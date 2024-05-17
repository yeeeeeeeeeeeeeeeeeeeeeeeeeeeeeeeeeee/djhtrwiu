// SPDX-License-Identifier: GPL-2.0

#include <errno.h>
#include <netlink/netlink.h>
#include <netlink/socket.h>
#include <netlink/genl/ctrl.h>
#include <netlink/genl/genl.h>
#include <netlink/genl/family.h>

#define NL_CROS_EC_NAME "cros_ec_ucsi"
#define NL_CROS_EC_VER 1
#define NL_CROS_EC_MC_GRP_NAME "cros_ec_ucsi_mc"

/* attributes */
enum nl_cros_ec_attrs {
	NL_CROS_EC_A_SRC,
	NL_CROS_EC_A_DIR,
	NL_CROS_EC_A_OFFSET,
	NL_CROS_EC_A_CMD_TYPE,
	NL_CROS_EC_A_TSTAMP_SEC,
	NL_CROS_EC_A_TSTAMP_USEC,
	NL_CROS_EC_A_PAYLOAD,
	NL_CROS_EC_A_MAX
};

enum nl_cros_ec_cmds {
	NL_CROS_EC_C_UCSI,
	NL_CROS_EC_C_MAX
};

/* where message was cpatured - EC or AP */
enum nl_cros_ec_src {
	NL_CROS_EC_AP,
	NL_CROS_EC_EC
};

/* message destination */
enum nl_cros_ec_msg_dir {
	NL_CROS_EC_TO_PPM,
	NL_CROS_EC_TO_OPM,
	NL_CROS_EC_TO_LPM
};

/* command type - read or write */
enum nl_cros_ec_cmd_type {
	NL_CROS_EC_RD,
	NL_CROS_EC_WR
};

#define prerr(...) fprintf(stderr, "error: " __VA_ARGS__)

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

static int nl_conn(struct nl_sock **sk)
{
	*sk = nl_socket_alloc();
	if (!sk)
		return -ENOMEM;

	return genl_connect(*sk);
}

static void nl_disconn(struct nl_sock *sk)
{
	nl_close(sk);
	nl_socket_free(sk);
}

static int print_msg(struct nlattr *tb[])
{
	u16 i, offset, msg_len;
	struct nlattr *attr;
	u8 src, dir, *msg;
	u32 sec, usec;

	attr = tb[NL_CROS_EC_A_SRC];
	if (!attr) {
		prerr("msg attribute source is missing\n");
		return NL_SKIP;
	}
	src = nla_get_u8(attr);

	attr = tb[NL_CROS_EC_A_DIR];
	if (!attr) {
		prerr("msg attribute direction is missing\n");
		return NL_SKIP;
	}
	dir = nla_get_u8(attr);

	attr = tb[NL_CROS_EC_A_OFFSET];
	if (!attr) {
		prerr("msg attribute offset is missing\n");
		return NL_SKIP;
	}
	offset = nla_get_u16(attr);

	attr = tb[NL_CROS_EC_A_TSTAMP_SEC];
	if (!attr) {
		prerr("msg attribute timestamp sec is missing\n");
		return NL_SKIP;
	}
	sec = nla_get_u32(attr);

	attr = tb[NL_CROS_EC_A_TSTAMP_USEC];
	if (!attr) {
		prerr("msg attribute timestamp usec is missing\n");
		return NL_SKIP;
	}
	usec = nla_get_u32(attr);

	attr = tb[NL_CROS_EC_A_PAYLOAD];
	if (!attr) {
		prerr("msg attribute payload is missing\n");
		return NL_SKIP;
	}
	msg = nla_data(attr);
	msg_len = nla_len(attr);

	printf("src: %u, dir: %u, offset: %u, timestamp: %u.%u, length: %u\n",
	       src, dir, offset, sec, usec, msg_len);
	for (i = 0; i < msg_len; i++)
		printf("0x%.2x ", *(msg + i));
	printf("\n");
	if (msg_len)
		printf("\n");

	return 0;
}

static int handle_msg(struct nl_msg *msg, void *arg)
{
	struct genlmsghdr *genlhdr = nlmsg_data(nlmsg_hdr(msg));
	struct nlattr *tb[NL_CROS_EC_A_MAX + 1];
	int ret;

	ret = nla_parse(tb, NL_CROS_EC_A_MAX, genlmsg_attrdata(genlhdr, 0),
			genlmsg_attrlen(genlhdr, 0), NULL);
	if (ret) {
		prerr("unable to parse message: %d\n", ret);
		return NL_SKIP;
	}

	ret = print_msg(tb);
	if (ret)
		return NL_SKIP;

	return NL_OK;
}

static inline int set_cb(struct nl_sock *sk)
{
	return nl_socket_modify_cb(sk, NL_CB_VALID, NL_CB_CUSTOM,
				   handle_msg, NULL);
}

static struct nl_sock *nlsk;

int main(int argc, char *argv[])
{
	int mcgrp;
	int ret;

	ret = nl_conn(&nlsk);
	if (ret) {
		prerr("failed to connect to netlink\n");
		return ret;
	}

	mcgrp = genl_ctrl_resolve_grp(nlsk, NL_CROS_EC_NAME,
				      NL_CROS_EC_MC_GRP_NAME);
	if (mcgrp < 0) {
		prerr("failed to resolve netlink multicast group: %d\n", mcgrp);
		return mcgrp;
	}

	nl_socket_disable_seq_check(nlsk);

	ret = nl_socket_add_membership(nlsk, mcgrp);
	if (ret) {
		prerr("failed to join multicast group: %d\n", ret);
		return mcgrp;
	}

	ret = set_cb(nlsk);
	if (ret) {
		prerr("failed to set callback: %d\n", ret);
		return ret;
	}

	printf("listening for messages\n");
	while (1)
		nl_recvmsgs_default(nlsk);

	nl_disconn(nlsk);
	return 0;
}
