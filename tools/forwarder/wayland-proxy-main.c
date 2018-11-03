#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

#define debug(...) do { \
	fprintf(stderr, "%s:%d\n", __func__, __LINE__); \
	fprintf(stderr, __VA_ARGS__); \
} while (0)

#define bug(...) do { \
	fprintf(stderr, "%s:%d\n", __func__, __LINE__); \
	fprintf(stderr, __VA_ARGS__); \
	exit(1); \
} while (0)

static const char wname[] = "wayland-0";

void wayland_proxy(int fd);

int main(int argc, char* argv[])
{
	struct sockaddr_un listen_addr={};
	int listen_fd;
	int opt = 1;

	char * proxy_dir = getenv("XDG_RUNTIME_DIR");
	if (proxy_dir == NULL || !proxy_dir[0]) {
		bug("No a valid XDG_RUNTIME_DIR\n");
	}
	if((listen_fd = socket(AF_UNIX, SOCK_STREAM, 0)) < 0){
	    bug("create socket\n");
	}
	if (setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR | SO_REUSEPORT,
		       &opt, sizeof(opt))) {
		bug("setsockopt");
	}
	listen_addr.sun_family = AF_UNIX;
	snprintf(listen_addr.sun_path, sizeof(listen_addr.sun_path), "%s/%s", proxy_dir, wname);
	unlink(listen_addr.sun_path);
	if (bind(listen_fd, (struct sockaddr *)&listen_addr, sizeof(listen_addr)) < 0) {
		bug("bind failed");
	}
	if (listen(listen_fd, 3) < 0) {
		bug("listen");
	}
	wayland_proxy(listen_fd);
}
