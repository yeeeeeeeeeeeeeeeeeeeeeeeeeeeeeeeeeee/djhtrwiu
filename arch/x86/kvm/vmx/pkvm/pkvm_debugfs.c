/*
 * SPDX-License-Identifier: GPL-2.0
 * Copyright (C) 2022 Intel Corporation
 */
#include <linux/debugfs.h>
#include <asm/vmx.h>
#include <asm/kvm_para.h>
#include <linux/mutex.h>
#include <pkvm_trace.h>
#include <asm/pkvm.h>
#include <linux/bitmap.h>
#include <linux/string.h>
#include <asm/pkvm.h>

#define NUM_POS_PER_PAGE	(PAGE_SIZE / sizeof(loff_t))

static loff_t *pkvm_pos_page;
static DECLARE_BITMAP(pkvm_pos_bitmap, NUM_POS_PER_PAGE);
static DEFINE_SPINLOCK(pkvm_pos_lock);

struct pkvm_debugfs_item {
	const char *name;
	umode_t mode;
	const struct file_operations *fops;
	struct dentry *dentry;
};

/*
 * struct pkvm_debugfs_xbuf -- Like the simple_attr_* and simple_transaction_*
 *				functions, but with extensible buffer.
 */
struct pkvm_debugfs_xbuf {
	char *buffer;
	size_t len;
	size_t max_len;
	ssize_t (*get)(struct pkvm_debugfs_xbuf *dp);
	ssize_t (*set)(struct pkvm_debugfs_xbuf *dp);
	struct file *file;
	struct dentry *dentry;
	void *l0_filep;
	struct mutex mutex;
};

#define DEFINE_XBUFFER_ATTRIBUTE(__fops, __get, __set)			\
static int __fops ## _open(struct inode *inode, struct file *file)	\
{									\
	return pkvm_debugfs_open(inode, file, __get, __set);		\
}									\
static const struct file_operations __fops = {				\
	.owner	 = THIS_MODULE,						\
	.open	 = __fops ## _open,					\
	.release = pkvm_debugfs_release,				\
	.read	 = pkvm_debugfs_read,					\
	.write	 = pkvm_debugfs_write,					\
	.llseek	 = generic_file_llseek,					\
}

static int pkvm_dbg_prt_realloc(struct pkvm_debugfs_xbuf *dp, size_t min_size)
{
	char *p;
	size_t sz;

	min_size = ALIGN(min_size, PAGE_SIZE);
	p = dp->buffer;
	if (!p) {
		dp->len = 0;
		dp->max_len = (min_size > PAGE_SIZE ? min_size : PAGE_SIZE);
		p = alloc_pages_exact(dp->max_len, GFP_KERNEL_ACCOUNT | __GFP_ZERO);
		if (unlikely(!p))
			return -ENOMEM;
		dp->buffer = p;
		return 0;
	}
	sz = dp->max_len << 1;
	if (sz < min_size)
		sz = min_size;
	p = alloc_pages_exact(sz, GFP_KERNEL_ACCOUNT | __GFP_ZERO);
	if (unlikely(!p))
		return -ENOMEM;
	memcpy(p, dp->buffer, dp->len);
	free_pages_exact(dp->buffer, dp->max_len);
	dp->buffer = p;
	dp->max_len = sz;
	return 0;
}

static int pkvm_dbg_prt(struct pkvm_debugfs_xbuf *dp, const char *fmt, ...)
{
	char *p;
	va_list args;
	size_t sz;
	int i;

	va_start(args, fmt);
	for (;;) {
		p = &dp->buffer[dp->len];
		sz = dp->max_len - dp->len;
		i = vsnprintf(p, sz, fmt, args);
		if (i < 0)
			break;
		if (i < sz) {
			dp->len += i;
			break;
		}
		i = pkvm_dbg_prt_realloc(dp, 0);	/* Used every byte, extend. */
		if (unlikely(i))
			break;
	}
	va_end(args);
	return i;
}

static long pkvm_debugfs_alloc_pos(void)
{
	long pos_idx;

	spin_lock(&pkvm_pos_lock);
	pos_idx = find_first_bit(pkvm_pos_bitmap, NUM_POS_PER_PAGE);
	if (likely(pos_idx < NUM_POS_PER_PAGE))
		bitmap_clear(pkvm_pos_bitmap, pos_idx, 1);
	else
		pos_idx = -EMFILE;
	spin_unlock(&pkvm_pos_lock);
	return pos_idx;
}

static void pkvm_debugfs_free_pos(long pos_idx)
{
	if (unlikely(pos_idx < 0 || pos_idx >= NUM_POS_PER_PAGE))
		return;
	spin_lock(&pkvm_pos_lock);
	bitmap_set(pkvm_pos_bitmap, pos_idx, 1);
	spin_unlock(&pkvm_pos_lock);
}

static int pkvm_debugfs_open(struct inode *inode, struct file *file,
			     ssize_t (*__get)(struct pkvm_debugfs_xbuf *),
			     ssize_t (*__set)(struct pkvm_debugfs_xbuf *))
{
	struct pkvm_debugfs_xbuf *dp = kzalloc(sizeof(*dp), GFP_KERNEL);
	int err;

	if (IS_ERR_OR_NULL(dp))
		return PTR_ERR(dp);
	dp->get = __get;
	dp->set = __set;
	dp->file = file;
	dp->dentry = ((struct pkvm_debugfs_item *)inode->i_private)->dentry;
	file->private_data = dp;
	mutex_init(&dp->mutex);
	err = pkvm_dbg_prt_realloc(dp, 0);
	if (unlikely(err))
		goto err_exit;
	err = generic_file_open(inode, file);
	if (unlikely(err))
		goto err_exit;
	return err;
err_exit:
	if (dp->buffer)
		free_pages_exact(dp->buffer, dp->max_len);
	kfree(dp);
	file->private_data = NULL;
	return err;
}

static int pkvm_debugfs_release(struct inode *inode, struct file *file)
{
	struct pkvm_debugfs_xbuf *dp = file->private_data;

	if (likely(dp)) {
		dp->get = NULL;
		dp->set = NULL;
		file->private_data = NULL;
		if (dp->buffer)
			free_pages_exact(dp->buffer, dp->max_len);
		kfree(dp);
	}
	return 0;
}

static ssize_t pkvm_debugfs_read(struct file *file, char __user *buf, size_t len, loff_t *ppos)
{
	struct pkvm_debugfs_xbuf *dp = file->private_data;
	ssize_t err;

	if (unlikely(!dp))
		return -ENODEV;
	if (unlikely(mutex_lock_interruptible(&dp->mutex)))
		return -ERESTARTSYS;
	if (unlikely(!dp->get)) {
		err = -EACCES;
		goto err_exit;
	}
	if (!dp->len || *ppos >= dp->len) {
		if (len > dp->max_len) {
			err = pkvm_dbg_prt_realloc(dp, len);
			if (unlikely(err))
				goto err_exit;
		}
		dp->len = 0;
		err = dp->get(dp);
		if (unlikely(err))
			goto err_exit;
	}
	err = simple_read_from_buffer((void __user *)buf, len, ppos, dp->buffer,
				      dp->len);
err_exit:
	mutex_unlock(&dp->mutex);
	return err;
}

static ssize_t pkvm_debugfs_write(struct file *file, const char __user *buf, size_t len,
				  loff_t *ppos)
{
	struct pkvm_debugfs_xbuf *dp = file->private_data;
	size_t sz;
	ssize_t ret;

	if (unlikely(!dp))
		return -ENODEV;
	if (unlikely(mutex_lock_interruptible(&dp->mutex)))
		return -ERESTARTSYS;
	if (unlikely(!dp->set)) {
		ret = -EACCES;
		goto err_exit;
	}
	sz = len + 1;
	if (dp->max_len < sz) {
		ret = pkvm_dbg_prt_realloc(dp, sz);
		if (unlikely(ret))
			goto err_exit;
	}
	if (copy_from_user(dp->buffer, buf, len)) {
		ret = -EFAULT;
		goto err_exit;
	}
	dp->len = len;
	dp->buffer[len] = '\0';
	ret = dp->set(dp);
	if (ret == 0)
		ret = len;	/* on success, claim we got the whole input */
err_exit:
	mutex_unlock(&dp->mutex);
	return ret;
}

static void set_vmexit_trace_func(void *data)
{
	u64 val;

	if (!data)
		return;

	val = *(u64 *)data;
	kvm_hypercall1(PKVM_HC_SET_VMEXIT_TRACE, val);
}

static ssize_t set_vmexit_trace(struct pkvm_debugfs_xbuf *dp)
{
	int cpu;
	u64 val;
	ssize_t ret;

	dp->buffer[dp->len] = '\0';
	ret = kstrtoull(dp->buffer, 0, &val);
	if (ret)
		return ret;

	dp->len = 0;		/* Ready for new output. */
	for_each_possible_cpu(cpu)
		smp_call_function_single(cpu, set_vmexit_trace_func, &val, true);

	return 0;
}

static struct trace_print_flags vmexit_reasons[] = { VMX_EXIT_REASONS, { -1, NULL }};

static const char *get_vmexit_reason(int index)
{
	struct trace_print_flags *p = vmexit_reasons;

	while (p->name) {
		if (p->mask == index)
			return p->name;
		p++;
	}

	return NULL;
}

static void __pkvm_vmexit_perf_dump_percpu(struct pkvm_debugfs_xbuf *dp,
					   struct vmexit_perf_dump *perf,
					   struct vmexit_perf_dump *count,
					   bool dump_l2)
{
	struct perf_data *perf_data, *count_perf_data;
	int cpu = perf->cpu;
	int i;

	if (dump_l2) {
		perf_data = &perf->l2data;
		count_perf_data = count ? &count->l2data : NULL;
	} else {
		perf_data = &perf->l1data;
		count_perf_data = count ? &count->l1data : NULL;
	}

	for (i = 0 ; i < 74; i++) {
		if (!perf_data->data.reasons[i])
			continue;

		pkvm_dbg_prt(dp,
			"CPU%d vmexit_from_%s reason %s %lld cycles %lld each-handler-cycle %lld\n",
			cpu, dump_l2 ? "l2" : "l1", get_vmexit_reason(i),
			perf_data->data.reasons[i], perf_data->data.cycles[i],
			perf_data->data.cycles[i] / perf_data->data.reasons[i]);

		if (count_perf_data) {
			count_perf_data->data.reasons[i] += perf_data->data.reasons[i];
			count_perf_data->data.cycles[i] += perf_data->data.cycles[i];
		}

		if (need_resched())
			cond_resched();
	}

	if (perf_data->data.total_count) {
		pkvm_dbg_prt(dp, "CPU%d total_vmexit_from_%s %lld total_cycles %lld\n",
			  cpu, dump_l2 ? "l2" : "l1",
			  perf_data->data.total_count,
			  perf_data->data.total_cycles);
		memset(perf_data, 0, sizeof(struct perf_data));
	}
}

static void __pkvm_vmexit_perf_dump_summary(struct pkvm_debugfs_xbuf *dp,
					    struct vmexit_perf_dump *perf,
					    bool dump_l2)
{
	struct perf_data *perf_data;
	int i;

	if (dump_l2)
		perf_data = &perf->l2data;
	else
		perf_data = &perf->l1data;

	for (i = 0 ; i < 74; i++) {
		if (!perf_data->data.reasons[i])
			continue;

		pkvm_dbg_prt(dp,
		      "AllCPU: vmexit_from_%s reason %s %lld cycles %lld each-handler-cycle %lld\n",
			dump_l2 ? "l2" : "l1", get_vmexit_reason(i),
			perf_data->data.reasons[i], perf_data->data.cycles[i],
			perf_data->data.cycles[i] / perf_data->data.reasons[i]);

		perf_data->data.total_count += perf_data->data.reasons[i];
		perf_data->data.total_cycles += perf_data->data.cycles[i];

		if (need_resched())
			cond_resched();
	}

	pkvm_dbg_prt(dp, "AllCPU: total_vmexit_from_%s %lld total_cycles %lld\n",
		  dump_l2 ? "l2" : "l1",
		  perf_data->data.total_count,
		  perf_data->data.total_cycles);
}

static struct vmexit_perf_dump pkvm_perf;
static void pkvm_dump_vmexit_trace(struct pkvm_debugfs_xbuf *dp,
				   struct vmexit_perf_dump *hvcpu_perf)
{
	struct vmexit_perf_dump *perf;
	int cpu;

	memset(&pkvm_perf.l1data, 0, sizeof(struct perf_data));
	memset(&pkvm_perf.l2data, 0, sizeof(struct perf_data));

	for (cpu = 0; cpu < num_possible_cpus(); cpu++) {
		perf = &hvcpu_perf[cpu];

		__pkvm_vmexit_perf_dump_percpu(dp, perf, &pkvm_perf, false);
		__pkvm_vmexit_perf_dump_percpu(dp, perf, &pkvm_perf, true);
	}

	__pkvm_vmexit_perf_dump_summary(dp, &pkvm_perf, false);
	__pkvm_vmexit_perf_dump_summary(dp, &pkvm_perf, true);
}

static ssize_t dump_vmexit_trace(struct pkvm_debugfs_xbuf *dp)
{
	struct vmexit_perf_dump *hvcpu_perf;
	unsigned long size = sizeof(struct vmexit_perf_dump) * num_possible_cpus();

	hvcpu_perf = alloc_pages_exact(size, GFP_KERNEL_ACCOUNT);

	kvm_hypercall2(PKVM_HC_DUMP_VMEXIT_TRACE, __pa(hvcpu_perf), size);
	barrier();

	pkvm_dump_vmexit_trace(dp, hvcpu_perf);

	free_pages_exact(hvcpu_perf, size);

	return 0;
}
DEFINE_XBUFFER_ATTRIBUTE(dump_vmexit_trace_fops, dump_vmexit_trace, set_vmexit_trace);

#define SYSLOG_BUF_SIZE	(4 * PAGE_SIZE)

static ssize_t pkvm_dbg_get_syslog(struct pkvm_debugfs_xbuf *dp)
{
	ssize_t ret;

	if (dp->max_len < SYSLOG_BUF_SIZE) {
		ret = pkvm_dbg_prt_realloc(dp, SYSLOG_BUF_SIZE);
		if (unlikely(ret))
			return ret;
	}
	ret = kvm_hypercall4(PKVM_HC_DBG_GET_SYSLOG, __pa(dp->buffer), dp->max_len, 0, 0);
	barrier();

	return ret;
}
DEFINE_XBUFFER_ATTRIBUTE(dump_get_syslog_fops, pkvm_dbg_get_syslog, NULL);

static ssize_t pkvm_ftrace_read(struct pkvm_debugfs_xbuf *dp)
{
	long pos_idx;
	ssize_t ret;

	pos_idx = pkvm_debugfs_alloc_pos();
	if (unlikely(pos_idx < 0))
		return pos_idx;
	pkvm_pos_page[pos_idx] = dp->file->f_pos;
	ret = kvm_hypercall4(PKVM_HC_DBG_FTRACE_READ, (u64)dp->l0_filep, __pa(dp->buffer),
			     dp->max_len, __pa(&pkvm_pos_page[pos_idx]));
	barrier();
	dp->file->f_pos = pkvm_pos_page[pos_idx];
	dp->len = 0;
	if (ret > 0 && ret < dp->max_len)
		dp->len = ret;
	pkvm_debugfs_free_pos(pos_idx);
	return ret;
}

static ssize_t pkvm_ftrace_write(struct pkvm_debugfs_xbuf *dp)
{
	long pos_idx;
	ssize_t ret;

	pos_idx = pkvm_debugfs_alloc_pos();
	if (unlikely(pos_idx < 0))
		return pos_idx;
	pkvm_pos_page[pos_idx] = dp->file->f_pos;
	ret = kvm_hypercall4(PKVM_HC_DBG_FTRACE_WRITE, (u64)dp->l0_filep, __pa(dp->buffer),
			     dp->len, __pa(&pkvm_pos_page[pos_idx]));
	barrier();
	dp->file->f_pos = pkvm_pos_page[pos_idx];
	dp->len = 0;
	pkvm_debugfs_free_pos(pos_idx);
	return ret;
}

static int pkvm_ftrace_fops_open(struct inode *inode, struct file *file)
{
	struct pkvm_debugfs_xbuf *dp;
	ssize_t ret;

	ret = pkvm_debugfs_open(inode, file, pkvm_ftrace_read, pkvm_ftrace_write);
	if (ret)
		return ret;
	dp = file->private_data;
	strscpy(dp->buffer, dp->dentry->d_name.name, dp->max_len);
	dp->len = strlen(dp->buffer);
	ret = kvm_hypercall4(PKVM_HC_DBG_FTRACE_OPEN, __pa(dp->buffer),
			     file->f_flags, dp->max_len, 0);
	dp->l0_filep = (void *)ret;
	dp->len = 0;
	return 0;
}

static const struct file_operations pkvm_ftrace_fops = {
	.owner	 = THIS_MODULE,
	.open	 = pkvm_ftrace_fops_open,
	.release = pkvm_debugfs_release,
	.read	 = pkvm_debugfs_read,
	.write	 = pkvm_debugfs_write,
	.llseek	 = generic_file_llseek,
};

static struct pkvm_debugfs_item pkvm_debugfs_files[] = {
	{ "dump_vmexit_trace", 0664, &dump_vmexit_trace_fops },
	{ "l0_syslog",	       0444, &dump_get_syslog_fops },
	{ NULL }
};

struct pkvm_debugfs_item pkvm_ftrace_files[] = {
	{ "current_tracer", 0664, &pkvm_ftrace_fops },
	{ "tracing_on",	    0664, &pkvm_ftrace_fops },
	{ "trace",	    0664, &pkvm_ftrace_fops },
	{ NULL }
};

struct pkvm_debugfs_symlink {
	const char *to_name;
	const char *from_name;
	struct dentry *dentry;
};

static struct pkvm_debugfs_symlink pkvm_debugfs_symlinks[] = {
	{ "set_vmexit_trace", "dump_vmexit_trace" },
	{ NULL }
};

static struct dentry *debugfs_dir;
static struct dentry *pkvm_ftrace_dir;

void pkvm_init_debugfs(void)
{
	struct pkvm_debugfs_item *p;
	struct pkvm_debugfs_symlink *s;

	pkvm_pos_page = alloc_pages_exact(PAGE_SIZE, GFP_KERNEL_ACCOUNT | __GFP_ZERO);
	if (IS_ERR_OR_NULL(pkvm_pos_page)) {
		pr_err("MCP_TEST: Can't alloc debugfs pos page. err=%ld\n", PTR_ERR(pkvm_pos_page));
		goto failed_dir;
	}
	bitmap_fill(pkvm_pos_bitmap, NUM_POS_PER_PAGE);

	debugfs_dir = debugfs_create_dir("pkvm", NULL);
	if (IS_ERR_OR_NULL(debugfs_dir)) {
		pr_err("MCP_TEST: Can't create debugfs root entry\n");
		goto failed_dir;
	}

	for (p = pkvm_debugfs_files; p->name; ++p) {
		p->dentry = debugfs_create_file(p->name, p->mode,
						debugfs_dir,
						p, p->fops);
		if (IS_ERR_OR_NULL(p->dentry))
			goto out_dir;
	}

	for (s = pkvm_debugfs_symlinks; s->to_name; ++s) {
		s->dentry = debugfs_create_symlink(s->to_name, debugfs_dir, s->from_name);
		if (IS_ERR_OR_NULL(s->dentry))
			goto out_dir;
	}

	pkvm_ftrace_dir = debugfs_create_dir("ftrace", debugfs_dir);
	if (IS_ERR_OR_NULL(pkvm_ftrace_dir)) {
		pr_err("MCP_TEST: Can't create debugfs pkvm/ftrace subdir\n");
		goto failed_dir;
	}

	for (p = pkvm_ftrace_files; p->name; ++p) {
		p->dentry = debugfs_create_file(p->name, p->mode,
						pkvm_ftrace_dir,
						p, p->fops);
		if (IS_ERR_OR_NULL(p->dentry))
			goto out_dir;
	}

	return;

out_dir:
	for (p = pkvm_ftrace_files; !IS_ERR_OR_NULL(p->dentry); ++p) {
		debugfs_remove(p->dentry);
		p->dentry = NULL;
	}
	for (s = pkvm_debugfs_symlinks; !IS_ERR_OR_NULL(s->dentry); ++s) {
		debugfs_remove(s->dentry);
		s->dentry = NULL;
	}
	for (p = pkvm_debugfs_files; !IS_ERR_OR_NULL(p->dentry); ++p) {
		debugfs_remove(p->dentry);
		p->dentry = NULL;
	}
	debugfs_remove_recursive(pkvm_ftrace_dir);
	debugfs_remove_recursive(debugfs_dir);
failed_dir:
	pkvm_ftrace_dir = NULL;
	debugfs_dir = NULL;
}
