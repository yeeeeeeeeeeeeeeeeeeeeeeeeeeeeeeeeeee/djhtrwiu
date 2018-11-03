#include <drm/drmP.h>
#include <drm/i915_drm.h>
#include <linux/anon_inodes.h>
#include <linux/cdev.h>
#include <linux/kthread.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/net.h>
#include <linux/nsproxy.h>
#include <linux/socket.h>
#include <linux/vm_sockets.h>
#include <uapi/linux/sync_file.h>

#include "forwarder.h"

static const int vsock_port = 30000;

#define SYS_DATA_SIZE (2 << 20)

#define MAX_IOCTL_DATA_SIZE (SYS_DATA_SIZE - offsetof(struct syscall_data, ioctl.data))


#define ERROR(k) do { \
	pr_err("ERR:%d %s:%d\n", (int)k, __func__, __LINE__); \
	return k; \
} while(0)

#define ERROR_RELEASE(k) do { \
	kfree(data); \
	if (k) pr_err("ERR:%d %s:%d\n", (int)k, __func__, __LINE__); \
	return k; \
} while(0)

#define bug(fmt, ...) do { \
	printk(KERN_ERR "ERR: %s:%d " fmt, __func__, __LINE__ , ##__VA_ARGS__); \
} while(0)


static DEFINE_SPINLOCK(waiting_lock);
static LIST_HEAD(waiting_list);

struct forward {
	struct socket* vsock;
	wait_queue_head_t wq;
	int host_fd;
	atomic_t count;
	struct mutex mutex;
	struct list_head waiting;
	char signaled;
};

struct wait_poll {
	void* data;
	int fd;
};

struct socket* wait_sock;

struct forward * get_forward(struct forward * fwd) {
	atomic_inc(&fwd->count);
	return fwd;
}

void put_forward(struct forward * fwd) {
	if(atomic_dec_and_test(&fwd->count)){
		pr_warn("free fwd %p\n", fwd);
		kfree(fwd);
	}
}

static int vsock_send(struct socket *vsock, void *buf, size_t size)
{
	struct msghdr msg = { };
	struct kvec iov[1];
	iov[0].iov_base = buf;
	iov[0].iov_len = size;
	return kernel_sendmsg(vsock, &msg, iov, 1, size);
}

static int vsock_recv(struct socket *vsock, void *buf, size_t size)
{
	struct msghdr msg = { };
	struct kvec iov[1];
	iov[0].iov_base = buf;
	iov[0].iov_len = size;
	return kernel_recvmsg(vsock, &msg, iov, 1, size, 0);
}

static int forwarder_open(struct inode *, struct file *);
static long forwarder_ioctl(struct file *, unsigned int, unsigned long);
static int forwarder_mmap(struct file *, struct vm_area_struct *);
static int forwarder_release(struct inode *, struct file *);

static int quick_mmap(struct file *, struct vm_area_struct *);
static int quick_release(struct inode *, struct file *);
static long wayland_ioctl(struct file *, unsigned int, unsigned long);
static loff_t forwarder_lseek(struct file *file, loff_t offset, int whence);
static long sync_ioctl(struct file *, unsigned int, unsigned long);
static unsigned int sync_poll(struct file *file, poll_table *wait);
static long sw_sync_ioctl(struct file *, unsigned int, unsigned long);

static const struct file_operations mmap_fops = {
	.owner = THIS_MODULE,
	.mmap = quick_mmap,
	.release = quick_release,
};

static const struct file_operations forwarder_fops = {
	.owner = THIS_MODULE,
	.open = forwarder_open,
	.unlocked_ioctl = forwarder_ioctl,
	.mmap = forwarder_mmap,
	.llseek = forwarder_lseek,
	.release = forwarder_release,
};

static const struct file_operations wayland_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = wayland_ioctl,
	.release = forwarder_release,
};

static const struct file_operations sync_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = sync_ioctl,
	.poll = sync_poll,
	.release = forwarder_release,
};

static const struct file_operations sw_sync_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = sw_sync_ioctl,
	.release = forwarder_release,
};

static const struct file_operations forwarder_mmap_fops = {
	.owner = THIS_MODULE,
	.mmap = forwarder_mmap,
	.release = forwarder_release,
	.llseek = forwarder_lseek,
};

static unsigned int sync_poll(struct file *file, poll_table *wait)
{
	struct forward* fwd = (struct forward *)file->private_data;
	int host_fd;
	int ret;
	struct wait_poll wp;
	int to_host = 0;
	poll_wait(file, &fwd->wq, wait);
	host_fd = fwd->host_fd;
	if (host_fd < 0) {
		BUG();
	}
	if (fwd->signaled)
		return POLLIN;

	spin_lock(&waiting_lock);
	if (list_empty(&fwd->waiting) && !fwd->signaled) {
		list_add_tail(&fwd->waiting, &waiting_list);
		to_host = 1;
	}
	spin_unlock(&waiting_lock);
	if (to_host) {
		wp.data = fwd;
		wp.fd = host_fd;
		ret = vsock_send(wait_sock, &wp, sizeof(wp));
		if (ret != sizeof(wp)) {
			BUG();
		}
	}
	return fwd->signaled ? POLLIN:0;
}

static struct socket* get_vsock(struct file *filp)
{
	struct forward* fwd = (struct forward *)filp->private_data;
	return fwd->vsock;
}

static int connect_vsock(struct socket** sock) {
	int err;
	struct socket *vsock;
	struct sockaddr_vm address = { };
	err = __sock_create(current->nsproxy->net_ns, PF_VSOCK, SOCK_STREAM, 0,
			    &vsock, 1);
	if (err) {
		printk(KERN_ERR "creat vsock %d\n", err);
		BUG();
	}
	address.svm_family = AF_VSOCK;
	address.svm_port = vsock_port;
	address.svm_cid = VMADDR_CID_HOST;
	err = vsock->ops->connect(vsock, (struct sockaddr *)&address,
				  sizeof(address), 0);
	if (err < 0) {
		printk(KERN_WARNING "fail connect\n");
		printk(KERN_ERR "connect vsock %d\n", err);
		sock_release(vsock);
		return err;
	}
	*sock = vsock;
	return 0;
}

struct task_struct * wait_wake;

static int forwarder_open(struct inode *inode, struct file *filp)
{
	int err, fd = -1;
	struct forward * fwd = kzalloc(sizeof(*fwd), GFP_KERNEL);
	int ret[2];

	if (fwd == NULL)
		ERROR(-ENOMEM);
	init_waitqueue_head(&fwd->wq);
	mutex_init(&fwd->mutex);
	INIT_LIST_HEAD(&fwd->waiting);

	if (wait_sock == NULL) {
		wake_up_process(wait_wake);
		while(wait_sock == NULL) {
			pr_warn("wait socket\n");
			msleep(1000);
		}
	}
	err = connect_vsock(&fwd->vsock);
	if (err) {
		printk(KERN_ERR "creat vsock %d\n", err);
		goto free;
	}
	if (!inode) {
		fd = *(int *)filp->private_data;
	}
	err = vsock_send(fwd->vsock, &fd, sizeof(fd));
	if (err != sizeof(fd)) {
		if (err >= 0)
			err = -EIO;
		goto release;
	}
	err = vsock_recv(fwd->vsock, ret, sizeof(ret));
	if (err != sizeof(ret) || ret[0] !=  FORWARD_MAGIC ||
	      (fd > 0 && ret[1] != fd) ){
	        BUG();
		if (err >= 0)
			err = -EIO;
		goto release;
	}
	if (fd < 0) {
		pr_warn("new dev fd %d\n", ret[1]);
	}
	fwd->host_fd = ret[1];
	filp->private_data = get_forward(fwd);
	return 0;
release:
	sock_release(fwd->vsock);
free:
	kfree(fwd);
	ERROR(err);
}

static int simple_ioctl_cmd[] = {
	DRM_IOCTL_GEM_CLOSE,
	DRM_IOCTL_GET_CAP,
	DRM_IOCTL_I915_GEM_BUSY,
	DRM_IOCTL_I915_GEM_CONTEXT_CREATE,
	DRM_IOCTL_I915_GEM_CONTEXT_DESTROY,
	DRM_IOCTL_I915_GEM_CONTEXT_GETPARAM,
	DRM_IOCTL_I915_GEM_CONTEXT_SETPARAM,
	DRM_IOCTL_I915_GEM_CREATE,
	DRM_IOCTL_I915_GEM_GET_APERTURE,
	DRM_IOCTL_I915_GEM_GET_TILING,
	DRM_IOCTL_I915_GEM_MADVISE,
	DRM_IOCTL_I915_GEM_MMAP_GTT,
	DRM_IOCTL_I915_GEM_SET_DOMAIN,
	DRM_IOCTL_I915_GEM_SET_TILING,
	DRM_IOCTL_I915_GEM_PWRITE,
	DRM_IOCTL_I915_GEM_THROTTLE,
	DRM_IOCTL_I915_GEM_WAIT,
	DRM_IOCTL_I915_GET_RESET_STATS,
	DRM_IOCTL_I915_REG_READ,
	DRM_IOCTL_MODE_GETPLANE,
	DRM_IOCTL_MODE_GETPLANERESOURCES,
	DRM_IOCTL_MODE_GETPROPERTY,
	DRM_IOCTL_MODE_OBJ_GETPROPERTIES,
	DRM_IOCTL_SET_CLIENT_CAP,
	DRM_IOCTL_VERSION,
	DRM_IOCTL_I915_GETPARAM,
	DRM_IOCTL_I915_GEM_EXECBUFFER2,
	DRM_IOCTL_I915_GEM_EXECBUFFER2_WR,
	DRM_IOCTL_PRIME_HANDLE_TO_FD,
	DRM_IOCTL_PRIME_FD_TO_HANDLE,
	DRM_IOCTL_I915_GEM_MMAP,
	WL_IOCTL_NEW_WL_FD,
	WL_IOCTL_NEW_MEM_FD,
	WL_IOCTL_NEW_SYNC_FD,
};

#define SYNC_IOC_LEGACY_MERGE 0xc0283e01
#define SYNC_IOC_LEGACY_FENCE_INFO 0xc0283e02

static int sync_ioctl_cmd[] = {
	SYNC_IOC_MERGE,
	SYNC_IOC_FILE_INFO,
};

static int sw_sync_ioctl_cmd[] = {
	SW_SYNC_IOC_CREATE_FENCE,
	SW_SYNC_IOC_INC,
};

static int get_next_ptr(char *buf, int len, char **ptr, size_t * size)
{
	unsigned int s;
	if (*ptr > buf + len - sizeof(unsigned int)) {
		printk(KERN_ERR "small buf 1 %p %p %d\n", buf, *ptr, len);
		return -1;
	}
	s = *(unsigned int *)*ptr;
	if (*ptr + sizeof(s) + s > buf + len) {
		printk(KERN_ERR "small buf 2 %p %p %d %d\n", buf, *ptr, len, s);
		return -1;
	}
	(*ptr) += sizeof(s);
	*size = s;
	return 0;
}

static void *append_arg(uint64_t usr, size_t usr_len,
			char *begin, size_t len, char **end)
{
	void *ret;
	if (*end + sizeof(unsigned int) + usr_len > begin + len) {
		pr_warn("too much data %ld %ld\n", usr_len, len);
		return NULL;
	}
	*(unsigned int *)*end = usr_len;
	(*end) += sizeof(unsigned int);
	if (copy_from_user(*end, (void __user *)usr, usr_len))
		return NULL;
	ret = *end;
	(*end) += usr_len;
	return ret;
}

static int get_host_fd(int fd, const struct file_operations* op, int line) {
	struct file * file = fget(fd);
	struct forward * fwd;
	int ret;
	if (!file)
		ERROR(-EBADF);
	if ((op && file->f_op != op) ||
	    (file->f_op != &forwarder_fops &&
	    file->f_op != &sync_fops &&
	    file->f_op != &forwarder_mmap_fops &&
	    file->f_op != &sw_sync_fops)) {
		fput(file);
		pr_warn("from %s %d %d\n", file->f_path.dentry->d_name.name, fd, line);
		BUG();
		ERROR(-EINVAL);
	}
	fwd = (struct forward *)file->private_data;
	if (fwd->host_fd == -1) {
		pr_warn("unexpected");
		BUG();
	}
	ret  = fwd->host_fd;
	fput(file);
	return ret;
}

static int pre_deep_copy(struct ioctl *ioctl, int *guest_fd)
{
	struct drm_i915_gem_execbuffer2 *eb;
	char *end;
	struct drm_i915_gem_exec_object2 *eo;
	struct drm_i915_gem_relocation_entry *re;
	struct drm_i915_gem_exec_fence *ef;
	struct drm_prime_handle *h;
	struct drm_i915_gem_pwrite *pw;
	struct sync_merge_data* md;
	int i, fd;
	switch (ioctl->cmd) {
	case SYNC_IOC_MERGE:
		md = (struct sync_merge_data *)ioctl->data;
		*guest_fd = md->fd2;
		fd = get_host_fd(md->fd2, &sync_fops, __LINE__);
		if (fd<0) {
			BUG();
			ERROR(-EINVAL);
		}
		md->fd2 = fd;
		return 0;
	case DRM_IOCTL_PRIME_FD_TO_HANDLE:
		h = (struct drm_prime_handle *)ioctl->data;
		*guest_fd = h->fd;
		fd = get_host_fd(h->fd, NULL, __LINE__);
		if (fd < 0)
			ERROR(fd);
		h->fd = fd;
		return 0;
	case DRM_IOCTL_I915_GEM_PWRITE:
		pw = (struct drm_i915_gem_pwrite *)ioctl->data;
		end = ioctl->data + sizeof(*pw);
		if(!append_arg(pw->data_ptr, pw->size, ioctl->data, MAX_IOCTL_DATA_SIZE, &end))
		   ERROR(-EFAULT);
		ioctl->len = end - ioctl->data;
		break;
	case DRM_IOCTL_I915_GEM_EXECBUFFER2_WR:
	case DRM_IOCTL_I915_GEM_EXECBUFFER2:
		eb = (struct drm_i915_gem_execbuffer2 *)ioctl->data;
		end = ioctl->data + sizeof(*eb);
		if (eb->flags & I915_EXEC_FENCE_ARRAY)BUG();
		if (eb->flags & I915_EXEC_FENCE_IN) {
			*guest_fd = lower_32_bits(eb->rsvd2);
			fd = get_host_fd(*guest_fd, &sync_fops, __LINE__);
			if (fd < 0) {
				BUG();
				ERROR(-EINVAL);
			}
			eb->rsvd2 = fd;
		}
		if (eb->buffer_count) {
			eo = append_arg(eb->buffers_ptr,
					sizeof(*eo) * eb->buffer_count,
					ioctl->data, MAX_IOCTL_DATA_SIZE, &end);
			if (eo == NULL)
				ERROR(-EFAULT);
			for (i = 0; i < eb->buffer_count; ++i, ++eo) {
				if (!append_arg
				    (eo->relocs_ptr,
				     sizeof(*re) * eo->relocation_count,
				     ioctl->data, MAX_IOCTL_DATA_SIZE, &end))
					ERROR(-EFAULT);
			}
		}
		if (eb->num_cliprects) {
			if (!append_arg
			    (eb->cliprects_ptr, sizeof(*ef) * eb->num_cliprects,
			     ioctl->data, MAX_IOCTL_DATA_SIZE, &end))
				ERROR(-EFAULT);
		}
		ioctl->len = end - ioctl->data;
		break;
	}
	return 0;
}

static int setup_fd(int *host_fd, const char* name,
		    const struct file_operations* fops)
{
	struct file *file;
	int ret;
	int flags = O_CLOEXEC;
	unsigned int call;

	file = anon_inode_getfile(name, fops, host_fd, flags);
	if (IS_ERR(file))
		ERROR(PTR_ERR(file));
	if (fops->llseek) {
		file->f_mode |= FMODE_LSEEK;
	}
	ret = forwarder_open(NULL, file);
	if (ret)
		goto error;
	if (!strcmp(name, "wayland")) {
		call = WAYLAND;
		ret = vsock_send(get_vsock(file), &call, sizeof(call));
		if (ret != sizeof(call))
			goto error;
	}

	ret = get_unused_fd_flags(flags);
	if (ret < 0)
		goto error;

	fd_install(ret, file);
	pr_warn("setup %s fd host %d guest %d\n", name, *host_fd, ret);
	*host_fd = ret;
	return 0;
error:
	fput(file);
	return ret;
}

static void *mmap_phy_addr(uint64_t phy_addr, size_t size, struct file *dev)
{
	void *ptr;
	struct file *filp = anon_inode_getfile("forwarder GEM_MMAP",
					       &mmap_fops, dev,
					       O_RDWR);
	if (IS_ERR(filp))
		return filp;
	get_file(dev);
	ptr = (void *)vm_mmap(filp, 0, size, PROT_READ | PROT_WRITE, MAP_SHARED,
			      phy_addr);
	fput(filp);
	return ptr;
}

static int deep_copy(struct file *filp, unsigned int cmd, char *buf, int len,
		     int guest_fd)
{
	char *ptr;
	size_t size;
	struct drm_version *v;
	struct drm_i915_getparam *g;
	struct drm_i915_gem_execbuffer2 *eb;
	struct drm_i915_gem_exec_object2 *eo;
	struct drm_i915_gem_relocation_entry *re;
	struct drm_i915_gem_mmap *mp;
	struct drm_prime_handle *h;
	struct wl_fd * wl;
	struct drm_mode_get_plane_res* pr;
	struct drm_mode_get_plane* mgp;
	struct drm_mode_obj_get_properties* opr;
	struct drm_mode_get_property* gp;
	struct sync_merge_data* md;
	struct sync_file_info* fi;
	struct sw_sync_create_fence_data* ss;
	int i;
	int hostfd;
	switch (cmd) {
	case SW_SYNC_IOC_CREATE_FENCE:
		ss = (struct sw_sync_create_fence_data *) buf;
		if (setup_fd(&ss->fence, "host sw sync", &sync_fops))
			ERROR(-ENOMEM);
		return 0;
	case SYNC_IOC_FILE_INFO:
		fi = (struct sync_file_info*) buf;
		ptr = buf + sizeof(*fi);
		if (get_next_ptr(buf, len, &ptr, &size))
			return -EFAULT;
		if (copy_to_user
		    ((void __user *)fi->sync_fence_info, ptr, min(size,  fi->num_fences
						       * sizeof(struct sync_fence_info))))
			return -EFAULT;
		return 0;
	case SYNC_IOC_MERGE:
		md = (struct sync_merge_data*) buf;
		md->fd2 = guest_fd;
		if (setup_fd(&md->fence, "host merge sync", &sync_fops))
			ERROR(-ENOMEM);
		return 0;
	case DRM_IOCTL_MODE_GETPLANE:
		mgp = (struct drm_mode_get_plane *)buf;
		ptr = buf + sizeof(*mgp);
		if (get_next_ptr(buf, len, &ptr, &size))
			return -EFAULT;
		if (copy_to_user
		    ((void __user *)mgp->format_type_ptr, ptr, min(size,  mgp->count_format_types
						       * sizeof(int))))
			return -EFAULT;
		return 0;
	case DRM_IOCTL_MODE_GETPLANERESOURCES:
		pr = (struct drm_mode_get_plane_res *)buf;
		ptr = buf + sizeof(*pr);
		if (get_next_ptr(buf, len, &ptr, &size))
			return -EFAULT;
		if (copy_to_user
		    ((void __user *)pr->plane_id_ptr, ptr, min(size,  pr->count_planes
						       * sizeof(int))))
			return -EFAULT;
		return 0;
	case DRM_IOCTL_MODE_OBJ_GETPROPERTIES:
		opr = (struct drm_mode_obj_get_properties *)buf;
		ptr = buf + sizeof(*opr);
		if (get_next_ptr(buf, len, &ptr, &size))
			return -EFAULT;
		if (copy_to_user
		    ((void __user *)opr->props_ptr, ptr, min(size,  opr->count_props
						       * sizeof(int))))
			return -EFAULT;
		ptr += size;
		if (get_next_ptr(buf, len, &ptr, &size))
			return -EFAULT;
		if (copy_to_user
		    ((void __user *)opr->prop_values_ptr, ptr, min(size, opr->count_props
								   * sizeof(uint64_t))))
			return -EFAULT;
		return 0;
	case DRM_IOCTL_MODE_GETPROPERTY:
		gp = (struct drm_mode_get_property *)buf;
		ptr = buf + sizeof(*gp);
		if (get_next_ptr(buf, len, &ptr, &size))
			return -EFAULT;
		if (copy_to_user
		    ((void __user *)gp->values_ptr, ptr, min(size,  gp->count_values
						       * sizeof(uint64_t))))
			return -EFAULT;
		ptr += size;
		if (get_next_ptr(buf, len, &ptr, &size))
			return -EFAULT;
		if (copy_to_user
		    ((void __user *)gp->enum_blob_ptr, ptr, min(size, gp->count_enum_blobs
								   * sizeof(struct drm_mode_property_enum
									    ))))
			return -EFAULT;
		return 0;
	case DRM_IOCTL_VERSION:
		v = (struct drm_version *)buf;
		ptr = buf + sizeof(*v);
		if (get_next_ptr(buf, len, &ptr, &size))
			return -EFAULT;
		if (copy_to_user
		    ((void __user *)v->name, ptr, min(size, v->name_len)))
			return -EFAULT;
		ptr += size;
		if (get_next_ptr(buf, len, &ptr, &size))
			return -EFAULT;
		if (copy_to_user
		    ((void __user *)v->date, ptr, min(size, v->date_len)))
			return -EFAULT;
		ptr += size;
		if (get_next_ptr(buf, len, &ptr, &size))
			return -EFAULT;
		if (copy_to_user
		    ((void __user *)v->desc, ptr, min(size, v->desc_len)))
			return -EFAULT;
		return 0;
	case DRM_IOCTL_I915_GETPARAM:
		g = (struct drm_i915_getparam *)buf;
		ptr = buf + sizeof(*g);
		if (get_next_ptr(buf, len, &ptr, &size))
			return -EFAULT;
		if (copy_to_user
		    ((void __user *)g->value, ptr, min(size, sizeof(int))))
			return -EFAULT;
		return 0;
	case DRM_IOCTL_I915_GEM_EXECBUFFER2:
	case DRM_IOCTL_I915_GEM_EXECBUFFER2_WR:
		eb = (struct drm_i915_gem_execbuffer2 *)buf;
		if (eb->flags & I915_EXEC_FENCE_ARRAY)
		if (eb->flags & I915_EXEC_FENCE_IN) {
			eb->rsvd2 = ((u64)upper_32_bits(eb->rsvd2) << 32)
				| guest_fd;
		}
		if (eb->flags & I915_EXEC_FENCE_OUT) {
			hostfd = upper_32_bits(eb->rsvd2);
			if (setup_fd(&hostfd, "host out sync", &sync_fops))
				ERROR(-ENOMEM);
			eb->rsvd2 &= GENMASK_ULL(0, 31);
			eb->rsvd2 |= (u64)hostfd << 32;
		}
		ptr = buf + sizeof(*eb);
		if (get_next_ptr(buf, len, &ptr, &size))
			ERROR(-EFAULT);
		eo = (struct drm_i915_gem_exec_object2 *)ptr;
		if (copy_to_user
		    ((void __user *)eb->buffers_ptr, ptr,
		     min(size, sizeof(*eo) * eb->buffer_count)))
			ERROR(-EFAULT);
		for (i = 0; i < eb->buffer_count; ++i, ++eo) {
			ptr += size;
			if (get_next_ptr(buf, len, &ptr, &size))
				ERROR(-EFAULT);
			if (copy_to_user((void __user *)eo->relocs_ptr,
					 ptr, min(size, sizeof(*re) *
						  eo->relocation_count)))
				ERROR(-EFAULT);
		}
		return 0;
	case DRM_IOCTL_I915_GEM_MMAP:
		mp = (struct drm_i915_gem_mmap *)buf;
		ptr = mmap_phy_addr(mp->addr_ptr, mp->size, filp);
		if (IS_ERR(ptr))
			ERROR(PTR_ERR(ptr));
		mp->addr_ptr = (uint64_t) ptr;
		return 0;
	case DRM_IOCTL_PRIME_FD_TO_HANDLE:
		h = (struct drm_prime_handle *)buf;
		h->fd = guest_fd;
		return 0;
	case DRM_IOCTL_PRIME_HANDLE_TO_FD:
		h = (struct drm_prime_handle *)buf;
		if (setup_fd(&h->fd, "forwarder", &forwarder_fops))
			ERROR(-ENOMEM);
		return 0;
	case WL_IOCTL_NEW_WL_FD:
		wl = (struct wl_fd *)buf;
		if (setup_fd(&wl->fd, "wayland", &wayland_fops))
			ERROR(-ENOMEM);
		return 0;
	case WL_IOCTL_NEW_MEM_FD:
		wl = (struct wl_fd *)buf;
		if (setup_fd(&wl->fd, "hostmem", &forwarder_mmap_fops))
			ERROR(-ENOMEM);

		return 0;
	case WL_IOCTL_NEW_SYNC_FD:
		wl = (struct wl_fd *)buf;
		if (setup_fd(&wl->fd, "host sw sync", &sw_sync_fops))
			ERROR(-ENOMEM);
		return 0;
	}
	return 0;
}

static int parse_msg(struct user_msghdr *msg, char *buf, size_t size, int* eaten)
{
	struct cmsghdr* cmsg;
	int clen;
	unsigned char* data;
	int * end;
	int *fd;
	if (size < sizeof(*cmsg)) {
		pr_warn("msg end %ld\n", size);
		return -1;
	}
	cmsg = (struct cmsghdr *)buf;
	clen = cmsg->cmsg_len ? cmsg->cmsg_len : sizeof(*cmsg);
	if (size < clen + 4)
		ERROR(-1);
	end = (int *)(buf + clen);
	if (*end + clen + 4 > size) {
		pr_warn("size:%d %d %ld\n", *end, clen, size);
		BUG();
		ERROR(-1);
	}
	msg->msg_iov->iov_base = (char *)(end + 1);
	msg->msg_iov->iov_len =  *end;
	if (cmsg->cmsg_len) {
		msg->msg_control = cmsg;
		msg->msg_controllen = cmsg->cmsg_len;
		data = CMSG_DATA(cmsg);
		for (fd = (int *)data; fd < end; ++fd) {
			if (setup_fd(fd, "host wayland", &forwarder_mmap_fops))
				ERROR(-ENOMEM);
		}
	} else {
		msg->msg_control = NULL;
		msg->msg_controllen = 0;
	}
	*eaten = *end + clen + 4;
	return *end;
}

static int wayland_recvmsg(struct socket* vsock, unsigned long arg, size_t size)
{
	struct user_msghdr msg, got;
	struct iovec iov, got_iov;
	char* data = kmalloc(SYS_DATA_SIZE, GFP_KERNEL);
	int ret, read, parsed, done, coff, doff, clen, s, total;
	if (copy_from_user(&msg, (void __user *)arg, size))
		ERROR_RELEASE(-EFAULT);
	// FIXME
	if (msg.msg_namelen||msg.msg_name)
		ERROR_RELEASE(-EINVAL);
	// FIXME
	if (msg.msg_iovlen != 1)
		ERROR_RELEASE(-EINVAL);
	if (copy_from_user(&iov, (void __user *)msg.msg_iov, sizeof(iov)))
		ERROR_RELEASE(-EFAULT);
	read = min((size_t)SYS_DATA_SIZE, iov.iov_len + 100);
	ret = vsock_recv(vsock, data, read);
	if (ret < 0)
		ERROR_RELEASE(ret);
	got.msg_iov = &got_iov;
	got.msg_iovlen = 1;
	clen = coff = 0;
	doff = 0;
	parsed = 0;
	total = ret;
	while(parsed < total) {
		ret = parse_msg(&got, data + parsed, total - parsed, &done);
		if (ret<0)
			ERROR_RELEASE(-EINVAL);
		parsed += done;

		if (got.msg_controllen) {
			s = min(msg.msg_controllen - coff, got.msg_controllen);
			if (copy_to_user((void __user *)msg.msg_control + coff,
				 got.msg_control, s))
				ERROR_RELEASE(-EFAULT);
			coff+=s;
			clen+=got.msg_controllen;
		}
		s = min((int)(iov.iov_len - doff), ret);
		if (s==0)
			ERROR_RELEASE(-ENOMEM);
		if (copy_to_user((void __user *)iov.iov_base + doff,
				 got_iov.iov_base, s))
			ERROR_RELEASE(-EFAULT);
		doff+=s;
	}
	if (put_user(clen,  &((struct user_msghdr *)arg)->msg_controllen))
		ERROR_RELEASE(-EFAULT);
	kfree(data);
	return doff;
}

static int wayland_sendmsg(struct socket* vsock, unsigned long arg, size_t size)
{
	struct user_msghdr msg = {};
	struct iovec iov;
	char* data = kmalloc(SYS_DATA_SIZE, GFP_KERNEL);
	struct cmsghdr* cmsg = (struct cmsghdr *)data;
	int ret;
        char *start, *end;
	int *fd;
	size_t outlen;
	if (copy_from_user(&msg, (void __user *)arg, size))
		ERROR_RELEASE(-EFAULT);
	// FIXME
	if (msg.msg_namelen||msg.msg_name)
		ERROR_RELEASE(-EINVAL);
	// FIXME
	if (msg.msg_iovlen != 1)
		ERROR_RELEASE(-EINVAL);
	if (copy_from_user(&iov, (void __user *)msg.msg_iov, sizeof(iov)))
		ERROR_RELEASE(-EFAULT);
	if (msg.msg_controllen) {
		if (copy_from_user(data, (void __user *)msg.msg_control,
				   msg.msg_controllen))
			ERROR_RELEASE(-EFAULT);
		if (cmsg->cmsg_level != SOL_SOCKET ||
		    cmsg->cmsg_type != SCM_RIGHTS)
			ERROR_RELEASE(-EINVAL);
		msg.msg_control = cmsg;
		//FIXME
		if (CMSG_ALIGN(msg.msg_controllen) !=
		    CMSG_ALIGN(cmsg->cmsg_len))
			ERROR_RELEASE(-EINVAL);
		start = CMSG_DATA(cmsg);
                end = start + cmsg->cmsg_len - CMSG_LEN(0);
		for (fd = (int *)start; fd < (int *)end; ++fd) {
			ret = get_host_fd(*fd, NULL, __LINE__);
			if (ret < 0)
				ERROR_RELEASE(-EINVAL);
			*fd = ret;
		}
	} else {
		memset(data, 0, sizeof(*cmsg));
		end = data + sizeof(*cmsg);
	}
	outlen = end - data;
	outlen += sizeof(int);
	outlen += iov.iov_len;
	*(int *)end = iov.iov_len;
	if (outlen > SYS_DATA_SIZE)
		ERROR_RELEASE(-ENOMEM);
	if (copy_from_user(end + sizeof(int), (void __user *)iov.iov_base, iov.iov_len))
		ERROR_RELEASE(-EFAULT);
	ret = vsock_send(vsock, data, outlen);
	if (ret != outlen)
		ERROR_RELEASE(-EIO);
	kfree(data);
	return 0;
}

static long wayland_ioctl(struct file *filp, unsigned int cmd,
			    unsigned long arg)
{
	switch (cmd) {
	case WL_IOCTL_RECVMSG:
		return wayland_recvmsg(get_vsock(filp), arg, _IOC_SIZE(cmd));
	case WL_IOCTL_SENDMSG:
		return wayland_sendmsg(get_vsock(filp), arg, _IOC_SIZE(cmd));
	default:
		return -ENOTTY;
	}
}

static unsigned int ioctl_cmd(unsigned int cmd)
{
	return  _IOC_NR(cmd) | (_IOC_TYPE(cmd) << 8)
		|(_IOC_DIR(cmd) << 16);
}

static long do_ioctl(struct file *filp, unsigned int cmd,
		     unsigned long arg, int ioctl_list[], int count)
{
	int ret;
	int i = 0;
	unsigned int nr = ioctl_cmd(cmd);
	unsigned int drv_cmd;
	unsigned int in_size, out_size, ksize;
	struct syscall_data *data = kmalloc(SYS_DATA_SIZE, GFP_KERNEL);
	struct forward * fwd = (struct forward *)filp->private_data;
	int guest_fd;

	if (data == NULL)
		ERROR(-ENOMEM);
	//pr_warn("ioctl %x\n", cmd);

	data->call = IOCTL;
	data->ret = FORWARD_MAGIC;
	for (i = 0; i < count; ++i) {
		if (ioctl_cmd(ioctl_list[i]) != nr)
			continue;
		drv_cmd = ioctl_list[i];
		out_size = in_size = _IOC_SIZE(drv_cmd);
		if ((cmd & drv_cmd & IOC_IN) == 0)
			in_size = 0;
		if ((cmd & drv_cmd & IOC_OUT) == 0)
			out_size = 0;
		ksize = max(in_size, out_size);
		if (ksize > MAX_IOCTL_DATA_SIZE) {
			printk(KERN_WARNING "Too much data\n");
			ERROR_RELEASE(-ENOMEM);
		}
		if (copy_from_user(data->ioctl.data, (void __user *)arg, in_size)
		    != 0)
			ERROR_RELEASE(-EFAULT);
		data->ioctl.cmd = drv_cmd;
		data->ioctl.len = in_size;
		if (pre_deep_copy(&data->ioctl, &guest_fd))
			ERROR_RELEASE(-EFAULT);
		in_size = data->ioctl.len;
		mutex_lock(&fwd->mutex);
		ret = vsock_send(get_vsock(filp), data,
				 offsetof(struct syscall_data,
					  ioctl.data) + in_size);
		if (ret != offsetof(struct syscall_data, ioctl.data) + in_size)
			{
			 pr_warn("size: %d %ld %d\n", ret,  offsetof(struct syscall_data,
                                          ioctl.data) + in_size, in_size);
			 BUG();
			ERROR_RELEASE(-EIO);
			}

		ret = vsock_recv(get_vsock(filp), data,
				 SYS_DATA_SIZE);
		mutex_unlock(&fwd->mutex);
		if (ret < offsetof(struct syscall_data, ioctl)) {
			printk(KERN_ERR "received:%d\n", ret);
			BUG();
			ERROR_RELEASE(-EIO);
		}
		if (data->ret) {
			pr_err("Failed for %x, got %d\n", cmd, -data->ret);
			ret = -data->ret;
			ERROR_RELEASE(ret);
		}
		if (ret < offsetof(struct syscall_data, ioctl.data) ||
		    ret != offsetof(struct syscall_data, ioctl.data) +
		    data->ioctl.len) {
			 pr_warn("got short %d %d\n", ret, data->ioctl.len);
			 BUG();
			 ERROR_RELEASE(-EIO);
		}
		if (deep_copy(filp, drv_cmd, data->ioctl.data, data->ioctl.len,
			      guest_fd))
			ERROR_RELEASE(-EFAULT);
		out_size = min(out_size, data->ioctl.len);
		if (copy_to_user((void __user *)arg, data->ioctl.data, out_size)
		    != 0)
			ERROR_RELEASE(-EFAULT);
		ERROR_RELEASE(0);
	}
	pr_warning("Not supported ioctl %x %d %d\n", cmd, count, fwd->host_fd);
	BUG();
	ERROR_RELEASE(-ENOTTY);
}

static long forwarder_ioctl(struct file *filp, unsigned int cmd,
		     unsigned long arg) {
	return do_ioctl(filp, cmd, arg, simple_ioctl_cmd,
			ARRAY_SIZE(simple_ioctl_cmd));
}


static long sync_ioctl(struct file *filp, unsigned int cmd,
		       unsigned long arg) {
	if (cmd == SYNC_IOC_LEGACY_MERGE ||
	    cmd == SYNC_IOC_LEGACY_FENCE_INFO)
		return -ENOTTY;
        return do_ioctl(filp, cmd, arg, sync_ioctl_cmd,
			ARRAY_SIZE(sync_ioctl_cmd));
}

static long sw_sync_ioctl(struct file *filp, unsigned int cmd,
		          unsigned long arg) {
        return do_ioctl(filp, cmd, arg, sw_sync_ioctl_cmd,
			ARRAY_SIZE(sw_sync_ioctl_cmd));
}

//FIXME  host need to verify address/size etc.
void munmap_host(struct vm_area_struct *vma)
{
	struct syscall_data data;
	struct file *dev = (struct file *)vma->vm_file->private_data;
	struct forward * fwd = (struct forward *)dev->private_data;
	struct socket *vsock = get_vsock(dev);
	int size, ret;
	data.call = MUNMAP;
	data.ret = FORWARD_MAGIC;
	data.munmap.addr = (unsigned long)vma->vm_private_data;
	data.munmap.size = vma->vm_end - vma->vm_start;
	size = offsetof(struct syscall_data, munmap) + sizeof(data.munmap);
	pr_warn("munmap size %d\n", size);
	mutex_lock(&fwd->mutex);
	ret = vsock_send(vsock, &data, size);
	mutex_unlock(&fwd->mutex);
	return;
}

static const struct vm_operations_struct vm_ops = {
	.close = munmap_host,
};

static int quick_mmap(struct file *filp, struct vm_area_struct *vma)
{
	int ret;
	unsigned long size = vma->vm_end - vma->vm_start;
	ret = io_remap_pfn_range(vma, vma->vm_start, vma->vm_pgoff,
				 size, vma->vm_page_prot);
	vma->vm_private_data = (void *)(vma->vm_pgoff << PAGE_SHIFT);
	if (ret) {
		bug("quick mmap fail");
		vm_ops.close(vma);
	}
	else
		vma->vm_ops = &vm_ops;
	return ret;
}

static loff_t forwarder_lseek(struct file *filp, loff_t offset, int whence)
{
	struct forward *fwd = (struct forward *) filp->private_data;
	struct socket *vsock = get_vsock(filp);
	struct syscall_data data;
	int ret, size;
	data.call = LSEEK;
	data.ret = FORWARD_MAGIC;
	data.lseek.off = offset;
	data.lseek.whence = whence;
	size = offsetof(struct syscall_data, lseek) + sizeof(data.lseek);
	mutex_lock(&fwd->mutex);
	ret = vsock_send(vsock, &data, size);
	if (ret != size) {
		printk(KERN_WARNING "send msg failure %d\n", ret);
		BUG();
		ERROR(-EIO);
	}
	ret = vsock_recv(vsock, &data, sizeof(data));
	mutex_unlock(&fwd->mutex);
	if (ret != size) {
		printk(KERN_WARNING "recv msg failure %d\n", ret);
		BUG();
		ERROR(-EIO);
	}
	if (data.ret)
		ERROR(-data.ret);
	return data.lseek.off;
}

static int forwarder_mmap(struct file *filp, struct vm_area_struct *vma)
{
	struct forward * fwd = (struct forward *)filp->private_data;
	struct socket *vsock = get_vsock(filp);
	struct syscall_data data;
	int ret, size;
	data.call = MMAP;
	data.ret = FORWARD_MAGIC;
	data.mmap.off = vma->vm_pgoff * PAGE_SIZE;
	data.mmap.size = vma->vm_end - vma->vm_start;
	size = offsetof(struct syscall_data, mmap) + sizeof(data.mmap);
	mutex_lock(&fwd->mutex);
	ret = vsock_send(vsock, &data, size);
	if (ret != size) {
		BUG();
		bug("mmap sendmsg failure %d\n", ret);
		ERROR(-EIO);
	}
	ret = vsock_recv(vsock, &data, sizeof(data));
	mutex_unlock(&fwd->mutex);
	if (ret != size) {
		bug("mmap recvmsg failure %d\n", ret);
		ERROR(-EIO);
	}
	if (data.ret) {
		bug("mmap from system failure %d\n", -data.ret);
		ERROR(-data.ret);
	}
	ret = io_remap_pfn_range(vma, vma->vm_start, data.mmap.pfn,
				 data.mmap.size, vma->vm_page_prot);
	//FIXME hook for vm_ops.close
	if(ret)
		pr_warn("forwarder mmap done %d\n", ret);
	return ret;
}

static int forwarder_release(struct inode *inode, struct file *filp)
{
	struct forward* fwd = (struct forward *)filp->private_data;
	int ret;
	struct wait_poll wp;
	spin_lock(&waiting_lock);
	if (!list_empty(&fwd->waiting)) {
		list_del_init(&fwd->waiting);
	}
	spin_unlock(&waiting_lock);
	pr_warn("sending cancel for %d\n", fwd->host_fd);
	wp.data = NULL;
	wp.fd = fwd->host_fd;
	ret = vsock_send(wait_sock, &wp, sizeof(wp));
	if (ret != sizeof(wp)) {
		BUG();
	}
	sock_release(get_vsock(filp));
	put_forward(fwd);
	filp->private_data = NULL;
	return 0;
}

static int quick_release(struct inode *inode, struct file *filp)
{
	fput((struct file *)filp->private_data);
	filp->private_data = NULL;
	return 0;
}

#define DRM_NAME "drm"
#define DEV_NAME "lepton"

struct forwarder_dev {
	dev_t dev_num;
	struct device *dev;
	struct class *class;
	struct cdev cdev;
};

#define FIRST_RENDER_MINOR (DRM_MINOR_RENDER << 6)
#define RENDER_NODE_NAME "renderD%d"



static int wait_wake_thread(void * data)
{
	int ret;
	struct wait_poll w;
	struct forward * fwd = NULL;
	struct list_head* p, * tmp;

	if ((ret = connect_vsock(&wait_sock))) {
		pr_warn("can't connect to host");
		BUG();
	}
	pr_warn("begin to wait wake\n");

	for(;;) {
		ret = vsock_recv(wait_sock, &w, sizeof(w));
		if (ret != sizeof(w)) {
			pr_warn("wait got %d\n", ret);
			BUG();
		}
		spin_lock(&waiting_lock);
		list_for_each_safe(p, tmp, &waiting_list) {
			if (w.data != list_entry(p, struct forward, waiting))
			    continue;
			fwd = get_forward(w.data);
			fwd->signaled = 1;
			list_del_init(p);
			break;
		}
		spin_unlock(&waiting_lock);
		if (fwd) {
			pr_warn("we weak up %p\n", fwd);
			wake_up_interruptible_all(&fwd->wq);
			put_forward(fwd);
			fwd = NULL;
		 } else {
			pr_warn("we skip wake\n");
		 }
	}
}

static int __init forwarder_init(void)
{
	struct forwarder_dev *dev = NULL;
	int ret;

	dev = kzalloc(sizeof(*dev), GFP_KERNEL);
	if (!dev)
		return -ENOMEM;
	dev->dev_num = MKDEV(DRM_MAJOR, FIRST_RENDER_MINOR);

	dev->class = class_create(THIS_MODULE, DRM_NAME);
	if (IS_ERR(dev->class)) {
		ret = PTR_ERR(dev->class);
		pr_warn("can't create class\n");
		goto free_dev;
	}
	dev->dev = device_create(dev->class, NULL, dev->dev_num,
				 dev, RENDER_NODE_NAME, FIRST_RENDER_MINOR);
	if (IS_ERR(dev->dev)) {
		ret = PTR_ERR(dev->dev);
		pr_warn(DEV_NAME ": failed to create device: %d\n", ret);
		goto destroy_class;
	}
	cdev_init(&dev->cdev, &forwarder_fops);
	dev->cdev.owner = THIS_MODULE;
	ret = cdev_add(&dev->cdev, dev->dev_num, 1);
	if (ret) {
		pr_warn("can't add char device %d", ret);
		goto destroy_device;
	}
	wait_wake = kthread_create(wait_wake_thread, NULL, "forwarder-wait-wake");
	if (IS_ERR(wait_wake)) {
		pr_warn("can't create kthread");
		ret = PTR_ERR(wait_wake);
		goto destroy_char;
	}
	return 0;
destroy_char:
	cdev_del(&dev->cdev);
destroy_device:
	put_device(dev->dev);
destroy_class:
	class_destroy(dev->class);
free_dev:
	kfree(dev);
	return ret;
}

static void __exit forwarder_exit(void)
{
	// FIXME
}

module_init(forwarder_init);
module_exit(forwarder_exit);
