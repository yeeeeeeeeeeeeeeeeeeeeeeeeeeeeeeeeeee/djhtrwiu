// SPDX-License-Identifier: GPL-2.0-only
/* This file provides encryption support for system snapshots. */

#include <linux/crypto.h>
#include <crypto/aead.h>
#include <crypto/gcm.h>
#include <keys/trusted-type.h>
#include <linux/key-type.h>
#include <crypto/sha.h>
#include <linux/random.h>
#include <linux/mm.h>
#include <linux/tpm.h>
#include <linux/uaccess.h>

#include "power.h"
#include "user.h"

/* sha256("To sleep, perchance to dream") */
static struct tpm_digest known_digest = { .alg_id = TPM_ALG_SHA256,
	.digest = {0x92, 0x78, 0x3d, 0x79, 0x2d, 0x00, 0x31, 0xb0, 0x55, 0xf9,
		   0x1e, 0x0d, 0xce, 0x83, 0xde, 0x1d, 0xc4, 0xc5, 0x8e, 0x8c,
		   0xf1, 0x22, 0x38, 0x6c, 0x33, 0xb1, 0x14, 0xb7, 0xec, 0x05,
		   0x5f, 0x49}};

/* sha256(sha256(empty_pcr | known_digest)) */
static const char expected_digest[] = {0x2f, 0x96, 0xf2, 0x1b, 0x70, 0xa9, 0xe8,
	0x42, 0x25, 0x8e, 0x66, 0x07, 0xbe, 0xbc, 0xe3, 0x1f, 0x2c, 0x84, 0x4a,
	0x3f, 0x85, 0x17, 0x31, 0x47, 0x9a, 0xa5, 0x53, 0xbb, 0x23, 0x0c, 0x32,
	0xf3};

/* Derive a key from the kernel and user keys for data encryption. */
static int snapshot_use_user_key(struct snapshot_data *data)
{
	u8 digest[SHA256_DIGEST_SIZE];
	struct trusted_key_payload *payload = data->key->payload.data[0];
	struct sha256_state sha256_state;

	/*
	 * Hash the kernel key and the user key together. This folds in the user
	 * key, but not in a way that gives the user mode predictable control
	 * over the key bits.
	 */
	sha256_init(&sha256_state);

	BUILD_BUG_ON(sizeof(payload->key) < SNAPSHOT_ENCRYPTION_KEY_SIZE);

	sha256_update(&sha256_state, payload->key, SNAPSHOT_ENCRYPTION_KEY_SIZE);
	sha256_update(&sha256_state, data->user_key, sizeof(data->user_key));
	sha256_final(&sha256_state, digest);

	BUILD_BUG_ON(SNAPSHOT_ENCRYPTION_KEY_SIZE > SHA256_DIGEST_SIZE);

	return crypto_aead_setkey(data->aead_tfm,
				  digest,
				  SNAPSHOT_ENCRYPTION_KEY_SIZE);
}

/* Check to see if it's time to switch to the user key, and do it if so. */
static int snapshot_check_user_key_switch(struct snapshot_data *data)
{
	if (data->user_key_valid && data->meta_size &&
	    data->crypt_total == data->meta_size) {
		return snapshot_use_user_key(data);
	}

	return 0;
}

/* Encrypt more data from the snapshot into the staging area. */
static int snapshot_encrypt_refill(struct snapshot_data *data)
{

	struct aead_request *req = data->aead_req;
	u8 nonce[GCM_AES_IV_SIZE];
	DECLARE_CRYPTO_WAIT(wait);
	size_t total = 0;
	int pg_idx;
	int res;

	if (data->crypt_total == 0) {
		data->meta_size = snapshot_get_meta_page_count() << PAGE_SHIFT;

	} else {
		res = snapshot_check_user_key_switch(data);
		if (res)
			return res;
	}

	/*
	 * The first buffer is the associated data, set to the offset to prevent
	 * attacks that rearrange chunks.
	 */
	sg_set_buf(&data->sg[0], &data->crypt_total, sizeof(data->crypt_total));

	/* Load the crypt buffer with snapshot pages. */
	for (pg_idx = 0; pg_idx < CHUNK_SIZE; pg_idx++) {
		void *buf = data->crypt_pages[pg_idx];

		/* Stop at the meta page boundary to potentially switch keys. */
		if (total &&
		    ((data->crypt_total + total) == data->meta_size))
			break;

		res = snapshot_read_next(&data->handle);
		if (res < 0)
			return res;
		if (res == 0)
			break;

		WARN_ON(res != PAGE_SIZE);

		/*
		 * Copy the page into the staging area. A future optimization
		 * could potentially skip this copy for lowmem pages.
		 */
		memcpy(buf, data_of(data->handle), PAGE_SIZE);
		sg_set_buf(&data->sg[1 + pg_idx], buf, PAGE_SIZE);
		total += PAGE_SIZE;
	}

	sg_set_buf(&data->sg[1 + pg_idx], &data->auth_tag, SNAPSHOT_AUTH_TAG_SIZE);
	aead_request_set_callback(req, 0, crypto_req_done, &wait);
	/*
	 * Use incrementing nonces for each chunk, since a 64 bit value won't
	 * roll into re-use for any given hibernate image.
	 */
	memcpy(&nonce[0], &data->nonce_low, sizeof(data->nonce_low));
	memcpy(&nonce[sizeof(data->nonce_low)],
	       &data->nonce_high,
	       sizeof(nonce) - sizeof(data->nonce_low));

	data->nonce_low += 1;
	/* Total does not include AAD or the auth tag. */
	aead_request_set_crypt(req, data->sg, data->sg, total, nonce);
	res = crypto_wait_req(crypto_aead_encrypt(req), &wait);
	if (res)
		return res;

	data->crypt_size = total;
	data->crypt_total += total;
	return 0;
}

/* Decrypt data from the staging area and push it to the snapshot. */
static int snapshot_decrypt_drain(struct snapshot_data *data)
{
	struct aead_request *req = data->aead_req;
	u8 nonce[GCM_AES_IV_SIZE];
	DECLARE_CRYPTO_WAIT(wait);
	int page_count;
	size_t total;
	int pg_idx;
	int res;

	/* Set up the associated data. */
	sg_set_buf(&data->sg[0], &data->crypt_total, sizeof(data->crypt_total));

	/*
	 * Get the number of full pages, which could be short at the end. There
	 * should also be a tag at the end, so the offset won't be an even page.
	 */
	page_count = data->crypt_offset >> PAGE_SHIFT;
	total = page_count << PAGE_SHIFT;
	if ((total == 0) || (total == data->crypt_offset))
		return -EINVAL;

	/*
	 * Load the sg list with the crypt buffer. Inline decrypt back into the
	 * staging buffer. A future optimization could decrypt directly into
	 * lowmem pages.
	 */
	for (pg_idx = 0; pg_idx < page_count; pg_idx++)
		sg_set_buf(&data->sg[1 + pg_idx], data->crypt_pages[pg_idx], PAGE_SIZE);

	/*
	 * It's possible this is the final decrypt, or the final decrypt of the
	 * meta region, and there are fewer than CHUNK_SIZE pages. If this is
	 * the case we would have just written the auth tag into the first few
	 * bytes of a new page. Copy to the tag if so.
	 */
	if ((page_count < CHUNK_SIZE) &&
	    (data->crypt_offset - total) == sizeof(data->auth_tag)) {

		memcpy(data->auth_tag,
			data->crypt_pages[pg_idx],
			sizeof(data->auth_tag));

	} else if (data->crypt_offset !=
		   ((CHUNK_SIZE << PAGE_SHIFT) + SNAPSHOT_AUTH_TAG_SIZE)) {

		return -EINVAL;
	}

	sg_set_buf(&data->sg[1 + pg_idx], &data->auth_tag, SNAPSHOT_AUTH_TAG_SIZE);
	aead_request_set_callback(req, 0, crypto_req_done, &wait);
	memcpy(&nonce[0], &data->nonce_low, sizeof(data->nonce_low));
	memcpy(&nonce[sizeof(data->nonce_low)],
	       &data->nonce_high,
	       sizeof(nonce) - sizeof(data->nonce_low));

	data->nonce_low += 1;
	aead_request_set_crypt(req, data->sg, data->sg, total + SNAPSHOT_AUTH_TAG_SIZE, nonce);
	res = crypto_wait_req(crypto_aead_decrypt(req), &wait);
	if (res)
		return res;

	data->crypt_size = 0;
	data->crypt_offset = 0;

	/* Push the decrypted pages further down the stack. */
	total = 0;
	for (pg_idx = 0; pg_idx < page_count; pg_idx++) {
		void *buf = data->crypt_pages[pg_idx];

		res = snapshot_write_next(&data->handle);
		if (res < 0)
			return res;
		if (res == 0)
			break;

		if (!data_of(data->handle))
			return -EINVAL;

		WARN_ON(res != PAGE_SIZE);

		/*
		 * Copy the page into the staging area. A future optimization
		 * could potentially skip this copy for lowmem pages.
		 */
		memcpy(data_of(data->handle), buf, PAGE_SIZE);
		total += PAGE_SIZE;
	}

	if (data->crypt_total == 0)
		data->meta_size = snapshot_get_meta_page_count() << PAGE_SHIFT;

	data->crypt_total += total;
	res = snapshot_check_user_key_switch(data);
	if (res)
		return res;

	return 0;
}

static ssize_t snapshot_read_next_encrypted(struct snapshot_data *data,
					    void **buf)
{
	size_t tag_off;

	/* Refill the encrypted buffer if it's empty. */
	if ((data->crypt_size == 0) ||
	    (data->crypt_offset >=
	     (data->crypt_size + SNAPSHOT_AUTH_TAG_SIZE))) {

		int rc;

		data->crypt_size = 0;
		data->crypt_offset = 0;
		rc = snapshot_encrypt_refill(data);
		if (rc < 0)
			return rc;
	}

	/* Return data pages if the offset is in that region. */
	if (data->crypt_offset < data->crypt_size) {
		size_t pg_idx = data->crypt_offset >> PAGE_SHIFT;
		size_t pg_off = data->crypt_offset & (PAGE_SIZE - 1);
		*buf = data->crypt_pages[pg_idx] + pg_off;
		return PAGE_SIZE - pg_off;
	}

	/* Use offsets just beyond the size to return the tag. */
	tag_off = data->crypt_offset - data->crypt_size;
	if (tag_off > SNAPSHOT_AUTH_TAG_SIZE)
		tag_off = SNAPSHOT_AUTH_TAG_SIZE;

	*buf = data->auth_tag + tag_off;
	return SNAPSHOT_AUTH_TAG_SIZE - tag_off;
}

static ssize_t snapshot_write_next_encrypted(struct snapshot_data *data,
					     void **buf)
{
	size_t tag_off;

	/* Return data pages if the offset is in that region. */
	if (data->crypt_offset < (PAGE_SIZE * CHUNK_SIZE)) {
		size_t pg_idx = data->crypt_offset >> PAGE_SHIFT;
		size_t pg_off = data->crypt_offset & (PAGE_SIZE - 1);
		size_t size_avail = PAGE_SIZE;
		*buf = data->crypt_pages[pg_idx] + pg_off;

		/*
		 * If this is the boundary where the meta pages end, then just
		 * return enough for the auth tag.
		 */
		if (data->meta_size && (data->crypt_total < data->meta_size)) {
			uint64_t total_done =
				data->crypt_total + data->crypt_offset;

			if ((total_done >= data->meta_size) &&
			    (total_done <
			     (data->meta_size + SNAPSHOT_AUTH_TAG_SIZE))) {

				size_avail = SNAPSHOT_AUTH_TAG_SIZE;
			}
		}

		return size_avail - pg_off;
	}

	/* Use offsets just beyond the size to return the tag. */
	tag_off = data->crypt_offset - (PAGE_SIZE * CHUNK_SIZE);
	if (tag_off > SNAPSHOT_AUTH_TAG_SIZE)
		tag_off = SNAPSHOT_AUTH_TAG_SIZE;

	*buf = data->auth_tag + tag_off;
	return SNAPSHOT_AUTH_TAG_SIZE - tag_off;
}

ssize_t snapshot_read_encrypted(struct snapshot_data *data,
				char __user *buf, size_t count, loff_t *offp)
{
	ssize_t total = 0;

	/* Loop getting buffers of varying sizes and copying to userspace. */
	while (count) {
		size_t copy_size;
		size_t not_done;
		void *src;
		ssize_t src_size = snapshot_read_next_encrypted(data, &src);

		if (src_size <= 0) {
			if (total == 0)
				return src_size;

			break;
		}

		copy_size = min(count, (size_t)src_size);
		not_done = copy_to_user(buf + total, src, copy_size);
		copy_size -= not_done;
		total += copy_size;
		count -= copy_size;
		data->crypt_offset += copy_size;
		if (copy_size == 0) {
			if (total == 0)
				return -EFAULT;

			break;
		}
	}

	*offp += total;
	return total;
}

ssize_t snapshot_write_encrypted(struct snapshot_data *data,
				 const char __user *buf, size_t count,
				 loff_t *offp)
{
	ssize_t total = 0;

	/* Loop getting buffers of varying sizes and copying from. */
	while (count) {
		size_t copy_size;
		size_t not_done;
		void *dst;
		ssize_t dst_size = snapshot_write_next_encrypted(data, &dst);

		if (dst_size <= 0) {
			if (total == 0)
				return dst_size;

			break;
		}

		copy_size = min(count, (size_t)dst_size);
		not_done = copy_from_user(dst, buf + total, copy_size);
		copy_size -= not_done;
		total += copy_size;
		count -= copy_size;
		data->crypt_offset += copy_size;
		if (copy_size == 0) {
			if (total == 0)
				return -EFAULT;

			break;
		}

		/*
		 * Drain the encrypted buffer if it's full, or if we hit the end
		 * of the meta pages and need a key change.
		 */
		if ((data->crypt_offset >=
		    ((PAGE_SIZE * CHUNK_SIZE) + SNAPSHOT_AUTH_TAG_SIZE)) ||
		    (data->meta_size && (data->crypt_total < data->meta_size) &&
		     ((data->crypt_total + data->crypt_offset) ==
		      (data->meta_size + SNAPSHOT_AUTH_TAG_SIZE)))) {

			int rc;

			rc = snapshot_decrypt_drain(data);
			if (rc < 0)
				return rc;
		}
	}

	*offp += total;
	return total;
}

void snapshot_teardown_encryption(struct snapshot_data *data)
{
	int i;

	/*
	 * Do NULL checks so this function can safely be called from error paths
	 * and other places where this context may not be fully set up.
	 */
	if (data->key) {
		key_revoke(data->key);
		key_put(data->key);
		data->key = NULL;
	}

	if (data->aead_req) {
		aead_request_free(data->aead_req);
		data->aead_req = NULL;
	}

	if (data->aead_tfm) {
		crypto_free_aead(data->aead_tfm);
		data->aead_tfm = NULL;
	}

	for (i = 0; i < CHUNK_SIZE; i++) {
		if (data->crypt_pages[i]) {
			free_page((unsigned long)data->crypt_pages[i]);
			data->crypt_pages[i] = NULL;
		}
	}

	memset(data->user_key, 0, sizeof(data->user_key));
}

static int tpm_setup_policy(struct tpm_chip *chip, int *session_handle)
{
	struct tpm_header *head;
	struct tpm_buf buf;
	char nonce[32] = {0x00};
	int rc;

	rc = tpm_buf_init(&buf, TPM2_ST_NO_SESSIONS,
			  TPM2_CC_START_AUTH_SESSION);
	if (rc)
		return rc;

	/* Decrypt key */
	tpm_buf_append_u32(&buf, TPM2_RH_NULL);

	/* Auth entity */
	tpm_buf_append_u32(&buf, TPM2_RH_NULL);

	/* Nonce - blank is fine here */
	tpm_buf_append_u16(&buf, sizeof(nonce));
	tpm_buf_append(&buf, nonce, sizeof(nonce));

	/* Encrypted secret - empty */
	tpm_buf_append_u16(&buf, 0);

	/* Session type - policy */
	tpm_buf_append_u8(&buf, 0x01);

	/* Encryption type - NULL */
	tpm_buf_append_u16(&buf, TPM_ALG_NULL);

	/* Hash type - SHA256 */
	tpm_buf_append_u16(&buf, TPM_ALG_SHA256);

	rc = tpm_send(chip, buf.data, tpm_buf_length(&buf));
	if (rc)
		goto out;

	head = (struct tpm_header *)buf.data;
	if (be32_to_cpu(head->length) != sizeof(struct tpm_header) +
	    sizeof(u32) + sizeof(u16) + sizeof(nonce)) {
		rc = -EINVAL;
		goto out;
	}

	*session_handle = be32_to_cpu(*(__be32 *)&buf.data[10]);
	memcpy(nonce, &buf.data[16], sizeof(nonce));
	tpm_buf_destroy(&buf);
	rc = tpm_buf_init(&buf, TPM2_ST_NO_SESSIONS, TPM2_CC_POLICY_PCR);
	if (rc)
		return rc;

	tpm_buf_append_u32(&buf, *session_handle);

	/* PCR digest - read from the PCR, we'll verify creation data later */
	tpm_buf_append_u16(&buf, 0);

	/* One PCR */
	tpm_buf_append_u32(&buf, 1);

	/* SHA256 banks */
	tpm_buf_append_u16(&buf, TPM_ALG_SHA256);

	/* Select PCR 23 */
	tpm_buf_append_u32(&buf, 0x03000080);
	rc = tpm_send(chip, buf.data, tpm_buf_length(&buf));
	if (rc)
		goto out;

out:
	tpm_buf_destroy(&buf);
	return rc;
}

static int tpm_policy_get_digest(struct tpm_chip *chip, int handle,
				 char *digest)
{
	struct tpm_header *head;
	struct tpm_buf buf;
	int rc;

	rc = tpm_buf_init(&buf, TPM2_ST_NO_SESSIONS, TPM2_CC_POLICY_GET_DIGEST);
	if (rc)
		return rc;

	tpm_buf_append_u32(&buf, handle);
	rc = tpm_send(chip, buf.data, tpm_buf_length(&buf));

	if (rc)
		goto out;

	head = (struct tpm_header *)buf.data;
	if (be32_to_cpu(head->length) != sizeof(struct tpm_header) +
	    sizeof(u16) + SHA256_DIGEST_SIZE) {
		rc = -EINVAL;
		goto out;
	}

	memcpy(digest, &buf.data[12], SHA256_DIGEST_SIZE);

out:
	tpm_buf_destroy(&buf);
	return rc;
}

static int snapshot_setup_encryption_common(struct snapshot_data *data)
{
	int i, rc;

	data->crypt_total = 0;
	data->crypt_offset = 0;
	data->crypt_size = 0;
	data->user_key_valid = false;
	memset(data->crypt_pages, 0, sizeof(data->crypt_pages));
	/* This only works once per hibernate. */
	if (data->aead_tfm)
		return -EINVAL;

	/* Set up the encryption transform */
	data->aead_tfm = crypto_alloc_aead("gcm(aes)", 0, 0);
	if (IS_ERR(data->aead_tfm)) {
		rc = PTR_ERR(data->aead_tfm);
		data->aead_tfm = NULL;
		return rc;
	}

	rc = -ENOMEM;
	data->aead_req = aead_request_alloc(data->aead_tfm, GFP_KERNEL);
	if (data->aead_req == NULL)
		goto setup_fail;

	/* Allocate the staging area */
	for (i = 0; i < CHUNK_SIZE; i++) {
		data->crypt_pages[i] = (void *)__get_free_page(GFP_ATOMIC);
		if (data->crypt_pages[i] == NULL)
			goto setup_fail;
	}

	sg_init_table(data->sg, CHUNK_SIZE + 2);

	/*
	 * The associated data will be the offset so that blocks can't be
	 * rearranged.
	 */
	aead_request_set_ad(data->aead_req, sizeof(data->crypt_total));
	rc = crypto_aead_setauthsize(data->aead_tfm, SNAPSHOT_AUTH_TAG_SIZE);
	if (rc)
		goto setup_fail;

	return 0;

setup_fail:
	snapshot_teardown_encryption(data);
	return rc;
}

static int snapshot_create_kernel_key(struct snapshot_data *data)
{
	/* Create a key sealed by the SRK. */
	const char *keytemplate =
		"new\t32\tkeyhandle=0x81000000\tcreationpcrs=0x00800000\tpolicydigest=%s";
	const struct cred *cred = current_cred();
	struct tpm_digest *digests = NULL;
	char policy[SHA256_DIGEST_SIZE];
	char *policydigest = NULL;
	int session_handle = -1;
	struct key *key = NULL;
	struct tpm_chip *chip;
	char *keyinfo = NULL;
	int ret, i;

	chip = tpm_default_chip();
	if (!chip)
		return -ENODEV;

	if (!(tpm_is_tpm2(chip))) {
		ret = -ENODEV;
		goto out_dev;
	}

	ret = tpm2_pcr_reset(chip, 23);
	if (ret)
		goto out;

	digests = kcalloc(chip->nr_allocated_banks, sizeof(struct tpm_digest),
			  GFP_KERNEL);
	if (!digests) {
		ret = -ENOMEM;
		goto out;
	}

	for (i = 0; i < chip->nr_allocated_banks; i++) {
		digests[i].alg_id = chip->allocated_banks[i].alg_id;
		if (digests[i].alg_id == known_digest.alg_id)
			memcpy(&digests[i], &known_digest, sizeof(known_digest));
	}

	ret = tpm_pcr_extend(chip, 23, digests);
	if (ret != 0)
		goto out;

	policydigest = kmalloc(SHA256_DIGEST_SIZE * 2 + 1, GFP_KERNEL);
	if (!policydigest) {
		ret = -ENOMEM;
		goto out;
	}

	ret = tpm_setup_policy(chip, &session_handle);
	if (ret != 0)
		goto out;

	ret = tpm_policy_get_digest(chip, session_handle, policy);
	if (ret != 0)
		goto out;

	bin2hex(policydigest, policy, SHA256_DIGEST_SIZE);
	policydigest[SHA256_DIGEST_SIZE * 2] = '\0';
	keyinfo = kasprintf(GFP_KERNEL, keytemplate, policydigest);
	if (!keyinfo) {
		ret = -ENOMEM;
		goto out;
	}

	key = key_alloc(&key_type_trusted, "swsusp", GLOBAL_ROOT_UID,
			GLOBAL_ROOT_GID, cred, 0, KEY_ALLOC_NOT_IN_QUOTA,
			NULL);

	if (IS_ERR(key)) {
		ret = PTR_ERR(key);
		key = NULL;
		goto out;
	}

	ret = key_instantiate_and_link(key, keyinfo, strlen(keyinfo) + 1, NULL,
				       NULL);
	if (ret != 0)
		goto out;

	data->key = key;
	key = NULL;

out:
	if (key) {
		key_revoke(key);
		key_put(key);
	}

	if (session_handle != -1) {
		if (tpm_try_get_ops(chip) == 0) {
			tpm2_flush_context(chip, session_handle);
			tpm_put_ops(chip);
		}
	}

	kfree(digests);
	kfree(keyinfo);
	kfree(policydigest);
	tpm2_pcr_reset(chip, 23);

out_dev:
	put_device(&chip->dev);
	return ret;
}

int snapshot_get_encryption_key(struct snapshot_data *data,
				struct uswsusp_key_blob __user *key)
{
	struct trusted_key_payload *payload;
	u8 nonce[USWSUSP_KEY_NONCE_SIZE];
	int rc;

	/* Don't pull a random key from a world that can be reset. */
	if (data->ready)
		return -EPIPE;

	rc = snapshot_setup_encryption_common(data);
	if (rc)
		return rc;

	/* Build a random starting nonce. */
	get_random_bytes(nonce, sizeof(nonce));
	memcpy(&data->nonce_low, &nonce[0], sizeof(data->nonce_low));
	memcpy(&data->nonce_high, &nonce[8], sizeof(data->nonce_high));

	/* Create a kernel key, and set it. */
	rc = snapshot_create_kernel_key(data);
	if (rc)
		goto fail;

	payload = data->key->payload.data[0];
	/* Install the key */
	rc = crypto_aead_setkey(data->aead_tfm, payload->key, SNAPSHOT_ENCRYPTION_KEY_SIZE);
	if (rc)
		goto fail;

	/* Hand the key back to user mode in sealed form. */
	rc = put_user(payload->blob_len, &key->blob_len);
	if (rc)
		goto fail;

	rc = copy_to_user(&key->blob, &payload->blob, payload->blob_len);
	if (rc)
		goto fail;

	/* The nonce just gets handed back in the clear. */
	rc = copy_to_user(&key->nonce, &nonce, sizeof(nonce));
	if (rc)
		goto fail;

	return 0;

fail:
	snapshot_teardown_encryption(data);
	return rc;
}

static int snapshot_load_kernel_key(struct snapshot_data *data,
				    struct uswsusp_key_blob *blob)
{

	char *keytemplate = "load\t%s\tkeyhandle=0x81000000\tpolicyhandle=0x%x";
	const struct cred *cred = current_cred();
	struct trusted_key_payload *payload;
	char certhash[SHA256_DIGEST_SIZE];
	struct tpm_digest *digests = NULL;
	char *blobstring = NULL;
	int session_handle = -1;
	struct key *key = NULL;
	struct tpm_chip *chip;
	char *keyinfo = NULL;
	int i, ret;

	chip = tpm_default_chip();
	if (!chip)
		return -ENODEV;

	if (!(tpm_is_tpm2(chip))) {
		ret = -ENODEV;
		goto out_dev;
	}

	ret = tpm2_pcr_reset(chip, 23);
	if (ret)
		goto out;

	digests = kcalloc(chip->nr_allocated_banks, sizeof(struct tpm_digest),
			  GFP_KERNEL);
	if (!digests) {
		ret = -ENOMEM;
		goto out;
	}

	for (i = 0; i < chip->nr_allocated_banks; i++) {
		digests[i].alg_id = chip->allocated_banks[i].alg_id;
		if (digests[i].alg_id == known_digest.alg_id)
			memcpy(&digests[i], &known_digest, sizeof(known_digest));
	}

	ret = tpm_pcr_extend(chip, 23, digests);
	if (ret != 0)
		goto out;

	ret = tpm_setup_policy(chip, &session_handle);
	if (ret != 0)
		goto out;

	blobstring = kmalloc(blob->blob_len * 2 + 1, GFP_KERNEL);
	if (!blobstring) {
		ret = -ENOMEM;
		goto out;
	}

	bin2hex(blobstring, blob->blob, blob->blob_len);
	blobstring[blob->blob_len * 2] = '\0';
	keyinfo = kasprintf(GFP_KERNEL, keytemplate, blobstring,
			    session_handle);

	if (!keyinfo) {
		ret = -ENOMEM;
		goto out;
	}

	key = key_alloc(&key_type_trusted, "swsusp", GLOBAL_ROOT_UID,
			GLOBAL_ROOT_GID, cred, 0, KEY_ALLOC_NOT_IN_QUOTA,
			NULL);

	if (IS_ERR(key)) {
		ret = PTR_ERR(key);
		key = NULL;
		goto out;
	}

	ret = key_instantiate_and_link(key, keyinfo, strlen(keyinfo) + 1, NULL,
				       NULL);
	if (ret != 0)
		goto out;

	/* Verify the creation hash matches the creation data. */
	payload = key->payload.data[0];
	if (!payload->creation || !payload->creation_hash ||
	    (payload->creation_len < 3) ||
	    (payload->creation_hash_len < SHA256_DIGEST_SIZE)) {
		ret = -EINVAL;
		goto out;
	}

	sha256(payload->creation + 2, payload->creation_len - 2, certhash);
	if (memcmp(payload->creation_hash + 2, certhash, SHA256_DIGEST_SIZE) != 0) {
		ret = -EINVAL;
		goto out;
	}

	/* We now know that the creation data is authentic - parse it */

	/* TPML_PCR_SELECTION.count */
	if (be32_to_cpu(*(__be32 *)&payload->creation[2]) != 1) {
		ret = -EINVAL;
		goto out;
	}

	if (be16_to_cpu(*(__be16 *)&payload->creation[6]) != TPM_ALG_SHA256) {
		ret = -EINVAL;
		goto out;
	}

	if (*(char *)&payload->creation[8] != 3) {
		ret = -EINVAL;
		goto out;
	}

	/* PCR 23 selected */
	if (be32_to_cpu(*(__be32 *)&payload->creation[8]) != 0x03000080) {
		ret = -EINVAL;
		goto out;
	}

	if (be16_to_cpu(*(__be16 *)&payload->creation[12]) !=
	    SHA256_DIGEST_SIZE) {
		ret = -EINVAL;
		goto out;
	}

	/* Verify PCR 23 contained the expected value when the key was created. */
	if (memcmp(&payload->creation[14], expected_digest,
		   SHA256_DIGEST_SIZE) != 0) {

		ret = -EINVAL;
		goto out;
	}

	data->key = key;
	key = NULL;

out:
	if (key) {
		key_revoke(key);
		key_put(key);
	}

	if (session_handle != -1) {
		if (tpm_try_get_ops(chip) == 0) {
			tpm2_flush_context(chip, session_handle);
			tpm_put_ops(chip);
		}
	}

	kfree(keyinfo);
	kfree(blobstring);
	kfree(digests);
	tpm2_pcr_reset(chip, 23);

out_dev:
	put_device(&chip->dev);
	return ret;
}

int snapshot_set_encryption_key(struct snapshot_data *data,
				struct uswsusp_key_blob __user *key)
{
	struct uswsusp_key_blob blob;
	struct trusted_key_payload *payload;
	int rc;

	/* It's too late if data's been pushed in. */
	if (data->handle.cur)
		return -EPIPE;

	rc = snapshot_setup_encryption_common(data);
	if (rc)
		return rc;

	/* Load the key from user mode. */
	rc = copy_from_user(&blob, key, sizeof(struct uswsusp_key_blob));
	if (rc)
		goto crypto_setup_fail;

	if (blob.blob_len > sizeof(key->blob)) {
		rc = -EINVAL;
		goto crypto_setup_fail;
	}

	rc = snapshot_load_kernel_key(data, &blob);
	if (rc)
		goto crypto_setup_fail;

	payload = data->key->payload.data[0];
	rc = crypto_aead_setkey(data->aead_tfm,
				payload->key,
				SNAPSHOT_ENCRYPTION_KEY_SIZE);

	if (rc)
		goto crypto_setup_fail;

	/* Load the starting nonce. */
	memcpy(&data->nonce_low, &blob.nonce[0], sizeof(data->nonce_low));
	memcpy(&data->nonce_high, &blob.nonce[8], sizeof(data->nonce_high));
	return 0;

crypto_setup_fail:
	snapshot_teardown_encryption(data);
	return rc;
}

static loff_t snapshot_encrypted_byte_count(loff_t plain_size)
{
	loff_t pages = plain_size >> PAGE_SHIFT;
	loff_t chunks = (pages + (CHUNK_SIZE - 1)) / CHUNK_SIZE;
	/*
	 * The encrypted size is the normal size, plus a stitched in
	 * authentication tag for every chunk of pages.
	 */
	return plain_size + (chunks * SNAPSHOT_AUTH_TAG_SIZE);
}

static loff_t snapshot_get_meta_data_size(void)
{
	loff_t pages = snapshot_get_meta_page_count();

	return snapshot_encrypted_byte_count(pages << PAGE_SHIFT);
}

int snapshot_set_user_key(struct snapshot_data *data,
	struct uswsusp_user_key __user *key)
{
	struct uswsusp_user_key user_key;
	unsigned int key_len;
	int rc;
	loff_t size;

	/*
	 * Return the metadata size, the number of bytes that can be fed in before
	 * the user data key is needed at resume time.
	 */
	size = snapshot_get_meta_data_size();
	rc = put_user(size, &key->meta_size);
	if (rc)
		return rc;

	rc = copy_from_user(&user_key, key, sizeof(struct uswsusp_user_key));
	if (rc)
		return rc;

	BUILD_BUG_ON(sizeof(data->user_key) < sizeof(user_key.key));

	key_len = min_t(__u32, user_key.key_len, sizeof(data->user_key));
	if (key_len < 8)
		return -EINVAL;

	/* Don't allow it if it's too late. */
	if (data->crypt_total > data->meta_size)
		return -EBUSY;

	memset(data->user_key, 0, sizeof(data->user_key));
	memcpy(data->user_key, user_key.key, key_len);
	data->user_key_valid = true;
	/* Install the key if the user is just under the wire. */
	rc = snapshot_check_user_key_switch(data);
	if (rc)
		return rc;

	return 0;
}

loff_t snapshot_get_encrypted_image_size(loff_t raw_size)
{
	loff_t pages = raw_size >> PAGE_SHIFT;
	loff_t meta_size;

	pages -= snapshot_get_meta_page_count();
	meta_size = snapshot_get_meta_data_size();
	return snapshot_encrypted_byte_count(pages << PAGE_SHIFT) + meta_size;
}

int snapshot_finalize_decrypted_image(struct snapshot_data *data)
{
	int rc;

	if (data->crypt_offset != 0) {
		rc = snapshot_decrypt_drain(data);
		if (rc)
			return rc;
	}

	return 0;
}
