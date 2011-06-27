#include <linux/bootstage.h>
#include <linux/of.h>

int write_bootstage_dt(char *buf, int size)
{
	struct device_node *node;
	struct device_node *child;
	int tot_len = 0;

	node = of_find_node_by_path("/bootstage");
	if (node == NULL)
		return 0;

	for_each_child_of_node(node, child) {
		int name_len;
		const char *name = of_get_property(child, "name", &name_len);
		int time_len;
		const int *timep = of_get_property(child, "time", &time_len);

		if (name && timep) {
			int ret = snprintf(buf, size, "%s\t%d\n", name,
					be32_to_cpu(*timep));

			buf += ret;
			size -= ret;
			tot_len += ret;
			if (size == 0)
				break;
		}
	}

	return tot_len;
}
