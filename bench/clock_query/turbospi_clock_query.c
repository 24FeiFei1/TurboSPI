// SPDX-License-Identifier: GPL-2.0-only
// Report rate rounding from the running clock provider. Never set a rate,
// parent, enable state or register. Load only for diagnosis on a Pi 5.
#include <linux/clk.h>
#include <linux/module.h>
#include <linux/of.h>

static int __init query_rates(void)
{
	static const unsigned long targets[] = { 200000000, 250000000,
						 294912000, 300000000,
						 320000000, 360000000 };
	struct device_node *node;
	struct clk *clk;
	unsigned int i;

	node = of_find_node_by_path("spi0");
	if (!node)
		return -ENODEV;
	if (!of_device_is_compatible(node, "snps,dw-apb-ssi")) {
		of_node_put(node);
		return -ENODEV;
	}
	clk = of_clk_get(node, 0);
	of_node_put(node);
	if (IS_ERR(clk))
		return PTR_ERR(clk);
	pr_info("TurboSPI-query: SPI0 source before=%lu\n", clk_get_rate(clk));
	for (i = 0; i < ARRAY_SIZE(targets); ++i)
		pr_info("TurboSPI-query: request=%lu round_rate=%ld\n",
			targets[i], clk_round_rate(clk, targets[i]));
	pr_info("TurboSPI-query: SPI0 source after=%lu\n", clk_get_rate(clk));
	clk_put(clk);
	return 0;
}
static void __exit query_exit(void)
{
}
module_init(query_rates);
module_exit(query_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Read-only SPI0 clock provider query");
