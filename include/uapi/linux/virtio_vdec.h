/*
 * Virtio Video Decoding Device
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

#define VIRTIO_VDEC_VQ_IN		0
#define VIRTIO_VDEC_VQ_OUT		1
#define VIRTIO_VDEC_QUEUE_COUNT	2

#define VIRTIO_VDEC_NUM_FORMATS	32
#define VIRTIO_VDEC_NUM_PLANES		3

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
	// For coded formats: Bit (1 << N) corresponds to raw_formats[N].
	// For raw formats:   Bit (1 << N) corresponds to coded_formats[N].
	__le32 mask; // entry invalid if 0
	// For coded formats: Stream coded resolution.
	// For raw formats:   Frame buffer resolution.
	struct virtio_vdec_range width;
	struct virtio_vdec_range height;
};

struct virtio_vdec_req_query {
	__le32 reserved[2];
};

struct virtio_vdec_resp_query {
	struct virtio_vdec_format_desc coded_formats[VIRTIO_VDEC_NUM_FORMATS];
	struct virtio_vdec_format_desc raw_formats[VIRTIO_VDEC_NUM_FORMATS];
};


/*
 * Open
 */

struct virtio_vdec_req_open {
	__le32 coded_fourcc;
	__le32 reserved;
};

struct virtio_vdec_resp_open {
	__le32 instance_id;
	__le32 reserved;
};


/*
 * Decode
 */

struct virtio_vdec_buffer {
	__le32 handle;
	__le32 offset;
	__le32 length; // length of valid data
	__le32 stride; // ignored for coded formats
	__le32 tag; // a tag to associate buffers in requests and responses
	__le32 reserved;
};

struct virtio_vdec_req_decode {
	__le32 instance_id;

// The request follows the stream information update
#define VIRTIO_VDEC_DECODE_ACK_STREAM_INFO	(1 << 0)
// The request includes a frame buffer to use for next frames
#define VIRTIO_VDEC_DECODE_FRAME_BUFFER		(1 << 1)
// The request includes a bitstream buffer with coded data
#define VIRTIO_VDEC_DECODE_BITSTREAM_BUFFER	(1 << 2)
// Tell the decoder to complete any enqueued decoding now
#define VIRTIO_VDEC_DECODE_DRAIN			(1 << 3)
// Tell the decoder to drop any enqueued decoding requests before this one
#define VIRTIO_VDEC_DECODE_FLUSH			(1 << 4)
	__le32 flags;

	// valid if (flags & VIRTIO_VDEC_DECODE_FRAME_BUFFER)
	struct virtio_vdec_buffer frame_buffer[VIRTIO_VDEC_NUM_PLANES];
	// valid if (flags & VIRTIO_VDEC_DECODE_BITSTREAM_BUFFER)
	struct virtio_vdec_buffer bitstream_buffer;
};

struct virtio_vdec_stream_info {
	__le32 raw_fourcc;
	__le32 fb_width;
	__le32 fb_height;

	struct {
		__le32 left;
		__le32 top;
		__le32 width;
		__le32 height;
	} crop;
};

struct virtio_vdec_resp_decode {
	__le32 instance_id;

// The response includes stream information (resolution, etc.)
#define VIRTIO_VDEC_DECODE_RESP_STREAM_INFO		(1 << 0)
// The response includes a frame buffer with decoded frame
#define VIRTIO_VDEC_DECODE_RESP_FRAME_BUFFER		(1 << 1)
// The response includes a frame buffer with decoded frame
#define VIRTIO_VDEC_DECODE_RESP_BITSTREAM_BUFFER	(1 << 2)
// The decoder completed a drain requested by the driver
#define VIRTIO_VDEC_DECODE_RESP_DRAINED			(1 << 3)
// The decoder completed a flush requested by the driver
#define VIRTIO_VDEC_DECODE_RESP_FLUSHED			(1 << 4)
// The frame returned contained an embedded End Of Stream mark
#define VIRTIO_VDEC_DECODE_RESP_EOS			(1 << 5)
// Given bitstream buffer triggered a decode error
#define VIRTIO_VDEC_DECODE_RESP_BITSTREAM_ERROR	(1 << 6)
// Decoding into given frame buffer ended with error
#define VIRTIO_VDEC_DECODE_RESP_FRAME_BUFFER_ERROR	(1 << 7)
	__le32 flags;

	// valid if (flags & VIRTIO_VDEC_DECODE_RESP_STREAM_INFO)
	struct virtio_vdec_stream_info stream_info;
	// valid if (flags & VIRTIO_VDEC_DECODE_RESP_FRAME_BUFFER)
	struct virtio_vdec_buffer frame_buffer[VIRTIO_VDEC_NUM_PLANES];
	// valid if (flags & VIRTIO_VDEC_DECODE_RESP_BITSTREAM_BUFFER)
	struct virtio_vdec_buffer bitstream_buffer;
};


/*
 * Close
 */

struct virtio_vdec_req_close {
	__le32 instance_id;
	__le32 reserved;
};

struct virtio_vdec_resp_close {
	__le32 instance_id;
	__le32 reserved;
};


/*
 * Request & Response
 */

struct virtio_vdec_req {
#define VIRTIO_VDEC_REQ_QUERY	0 // global
#define VIRTIO_VDEC_REQ_OPEN	1 // global
#define VIRTIO_VDEC_REQ_DECODE	2 // per-instance
#define VIRTIO_VDEC_REQ_CLOSE	3 // per-instance
	__le32 type;
	__le32 reserved;
	union {
		struct virtio_vdec_req_query query;
		struct virtio_vdec_req_open open;
		struct virtio_vdec_req_decode decode;
		struct virtio_vdec_req_close close;
	};
};

struct virtio_vdec_resp {
	__le32 type; // VIRTIO_VDEC_REQ_*
	// TODO(keiichiw): more precise errors
#define VIRTIO_VDEC_RESP_RESULT_SUCCESS		0
#define VIRTIO_VDEC_RESP_RESULT_ERROR			1
	__le32 result;
	__le32 reserved;
	union {
		struct virtio_vdec_resp_query query;
		struct virtio_vdec_resp_open open;
		struct virtio_vdec_resp_decode decode;
		struct virtio_vdec_resp_close close;
	};
};

#endif /* _LINUX_VIRTIO_VDEC_H */
