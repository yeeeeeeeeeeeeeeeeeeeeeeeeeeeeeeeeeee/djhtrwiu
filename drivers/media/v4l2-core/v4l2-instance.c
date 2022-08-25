// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * v4l2-instance
 */

#include <media/media-device.h>
#include <media/videobuf2-v4l2.h>
#include <media/v4l2-dev.h>
#include <media/v4l2-device.h>
#include <media/v4l2-instance.h>
#include <media/v4l2-fh.h>

static struct vb2_queue *vb2_queue(struct file *file)
{
	struct v4l2_instance_ctx *ctx;
	struct v4l2_fh *fh = file->private_data;

	if (!fh)
		return NULL;

	ctx = fh->instance_ctx;
	if (!ctx)
		return NULL;

	return &ctx->q;
}

struct v4l2_instance_ctx *v4l2_instance_ctx_init(
		struct video_device *vdev,
		void *drv_priv,
		int (*queue_init)(void *priv, struct vb2_queue *vq))
{
	struct v4l2_instance_ctx *ctx;
	int ret;

	ctx = kzalloc(sizeof(*ctx), GFP_KERNEL);
	if (!ctx)
		return ERR_PTR(-ENOMEM);

	ctx->priv = drv_priv;
	ctx->dev = vdev;

	ret = queue_init(drv_priv, &ctx->q);
	if (ret)
		goto err;

	return ctx;
err:
	kfree(ctx);
	return ERR_PTR(ret);
}
EXPORT_SYMBOL_GPL(v4l2_instance_ctx_init);

int v4l2_instance_ioctl_reqbufs(struct file *file, void *priv,
				struct v4l2_requestbuffers *rb)
{
	struct vb2_queue *vq = vb2_queue(file);
	int ret = vb2_reqbufs(vq, rb);

	if (ret == 0)
		vq->owner = rb->count ? file->private_data : NULL;

	return ret;
}
EXPORT_SYMBOL_GPL(v4l2_instance_ioctl_reqbufs);

int v4l2_instance_ioctl_create_bufs(struct file *file, void *priv,
				    struct v4l2_create_buffers *create)
{
	return vb2_create_bufs(vb2_queue(file), create);
}
EXPORT_SYMBOL_GPL(v4l2_instance_ioctl_create_bufs);

int v4l2_instance_ioctl_querybuf(struct file *file, void *priv,
				 struct v4l2_buffer *buf)
{
	return vb2_querybuf(vb2_queue(file), buf);
}
EXPORT_SYMBOL_GPL(v4l2_instance_ioctl_querybuf);

int v4l2_instance_ioctl_expbuf(struct file *file, void *priv,
			       struct v4l2_exportbuffer *eb)
{
	return vb2_expbuf(vb2_queue(file), eb);
}
EXPORT_SYMBOL_GPL(v4l2_instance_ioctl_expbuf);

int v4l2_instance_ioctl_qbuf(struct file *file, void *priv,
			     struct v4l2_buffer *buf)
{
	struct v4l2_fh *fh = file->private_data;

	if (!fh || !fh->vdev)
		return -EINVAL;

	return vb2_qbuf(vb2_queue(file), fh->vdev->v4l2_dev->mdev, buf);
}
EXPORT_SYMBOL_GPL(v4l2_instance_ioctl_qbuf);

int v4l2_instance_ioctl_dqbuf(struct file *file, void *priv,
			      struct v4l2_buffer *buf)
{
	return vb2_dqbuf(vb2_queue(file), buf, file->f_flags & O_NONBLOCK);
}
EXPORT_SYMBOL_GPL(v4l2_instance_ioctl_dqbuf);

int v4l2_instance_ioctl_prepare_buf(struct file *file, void *priv,
				    struct v4l2_buffer *buf)
{
	struct v4l2_fh *fh = file->private_data;

	if (!fh || !fh->vdev)
		return -EINVAL;

	return vb2_prepare_buf(vb2_queue(file), fh->vdev->v4l2_dev->mdev, buf);
}
EXPORT_SYMBOL_GPL(v4l2_instance_ioctl_prepare_buf);

int v4l2_instance_ioctl_streamon(struct file *file, void *priv,
				 enum v4l2_buf_type type)
{
	return vb2_streamon(vb2_queue(file), type);
}
EXPORT_SYMBOL_GPL(v4l2_instance_ioctl_streamon);

int v4l2_instance_ioctl_streamoff(struct file *file, void *priv,
				  enum v4l2_buf_type type)
{
	return vb2_streamoff(vb2_queue(file), type);
}
EXPORT_SYMBOL_GPL(v4l2_instance_ioctl_streamoff);

int v4l2_instance_mmap(struct v4l2_instance_ctx *ctx,
		       struct vm_area_struct *vma)
{
	return vb2_mmap(&ctx->q, vma);
}
EXPORT_SYMBOL(v4l2_instance_mmap);
