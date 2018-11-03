#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

#include "forwarder.h"

#define debug(fmt, ...) do { \
	fprintf(stderr, "%s:%d\n", __func__, __LINE__); \
	fprintf(stderr, fmt "\n", __VA_ARGS__); \
} while (0)

#define bug(...) do { \
	fprintf(stderr, "%s:%d\n", __func__, __LINE__); \
	fprintf(stderr, __VA_ARGS__); \
	exit(1); \
} while (0)

struct worker {
	pthread_t tid;
	int src;
	int dst;
	int done;
	struct worker* peer;
	char buf[16384];
	char cmsg[1024];
};

void do_send(int fd, char * buf, int len){
	int ret = send(fd, buf, len, 0);
	if (ret != len) {
		bug("send buf");
	}
}

void do_sendmsg(int fd, struct msghdr* msg){
	int ret = sendmsg(fd, msg, 0);
	if (ret < 0) {
		bug("send msg %d\n", errno);
	}
}

void close_all(struct worker *w)
{
	if (w->src >=0 ) {
		close(w->src);
		w->src = -1;
		w->peer->dst = -1;
	}
	if (w->dst >=0 ) {
		close(w->dst);
		w->dst = -1;
		w->peer->src = -1;
	}
}

void * forward_for_vm(void * arg)
{
	struct worker*  w = arg;
	int cfd = w->src;
	int wl = w->dst;
	struct cmsghdr *cmsg;

	struct iovec iov;
        struct msghdr msg = {};

	iov.iov_base = w->buf;

        for(;;) {
		iov.iov_len = sizeof(w->buf);
		msg.msg_iov = &iov;
		msg.msg_iovlen = 1;
		msg.msg_control = w->cmsg;
		msg.msg_controllen = sizeof (w->cmsg);

		ssize_t ret = recvmsg(cfd, &msg, 0);
		if (ret < 0 || (ret == 0 && msg.msg_controllen == 0)) {
			//FIXME lock
			close_all(w);
			w->done = 1;
			if (!w->peer->done)
				pthread_kill(w->peer->tid, SIGUSR1);
			return NULL;
		}
		cmsg = CMSG_FIRSTHDR(&msg);
		if (cmsg && CMSG_NXTHDR(&msg, cmsg))
			bug("multiple cmsg");
		if (cmsg && (cmsg->cmsg_level != SOL_SOCKET ||
			     cmsg->cmsg_type != SCM_RIGHTS))
			bug("level:%d type:%d\n", cmsg->cmsg_level,
			    cmsg->cmsg_type);
		iov.iov_len = ret;
		ret = ioctl(wl, WL_IOCTL_SENDMSG, &msg);
		if (cmsg) {
			unsigned char *data = CMSG_DATA(cmsg);
			unsigned char *end = data + cmsg->cmsg_len - CMSG_LEN(0);
			int * fd;
			for (fd = (int *)data; fd < (int *)end; ++fd) {
				close(*fd);
			}
		}
		if (ret < 0) {
			debug("send msg fail %d", errno);
			//FIXME lock
			close_all(w);
			w->done = 1;
			if (!w->peer->done)
				pthread_kill(w->peer->tid, SIGUSR1);
			return NULL;
		}
	}
}

void * forward_for_wl(void * arg)
{
	struct worker*  w = arg;
	int wl = w->src;
	int cfd = w->dst;
	int ret;

	struct iovec iov;
        struct msghdr msg = {};
	struct cmsghdr* cmsg;

	iov.iov_base = w->buf;
//	pthread_setcanceltype(PTHREAD_CANCEL_ASYNCHRONOUS, NULL);

        for(;;) {
		iov.iov_len = sizeof(w->buf);
		msg.msg_iov = &iov;
		msg.msg_iovlen = 1;
		msg.msg_control = w->cmsg;
		msg.msg_controllen = sizeof (w->cmsg);

		ret = ioctl(wl, WL_IOCTL_RECVMSG, &msg);
		if (ret < 0 || (ret == 0 && msg.msg_controllen == 0)) {
			debug("recv msg %d %d\n", ret, errno);
			//FIXME lock
			close_all(w);
			w->done = 1;
			if (!w->peer->done)
				pthread_kill(w->peer->tid, SIGUSR1);
			return NULL;
		}
		iov.iov_len = ret;
		do_sendmsg(cfd, &msg);
		cmsg = CMSG_FIRSTHDR(&msg);
		if (cmsg) {
			unsigned char *data = CMSG_DATA(cmsg);
			unsigned char *end = data + cmsg->cmsg_len - CMSG_LEN(0);
			int * fd;
			for (fd = (int *)data; fd < (int *)end; ++fd) {
				close(*fd);
			}
		}
	}
}

static void create_thread(void *(*start_routing) (void *), void *arg)
{
	pthread_attr_t attr;
	int ret = pthread_attr_init(&attr);
	if (ret)
		bug("init thread attr");
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	struct worker * w = arg;
	ret = pthread_create(&w->tid, &attr, start_routing, arg);
	if (ret)
		bug("create thread %d\n", ret);
}

int open_wl_dev()
{
	int fd = open("/dev/dri/renderD128", O_RDWR);
	if (fd < 0)
		return -1;
	struct wl_fd wl;
	int ret = ioctl(fd, WL_IOCTL_NEW_WL_FD, &wl);
	if (ret < 0) {
		close(fd);
		return -1;
	}
	close(fd);
	debug("Got fd %d\n", wl.fd);
	return wl.fd;
}

void quit_thread(int sig)
{
}

void wayland_proxy(int listen_fd)
{
	struct sockaddr_un listen_addr={};
	int dst_fd;
	int cfd;

	signal(SIGUSR1, quit_thread);

	if((dst_fd = open_wl_dev()) < 0){
	    bug("connect to wl dev\n");
	}
	close(dst_fd);
	size_t addrlen = sizeof(listen_addr);
	for(;;) {
		cfd = accept(listen_fd, (struct sockaddr *)&listen_addr,
			    (socklen_t *) & addrlen);
		if (cfd <0) {
			bug("accept");
		}
		if((dst_fd = open_wl_dev()) < 0){
			bug("connect to wl dev\n");
		}
		struct  worker* w = malloc(sizeof(*w) * 2);
		w[0].src = cfd;
		w[0].dst = dst_fd;
		w[0].peer = &w[1];
		w[0].done = 0;
		w[1].src = dst_fd;
		w[1].dst = cfd;
		w[1].peer = &w[0];
		w[1].done = 0;
		create_thread(forward_for_vm, &w[0]);
		create_thread(forward_for_wl, &w[1]);
	}
}
