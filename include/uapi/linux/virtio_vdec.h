/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Virtio Video Decoder
 *
 * Copyright 2019 Google LLC.
 *
 * This header is BSD licensed so anyone can use the definitions to implement
 * compatible drivers/servers.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. Neither the name of IBM nor the names of its contributors
 *    may be used to endorse or promote products derived from this software
 *    without specific prior written permission.
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
 * FOR A PARTICULAR PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL IBM OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF
 * USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
 * OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT
 * OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */
#ifndef _LINUX_VIRTIO_VDEC_H
#define _LINUX_VIRTIO_VDEC_H
#include <linux/types.h>
#define VIRTIO_VDEC_VQ_IN 0
#define VIRTIO_VDEC_VQ_OUT 1
#define VIRTIO_VDEC_QUEUE_COUNT 2
#define VIRTIO_VDEC_NUM_FORMATS 32
#define VIRTIO_VDEC_NUM_PLANES 3
/*
 * Query
 */
struct virtio_vdec_range {
	__le32 min;
	__le32 max;
	__le32 step;
};
struct virtio_vdec_format_desc {
	__le32 fourcc;
	/*
	 * For coded formats: Bit (1 << N) corresponds to raw_formats[N].
	 * For raw formats:   Bit (1 << N) corresponds to coded_formats[N].
	 * entry is invalid if 0
	 */
	__le32 mask;
	/*
	 * For coded formats: Stream coded resolution.
	 * For raw formats:   Frame buffer resolution.
	 */
	struct virtio_vdec_range width;
	struct virtio_vdec_range height;
};
struct virtio_vdec_guest_req_query {
	__le32 reserved[2];
};
struct virtio_vdec_host_req_query {
	struct virtio_vdec_format_desc coded_formats[VIRTIO_VDEC_NUM_FORMATS];
	struct virtio_vdec_format_desc raw_formats[VIRTIO_VDEC_NUM_FORMATS];
};
/*
 * Open
 */
struct virtio_vdec_guest_req_open {
	__le32 coded_fourcc;
};
/*
 * Buffer registration
 */
#define VIRTIO_VDEC_GUEST_REQ_BUFFER_TYPE_BITSTREAM 0
#define VIRTIO_VDEC_GUEST_REQ_BUFFER_TYPE_FRAME 1
struct virtio_vdec_guest_req_set_buffer_count {
	__le32 type;
	__le32 buffer_count;
};
struct virtio_vdec_host_req_set_buffer_count {
	__le32 type;
	__le32 buffer_count;
};
#define VIRTIO_VDEC_NUM_PLANES 3
struct virtio_vdec_guest_req_register_buffer {
	__le32 type;
	__le32 index;
	__le32 num_planes;
	struct virtio_vdec_plane {
		__le32 handle;
		__le32 offset;
		__le32 length;
	} planes[VIRTIO_VDEC_NUM_PLANES];
};
struct virtio_vdec_host_req_register_buffer {
	__le32 type;
	__le32 index;
};
/*
 * Decode
 */
struct virtio_vdec_guest_req_frame_buffer {
	__le32 index;
	struct virtio_vdec_frame_buffer_plane {
		/* starts from the offset set at buffer registration time */
		__le32 offset;
		__le32 stride;
		__le32 length; /* length of plane data */
	} planes[VIRTIO_VDEC_NUM_PLANES];
};
struct virtio_vdec_guest_req_bitstream_buffer {
	__le32 index;
	__le32 offset;
	__le32 length; /* length of valid data */
	__le64 cookie;
};
/*
 * Stream info
 */
struct virtio_vdec_host_req_stream_info {
	__le32 raw_fourcc;
	__le32 fb_width;
	__le32 fb_height;
	__le32 min_frame_buffer_count;
	__le32 max_frame_buffer_count;
	struct virtio_vdec_host_req_stream_crop {
		__le32 left;
		__le32 top;
		__le32 width;
		__le32 height;
	} crop;
};
struct virtio_vdec_host_req_frame_buffer {
	__le32 index;
	__le64 cookie;
};
struct virtio_vdec_host_req_bitstream_buffer {
	__le32 index;
};
/*
 * Request & Response
 */
struct virtio_vdec_guest_req {
#define VIRTIO_VDEC_GUEST_REQ_QUERY 0		 /* global*/
#define VIRTIO_VDEC_GUEST_REQ_OPEN 1		 /* per-instance */
#define VIRTIO_VDEC_GUEST_REQ_SET_BUFFER_COUNT 2 /* per-instance */
#define VIRTIO_VDEC_GUEST_REQ_REGISTER_BUFFER 3  /* per-instance */
#define VIRTIO_VDEC_GUEST_REQ_ACK_STREAM_INFO 4  /* per-instance */
#define VIRTIO_VDEC_GUEST_REQ_FRAME_BUFFER 5     /* per-instance */
#define VIRTIO_VDEC_GUEST_REQ_BITSTREAM_BUFFER 6 /* per-instance */
#define VIRTIO_VDEC_GUEST_REQ_DRAIN 7		 /* per-instance */
#define VIRTIO_VDEC_GUEST_REQ_FLUSH 8		 /* per-instance */
#define VIRTIO_VDEC_GUEST_REQ_CLOSE 9		 /* per-instance */
	__le32 type;
	__le32 instance_id;
	__le32 reserved;
	union {
		struct virtio_vdec_guest_req_query query;
		struct virtio_vdec_guest_req_open open;
		struct virtio_vdec_guest_req_set_buffer_count set_buffer_count;
		struct virtio_vdec_guest_req_register_buffer register_buffer;
		struct virtio_vdec_guest_req_frame_buffer fb;
		struct virtio_vdec_guest_req_bitstream_buffer bitstream;
	};
};
struct virtio_vdec_host_req {
#define VIRTIO_VDEC_HOST_REQ_QUERY 0
#define VIRTIO_VDEC_HOST_REQ_OPEN 1
#define VIRTIO_VDEC_HOST_REQ_SET_BUFFER_COUNT 2
#define VIRTIO_VDEC_HOST_REQ_REGISTER_BUFFER 3
/* Stream information (resolution, etc.) */
#define VIRTIO_VDEC_HOST_REQ_STREAM_INFO 4
/* Frame buffer with decoded frame */
#define VIRTIO_VDEC_HOST_REQ_FRAME_BUFFER 5
/* Bitstream buffer that was already decoded */
#define VIRTIO_VDEC_HOST_REQ_BITSTREAM_BUFFER 6
/* The decoder completed a drain requested by the driver */
#define VIRTIO_VDEC_HOST_REQ_DRAINED 7
/* The decoder completed a flush requested by the driver */
#define VIRTIO_VDEC_HOST_REQ_FLUSHED 8
#define VIRTIO_VDEC_HOST_REQ_CLOSE 9
/* The frame returned contained an embedded End Of Stream mark */
#define VIRTIO_VDEC_HOST_REQ_EOS 64
/* Error that is not associated with any guest request */
#define VIRTIO_VDEC_HOST_REQ_NOTIFY_ERROR 128
	__le32 type; /* VIRTIO_VDEC_HOST_REQ_* */
/* TODO(keiichiw): more precise errors */
#define VIRTIO_VDEC_HOST_REQ_RESULT_SUCCESS 0
#define VIRTIO_VDEC_HOST_REQ_RESULT_ERROR 1
	__le32 result;
	__le32 instance_id;
	__le32 reserved; /* for 64-bit alignment */
	union {
		struct virtio_vdec_host_req_query query;
		struct virtio_vdec_host_req_set_buffer_count set_buffer_count;
		struct virtio_vdec_host_req_register_buffer register_buffer;
		struct virtio_vdec_host_req_stream_info stream_info;
		struct virtio_vdec_host_req_frame_buffer frame_buffer;
		struct virtio_vdec_host_req_bitstream_buffer bitstream_buffer;
	};
};
#endif /* _LINUX_VIRTIO_VDEC_H */
