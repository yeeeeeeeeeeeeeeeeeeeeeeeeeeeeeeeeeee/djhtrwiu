/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/crypto.h>
#include <linux/suspend_ioctls.h>
#include <crypto/aead.h>
#include <crypto/aes.h>

#define SNAPSHOT_ENCRYPTION_KEY_SIZE AES_KEYSIZE_128
#define SNAPSHOT_AUTH_TAG_SIZE 16

/* Define the number of pages in a single AEAD encryption chunk. */
#define CHUNK_SIZE 16

struct snapshot_data {
	struct snapshot_handle handle;
	int swap;
	int mode;
	bool frozen;
	bool ready;
	bool platform_support;
	bool free_bitmaps;
	dev_t dev;

#if defined(CONFIG_ENCRYPTED_HIBERNATION)
	struct crypto_aead *aead_tfm;
	struct aead_request *aead_req;
	void *crypt_pages[CHUNK_SIZE];
	u8 auth_tag[SNAPSHOT_AUTH_TAG_SIZE];
	struct scatterlist sg[CHUNK_SIZE + 2]; /* Add room for AD and auth tag. */
	size_t crypt_offset;
	size_t crypt_size;
	uint64_t crypt_total;
	uint64_t nonce_low;
	uint64_t nonce_high;
	struct key *key;
	u8 user_key[USWSUSP_USER_KEY_SIZE] __nonstring;
	bool user_key_valid;
	uint64_t meta_size;
#endif

};

extern struct snapshot_data snapshot_state;

/* kernel/power/swapenc.c routines */
#if defined(CONFIG_ENCRYPTED_HIBERNATION)

ssize_t snapshot_read_encrypted(struct snapshot_data *data,
				char __user *buf, size_t count, loff_t *offp);

ssize_t snapshot_write_encrypted(struct snapshot_data *data,
				 const char __user *buf, size_t count,
				 loff_t *offp);

void snapshot_teardown_encryption(struct snapshot_data *data);
int snapshot_get_encryption_key(struct snapshot_data *data,
				struct uswsusp_key_blob __user *key);

int snapshot_set_encryption_key(struct snapshot_data *data,
				struct uswsusp_key_blob __user *key);

int snapshot_set_user_key(struct snapshot_data *data,
	struct uswsusp_user_key __user *key);

loff_t snapshot_get_encrypted_image_size(loff_t raw_size);

int snapshot_finalize_decrypted_image(struct snapshot_data *data);

#define snapshot_encryption_enabled(data) (!!(data)->aead_tfm)

#else

ssize_t snapshot_read_encrypted(struct snapshot_data *data,
				char __user *buf, size_t count, loff_t *offp)
{
	return -ENOTTY;
}

ssize_t snapshot_write_encrypted(struct snapshot_data *data,
				 const char __user *buf, size_t count,
				 loff_t *offp)
{
	return -ENOTTY;
}

static void snapshot_teardown_encryption(struct snapshot_data *data) {}
static int snapshot_get_encryption_key(struct snapshot_data *data,
				       struct uswsusp_key_blob __user *key)
{
	return -ENOTTY;
}

static int snapshot_set_encryption_key(struct snapshot_data *data,
				       struct uswsusp_key_blob __user *key)
{
	return -ENOTTY;
}

static int snapshot_set_user_key(struct snapshot_data *data,
	struct uswsusp_user_key __user *key)
{
	return -ENOTTY;
}

static loff_t snapshot_get_encrypted_image_size(loff_t raw_size)
{
	return raw_size;
}

static int snapshot_finalize_decrypted_image(struct snapshot_data *data)
{
	return -ENOTTY;
}

#define snapshot_encryption_enabled(data) (0)

#endif
