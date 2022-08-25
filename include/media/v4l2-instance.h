// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * v4l2-instance
 */

#ifndef _MEDIA_V4L2_INSTANCE_H
#define _MEDIA_V4L2_INSTANCE_H

struct video_device;

struct v4l2_instance_ctx {
	struct video_device *dev;
	struct vb2_queue q;
	void *priv;
};

struct v4l2_instance_ctx *v4l2_instance_ctx_init(
		struct video_device *vdev,
		void *drv_priv,
		int (*queue_init)(void *priv, struct vb2_queue *vq));

int v4l2_instance_ioctl_reqbufs(struct file *file, void *priv,
				struct v4l2_requestbuffers *rb);
int v4l2_instance_ioctl_create_bufs(struct file *file, void *priv,
				    struct v4l2_create_buffers *create);
int v4l2_instance_ioctl_querybuf(struct file *file, void *priv,
				 struct v4l2_buffer *buf);
int v4l2_instance_ioctl_expbuf(struct file *file, void *priv,
			       struct v4l2_exportbuffer *eb);
int v4l2_instance_ioctl_qbuf(struct file *file, void *priv,
			     struct v4l2_buffer *buf);
int v4l2_instance_ioctl_dqbuf(struct file *file, void *priv,
			      struct v4l2_buffer *buf);
int v4l2_instance_ioctl_prepare_buf(struct file *file, void *priv,
				    struct v4l2_buffer *buf);
int v4l2_instance_ioctl_streamon(struct file *file, void *priv,
				 enum v4l2_buf_type type);
int v4l2_instance_ioctl_streamoff(struct file *file, void *priv,
				  enum v4l2_buf_type type);
int v4l2_instance_mmap(struct v4l2_instance_ctx *ctx,
		       struct vm_area_struct *vma);

#endif
