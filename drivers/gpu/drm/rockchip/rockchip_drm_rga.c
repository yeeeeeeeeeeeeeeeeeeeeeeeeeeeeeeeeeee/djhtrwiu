static int rga_probe(struct platform_device *pdev)
{
	return 0;
}

static int rga_remove(struct platform_device *pdev)
{
	return 0;
}

struct platform_driver rga_platform_driver = {
	.probe = rga_probe,
	.remove = rga_remove,
	.driver = {
		.name = "rga",
		.owner = THIS_MODULE,
		.of_match_table = rga_match,
	},
};

module_platform_driver(rga_platform_driver);

MODULE_AUTHOR("Yakir Yang <ykk@rock-chips.com>");
MODULE_DESCRIPTION("Rockchip RGA Driver");
MODULE_LICENSE("GPL v2");
