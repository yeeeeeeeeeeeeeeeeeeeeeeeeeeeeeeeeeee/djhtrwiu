enum forward_call {
  IOCTL,
  MMAP,
  HOSTFD,
  MUNMAP,
  WAYLAND,
  LSEEK,
};

struct mmap {
  union {
  unsigned long off;
  unsigned long pfn;
  unsigned long addr;
  };
  unsigned long size;
};

struct lseek {
	int64_t off;
	int whence;
};

struct ioctl {
  unsigned int cmd;
  unsigned int len;
  char data[0];
};

struct syscall_data {
  int call;
  int ret;
  union {
    struct ioctl ioctl;
    struct mmap mmap;
    struct mmap munmap;
    struct lseek lseek;
  };
};

struct wl_fd {
	int fd;
	unsigned int size;
};

#define WL_IOCTL_BASE 'w'
#define WL_IO(nr)		_IO(WL_IOCTL_BASE, nr)
#define WL_IOR(nr, type)	_IOR(WL_IOCTL_BASE, nr, type)
#define WL_IOW(nr, type)	_IOW(WL_IOCTL_BASE, nr, type)
#define WL_IOWR(nr, type)	_IOWR(WL_IOCTL_BASE, nr, type)

#define WL_IOCTL_NEW_WL_FD WL_IOWR(0x00, struct wl_fd)
#ifndef __KERNEL__
#define user_msghdr msghdr
#endif
#define WL_IOCTL_RECVMSG WL_IOWR(0x01, struct user_msghdr)
#define WL_IOCTL_SENDMSG WL_IOR(0x02, struct user_msghdr)
#define WL_IOCTL_NEW_MEM_FD WL_IOWR(0x03, struct wl_fd)
#define WL_IOCTL_NEW_SYNC_FD WL_IOWR(0x04, struct wl_fd)

#define SW_SYNC_IOC_MAGIC	'W'

struct sw_sync_create_fence_data {
	unsigned int	value;
	char	name[32];
	int	fence; /* fd of new fence */
};

#define SW_SYNC_IOC_CREATE_FENCE	_IOWR(SW_SYNC_IOC_MAGIC, 0,\
		struct sw_sync_create_fence_data)

#define SW_SYNC_IOC_INC			_IOW(SW_SYNC_IOC_MAGIC, 1, __u32)

#define FORWARD_MAGIC 0xfee1beef
