#include <net/genetlink.h>

enum dpauxmon_cmd {
	__DPAUXMON_CMD_UNSPEC,
	DPAUXMON_CMD_START,
	DPAUXMON_CMD_STOP,
	DPAUXMON_CMD_DATA,

	/* keep last */
	__DPAUXMON_CMD_MAX,
	DPAUXMON_CMD_MAX = __DPAUXMON_CMD_MAX - 1,
};

enum dpauxmon_attr {
	__DPAUXMON_ATTR_UNSPEC,
	DPAUXMON_ATTR_IFINDEX, /* NLA_U32 */
	DPAUXMON_ATTR_DATA, /* NLA_BINARY */
	DPAUXMON_ATTR_FROM_SOURCE, /* NLA_FLAG */
	DPAUXMON_ATTR_TIMESTAMP, /* NLA_MSECS */
	DPAUXMON_ATTR_PAD, /* NLA_MSECS */

	/* keep last */
	__DPAUXMON_ATTR_AFTER_LAST,
	DPAUXMON_ATTR_MAX = __DPAUXMON_ATTR_AFTER_LAST - 1
};

enum dpauxmon_mcgrp_id {
	DPAUXMON_MCGRP_NOTIFY,
};

static const struct nla_policy dpauxmon_policy[] = {
	[DPAUXMON_ATTR_IFINDEX] = { .type = NLA_U32 },
	[DPAUXMON_ATTR_FROM_SOURCE] = { .type = NLA_FLAG },
	[DPAUXMON_ATTR_TIMESTAMP] = { .type = NLA_MSECS },
};

static int dpauxmon_start_doit(struct sk_buff *skb, struct genl_info *info)
{
	return 0;
}

static int dpauxmon_stop_doit(struct sk_buff *skb, struct genl_info *info)
{
	return 0;
}

static const struct genl_small_ops aux_ops[] = {
{
	.cmd = DPAUXMON_CMD_START,
	.doit = dpauxmon_start_doit,
	.dumpit = NULL,
},
{
	.cmd = DPAUXMON_CMD_STOP,
	.doit = dpauxmon_stop_doit,
	.dumpit = NULL,
},
};

static const struct genl_multicast_group aux_mcgrps[] = {
	[DPAUXMON_MCGRP_NOTIFY] = { .name = "notify" },
};

static struct genl_family dpauxmon_family = {
	.name = "dpauxmon",
	.version = 1,
	.maxattr = DPAUXMON_ATTR_MAX,
	.policy = dpauxmon_policy,
	.module = THIS_MODULE,
	.small_ops = aux_ops,
	.n_small_ops = ARRAY_SIZE(aux_ops),
	.mcgrps = aux_mcgrps,
	.n_mcgrps = ARRAY_SIZE(aux_mcgrps),
};

static int init_done = 0;

int intel_dprx_nl_init(void)
{
	if (init_done)
		return 0;
	init_done = 1;

	return genl_register_family(&dpauxmon_family);
}

void intel_dprx_nl_send(u8 *data, int len, int req)
{
	struct sk_buff *skb;
	void *header;
	int res;

	skb = genlmsg_new(NLMSG_GOODSIZE, GFP_KERNEL);
	if (!skb)
		return;

	header = genlmsg_put(skb, 0, 0, &dpauxmon_family, 0, DPAUXMON_CMD_DATA);
	if (!header)
		return;

	res = nla_put(skb, DPAUXMON_ATTR_DATA, len, data);
	if (res)
		return;

	if (req) {
		res = nla_put_flag(skb, DPAUXMON_ATTR_FROM_SOURCE);
		if (res)
			return;
	}

	res = nla_put_msecs(skb, DPAUXMON_ATTR_TIMESTAMP, jiffies, DPAUXMON_ATTR_PAD);
	if (res)
		return;

	genlmsg_end(skb, header);

	genlmsg_multicast(&dpauxmon_family, skb, 0, 0, GFP_KERNEL);
}
