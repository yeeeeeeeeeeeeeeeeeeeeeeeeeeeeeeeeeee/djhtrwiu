/*
 * Squashfs - a compressed read only filesystem for Linux
 *
 * Copyright (c) 2002, 2003, 2004, 2005, 2006, 2007, 2008
 * Phillip Lougher <phillip@squashfs.org.uk>
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2,
 * or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 *
 * block.c
 */

/*
 * This file implements the low-level routines to read and decompress
 * datablocks and metadata blocks.
 */

#include <linux/fs.h>
#include <linux/vfs.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/buffer_head.h>
#include <linux/bio.h>
#include <linux/pagemap.h>

#include "squashfs_fs.h"
#include "squashfs_fs_sb.h"
#include "squashfs.h"
#include "decompressor.h"
#include "page_actor.h"

struct squashfs_read_request {
	struct super_block *sb;
	u64 index;
	int length;
	int compressed;
	int offset;
	u64 read_end;
	struct squashfs_page_actor *output;

	enum {
		SQUASHFS_METADATA,
		SQUASHFS_DATA,
	} data_type;

	int *res;
	int *bytes_read;
	int *bytes_uncompressed;

	int nr_buffers;
	struct buffer_head **bh;
};

struct squashfs_bio_request {
	struct buffer_head **bh;
	int nr_buffers;
};

static int squashfs_bh_to_actor(struct buffer_head **bh, int nr_buffers,
				struct squashfs_page_actor *actor,
				int blk_offset, int req_length, int blk_size)
{
	int bytes_to_copy = 0, copied_bytes = 0;
	int actor_offset = 0, bh_offset = 0;
	const int input_size = nr_buffers * blk_size;
	const int output_capacity = actor->pages * PAGE_SIZE;
	void *actor_addr = squashfs_first_page(actor);

	if (blk_offset + req_length > input_size ||
	    req_length > output_capacity)
		return -EIO;

	while (copied_bytes < req_length) {
		bytes_to_copy = min_t(int, blk_size - blk_offset,
				      PAGE_SIZE - actor_offset);
		bytes_to_copy = min_t(int, bytes_to_copy,
				      req_length - copied_bytes);
		memcpy(actor_addr + actor_offset,
		       bh[bh_offset]->b_data + blk_offset, bytes_to_copy);

		actor_offset += bytes_to_copy;
		copied_bytes += bytes_to_copy;
		blk_offset += bytes_to_copy;

		if (actor_offset >= PAGE_SIZE) {
			actor_offset = 0;
			actor_addr = squashfs_next_page(actor);
		}
		if (blk_offset >= blk_size) {
			blk_offset = 0;
			put_bh(bh[bh_offset++]);
		}
	}
	squashfs_finish_page(actor);
	return 0;
}

static void put_bh_array(struct buffer_head **bh, int start, int len)
{
	int i;

	for (i = start; i < start + len; ++i) {
		if (bh[i])
			put_bh(bh[i]);
	}
}

static int squashfs_bio_submit(struct squashfs_read_request *req);

static void squashfs_process_blocks(struct squashfs_read_request *req)
{
	int error = 0;
	int i, length;
	struct squashfs_sb_info *msblk = req->sb->s_fs_info;
	struct squashfs_page_actor *actor = req->output;
	struct buffer_head **bh = req->bh;
	int nr_buffers = req->nr_buffers;

	for (i = 0; i < nr_buffers; ++i) {
		if (!bh[i])
			continue;
		wait_on_buffer(bh[i]);
		if (!buffer_uptodate(bh[i]))
			error = -EIO;
	}
	if (error)
		goto cleanup;

	if (req->data_type == SQUASHFS_METADATA) {
		/* Extract the length of the metadata block */
		if (req->offset != msblk->devblksize - 1)
			length = *((u16 *)(bh[0]->b_data + req->offset));
		else {
			length = bh[0]->b_data[req->offset];
			length |= bh[1]->b_data[0] << 8;
		}
		req->compressed = SQUASHFS_COMPRESSED(length);
		length = SQUASHFS_COMPRESSED_SIZE(length);
		req->length = length;
		if (req->index + length + 2 > req->read_end) {
			put_bh_array(bh, 0, nr_buffers);
			req->data_type = SQUASHFS_DATA;
			req->index += 2;
			kfree(req->bh);
			req->bh = NULL;
			squashfs_bio_submit(req);
			return;
		}
		req->offset = (req->offset + 2) % PAGE_SIZE;
		if (req->offset < 2) {
			put_bh(bh[0]);
			++bh;
			--nr_buffers;
		}
	}
	if (req->bytes_read)
		*req->bytes_read = req->length;

	if (req->compressed) {
		req->length = squashfs_decompress(msblk, bh, nr_buffers,
			req->offset, req->length, actor);
		if (req->length < 0)
			error = -EIO;
	} else {
		error = squashfs_bh_to_actor(bh, nr_buffers, req->output,
					     req->offset, req->length,
					     msblk->devblksize);
	}

cleanup:
	if (req->bytes_uncompressed)
		*req->bytes_uncompressed = req->length;
	if (error)
		put_bh_array(bh, 0, nr_buffers);

	*req->res = error;
}

static void squashfs_bio_end_io(struct bio *bio)
{
	int i;
	int error = bio->bi_status;
	struct squashfs_bio_request *bio_req = bio->bi_private;

	bio_put(bio);

	for (i = 0; i < bio_req->nr_buffers; ++i) {
		if (!bio_req->bh[i])
			continue;
		if (error)
			clear_buffer_uptodate(bio_req->bh[i]);
		else
			set_buffer_uptodate(bio_req->bh[i]);
		unlock_buffer(bio_req->bh[i]);
	}
	kfree(bio_req);
}

static struct buffer_head **
create_buffer_head_array(const struct squashfs_read_request *req, u64 block)
{
	int i;
	struct buffer_head **bh;

	bh = kmalloc_array(req->nr_buffers, sizeof(*bh), GFP_NOIO);
	if (!bh)
		return NULL;

	for (i = 0; i < req->nr_buffers; ++i) {
		bh[i] = sb_getblk(req->sb, block + i);
		if (!bh[i]) {
			put_bh_array(bh, 0, i);
			kfree(bh);
			return NULL;
		}
	}
	return bh;
}

static int squashfs_bio_submit(struct squashfs_read_request *req)
{
	struct bio *bio = NULL;
	struct buffer_head *bh;
	struct squashfs_bio_request *bio_req = NULL;
	int i = 0, prev_block = 0;
	struct squashfs_sb_info *msblk = req->sb->s_fs_info;

	const u64 read_start = round_down(req->index, msblk->devblksize);
	const u64 read_end = round_up(req->index + req->length,
				      msblk->devblksize);
	sector_t block = read_start >> msblk->devblksize_log2;
	const sector_t block_end = read_end >> msblk->devblksize_log2;
	int offset = read_start - round_down(req->index, PAGE_SIZE);
	const int nr_buffers = block_end - block;
	const int blksz = msblk->devblksize;
	const int bio_max_pages = min_t(int, nr_buffers, BIO_MAX_PAGES);

	/* Setup the request */
	req->read_end = read_end;
	req->offset = req->index - read_start;
	req->nr_buffers = nr_buffers;
	req->bh = create_buffer_head_array(req, block);
	if (!req->bh)
		goto alloc_failed;

	/* Create and submit the BIOs */
	for (i = 0; i < nr_buffers; ++i, offset += blksz) {
		bh = req->bh[i];
		if (!bh || !trylock_buffer(bh))
			continue;
		if (buffer_uptodate(bh)) {
			unlock_buffer(bh);
			continue;
		}
		offset %= PAGE_SIZE;

		/* Append the buffer to the current BIO if it is contiguous */
		if (bio && bio_req && prev_block + 1 == i) {
			if (bio_add_page(bio, bh->b_page, blksz, offset)) {
				bio_req->nr_buffers += 1;
				prev_block = i;
				continue;
			}
		}

		/* Otherwise, submit the current BIO and create a new one */
		if (bio)
			submit_bio(bio);

		bio_req = kcalloc(1, sizeof(struct squashfs_bio_request),
				  GFP_NOIO);
		if (!bio_req)
			goto req_alloc_failed;

		bio = bio_alloc(GFP_NOIO, bio_max_pages);
		if (!bio)
			goto bio_alloc_failed;

		bio_set_dev(bio, req->sb->s_bdev);
		bio->bi_iter.bi_sector =
			(block + i) << (msblk->devblksize_log2 - 9);
		bio->bi_private = bio_req;
		bio->bi_end_io = squashfs_bio_end_io;
		bio->bi_opf = READ;

		bio_req->bh = &req->bh[i];
		bio_add_page(bio, bh->b_page, blksz, offset);
		bio_req->nr_buffers += 1;
		prev_block = i;
	}
	if (bio)
		submit_bio(bio);

	squashfs_process_blocks(req);
	return 0;

bio_alloc_failed:
	kfree(bio_req);
req_alloc_failed:
	unlock_buffer(bh);
	put_bh_array(req->bh, i, nr_buffers - i);
	while (--i >= 0)
		if (req->bh[i])
			wait_on_buffer(req->bh[i]);
alloc_failed:
	*req->res = -ENOMEM;
	return -ENOMEM;
}

static int read_metadata_block(struct squashfs_read_request *req,
			       u64 *next_index)
{
	int ret, error, bytes_read = 0, bytes_uncompressed = 0;
	struct squashfs_sb_info *msblk = req->sb->s_fs_info;

	if (req->index + 2 > msblk->bytes_used) {
		*req->res = -EINVAL;
		return -EINVAL;
	}
	req->data_type = SQUASHFS_METADATA;
	req->length = 2;

	/* Do not read beyond the end of the device */
	if (req->index + req->length > msblk->bytes_used)
		req->length = msblk->bytes_used - req->index;

	req->res = &error;
	req->bytes_read = &bytes_read;
	req->bytes_uncompressed = &bytes_uncompressed;

	TRACE("Metadata block @ 0x%llx, %scompressed size %d, src size %d\n",
	      req->index, req->compressed ? "" : "un", bytes_read,
	      req->output->length);

	ret = squashfs_bio_submit(req);
	if (ret)
		return ret;
	if (error)
		return error;
	if (next_index)
		*next_index += 2 + bytes_read;

	return bytes_uncompressed;
}

static int read_data_block(struct squashfs_read_request *req, int length,
			   u64 *next_index)
{
	int ret, error = 0, bytes_uncompressed = 0, bytes_read = 0;

	req->data_type = SQUASHFS_DATA;
	req->compressed = SQUASHFS_COMPRESSED_BLOCK(length);
	req->length = length = SQUASHFS_COMPRESSED_SIZE_BLOCK(length);

	req->res = &error;
	req->bytes_read = &bytes_read;
	req->bytes_uncompressed = &bytes_uncompressed;

	TRACE("Data block @ 0x%llx, %scompressed size %d, src size %d\n",
	      req->index, req->compressed ? "" : "un", req->length,
	      req->output->length);

	ret = squashfs_bio_submit(req);
	if (ret)
		return ret;
	ret = error ? error : bytes_uncompressed;
	if (next_index)
		*next_index += length;
	return ret;
}

/*
 * Read and decompress a metadata block or datablock.  Length is non-zero
 * if a datablock is being read (the size is stored elsewhere in the
 * filesystem), otherwise the length is obtained from the first two bytes of
 * the metadata block.  A bit in the length field indicates if the block
 * is stored uncompressed in the filesystem (usually because compression
 * generated a larger block - this does occasionally happen with compression
 * algorithms).
 */
int squashfs_read_data(struct super_block *sb, u64 index, int length,
		       u64 *next_index, struct squashfs_page_actor *output)
{
	struct squashfs_read_request req;

	memset(&req, 0, sizeof(req));
	req.sb = sb;
	req.index = index;
	req.output = output;

	if (next_index)
		*next_index = index;

	if (length)
		length = read_data_block(&req, length, next_index);
	else
		length = read_metadata_block(&req, next_index);

	kfree(req.bh);

	if (length < 0) {
		ERROR("squashfs_read_data failed to read block 0x%llx\n",
					(unsigned long long)index);
		return -EIO;
	}

	return length;
}
