/*
* Copyright (C) Fuzhou Rockchip Electronics Co.Ltd
*
* This program is free software; you can redistribute it and/or modify it
* under the terms of the GNU General Public License as published by the
* Free Software Foundation; either version 2 of the License, or (at your
* option) any later version.
*/

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/clk.h>
#include <linux/of_platform.h>
#include <linux/pm_qos.h>
#include <asm/io.h>
#include <linux/freezer.h>
#include <linux/kthread.h>
#include <linux/of_address.h>
#include <linux/clkdev.h>

#include <linux/platform_device.h>
#include <linux/interrupt.h>
#include <linux/of.h>

#include <linux/clk-provider.h>
#include <linux/clk.h>
#include <linux/sched/rt.h>

#include <linux/regulator/consumer.h>
#include <linux/regulator/driver.h>

#include <linux/mfd/syscon.h>
#include <linux/regmap.h>

#define RK3288_DDRFREQ_GPU_CPU_FREQ_NOTIFIER_ENABLE

#define RK3288_DDRFREQ_REGULATOR_ENABLE
#define RK3288_DDRFREQ_BANDWINDTH_ENABLE
#define DMCS_DEBUG

#if defined DMCS_DEBUG
#define dmcs_print(x...) printk( "DMCS DEBUG: " x )
#else
#define dmcs_print(x...)
#endif

#if defined RK3288_DDRFREQ_BANDWINDTH_ENABLE
#include <linux/platform_data/rk3288_dmcs.h>
#endif

#define NUM_MC_CHANNEL_MAX	2

#define EMC_FREQ_CUTOFF_USE_130_PERCENT	100000000
#define EMC_FREQ_CUTOFF_USE_140_PERCENT	50000000
#define BYTES_PER_EMC_CLOCK 16

static int high_load = 55;
static int low_load = 35;
static int auto_freq_interval_ms = 50;
static long down_rate_delay_ms = 500;

#define RK3288_DDR_FLOOR_FREQ 200000000
#define RK3288_DDR_CEILING_FREQ 600000000
#define RK3288_DDR_LOW_FREQ 264000000
#define RK3288_DDR_HIGH_FREQ 528000000

struct ddr_bw_info{
    u32 ddr_wr;
    u32 ddr_rd;
    u32 ddr_act;
    u32 ddr_time;
    u32 ddr_total;
    u32 ddr_percent;

    u32 cpum;
    u32 gpu;
    u32 peri;
    u32 video;
    u32 vio0;
    u32 vio1;
    u32 vio2;
};
static struct ddr_bw_info ddr_bw_ch0={0}, ddr_bw_ch1={0};

enum ddr_bandwidth_id{
    ddrbw_wr_num=0,
    ddrbw_rd_num,
    ddrbw_act_num,
    ddrbw_time_num,
    ddrbw_eff,
    ddrbw_id_end
};

struct rk3288_dmcs {
	struct clk *clk;
	u32 channel_num;
	struct regulator *regulator;

	void __iomem *grf;
	void __iomem *pmu;
	void __iomem *noc;
	void __iomem *dmc;	
	#if defined RK3288_DDRFREQ_BANDWINDTH_ENABLE
	unsigned long bandwidth_requests[RK3288_EMC_CONSUMER_LAST];
	#endif
	unsigned long floor_freq;
	unsigned long floor_freq_1;
	unsigned long floor_freq_2;
	unsigned long ceiling_freq;

	struct clk *armclk;	
	struct clk *gpuclk;
	/*
	 * Cannot use a mutex here because the ACTMON driver would set a floor
	 * frequency from an IRQ handler.
	 */
	spinlock_t spinlock;

	struct task_struct *task;
	wait_queue_head_t wait;

	struct notifier_block memory_bw_notifier;
};

static struct platform_device *dmcs_pdev = NULL;


#if defined RK3288_DDRFREQ_GPU_CPU_FREQ_NOTIFIER_ENABLE
#define CPUFREQ_ID	0
#define GPUFREQ_ID	1
#define FREQ_ID_MAX	2

#define FREQ_LOW	0
#define FREQ_HIGT	1

#define CPUFREQ_HIGH_RATE 1800000000
#define GPUFREQ_HIGH_RATE 500000000

#define HIGH_FREQ_LOAD	95
#define LOW_FREQ_LOAD	60

struct _freq_time_state {
	int freq_id;	
	u64 prev_time;
	unsigned long last_clock;
	unsigned long long last_low_time;	
	unsigned long long last_high_time;
	unsigned long long low_time;	
	unsigned long long high_time;
};

static struct _freq_time_state freq_time[FREQ_ID_MAX];

static void freq_update_time_in_state(int freq_id)
{
	u64 current_time;
	unsigned long high_rate;

	if(freq_id == CPUFREQ_ID)
		high_rate = CPUFREQ_HIGH_RATE;
	else if(freq_id == GPUFREQ_ID)
		high_rate = GPUFREQ_HIGH_RATE;

	if (freq_time[freq_id].prev_time == 0)
		freq_time[freq_id].prev_time = get_jiffies_64();

	current_time = get_jiffies_64();

	if(freq_time[freq_id].last_clock >= high_rate)
		freq_time[freq_id].high_time += current_time-freq_time[freq_id].prev_time;
	else
		freq_time[freq_id].low_time += current_time-freq_time[freq_id].prev_time;

	freq_time[freq_id].prev_time = current_time;
}

static int cpufreq_dmc_transition_notifier(struct notifier_block *nb,
					unsigned long event, void *data)
{
	struct clk_notifier_data *ndata = data;

	//printk("%s: event %lu, old_rate %lu, new_rate: %lu\n",
		// __func__, event, ndata->old_rate, ndata->new_rate);

	if(event == POST_RATE_CHANGE)
	{
		freq_update_time_in_state(CPUFREQ_ID);

		freq_time[CPUFREQ_ID].last_clock = ndata->new_rate;
		//printk("CPUFREQ_ID last_clock=%lu\n",freq_time[CPUFREQ_ID].last_clock);
		//printk("CPUFREQ_ID low_time=%llu\n",freq_time[CPUFREQ_ID].low_time);
		//printk("CPUFREQ_ID high_time=%llu\n",freq_time[CPUFREQ_ID].high_time);
	}
	return 0;
}

/* Notifier for cpufreq transition change */
static struct notifier_block dmc_cpufreq_transition_notifier_block = {
	.notifier_call = cpufreq_dmc_transition_notifier,
};

static int gpufreq_dmc_transition_notifier(struct notifier_block *nb,
					unsigned long event, void *data)
{
	struct clk_notifier_data *ndata = data;
	
	//printk("%s: event %lu, old_rate %lu, new_rate: %lu\n",
		 //__func__, event, ndata->old_rate, ndata->new_rate);

	if(event == POST_RATE_CHANGE)
	{
		freq_update_time_in_state(CPUFREQ_ID);
	
		freq_time[GPUFREQ_ID].last_clock = ndata->new_rate;
	}
	return 0;
}

/* Notifier for cpufreq transition change */
static struct notifier_block dmc_gpufreq_transition_notifier_block = {
	.notifier_call = gpufreq_dmc_transition_notifier,
};

static u32 freq_get_high_percent(int freq_id)
{
	u32 low_time_total,high_time_total,total_time,high_percent;
	
	freq_update_time_in_state(freq_id);

	low_time_total = freq_time[freq_id].low_time - freq_time[freq_id].last_low_time;
	high_time_total = freq_time[freq_id].high_time - freq_time[freq_id].last_high_time;

	total_time= low_time_total + high_time_total;
	high_percent = high_time_total * 100;
	do_div(high_percent, total_time);	
	//printk("freq_id[%d] last_clock=%lu\n",freq_id, freq_time[freq_id].last_clock);
	//printk("freq_id[%d] low_time=%llu\n",freq_id, freq_time[freq_id].low_time);
	//printk("freq_id[%d] high_time=%llu\n",freq_id, freq_time[freq_id].high_time);
	//printk("freq_id[%d] last_low_time=%llu\n",freq_id, freq_time[freq_id].last_low_time);
	//printk("freq_id[%d] last_high_time=%llu\n",freq_id, freq_time[freq_id].last_high_time);
	//printk("freq_id[%d] total_time=%d\n",freq_id, total_time);
	//printk("freq_id[%d] low_time=%d\n",freq_id, low_time);
	//printk("freq_id[%d] high_time=%d\n",freq_id, high_time);
	//printk("freq_id[%d] high_percent=%d\n",freq_id, high_percent);
	freq_time[freq_id].last_low_time = freq_time[freq_id].low_time;
	freq_time[freq_id].last_high_time = freq_time[freq_id].high_time;

	return high_percent;
}

#endif

#if defined RK3288_DDRFREQ_BANDWINDTH_ENABLE
static unsigned long rk3288_dmcs_bw_to_freq_req(unsigned long bw)
{

	return (bw + BYTES_PER_EMC_CLOCK - 1) / BYTES_PER_EMC_CLOCK;
}

static void rk3288_dmcs_update_rate(struct rk3288_dmcs *dmcs)
{
	int i;
	struct clk *emc_master;
	unsigned long total_bandwidth = 0;
	unsigned long freq;
	unsigned long flags;
return ;

	spin_lock_irqsave(&dmcs->spinlock, flags);

	for (i = 0; i < RK3288_EMC_CONSUMER_LAST; i++)
		total_bandwidth += dmcs->bandwidth_requests[i];

	emc_master = clk_get_parent(dmcs->clk);
	freq = rk3288_dmcs_bw_to_freq_req(total_bandwidth) * 1000;
	freq = clk_round_rate(emc_master, freq);

	/* XXX: Add safety margins for DVFS */

	if (freq < EMC_FREQ_CUTOFF_USE_140_PERCENT)
		total_bandwidth += 4 * total_bandwidth / 10;
	else if (freq < EMC_FREQ_CUTOFF_USE_130_PERCENT)
		total_bandwidth += 3 * total_bandwidth / 10;
	else
		total_bandwidth += total_bandwidth / 10;

	freq = rk3288_dmcs_bw_to_freq_req(total_bandwidth) * 1000;
	freq = max(freq, dmcs->floor_freq);
	freq = min(freq, dmcs->ceiling_freq);

	spin_unlock_irqrestore(&dmcs->spinlock, flags);

	clk_set_rate(dmcs->clk, freq);
}

int memory_bw_notify(struct notifier_block *nb, unsigned long total_bw, void *dummy)
{
	struct rk3288_dmcs *dmcs =
		container_of(nb, struct rk3288_dmcs,
			     memory_bw_notifier);

	rk3288_dmcs_update_rate(dmcs);

	return NOTIFY_OK;
}

int rk3288_dmcs_reserve_bandwidth(unsigned int consumer, unsigned long rate)
{
	struct rk3288_dmcs *dmcs = platform_get_drvdata(dmcs_pdev);
	unsigned long flags;

	if (consumer >= RK3288_EMC_CONSUMER_LAST) {
		dev_err(&dmcs_pdev->dev, "Invalid EMC consumer ID (%u)\n", consumer);
		return -EINVAL;
	}

	spin_lock_irqsave(&dmcs->spinlock, flags);
	dmcs->bandwidth_requests[consumer] = rate;
	spin_unlock_irqrestore(&dmcs->spinlock, flags);

	rk3288_dmcs_update_rate(dmcs);

	return 0;
}

void rk3288_dmcs_set_floor(unsigned long freq,int type)
{
	struct rk3288_dmcs *dmcs;
	unsigned long flags;
return;
	if(!likely(dmcs_pdev))
		return;
	else
		dmcs = platform_get_drvdata(dmcs_pdev);

	spin_lock_irqsave(&dmcs->spinlock, flags);
	if(type ==1)
		;//dmcs->floor_freq_1 = freq;
	else if(type ==2)
		dmcs->floor_freq_2 = freq;

	dmcs->floor_freq = max(dmcs->floor_freq_1,dmcs->floor_freq_2);
	spin_unlock_irqrestore(&dmcs->spinlock, flags);

	//rk3288_dmcs_update_rate(dmcs);
}

void rk3288_dmcs_set_ceiling(unsigned long freq)
{
	struct rk3288_dmcs *dmcs;
	unsigned long flags;

	if(!likely(dmcs_pdev))
		return;
	else
		dmcs = platform_get_drvdata(dmcs_pdev);

	spin_lock_irqsave(&dmcs->spinlock, flags);
	dmcs->ceiling_freq = freq;
	spin_unlock_irqrestore(&dmcs->spinlock, flags);

	//rk3288_dmcs_update_rate(dmcs);
}
#endif

void rk3288_ddr_monitor_start(void)
{
	struct rk3288_dmcs *dmcs = platform_get_drvdata(dmcs_pdev);
	int i;

	for(i=1;i<4;i++)
	{
		writel_relaxed(0x8, dmcs->noc+(0x400*i+0x8));
		writel_relaxed(0x1, dmcs->noc+(0x400*i+0xc));
		writel_relaxed(0x6, dmcs->noc+(0x400*i+0x138));
		writel_relaxed(0x10, dmcs->noc+(0x400*i+0x14c));
		writel_relaxed(0x8, dmcs->noc+(0x400*i+0x160));
		writel_relaxed(0x10, dmcs->noc+(0x400*i+0x174));
	}
	/*RK3288_GRF_SOC_CON4*/
	writel_relaxed((((readl_relaxed(dmcs->pmu + 0x9c)>>13)&7)==3)?0xc000c000:0xe000e000,dmcs->grf+0x0254); // ddr

	for(i=1;i<4;i++)
	{
		writel_relaxed(0x1, dmcs->noc+(0x400*i+0x28));
	}
}

void rk3288_ddr_monitor_stop(void)
{
	struct rk3288_dmcs *dmcs = platform_get_drvdata(dmcs_pdev);
	/*RK3288_GRF_SOC_CON4*/
	writel_relaxed(0xc0000000,dmcs->grf + 0x0254);
}

void rk3288_ddr_bandwidth_get(struct ddr_bw_info *ddr_bw_ch0, struct ddr_bw_info *ddr_bw_ch1)
{
	struct rk3288_dmcs *dmcs = platform_get_drvdata(dmcs_pdev);

	u32 ddr_bw_val[2][ddrbw_id_end], ddr_freq;
	u64 temp64;
	int i, j;
	rk3288_ddr_monitor_stop();
	for(j = 0; j < 2; j++) {
		for(i = 0; i < ddrbw_eff; i++ ){
			/*RK3288_GRF_SOC_STATUS11*/
			ddr_bw_val[j][i] = readl_relaxed(dmcs->grf + 0x02ac +i*4+j*16);
		}
	}

	if (!ddr_bw_val[0][ddrbw_time_num])
		goto end;

	if (ddr_bw_ch0) {
		ddr_freq = readl_relaxed(dmcs->dmc + 0xc0);

		temp64 = ((u64)ddr_bw_val[0][0]+ddr_bw_val[0][1])*4*100;
		do_div(temp64, ddr_bw_val[0][ddrbw_time_num]);
		ddr_bw_val[0][ddrbw_eff] = temp64;

		ddr_bw_ch0->ddr_percent = temp64;
		ddr_bw_ch0->ddr_time = ddr_bw_val[0][ddrbw_time_num]/(ddr_freq*1000);
		ddr_bw_ch0->ddr_wr = (ddr_bw_val[0][ddrbw_wr_num]*8*4)*ddr_freq/ddr_bw_val[0][ddrbw_time_num];
		ddr_bw_ch0->ddr_rd = (ddr_bw_val[0][ddrbw_rd_num]*8*4)*ddr_freq/ddr_bw_val[0][ddrbw_time_num];
		ddr_bw_ch0->ddr_act = ddr_bw_val[0][ddrbw_act_num];
		ddr_bw_ch0->ddr_total = ddr_freq*2*4;

		ddr_bw_ch0->cpum = (readl_relaxed(dmcs->noc+0x400+0x178)<<16)
			  + (readl_relaxed(dmcs->noc+0x400+0x164));
		ddr_bw_ch0->gpu = (readl_relaxed(dmcs->noc+0x800+0x178)<<16)
			  + (readl_relaxed(dmcs->noc+0x800+0x164));
		ddr_bw_ch0->peri = (readl_relaxed(dmcs->noc+0xc00+0x178)<<16)
			  + (readl_relaxed(dmcs->noc+0xc00+0x164));
		ddr_bw_ch0->video = (readl_relaxed(dmcs->noc+0x1000+0x178)<<16)
			  + (readl_relaxed(dmcs->noc+0x1000+0x164));
		ddr_bw_ch0->vio0 = (readl_relaxed(dmcs->noc+0x1400+0x178)<<16)
			  + (readl_relaxed(dmcs->noc+0x1400+0x164));
		ddr_bw_ch0->vio1 = (readl_relaxed(dmcs->noc+0x1800+0x178)<<16)
			  + (readl_relaxed(dmcs->noc+0x1800+0x164));
		ddr_bw_ch0->vio2 = (readl_relaxed(dmcs->noc+0x1c00+0x178)<<16)
			  + (readl_relaxed(dmcs->noc+0x1c00+0x164));

		ddr_bw_ch0->cpum = ddr_bw_ch0->cpum*ddr_freq/ddr_bw_val[0][ddrbw_time_num];
		ddr_bw_ch0->gpu = ddr_bw_ch0->gpu*ddr_freq/ddr_bw_val[0][ddrbw_time_num];
		ddr_bw_ch0->peri = ddr_bw_ch0->peri*ddr_freq/ddr_bw_val[0][ddrbw_time_num];
		ddr_bw_ch0->video = ddr_bw_ch0->video*ddr_freq/ddr_bw_val[0][ddrbw_time_num];
		ddr_bw_ch0->vio0 = ddr_bw_ch0->vio0*ddr_freq/ddr_bw_val[0][ddrbw_time_num];
		ddr_bw_ch0->vio1 = ddr_bw_ch0->vio1*ddr_freq/ddr_bw_val[0][ddrbw_time_num];
		ddr_bw_ch0->vio2 = ddr_bw_ch0->vio2*ddr_freq/ddr_bw_val[0][ddrbw_time_num];
	}
end:

	rk3288_ddr_monitor_start();
}

static int rk3288_ddr_auto_freq(void)
{
	struct rk3288_dmcs *dmcs = platform_get_drvdata(dmcs_pdev);

	unsigned long freq, new_freq=0;
	u32 ddr_percent;
	static u32 local_jiffies=0;
	#if defined (RK3288_DDRFREQ_REGULATOR_ENABLE)
	int ret = 0,voltage;
	#endif
	#if defined RK3288_DDRFREQ_GPU_CPU_FREQ_NOTIFIER_ENABLE
	u32 cpu_high_percent,gpu_high_percent;	
	static u32 cpu_average_percent,gpu_average_percent;
	static u32 down_count=100,rise_count=10;
	#endif

	if (!local_jiffies)
		local_jiffies = jiffies;
	freq = clk_get_rate(dmcs->clk);

	rk3288_ddr_bandwidth_get(&ddr_bw_ch0, &ddr_bw_ch1);
	ddr_percent = ddr_bw_ch0.ddr_percent;
#if 0
	printk("Unit:MB/s total  use%%	  rd	wr  cpum   gpu	peri video  vio0  vio1	vio2\n");
	printk("%3u(ms): %5u %5u %5u %5u %5u %5u %5u %5u %5u %5u %5u\n",
		ddr_bw_ch0.ddr_time,
		ddr_bw_ch0.ddr_total,
		ddr_bw_ch0.ddr_percent,
		ddr_bw_ch0.ddr_rd,
		ddr_bw_ch0.ddr_wr,
		ddr_bw_ch0.cpum,
		ddr_bw_ch0.gpu,
		ddr_bw_ch0.peri,
		ddr_bw_ch0.video,
		ddr_bw_ch0.vio0,
		ddr_bw_ch0.vio1,
		ddr_bw_ch0.vio2);
#endif

	#if defined RK3288_DDRFREQ_GPU_CPU_FREQ_NOTIFIER_ENABLE
	if(freq_time[CPUFREQ_ID].last_clock == 0)
		return 0;

	cpu_high_percent = freq_get_high_percent(CPUFREQ_ID);
	cpu_average_percent +=cpu_high_percent;
	if(cpu_average_percent != 0)
		do_div(cpu_average_percent,2);

	gpu_high_percent = freq_get_high_percent(GPUFREQ_ID);
	gpu_average_percent +=gpu_high_percent;
	if(gpu_average_percent != 0)
		do_div(gpu_average_percent,2);
	//printk("cpu=%d[%d] gpu=%d[%d] ddr=%d down_count=%d\n",
		//cpu_high_percent, cpu_average_percent, gpu_high_percent, gpu_average_percent, ddr_percent, down_count);

	new_freq = freq;
	if((cpu_average_percent > HIGH_FREQ_LOAD) 
	  //|| (gpu_average_percent > HIGH_FREQ_LOAD)
	  || (ddr_percent > high_load)){
			new_freq = RK3288_DDR_HIGH_FREQ;
			//down_count = 10;
	}
	else if((cpu_average_percent < LOW_FREQ_LOAD)
	  //&& (gpu_average_percent < LOW_FREQ_LOAD)
	  && (ddr_percent < low_load)){
		//if(down_count)
			//down_count --;
		//else{
			new_freq = RK3288_DDR_LOW_FREQ;	
		//}
	}
	new_freq = max(new_freq, dmcs->floor_freq);
	new_freq = min(new_freq, dmcs->ceiling_freq);

	#endif

#if 0
	if(ddr_percent > high_load || ddr_percent < low_load){
		target_load = (low_load+high_load)/2;
		total_bw_req_freq = ddr_percent*(freq/target_load);
	}
	new_freq = total_bw_req_freq;
	new_freq = max(new_freq, dmcs->floor_freq);
	new_freq = min(new_freq, dmcs->ceiling_freq);
#endif
#if 0
	new_freq = freq;
	if(ddr_percent > high_load)
		new_freq = RK3288_DDR_HIGH_FREQ;
	else if(ddr_percent < low_load)
		new_freq = RK3288_DDR_LOW_FREQ;
	new_freq = max(new_freq, dmcs->floor_freq);
	new_freq = min(new_freq, dmcs->ceiling_freq);
#endif
	//dmcs_print("-cym->rk3288_ddr_auto_freq:ddr_percent=%u freq=%lu new_freq=%lu\n",ddr_percent,freq,new_freq);
	//dmcs_print("-cym->rk3288_ddr_auto_freq:dmcs->floor_freq=%lu dmcs->ceiling_freq=%lu\n",dmcs->floor_freq,dmcs->ceiling_freq);

	if (new_freq < freq) {		
		if (time_after(jiffies, local_jiffies+down_rate_delay_ms/10)) {			
			dmcs_print("down rk3288_ddr_auto_freq:ddr_percent=%u freq=%lu new_freq=%lu\n",ddr_percent,freq,new_freq);
			dmcs_print("down rk3288_ddr_auto_freq:dmcs->floor_freq=%lu dmcs->ceiling_freq=%lu\n",dmcs->floor_freq,dmcs->ceiling_freq);
			dmcs_print("cpu=%d[%d] gpu=%d[%d] ddr=%d down_count=%d\n",
				cpu_high_percent, cpu_average_percent, gpu_high_percent, gpu_average_percent, ddr_percent, down_count);
		
			local_jiffies = jiffies;
			if(clk_set_rate(dmcs->clk,new_freq)){				
				dev_err(&dmcs_pdev->dev, "failed to set rate\n");
				return -1;
			}
			#if defined (RK3288_DDRFREQ_REGULATOR_ENABLE)
			ret = regulator_set_voltage(dmcs->regulator,950000,950000);
			if (ret != 0) {
				dev_err(&dmcs_pdev->dev, "failed to set vdd_logic \n");
				return -1;
			}
			dmcs_print("-cym->rk3288_ddr_auto_freq->auto down rate,regulator=%d\n",regulator_get_voltage(dmcs->regulator));
			#endif
		}
	} else if(new_freq > freq){
		dmcs_print("rise rk3288_ddr_auto_freq:ddr_percent=%u freq=%lu new_freq=%lu\n",ddr_percent,freq,new_freq);
		dmcs_print("rise rk3288_ddr_auto_freq:dmcs->floor_freq=%lu dmcs->ceiling_freq=%lu\n",dmcs->floor_freq,dmcs->ceiling_freq);
		dmcs_print("cpu=%d[%d] gpu=%d[%d] ddr=%d down_count=%d\n",
			cpu_high_percent, cpu_average_percent, gpu_high_percent, gpu_average_percent, ddr_percent, down_count);

		local_jiffies = jiffies;
		#if defined (RK3288_DDRFREQ_REGULATOR_ENABLE)
		voltage = regulator_get_voltage(dmcs->regulator);
		ret = regulator_set_voltage(dmcs->regulator,1050000,1050000);
		if (ret != 0) {
			dev_err(&dmcs_pdev->dev, "failed to set vdd_logic \n");
			return -1;
		}
		dmcs_print("-cym->rk3288_ddr_auto_freq->auto up rate,regulator=%d\n",regulator_get_voltage(dmcs->regulator));
		#endif
		if(clk_set_rate(dmcs->clk,new_freq)){
			dev_err(&dmcs_pdev->dev, "failed to set rate\n");
			#if defined (RK3288_DDRFREQ_REGULATOR_ENABLE)
			regulator_set_voltage(dmcs->regulator,voltage,voltage);
			#endif
			return -1;
		}		
	}
	return 0;
}

static long rk3288_ddrfreq_work(void)
{
	long timeout = LONG_MAX;

	rk3288_ddr_auto_freq();
	timeout = auto_freq_interval_ms/10;

	return timeout;

}

static int rk3288_ddrfreq_task(void *data)
{
	struct rk3288_dmcs *dmcs = platform_get_drvdata(dmcs_pdev);
	long timeout;

	set_freezable();

	do {
		timeout = rk3288_ddrfreq_work();
		wait_event_freezable_timeout(dmcs->wait, false || kthread_should_stop(), timeout);
	} while (!kthread_should_stop());

	return 0;
}

static int rk3288_dmcs_probe(struct platform_device *pdev)
{
	struct rk3288_dmcs *dmcs;
	struct resource node_res;
	int ret=0;
	struct device_node *node;
	struct sched_param param = { .sched_priority = MAX_RT_PRIO - 1 };

	dmcs_pdev = pdev;

	dmcs = devm_kzalloc(&pdev->dev, sizeof(*dmcs), GFP_KERNEL);
	if (dmcs == NULL) {
		dev_err(&pdev->dev, "Failed to allocate private memory\n");
		return -ENOMEM;
	}

	dmcs->floor_freq = RK3288_DDR_FLOOR_FREQ;
	dmcs->ceiling_freq = RK3288_DDR_CEILING_FREQ;

	node = of_parse_phandle(pdev->dev.of_node, "rockchip,dmc", 0);
	ret = of_address_to_resource(node, 0, &node_res);
	if (ret)
		dev_err(&pdev->dev, "failed to get DMC registers\n");

	dmcs->dmc = devm_ioremap(&pdev->dev, node_res.start,
				resource_size(&node_res));
	if (!dmcs->dmc) {
		dev_err(&pdev->dev, "could not map DMC registers\n");
		return -ENOMEM;
	}

	node = of_parse_phandle(pdev->dev.of_node, "rockchip,grf", 0);
	ret = of_address_to_resource(node, 0, &node_res);
	if (ret)
		dev_err(&pdev->dev, "failed to get GRF registers\n");

	dmcs->grf = devm_ioremap(&pdev->dev, node_res.start,
				resource_size(&node_res));
	if (!dmcs->grf) {
		dev_err(&pdev->dev, "could not map GRF registers\n");
		return -ENOMEM;
	}

	node = of_parse_phandle(pdev->dev.of_node, "rockchip,pmu", 0);
	ret = of_address_to_resource(node, 0, &node_res);
	if (ret)
		dev_err(&pdev->dev, "failed to get PMU registers\n");

	dmcs->pmu = devm_ioremap(&pdev->dev, node_res.start,
				resource_size(&node_res));
	if (!dmcs->pmu) {
		dev_err(&pdev->dev, "could not map PMU registers\n");
		return -ENOMEM;
	}

	node = of_parse_phandle(pdev->dev.of_node, "rockchip,noc", 0);
	ret = of_address_to_resource(node, 0, &node_res);
	if (ret)
		dev_err(&pdev->dev, "failed to get NOC registers\n");

	dmcs->noc = devm_ioremap(&pdev->dev, node_res.start,
				resource_size(&node_res));
	if (!dmcs->noc) {
		dev_err(&pdev->dev, "could not map NOC registers\n");
		return -ENOMEM;
	}

	#if defined (RK3288_DDRFREQ_REGULATOR_ENABLE)
	dmcs->regulator = devm_regulator_get_optional(&pdev->dev, "dmcs");
	if (IS_ERR(dmcs->regulator)) {
		/*
		 * If cpu0 regulator supply node is present, but regulator is
		 * not yet registered, we should try defering probe.
		 */
		if (PTR_ERR(dmcs->regulator) == -EPROBE_DEFER) {
			dev_err(&pdev->dev, "dmcs regulator not ready, retry\n");
			return -EPROBE_DEFER;
		}
		dev_warn(&pdev->dev, "failed to get dmcs regulator: %ld\n",
			PTR_ERR(dmcs->regulator));
	}
	#endif

	dmcs->clk = clk_get(NULL, "ddrtest");
	if (IS_ERR(dmcs->clk)) {
		devm_kfree(&pdev->dev, dmcs);
		dev_err(&pdev->dev, "Can not find ddrtest clock\n");
		return -EINVAL;
	}
	
	spin_lock_init(&dmcs->spinlock);
	platform_set_drvdata(dmcs_pdev, dmcs);
	
	#if defined RK3288_DDRFREQ_GPU_CPU_FREQ_NOTIFIER_ENABLE	
	dmcs->armclk= devm_clk_get(&pdev->dev, "arm_clk");
	if (IS_ERR(dmcs->armclk)) {
		dev_err(&pdev->dev, "cannot get arm_clk\n");
		return PTR_ERR(dmcs->armclk);
	}
	ret = clk_notifier_register(dmcs->armclk, &dmc_cpufreq_transition_notifier_block);
	if (ret) {
		dev_err(&pdev->dev, "failed to register clock notifier for armclk\n");
		return -1;
	}
	
	dmcs->gpuclk= devm_clk_get(&pdev->dev, "aclk_gpu");
	if (IS_ERR(dmcs->gpuclk)) {
		dev_err(&pdev->dev, "cannot get aclk_gpu\n");
		return PTR_ERR(dmcs->gpuclk);
	}
	ret = clk_notifier_register(dmcs->gpuclk, &dmc_gpufreq_transition_notifier_block);
	if (ret) {
		dev_err(&pdev->dev, "failed to register clock notifier for gpuclk\n");
		return -1;
	}
	#endif
	#if defined RK3288_DDRFREQ_BANDWINDTH_ENABLE
	//dmcs->memory_bw_notifier.notifier_call = memory_bw_notify;
	//pm_qos_add_notifier(PM_QOS_MEMORY_BANDWIDTH, &dmcs->memory_bw_notifier);
	#endif

	#if 1
	init_waitqueue_head(&dmcs->wait);

	dmcs->task = kthread_create(rk3288_ddrfreq_task, NULL, "ddrfreqd");
	if (IS_ERR(dmcs->task)) {
		ret = PTR_ERR(dmcs->task);
		pr_err("failed to create kthread! error %d\n", ret);
		return -EINVAL;
	}

	sched_setscheduler_nocheck(dmcs->task, SCHED_FIFO, &param);
	get_task_struct(dmcs->task);
	kthread_bind(dmcs->task, 0);
	wake_up_process(dmcs->task);
	#endif

	dev_info(&pdev->dev, "rk3288_dmcs_probe end\n");

	return 0;
}

static struct of_device_id rk3288_dmcs_of_match[] = {
	{ .compatible = "rockchip,rk3288-dmc-scal", },
	{ },
};

static struct platform_driver rk3288_dmcs_driver = {
	.driver 		= {
	.name	= "rk3288-dmc-scal",
	.owner	= THIS_MODULE,
	.of_match_table = rk3288_dmcs_of_match,
	},
	.probe			= rk3288_dmcs_probe,
};

module_platform_driver(rk3288_dmcs_driver);

MODULE_DESCRIPTION("rockchip rk3288 DMC Scalling driver");
MODULE_LICENSE("GPL v2");
MODULE_ALIAS("platform:" "rk3288-dmcs");
