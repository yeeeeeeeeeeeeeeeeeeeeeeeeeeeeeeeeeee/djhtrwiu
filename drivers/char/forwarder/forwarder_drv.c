#include <drm/drmP.h>
#include <drm/i915_drm.h>
#include <linux/atomic.h>
#include <linux/anon_inodes.h>
#include <linux/cdev.h>
#include <linux/compat.h>
#include <linux/kthread.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/net.h>
#include <linux/nsproxy.h>
#include <linux/socket.h>
#include <linux/syscalls.h>
#include <linux/vm_sockets.h>
#include <uapi/linux/kvm_para.h>
#include <uapi/linux/sync_file.h>

#include "forwarder.h"

static const int vsock_port = 30000;

#define SYS_DATA_SIZE (2 << 20)

#define MAX_IOCTL_DATA_SIZE (SYS_DATA_SIZE - offsetof(struct syscall_data, ioctl.data))

#define MAX_IPC_DATA_SIZE (IPC_PAGE_SIZE - offsetof(struct ipc, data))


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
	BUG(); \
} while(0)

struct forward {
	struct socket* vsock;
	wait_queue_head_t wq;
	int host_fd;
	struct mutex mutex;
	atomic_t in_wait;
	char restarted;
	char signaled;
};

struct wait_poll {
	void* data;
	int fd;
};

struct socket* wait_sock;

static int enable;
static ushort major = 0;
static int hyper_ipc = 1;
static int cursor_hack;
static int stream_bar = 65536;
static int hyper_ipc_working;

//FIXME, we should get these from host.
static ushort vendor = 0x8086;
static ushort device = 0x591e;
static ushort subsystem_vendor;
static ushort subsystem_device;

enum {
	RENDER_MINOR = (DRM_MINOR_RENDER << 6),
	SYNC_MINOR,
	WL_MINOR,
};

#define MINOR_NUM 3

static int vsock_send(struct socket *vsock, void *buf, size_t size)
{
	struct msghdr msg = { };
	struct kvec iov[1];
	iov[0].iov_base = buf;
	iov[0].iov_len = size;
	return kernel_sendmsg(vsock, &msg, iov, 1, size);
}

static int _vsock_recv(struct socket *vsock, void *buf, size_t size, int flag)
{
	struct msghdr msg = { };
	struct kvec iov[1];
	iov[0].iov_base = buf;
	iov[0].iov_len = size;
	return kernel_recvmsg(vsock, &msg, iov, 1, size, flag);
}

static int vsock_recv(struct socket *vsock, void *buf, size_t size)
{
	return _vsock_recv(vsock, buf, size, 0);
}

static int vsock_clear(struct socket *vsock, void *buf, size_t size)
{
	return _vsock_recv(vsock, buf, size, MSG_DONTWAIT);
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

static long compat_ioctl(struct file *, unsigned int, unsigned long);

ssize_t no_read(struct file * f, char __user * tr, size_t l, loff_t * off)
{
	BUG();
}

ssize_t no_write(struct file *f, const char __user * tr, size_t l, loff_t *off)
{
	BUG();
}

static unsigned int no_poll(struct file *file, poll_table *wait)
{
	BUG();
}

static const struct file_operations mmap_fops = {
	.owner = THIS_MODULE,
	.mmap = quick_mmap,
	.release = quick_release,
	.read = no_read,
	.write = no_write,
	.poll = no_poll,
};

static const struct file_operations forwarder_fops = {
	.owner = THIS_MODULE,
	.open = forwarder_open,
	.unlocked_ioctl = forwarder_ioctl,
	.compat_ioctl = compat_ioctl,
	.mmap = forwarder_mmap,
	.llseek = forwarder_lseek,
	.release = forwarder_release,
	.read = no_read,
	.write = no_write,
	.poll = no_poll,
};

static const struct file_operations wayland_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = wayland_ioctl,
	.release = forwarder_release,
	.read = no_read,
	.write = no_write,
	.poll = no_poll,
};

static const struct file_operations sync_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = sync_ioctl,
	.compat_ioctl = sync_ioctl,
	.poll = sync_poll,
	.release = forwarder_release,
	.read = no_read,
	.write = no_write,
};

static const struct file_operations sw_sync_fops = {
	.owner = THIS_MODULE,
	.unlocked_ioctl = sw_sync_ioctl,
	.compat_ioctl = sw_sync_ioctl,
	.release = forwarder_release,
	.read = no_read,
	.write = no_write,
	.poll = no_poll,
};

static const struct file_operations forwarder_mmap_fops = {
	.owner = THIS_MODULE,
	.mmap = forwarder_mmap,
	.release = forwarder_release,
	.llseek = forwarder_lseek,
	.read = no_read,
	.write = no_write,
	.poll = no_poll,
};

struct host_mmap {
	uint64_t phy_addr;
	uint64_t size;
	uint64_t count;
	struct file* dev;
};

static unsigned int sync_poll(struct file *file, poll_table *wait)
{
	struct forward* fwd = (struct forward *)file->private_data;
	int host_fd;
	int ret;
	struct wait_poll wp;
	poll_wait(file, &fwd->wq, wait);
	host_fd = fwd->host_fd;
	if (host_fd < 0) {
		BUG();
	}
	if (!atomic_cmpxchg(&fwd->in_wait, 0, 1)) {
		get_file(file);
		wp.data = file;
		wp.fd = host_fd;
		ret = vsock_send(wait_sock, &wp, sizeof(wp));
		if (ret != sizeof(wp))
			BUG();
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
	int i;

	err = __sock_create(current->nsproxy->net_ns, PF_VSOCK, SOCK_STREAM, 0,
			    &vsock, 1);
	if (err) {
		printk(KERN_ERR "creat vsock %d\n", err);
		BUG();
	}
	address.svm_family = AF_VSOCK;
	address.svm_port = vsock_port;
	address.svm_cid = VMADDR_CID_HOST;
	for (i = 0; i < 3; ++i) {
		err = vsock->ops->connect(vsock, (struct sockaddr *)&address,
				  sizeof(address), 0);
		if (err == -EINTR) {
			msleep(10);
			continue;
		}
		break;
	}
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

static int quick_forwarder_open(struct file *filp)
{
	int fd = -1;
	struct forward * fwd = kzalloc(sizeof(*fwd), GFP_KERNEL);

	if (fwd == NULL)
		ERROR(-ENOMEM);
	init_waitqueue_head(&fwd->wq);
	mutex_init(&fwd->mutex);

	if (wait_sock == NULL) {
		wake_up_process(wait_wake);
		while(wait_sock == NULL) {
			pr_warn("wait socket\n");
			msleep(1000);
		}
	}
	fd = *(int *)filp->private_data;
	if (fd < 0) {
		bug("new dev fd %d\n", fd);
	}
	fwd->host_fd = fd;
	filp->private_data = fwd;
	return 0;
}

static int ipc_new_host_fd(unsigned long cmd);

static int alter_open(struct inode* inode, struct file *filp, struct forward *fwd)
{
	unsigned long cmd;
	const struct file_operations *ops, *new_ops;
	int ret;
	unsigned short minor = iminor(inode);

	switch (minor) {
		case SYNC_MINOR:
			cmd = WL_IOCTL_NEW_SYNC_FD;
			ops = &sw_sync_fops;
			break;
		default:
			return -EBADF;
	}
	new_ops = fops_get(ops);
	if (new_ops == NULL)
		return -ENODEV;
	ret = ipc_new_host_fd(cmd);
	if (ret < 0)
		goto err;
	fwd->host_fd = ret;
	filp->private_data = fwd;
	replace_fops(filp, new_ops);
	return 0;
err:
	fops_put(new_ops);
	return ret;
}

static int forwarder_open(struct inode *inode, struct file *filp)
{
	int err, fd = -1;
	struct forward * fwd = kzalloc(sizeof(*fwd), GFP_KERNEL);
	int ret[2];

	if (fwd == NULL)
		ERROR(-ENOMEM);
	init_waitqueue_head(&fwd->wq);
	mutex_init(&fwd->mutex);

	if (wait_sock == NULL) {
		wake_up_process(wait_wake);
		while(wait_sock == NULL) {
			pr_warn("wait socket\n");
			msleep(1000);
		}
	}

	if (inode) {
		err = alter_open(inode, filp, fwd);
		if (err != -EBADF) {
			if (err < 0)
				goto free;
			return err;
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
		pr_warn("err %d %x %d %d\n", err, ret[0], fd, ret[1]);
	        BUG();
		if (err >= 0)
			err = -EIO;
		goto release;
	}
	if (fd < 0) {
		pr_warn("new dev fd %d\n", ret[1]);
	}
	fwd->host_fd = ret[1];
	filp->private_data = fwd;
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
	DRM_IOCTL_I915_GEM_SW_FINISH,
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
	WL_IOCTL_CLEAR_COUNTER,
	WL_IOCTL_SHOW_COUNTER,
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
		bug("too much data %ld %ld\n", usr_len, len);
	}
	*(unsigned int *)*end = usr_len;
	(*end) += sizeof(unsigned int);
	if (copy_from_user(*end, (void __user *)usr, usr_len))
		return NULL;
	ret = *end;
	(*end) += usr_len;
	return ret;
}

static void *ipc_append_arg(uint64_t usr, size_t usr_len,
			    char *begin, char **end, int line)
{
	void *ret;
	if (*end + usr_len > begin + MAX_IPC_DATA_SIZE) {
		bug("too much data %ld %d\n", usr_len, line);
		return NULL;
	}
	if (copy_from_user(*end, (void __user *)usr, usr_len)) {
		bug("can't copy %llx %p %d %ld\n", usr, *end, line, usr_len);
		return NULL;
	}
	ret = *end;
	(*end) += usr_len;
	return ret;
}

static int get_host_fd(int fd, const struct file_operations* op, struct file**
		       fp, int line) {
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
		if (cursor_hack &&
		    strstr(file->f_path.dentry->d_name.name, "cursor")) {
			*fp = NULL;
			return 200;
		}
		BUG();
		ERROR(-EINVAL);
	}
	fwd = (struct forward *)file->private_data;
	if (fwd->host_fd < 0) {
		pr_warn("unexpected");
		BUG();
	}
	ret  = fwd->host_fd;
	*fp = file;
	return ret;
}

static int pre_deep_copy(struct ioctl *ioctl, int *guest_fd, struct file**
			 hold_fp)
{
	struct drm_i915_gem_execbuffer2 *eb;
	char *end;
	struct drm_i915_gem_exec_object2 *eo;
	struct drm_i915_gem_relocation_entry *re;
	struct drm_i915_gem_exec_fence *ef;
	struct drm_prime_handle *h;
	struct drm_i915_gem_pwrite *pw;
	struct sync_merge_data* md;
	struct wl_fd * wl;
	int i, fd;
	switch (ioctl->cmd) {
	case WL_IOCTL_NEW_MEM_FD:
		wl = (struct wl_fd *) ioctl->data;
		wl->size = PAGE_ALIGN(wl->size);
		return 0;
	case SYNC_IOC_MERGE:
		md = (struct sync_merge_data *)ioctl->data;
		*guest_fd = md->fd2;
		fd = get_host_fd(md->fd2, &sync_fops, hold_fp, __LINE__);
		if (fd<0) {
			BUG();
			ERROR(-EINVAL);
		}
		md->fd2 = fd;
		return 0;
	case DRM_IOCTL_PRIME_FD_TO_HANDLE:
		h = (struct drm_prime_handle *)ioctl->data;
		*guest_fd = h->fd;
		fd = get_host_fd(h->fd, NULL, hold_fp, __LINE__);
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
			fd = get_host_fd(*guest_fd, &sync_fops, hold_fp, __LINE__);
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

uint64_t host_offset;

static uint64_t phy_host_addr(uint64_t addr)
{
	return addr + host_offset;
}

static uint64_t get_host_addr(void * addr)
{
	uint64_t guest_phy = virt_to_phys(addr);
	return guest_phy + host_offset;
}


static inline void to_keep(uint64_t v, uint64_t keep[], uint32_t c,
			   uint32_t *maxc)
{
	if (c >= (*maxc)) {
		pr_warn("Too much too keep %d\n", c);
		BUG();
	}
	keep[c] = v;
}

static int ipc_pre_deep_copy(unsigned int cmd, char *data, int *guest_fd,
			     struct file** hold_fp, uint64_t keep_ptr[],
			     uint32_t *count)
{
	struct drm_i915_gem_execbuffer2 *eb;
	char *end;
	struct drm_i915_gem_exec_object2 *eo;
	struct drm_i915_gem_relocation_entry *re;
	struct drm_i915_gem_exec_fence *ef;
	struct drm_prime_handle *h;
	struct sync_merge_data* md;
	struct sync_file_info* fi;
	struct sync_fence_info* sf;
	int i, fd;
	uint32_t c = 0;
	switch (cmd) {
	case SYNC_IOC_FILE_INFO:
		fi = (struct sync_file_info*) data;
		if (fi->num_fences && fi->sync_fence_info) {
			if (fi->num_fences * sizeof(*sf) + sizeof(*fi) >
			    MAX_IPC_DATA_SIZE) {
				pr_warn("too many fences %d\n", fi->num_fences);
				BUG();
			}
			to_keep(fi->sync_fence_info, keep_ptr, c++, count);
			fi->sync_fence_info = get_host_addr(fi + 1);
		}
		break;
	case SYNC_IOC_MERGE:
		md = (struct sync_merge_data *)data;
		*guest_fd = md->fd2;
		fd = get_host_fd(md->fd2, &sync_fops, hold_fp, __LINE__);
		if (fd<0) {
			BUG();
			ERROR(-EINVAL);
		}
		md->fd2 = fd;
		break;
	case DRM_IOCTL_PRIME_FD_TO_HANDLE:
		h = (struct drm_prime_handle *)data;
		*guest_fd = h->fd;
		fd = get_host_fd(h->fd, NULL, hold_fp, __LINE__);
		if (fd < 0)
			ERROR(fd);
		h->fd = fd;
		break;
	case DRM_IOCTL_I915_GEM_EXECBUFFER2_WR:
	case DRM_IOCTL_I915_GEM_EXECBUFFER2:
		eb = (struct drm_i915_gem_execbuffer2 *)data;
		end = data + sizeof(*eb);
		if (eb->flags & I915_EXEC_FENCE_ARRAY)BUG();
		if (eb->flags & I915_EXEC_FENCE_IN) {
			*guest_fd = lower_32_bits(eb->rsvd2);
			fd = get_host_fd(*guest_fd, &sync_fops, hold_fp, __LINE__);
			if (fd < 0) {
				BUG();
				ERROR(-EINVAL);
			}
			eb->rsvd2 = fd;
		}
		if (eb->buffer_count) {
			eo = ipc_append_arg(eb->buffers_ptr,
					    sizeof(*eo) * eb->buffer_count,
					    data, &end, __LINE__);
			if (eo == NULL)
				ERROR(-EFAULT);
			if (c>=*count) {
				pr_warn("too much data too keep");
			}
			to_keep(eb->buffers_ptr, keep_ptr, c++, count);
			eb->buffers_ptr = get_host_addr(eo);
			for (i = 0; i < eb->buffer_count; ++i, ++eo) {
				to_keep(eo->offset, keep_ptr, c++, count);
				if (eo->relocation_count==0)
					continue;
				re = ipc_append_arg(eo->relocs_ptr,
				     sizeof(*re) * eo->relocation_count,
				     data, &end, __LINE__);
				if (re == NULL)
					ERROR(-EFAULT);
				eo->relocs_ptr = get_host_addr(re);
			}
		}
		if (eb->num_cliprects) {
			ef = ipc_append_arg(eb->cliprects_ptr,
					    sizeof(*ef) * eb->num_cliprects,
					    data, &end, __LINE__);
			if (ef == NULL)
				ERROR(-EFAULT);
			eb->cliprects_ptr = get_host_addr(ef);
		}
		break;
	}
	*count = c;
	return 0;
}

static int setup_fd(int *host_fd, const char* name,
		    const struct file_operations* fops)
{
	struct file *file;
	int ret;
	int flags = O_RDWR | O_CLOEXEC;
	unsigned int call;

	file = anon_inode_getfile(name, fops, host_fd, flags);
	if (IS_ERR(file))
		ERROR(PTR_ERR(file));
	if (fops->llseek) {
		file->f_mode |= FMODE_LSEEK;
	}
	if (fops == &sync_fops)
		ret = quick_forwarder_open(file);
	else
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
	//pr_warn("setup %s fd host %d guest %d\n", name, *host_fd, ret);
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
		     int guest_fd, struct file *hold_fp)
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

	if(hold_fp)fput(hold_fp);

	switch (cmd) {
	case SW_SYNC_IOC_CREATE_FENCE:
		ss = (struct sw_sync_create_fence_data *) buf;
		if (setup_fd(&ss->fence, "host sw fence", &sync_fops))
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

static int ipc_deep_copy(struct file *filp, unsigned int cmd, char *buf,
		     int guest_fd, struct file *hold_fp, uint64_t keep[],
		     uint32_t c)
{
	char *ptr;
	struct drm_version *v;
	struct drm_i915_getparam *g;
	struct drm_i915_gem_execbuffer2 *eb;
	struct drm_i915_gem_exec_object2 *eo;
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
	int i, hostfd;

	if(hold_fp)fput(hold_fp);

	switch (cmd) {
	case SW_SYNC_IOC_CREATE_FENCE:
		ss = (struct sw_sync_create_fence_data *) buf;
		if (setup_fd(&ss->fence, "host sw fence", &sync_fops))
			ERROR(-ENOMEM);
		return 0;
	case SYNC_IOC_FILE_INFO:
		fi = (struct sync_file_info*) buf;
		ptr = buf + sizeof(*fi);
		if (fi->num_fences && fi->sync_fence_info) {
			if (c!=1) {
				pr_warn("c is:%d\n", c);
				BUG();
			}
			if(copy_to_user((void __user *)keep[0], fi+1,
					fi->num_fences * sizeof(struct sync_fence_info)))
				return -EFAULT;
			fi->sync_fence_info = keep[0];
		}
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
		if (mgp->format_type_ptr && mgp->count_format_types &&
		     copy_to_user
		    ((void __user *)mgp->format_type_ptr, ptr, mgp->count_format_types
						       * sizeof(int)))
			return -EFAULT;
		return 0;
	case DRM_IOCTL_MODE_GETPLANERESOURCES:
		pr = (struct drm_mode_get_plane_res *)buf;
		ptr = buf + sizeof(*pr);
		if (pr->plane_id_ptr && pr->count_planes && copy_to_user
		    ((void __user *)pr->plane_id_ptr, ptr, pr->count_planes
						       * sizeof(int)))
			return -EFAULT;
		return 0;
	case DRM_IOCTL_MODE_OBJ_GETPROPERTIES:
		opr = (struct drm_mode_obj_get_properties *)buf;
		ptr = buf + sizeof(*opr);
		if (opr->props_ptr && opr->count_props) {
		    if (copy_to_user((void __user *)opr->props_ptr,
				     ptr,
				     opr->count_props * sizeof(int)))
			return -EFAULT;
		    ptr += opr->count_props * sizeof(int);
		}
		if (opr->prop_values_ptr && opr->count_props) {
			if (copy_to_user((void __user *)opr->prop_values_ptr,
					 ptr,
					 opr->count_props * sizeof(uint64_t)))
			return -EFAULT;
		}
		return 0;
	case DRM_IOCTL_MODE_GETPROPERTY:
		gp = (struct drm_mode_get_property *)buf;
		ptr = buf + sizeof(*gp);
		if (gp->values_ptr && gp->count_values) {
			if (copy_to_user((void __user *)gp->values_ptr,
					 ptr,
					 gp->count_values * sizeof(uint64_t)))
				return -EFAULT;
			ptr += gp->count_values * sizeof(uint64_t);
		}
		if (gp->enum_blob_ptr && gp->count_enum_blobs
			&& copy_to_user
		    ((void __user *)gp->enum_blob_ptr, ptr, gp->count_enum_blobs
								   * sizeof(struct drm_mode_property_enum
									    )))
			return -EFAULT;
		return 0;
	case DRM_IOCTL_VERSION:
		v = (struct drm_version *)buf;
		ptr = buf + sizeof(*v);
		if (v->name && v->name_len ) {
			if(copy_to_user
		    ((void __user *)v->name, ptr, v->name_len))
			return -EFAULT;
			ptr += v->name_len;
		}
		if (v->date && v->date_len) {
			if (copy_to_user((void __user *)v->date, ptr,
					 v->date_len))
				return -EFAULT;
			ptr += v->date_len;
		}
		if (v->desc && v->desc_len &&
		    copy_to_user((void __user *)v->desc,
				 ptr, v->desc_len))
			return -EFAULT;
		return 0;
	case DRM_IOCTL_I915_GETPARAM:
		g = (struct drm_i915_getparam *)buf;
		ptr = buf + sizeof(*g);
		if (copy_to_user
		    ((void __user *)g->value, ptr, sizeof(int)))
			return -EFAULT;
		return 0;
	case DRM_IOCTL_I915_GEM_EXECBUFFER2:
	case DRM_IOCTL_I915_GEM_EXECBUFFER2_WR:
		eb = (struct drm_i915_gem_execbuffer2 *)buf;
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
		eo = (struct drm_i915_gem_exec_object2 *)ptr;
		if (!eb->buffers_ptr || !eb->buffer_count)
			return 0;
		if (c != eb->buffer_count + 1) {
			pr_warn("wrong buffer count: %d %d\n",
				c, eb->buffer_count);
			BUG();
		}
		eb->buffers_ptr = keep[0];
		for (i = 0; i < eb->buffer_count; ++i, ++eo) {
			if (eo->offset != keep[i+1]) {
				if(put_user(eo->offset, (u64 __user *)(keep[0]
					    + i * sizeof(*eo)
					    + offsetof(struct
						       drm_i915_gem_exec_object2
						       , offset))))
				   ERROR(-EFAULT);
			}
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
	if (doff == 0)  {
		pr_warn("recv msg got len: %d %d %d\n", read, doff, clen);
		BUG();
	}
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
	struct file *hold_fp[16];
	int hold_count = 0;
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
			if (hold_count > 15)
				BUG();
			ret = get_host_fd(*fd, NULL, &hold_fp[hold_count++], __LINE__);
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
	if (hold_count && hold_fp[0]) {
		msleep(100); // FIXME
		for (ret = 0; ret < hold_count; ++ret) {
			fput(hold_fp[ret]);
		}
	}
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
		BUG();
		return -ENOTTY;
	}
}

static unsigned int ioctl_cmd(unsigned int cmd)
{
	return  _IOC_NR(cmd) | (_IOC_TYPE(cmd) << 8)
		| (_IOC_DIR(cmd) << 16);
}

static long stream_pwrite(struct forward* fwd, struct drm_i915_gem_pwrite* pw)
{
	struct socket* vsock = fwd->vsock;
	struct syscall_data data;
	struct msghdr msg;
	struct iovec iov;
	int ret;
	ret = import_single_range(WRITE, (void __user *)pw->data_ptr, pw->size, &iov, &msg.msg_iter);
	if (unlikely(ret)) {
		bug("can't import range %d\n", ret);
		return ret;
	}
	data.call = PWRITE;
	data.pw.handle = pw->handle;
	data.pw.offset = pw->offset;
	data.pw.size = pw->size;
	mutex_lock(&fwd->mutex);
	ret = vsock_send(vsock, &data, sizeof(data));
	if (ret != sizeof(data)) {
		mutex_unlock(&fwd->mutex);
		return -EIO;
	}
	msg.msg_name = NULL;
	msg.msg_control = NULL;
	msg.msg_controllen = 0;
	msg.msg_namelen = 0;
	msg.msg_flags = 0;
	ret = sock_sendmsg(vsock, &msg);
	mutex_unlock(&fwd->mutex);
	if (ret >=0 && ret != pw->size) {
		ERROR(-EIO);
	}
	return ret;
}

struct mutex ipc_mutex;
static struct ipc* ipc;

static inline int host_ioctl(int host_fd, unsigned int cmd, unsigned long host_arg)
{
	static unsigned int ipc_seq;

	if (hyper_ipc && hyper_ipc_working && host_fd > 0)
		return kvm_hypercall3(KVM_HC_FORWARDING, host_fd, cmd,
				      host_arg);
	ipc->cmd = cmd;
	ipc->fd = host_fd;
	ipc->seq = (++ipc_seq);
	++ipc_seq;
	do {} while(ipc->seq != ipc_seq);
	return ipc->ret;
}

static long ipc_pwrite(int host_fd, uint32_t handle,
		       uint64_t size, uint64_t offset, struct sg_table* sg) {
	int i;
	long ret;
	struct scatterlist *sgl;
	struct drm_i915_gem_pwrite* pw = (struct drm_i915_gem_pwrite *)ipc + 1;
	unsigned long host_arg = get_host_addr(pw);
	if (sg->nents > IPC_PAGE_SIZE/sizeof(*pw) - 1) {
		pr_warn("too much entries %d %lld", sg->nents, size);
		return -ENOMEM;
	}
	mutex_lock(&ipc_mutex);
	pw->pad = sg->nents;
	for_each_sg(sg->sgl, sgl, sg->nents, i) {
		pw->handle = handle;
		pw->offset = offset;
		pw->size = sgl->length;
		pw->data_ptr = phy_host_addr(sg_phys(sgl));
		offset += sgl->length;
		pw++;
	}
	ret = host_ioctl(host_fd, DRM_IOCTL_I915_GEM_PWRITE, host_arg);
	mutex_unlock(&ipc_mutex);
	return ret;
}

static int ipc_new_host_fd(unsigned long cmd) {
	int ret;
	mutex_lock(&ipc_mutex);
	ret = host_ioctl(-1, cmd, 0);
	mutex_unlock(&ipc_mutex);
	return ret;
}

static long less_copy_pwrite(struct drm_i915_gem_pwrite* pw, int host_fd)
{
	long pc, page_nr;
	int i;
	struct page **pages;
	struct sg_table sg = {};
	long ret = -ENOMEM;
	uint64_t user_ptr = ALIGN_DOWN(pw->data_ptr, PAGE_SIZE);
	uint64_t end_ptr = PAGE_ALIGN(pw->data_ptr + pw->size);
	uint64_t size = end_ptr - user_ptr;
	uint64_t offset = pw->data_ptr - user_ptr;

	pc = size >> PAGE_SHIFT;

	pages = kmalloc(sizeof(struct page *) * pc, GFP_KERNEL);
	if (pages == NULL)
		return -ENOMEM;

	down_read(&current->mm->mmap_sem);
	page_nr = get_user_pages(user_ptr, pc, 0, pages, NULL);
	up_read(&current->mm->mmap_sem);
	if (page_nr != pc) {
		pr_warn("can't pin all pages %ld %ld\n", page_nr, pc);
		goto out;
	}
	ret = sg_alloc_table_from_pages(&sg, pages, pc, offset,
					pw->size, GFP_KERNEL);
	if (ret) {
		pr_warn("can't get sg table");
		goto out;
	}
	ret = ipc_pwrite(host_fd, pw->handle, pw->size, pw->offset, &sg);
out:
	sg_free_table(&sg);
	for (i = 0; i < page_nr; ++i)
		put_page(pages[i]);
	kfree(pages);
	return ret;
}

static long do_fastipc(struct file* filp, unsigned int cmd, unsigned long arg)
{
	struct forward* fwd = (struct forward *)filp->private_data;
	long ret = -EFAULT;
	size_t s = _IOC_SIZE(cmd);
	int guest_fd = -1;
	struct file* hold_fp = NULL;
	uint64_t keep[224];
	uint32_t count = ARRAY_SIZE(keep);
	struct drm_i915_gem_pwrite pw;

	if (cmd == DRM_IOCTL_I915_GEM_MADVISE)
		return 0;

	if (cmd == DRM_IOCTL_I915_GEM_PWRITE) {
		if (copy_from_user(&pw, (void __user *)arg, s))
			return -EFAULT;
		if (pw.size > stream_bar || (ret = less_copy_pwrite(&pw, fwd->host_fd))
			== -ENOMEM)
			return stream_pwrite(fwd, &pw);
		else
			return ret;
	}

	switch(cmd) {
	case DRM_IOCTL_GEM_CLOSE:
	case DRM_IOCTL_GET_CAP:
	case DRM_IOCTL_I915_GEM_BUSY:
	case DRM_IOCTL_I915_GEM_GET_TILING:
	case DRM_IOCTL_I915_GEM_MADVISE:
	case DRM_IOCTL_I915_GEM_WAIT:
	case DRM_IOCTL_I915_GEM_EXECBUFFER2:
	case DRM_IOCTL_I915_GEM_EXECBUFFER2_WR:
	case DRM_IOCTL_I915_GEM_THROTTLE:
	case DRM_IOCTL_I915_GEM_SET_DOMAIN:
	case DRM_IOCTL_I915_GEM_SET_TILING:
	case SYNC_IOC_FILE_INFO:
	case SYNC_IOC_MERGE:
	case SW_SYNC_IOC_CREATE_FENCE:
	case SW_SYNC_IOC_INC:
	case DRM_IOCTL_PRIME_FD_TO_HANDLE:
		break;
	default:
		return -ENOSYS;
	}
	if (s > MAX_IPC_DATA_SIZE) {
		bug("too big ioctl\n");
	}
	mutex_lock(&ipc_mutex);
	if (cmd & IOC_IN) {
		if (copy_from_user(ipc->data, (void __user *)arg, s))
			goto out;
		if (ipc_pre_deep_copy(cmd, ipc->data, &guest_fd, &hold_fp, keep, &count))
			goto out;
	}
	ret = host_ioctl(fwd->host_fd, cmd, get_host_addr(ipc->data));
	if (ret == 0) {
		if (ipc_deep_copy(filp, cmd, ipc->data, guest_fd, hold_fp,
				  keep, count) ||
		    ((cmd & IOC_OUT) && copy_to_user((void __user *)arg, (void *)&ipc->data, s))) {
			ret = -EFAULT;
		}
	}
out:
	mutex_unlock(&ipc_mutex);
	return ret;
}

static long do_ioctl(struct file *filp, unsigned int cmd,
		     unsigned long arg, int ioctl_list[], int count)
{
	int ret = -ENOSYS, left, off;
	int i = 0;
	unsigned int nr = ioctl_cmd(cmd);
	unsigned int drv_cmd;
	unsigned int in_size, out_size, ksize;
	struct syscall_data *data = NULL;
	struct forward * fwd = (struct forward *)filp->private_data;
	int guest_fd;
	struct file* hold_fp = NULL;

	ret = do_fastipc(filp, cmd, arg);

	if (ret != -ENOSYS) {
		return ret;
	}

	data = kmalloc(SYS_DATA_SIZE, GFP_KERNEL);
	if (data == NULL)
		ERROR(-ENOMEM);
	if (fwd->restarted) {
		ret = vsock_clear(get_vsock(filp), data, SYS_DATA_SIZE);
		if (ret <= 0) {
			pr_warn("Nothing got");
			BUG();
		}
		fwd->restarted = 0;
	}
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
		if (pre_deep_copy(&data->ioctl, &guest_fd, &hold_fp))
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
		if (ret == -ERESTARTSYS) {
			pr_warn("We got restarted for cmd %x\n", cmd);
			fwd->restarted = 1;
			ERROR_RELEASE(-EINTR);
		}
		if (ret < 0 || ret < offsetof(struct syscall_data, ioctl)) {
			printk(KERN_ERR "received:%d\n", ret);
			BUG();
			ERROR_RELEASE(-EIO);
	}
		if (data->ret) {
			ret = -data->ret;
			kfree(data);
			return ret;
		}
		if (ret >  offsetof(struct syscall_data, ioctl.data) +
		    data->ioctl.len) {
			 pr_warn("got short %d %d\n", ret, data->ioctl.len);
			 BUG();
			 ERROR_RELEASE(-EIO);
		}
		if (ret <  offsetof(struct syscall_data, ioctl.data) +
		    data->ioctl.len) {
			 off = ret;
			 left = offsetof(struct syscall_data, ioctl.data) +
		    data->ioctl.len - off;
			 while (left > 0) {
		    	  ret = vsock_recv(get_vsock(filp), data + off,
				 left);
			  if (ret < 0) {
				 pr_warn("got short %d %d\n", ret, data->ioctl.len);
				 BUG();
	
			 	ERROR_RELEASE(-EIO);
			  }
			  off += ret;
			  left -= ret;
			 }
		}
		if (deep_copy(filp, drv_cmd, data->ioctl.data, data->ioctl.len,
			      guest_fd, hold_fp))
			ERROR_RELEASE(-EFAULT);
		out_size = min(out_size, data->ioctl.len);
		if (copy_to_user((void __user *)arg, data->ioctl.data, out_size)
		    != 0)
			ERROR_RELEASE(-EFAULT);
		ERROR_RELEASE(0);
	}
	bug("Not supported ioctl %x %d %d\n", cmd, count, fwd->host_fd);
	ERROR_RELEASE(-ENOTTY);
}

static long forwarder_ioctl(struct file *filp, unsigned int cmd,
		     unsigned long arg) {
	return do_ioctl(filp, cmd, arg, simple_ioctl_cmd,
			ARRAY_SIZE(simple_ioctl_cmd));
}

typedef struct drm_version_32 {
	int version_major;	  /* Major version */
	int version_minor;	  /* Minor version */
	int version_patchlevel;	   /* Patch level */
	u32 name_len;		  /* Length of name buffer */
	u32 name;		  /* Name of driver */
	u32 date_len;		  /* Length of date buffer */
	u32 date;		  /* User-space buffer to hold date */
	u32 desc_len;		  /* Length of desc buffer */
	u32 desc;		  /* User-space buffer to hold desc */
} drm_version32_t;

typedef struct drm_i915_getparam_32 {
	__s32 param;
	u32 value;   /* User-space pointr to hold int */
} drm_i915_getparam32_t;

#define COMPAT_DRM_IOCTL_VERSION DRM_IOWR(0x00, drm_version32_t)
#define COMPAT_DRM_IOCTL_I915_GETPARAM DRM_IOWR(DRM_COMMAND_BASE + DRM_I915_GETPARAM, drm_i915_getparam32_t)

void translate_from32(struct ioctl* ioctl)
{
	struct drm_version dv;
	struct drm_i915_getparam  gv;
	drm_version32_t* dv32;
	drm_i915_getparam32_t* gv32;
	switch (ioctl->cmd) {
	case COMPAT_DRM_IOCTL_VERSION:
		dv32 = (drm_version32_t *)ioctl->data;
		ioctl->cmd = DRM_IOCTL_VERSION;
		ioctl->len = sizeof(dv);
		dv.name_len = dv32->name_len;
		dv.name = compat_ptr(dv32->name);
		dv.date_len = dv32->date_len;
		dv.date = compat_ptr(dv32->date);
		dv.desc_len = dv32->desc_len;
		dv.desc = compat_ptr(dv32->desc);
		memcpy(ioctl->data, &dv, sizeof(dv));
		break;
	case COMPAT_DRM_IOCTL_I915_GETPARAM:
		gv32 = (drm_i915_getparam32_t *)ioctl->data;
		ioctl->cmd = DRM_IOCTL_I915_GETPARAM;
		ioctl->len = sizeof(gv);
		gv.param = gv32->param;
		gv.value = compat_ptr(gv32->value);
		memcpy(ioctl->data, &gv, sizeof(gv));
		break;
	default:
		BUG();
	}
}

void translate_to32(struct ioctl* ioctl)
{
	struct drm_version* dv;
	struct drm_i915_getparam*  gv;
	drm_version32_t dv32;
	drm_i915_getparam32_t gv32;
	switch (ioctl->cmd) {
	case DRM_IOCTL_VERSION:
		dv = (struct drm_version *)ioctl->data;
		dv32.version_major = dv->version_major;
		dv32.version_minor = dv->version_minor;
		dv32.version_patchlevel = dv->version_patchlevel;
		dv32.name_len = dv->name_len;
		dv32.name = ptr_to_compat(dv->name);
		dv32.date_len = dv->date_len;
		dv32.date = ptr_to_compat(dv->date);
		dv32.desc_len = dv->desc_len;
		dv32.desc = ptr_to_compat(dv->desc);
		memcpy(ioctl->data, &dv32, sizeof(dv32));
		break;
	case DRM_IOCTL_I915_GETPARAM:
		gv = (drm_i915_getparam_t *)ioctl->data;
		gv32.param = gv->param;
		gv32.value = ptr_to_compat(gv->value);
		memcpy(ioctl->data, &gv32, sizeof(gv32));
		break;
	default:
		BUG();
	}
}

static long compat_ioctl(struct file *filp, unsigned int cmd,
		         unsigned long arg)
{
	unsigned int in_size, out_size, ksize;
	struct syscall_data *data;
	struct forward * fwd = (struct forward *)filp->private_data;
	int ret;

	if (cmd != COMPAT_DRM_IOCTL_VERSION &&
	    cmd != COMPAT_DRM_IOCTL_I915_GETPARAM) {
		return forwarder_ioctl(filp, cmd, arg);
	}

	data = kmalloc(SYS_DATA_SIZE, GFP_KERNEL);
	if (NULL == data)
		ERROR(-ENOMEM);
	data->call = IOCTL;
	data->ret = FORWARD_MAGIC;
	out_size = in_size = _IOC_SIZE(cmd);
	if ((cmd & IOC_IN) == 0)
		in_size = 0;
	if ((cmd & IOC_OUT) == 0)
		out_size = 0;
	ksize = max(in_size, out_size);
	if (ksize > 128) {
		pr_warn("Too much data\n");
		ERROR_RELEASE(-ENOMEM);
	}
	if (copy_from_user(data->ioctl.data, (void __user *)arg, in_size)
		    != 0)
		ERROR_RELEASE(-EFAULT);
	data->ioctl.cmd = cmd;
	data->ioctl.len = in_size;
	translate_from32(&data->ioctl);
	if (pre_deep_copy(&data->ioctl, NULL, NULL))
		ERROR_RELEASE(-EFAULT);
	in_size = data->ioctl.len;
	mutex_lock(&fwd->mutex);
	ret = vsock_send(get_vsock(filp), data,
		offsetof(struct syscall_data,
		ioctl.data) + in_size);
	if (ret != offsetof(struct syscall_data, ioctl.data) + in_size) {
		pr_warn("size: %d %ld %d\n", ret,  offsetof(struct syscall_data,
                                          ioctl.data) + in_size, in_size);
		BUG();
		ERROR_RELEASE(-EIO);
	}

	ret = vsock_recv(get_vsock(filp), data,
				 SYS_DATA_SIZE);
	mutex_unlock(&fwd->mutex);
	if (ret < 0 || ret < offsetof(struct syscall_data, ioctl)) {
		printk(KERN_ERR "received:%d\n", ret);
		BUG();
		ERROR_RELEASE(-EIO);
	}
	if (data->ret) {
		pr_err("ret:%d Failed for %x, got %x %d\n", ret, cmd,
			       data->ioctl.cmd, -data->ret);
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
	if (deep_copy(filp, data->ioctl.cmd, data->ioctl.data, data->ioctl.len,
			    -1, NULL))
		ERROR_RELEASE(-EFAULT);
	translate_to32(&data->ioctl);
	out_size = min(out_size, data->ioctl.len);
	if (copy_to_user((void __user *)arg, data->ioctl.data, out_size)
		!= 0)
		ERROR_RELEASE(-EFAULT);
	ERROR_RELEASE(0);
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
void host_mmap_open(struct vm_area_struct *vma)
{
	struct host_mmap* m = vma->vm_private_data;
	m->count++;
	return;
}

//FIXME  host need to verify address/size etc.
void host_mmap_close(struct vm_area_struct *vma)
{
	struct syscall_data data;
	struct host_mmap* m = vma->vm_private_data;
	struct file *dev = m->dev;
	struct forward * fwd = (struct forward *)dev->private_data;
	struct socket *vsock = get_vsock(dev);
	int size, ret;

	m->count--;
	if (m->count) {
		return;
	}
	data.call = MUNMAP;
	data.ret = FORWARD_MAGIC;
	data.munmap.addr = m->phy_addr;
	data.munmap.size = m->size;
	size = offsetof(struct syscall_data, munmap) + sizeof(data.munmap);
	mutex_lock(&fwd->mutex);
	ret = vsock_send(vsock, &data, size);
	mutex_unlock(&fwd->mutex);
	kfree(m);
	vma->vm_private_data = NULL;
	return;
}

//FIXME  host need to verify address/size etc.
void munmap_forwarder(struct vm_area_struct *vma)
{
	struct syscall_data data;
	struct file *dev = (struct file *)vma->vm_file;
	struct forward * fwd = (struct forward *)dev->private_data;
	struct socket *vsock = get_vsock(dev);
	int size, ret;
	data.call = MUNMAP;
	data.ret = FORWARD_MAGIC;
	data.munmap.addr = (unsigned long)vma->vm_private_data;
	data.munmap.size = vma->vm_end - vma->vm_start;
	size = offsetof(struct syscall_data, munmap) + sizeof(data.munmap);
	mutex_lock(&fwd->mutex);
	ret = vsock_send(vsock, &data, size);
	mutex_unlock(&fwd->mutex);
	return;
}


static const struct vm_operations_struct vm_ops = {
	.open = host_mmap_open,
	.close = host_mmap_close,
};

static int quick_mmap(struct file *filp, struct vm_area_struct *vma)
{
	int ret;
	unsigned long size = vma->vm_end - vma->vm_start;
	struct host_mmap* m;

	ret = io_remap_pfn_range(vma, vma->vm_start, vma->vm_pgoff,
				 size, vma->vm_page_prot);
	//FIXME hook for vm_ops.close
	if(ret) {
		bug("quick mmap done %d\n", ret);
	} else {
		if (vma->vm_private_data || vma->vm_ops) {
			bug("We already have it %p %p\n", vma->vm_private_data,
			    vma->vm_ops);
			BUG();
		}
		m = kmalloc(sizeof(*m), GFP_KERNEL);
		m->phy_addr = vma->vm_pgoff << PAGE_SHIFT;
		m->size = size;
		m->count = 1;
		m->dev = filp->private_data;
		vma->vm_private_data = m;
		vma->vm_ops = &vm_ops;
	}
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
	struct host_mmap* m;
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
	if(ret) {
		bug("forwarder mmap done %d\n", ret);
	} else {
		if (vma->vm_private_data || vma->vm_ops) {
			bug("We already have it %p %p\n", vma->vm_private_data,
			    vma->vm_ops);
			BUG();
		}
		m = kmalloc(sizeof(*m), GFP_KERNEL);
		m->phy_addr = data.mmap.pfn << PAGE_SHIFT;
		m->size = data.mmap.size;
		m->count = 1;
		m->dev = filp;
		vma->vm_private_data = m;
		vma->vm_ops = &vm_ops;
	}
	return ret;
}

static int forwarder_release(struct inode *inode, struct file *filp)
{
	struct forward* fwd = (struct forward *)filp->private_data;
	int ret;
	struct wait_poll wp;
	wp.data = NULL;
	wp.fd = fwd->host_fd;
	ret = vsock_send(wait_sock, &wp, sizeof(wp));
	if (ret != sizeof(wp)) {
		BUG();
	}
	if (fwd->vsock)sock_release(fwd->vsock);
	kfree(fwd);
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
#define DUMMY_NAME "dummy"
#define DEV_NAME "forwarder"

struct forwarder_dev {
	struct device *root;
	struct class *drm;
	struct class *dummy;
	struct device *render;
	struct device *sync;
	struct device *wl;
};

#define RENDER_NODE_NAME "renderD%d"

static int replace_devices(void)
{
	int ret;
	ret = sys_chmod("/sys/kernel/debug/sync/sw_sync", 0);
	if (ret && ret != -ENOENT)
		return ret;
	return sys_chown("/dev/sw_sync", 1000, 1000);
}

static int wait_wake_thread(void * data)
{
	int ret;
	struct wait_poll w;
	struct file * filp = NULL;
	struct forward * fwd;
	unsigned long ipc_phy_addr;
	unsigned long host_addr;
	struct socket* sock;

	ipc  = kzalloc(IPC_PAGE_SIZE, GFP_KERNEL);

	if (ipc == NULL) {
		pr_warn("can't allocate ipc ram");
		BUG();
	}
	mutex_init(&ipc_mutex);
	ipc_phy_addr = virt_to_phys(ipc);

	ret = kvm_hypercall3(KVM_HC_FORWARDING, -1, 0, 0);
	hyper_ipc_working = (ret == -EBADF);

	if ((ret = connect_vsock(&sock))) {
		pr_warn("can't connect to host");
		BUG();
	}
	ret = vsock_send(sock, &ipc_phy_addr, sizeof(ipc_phy_addr));
	if (ret != sizeof(ipc_phy_addr)) {
		pr_warn("can't get ipc phy addr %d\n", ret);
		BUG();
	}
	ret = vsock_recv(sock, &host_addr, sizeof(host_addr));
	if (ret != sizeof(host_addr)) {
		pr_warn("can't get back host_addr %d\n", ret);
		BUG();
	}
	host_offset = host_addr - ipc_phy_addr;

	ret = replace_devices();
	if (ret < 0) {
		pr_warn("can't replace devices\n");
		BUG();
	}

	wait_sock = sock;
	for(;;) {
		ret = vsock_recv(wait_sock, &w, sizeof(w));
		if (ret != sizeof(w)) {
			pr_warn("wait got %d\n", ret);
			BUG();
		}
		filp = w.data;
		fwd = (struct forward *)filp->private_data;
		fwd->signaled = 1;
		wake_up_all(&fwd->wq);
		fput(filp);
	}
}

static char *render_node_name(struct device *dev, umode_t *mode)
{
	return kasprintf(GFP_KERNEL, "dri/%s", dev_name(dev));
}

static int pci_dummy_uevent(struct device *dev, struct kobj_uevent_env *env)
{
	return add_uevent_var(env, "PCI_SLOT_NAME=0000:00:00.0");
}

#define pci_config_attr(field, format_string)				   \
static ssize_t								   \
field##_show(struct device *dev, struct device_attribute *attr, char *buf) \
{									    \
	return sprintf(buf, format_string, field);			\
}									\
static DEVICE_ATTR_RO(field)

pci_config_attr(vendor, "0x%04x\n");
pci_config_attr(device, "0x%04x\n");
pci_config_attr(subsystem_vendor, "0x%04x\n");
pci_config_attr(subsystem_device, "0x%04x\n");

static struct attribute *pci_dev_attrs[] = {
	&dev_attr_vendor.attr,
	&dev_attr_device.attr,
	&dev_attr_subsystem_vendor.attr,
	&dev_attr_subsystem_device.attr,
	NULL,
};

static const struct attribute_group pci_dev_group = {
	.attrs = pci_dev_attrs,
};

static const struct attribute_group *pci_dev_groups[] = {
	&pci_dev_group,
	NULL,
};

// Make libdrm happy to work around some checks for sysfs files.
static struct bus_type pci_dummy_bus = {
	.name = "pci_dummy",
	.uevent = pci_dummy_uevent,
	.dev_groups = pci_dev_groups,
};

static int __init forwarder_init(void)
{
	struct forwarder_dev *dev = NULL;
	int ret;
	unsigned int dev_num;

	if(!enable)
		return -ENODEV;

	dev = kzalloc(sizeof(*dev), GFP_KERNEL);
	if (!dev) {
		ret = -ENOMEM;
		goto err;
	}
	ret = bus_register(&pci_dummy_bus);
	if (ret)
		goto free_dev;
	dev->root = kzalloc(sizeof(*dev->root), GFP_KERNEL);
	if (!dev->root)
		goto unregister_bus;
	device_initialize(dev->root);
	dev->root->bus = &pci_dummy_bus;
	dev_set_name(dev->root, DEV_NAME);
	ret = device_add(dev->root);
	if (ret) {
		pr_warn("can't create config %d\n", ret);
		goto destroy_root;
	}
	ret = __register_chrdev(major, RENDER_MINOR, MINOR_NUM, DEV_NAME,
				&forwarder_fops);
	if (ret < 0) {
		pr_warn("can't register chrdev %d\n", ret);
		goto destroy_root;
	}
	if (major == 0) major = ret;
	dev_num = MKDEV(major, RENDER_MINOR);

	dev->drm = class_create(THIS_MODULE, DRM_NAME);
	if (IS_ERR(dev->drm)) {
		ret = PTR_ERR(dev->drm);
		pr_warn("can't create class %d\n", ret);
		goto unregister_dev;
	}
	dev->drm->devnode = render_node_name;

	dev->dummy = class_create(THIS_MODULE, DUMMY_NAME);
	if (IS_ERR(dev->dummy)) {
		ret = PTR_ERR(dev->dummy);
		pr_warn("can't create class %d\n", ret);
		goto destroy_drm;
	}

	dev->render = device_create(dev->drm, dev->root,
				    dev_num, dev,
				    RENDER_NODE_NAME, RENDER_MINOR);
	if (IS_ERR(dev->render)) {
		ret = PTR_ERR(dev->render);
		pr_warn(DEV_NAME ": failed to create device: %d\n", ret);
		goto destroy_dummy;
	}
	dev->sync = device_create(dev->dummy, dev->root,
				  dev_num + 1, dev, "sw_sync");

	if (IS_ERR(dev->sync)) {
		ret = PTR_ERR(dev->sync);
		pr_warn(DEV_NAME ": failed to create device: %d\n", ret);
		goto destroy_render;
	}

	dev->wl = device_create(dev->dummy, dev->root,
				  dev_num + 2, dev, "dummy");

	if (IS_ERR(dev->wl)) {
		ret = PTR_ERR(dev->wl);
		pr_warn(DEV_NAME ": failed to create device: %d\n", ret);
		goto destroy_sync;
	}

	wait_wake = kthread_create(wait_wake_thread, NULL, "forwarder-wait-wake");
	if (IS_ERR(wait_wake)) {
		ret = PTR_ERR(wait_wake);
		pr_warn("can't create kthread %d", ret);
		goto destroy_wl;
	}
	return 0;
destroy_wl:
	put_device(dev->wl);
destroy_sync:
	put_device(dev->sync);
destroy_render:
	put_device(dev->render);
destroy_dummy:
	class_destroy(dev->dummy);
destroy_drm:
	class_destroy(dev->drm);
unregister_dev:
	unregister_chrdev_region(dev_num, MINOR_NUM);
destroy_root:
	put_device(dev->root);
unregister_bus:
	bus_unregister(&pci_dummy_bus);
free_dev:
	kfree(dev);
err:
	bug("ret: %d\n", ret);
	return ret;
}

static void __exit forwarder_exit(void)
{
	// FIXME
}

module_init(forwarder_init);
module_exit(forwarder_exit);

module_param(enable, int, 0444);
module_param(major, ushort, 0444);
module_param(hyper_ipc, int, 0644);
module_param(hyper_ipc_working, int, 0444);
module_param(cursor_hack, int, 0644);
module_param(stream_bar, int, 0644);
module_param(vendor, ushort, 0444);
module_param(device, ushort, 0444);
MODULE_PARM_DESC(enable, "Boolean to enable forwarder");
