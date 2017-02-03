#include <net/bluetooth/bluetooth.h>
#include <net/bluetooth/hci.h>
#include <net/bluetooth/hci_core.h>
#include <net/bluetooth/hci_le_splitter.h>
#include <linux/miscdevice.h>
#include <linux/semaphore.h>



#define MAX_RX_QUEUE_SZ				524288 //RXed bytes we'll queue before giving up on userspace. picked arbitrarily

#define LOGTAG					"le_splitter "
#define LOGV(...)				pr_debug(LOGTAG __VA_ARGS__)
#define LOGI(...)				pr_info(LOGTAG __VA_ARGS__)
#define LOGW(...)				pr_warning(LOGTAG __VA_ARGS__)
#define LOGE(...)				pr_err(LOGTAG __VA_ARGS__)



struct hci_le_splitter_le_conn {
	uint16_t conn_id;
	size_t tx_in_flight;
};


static DEFINE_MUTEX(hci_state_lock); //protects the below (essentially splitter internal state)
static struct hci_dev *cur_dev = NULL;
static uint16_t le_waiting_on_opcode;
static int local_lmp_ver;
static struct hci_le_splitter_le_conn hci_le_splitter_tracked_le_conns[HCI_LE_SPLITTER_MAX_LE_CONNS];
static uint32_t hci_le_splitter_max_tx_in_flight;
static uint32_t hci_le_splitter_cur_tx_in_flight;

//protects command sequencing
DEFINE_SEMAPHORE(cmd_sem);



static DEFINE_MUTEX(api_lock); //protects usr_connected
static bool usr_connected = false; //is userspace connected ?


static DEFINE_MUTEX(usr_msg_q_lock); //protects messages waiting to be read
static DECLARE_WAIT_QUEUE_HEAD(usr_msg_wait_q);
static struct sk_buff_head usr_msg_q;
static size_t usr_msg_q_len = 0; //in bytes of actual data

static DECLARE_WAIT_QUEUE_HEAD(tx_has_room_wait_q);


static DEFINE_MUTEX(usr_state_lock); //protects these next two variables
static bool usr_inited = false; //is our userspace interface ready ?
static bool usr_stack_rdy = false; //are we ready for userspace requests ?



/* event masks for things we need */
static const uint64_t evtsNeeded = 0x0000800000000090ULL; //disconnect, encr_change, encr_refresh
static const uint64_t evtsLE = 0x2000000000000000ULL; //LE meta event

#define INVALID_CONN_ID			0xffff

//missing hci defs
#define HCI_OGF_LE			0x08
#define BT_HCI_VERSION_3		5
#define BT_LMP_VERSION_3		5
#define HCI_OP_READ_LE_HOST_SUPPORTED	0x0c6c

struct hci_rp_read_le_host_supported {
	__u8	status;
	__u8	le;
	__u8	simul;
} __packed;



static void hci_le_splitter_usr_queue_ready_message(void);
static struct hci_le_splitter_le_conn *cid_find_le_conn(uint16_t cid);


static void hci_le_splitter_usr_purge_rx_q(void) /* always called with usr_msg_q_lock held */
{
	struct sk_buff *skb;
	while (!skb_queue_empty(&usr_msg_q)) {
		skb = skb_dequeue(&usr_msg_q);
		if (skb)
			kfree_skb(skb);
	}
	usr_msg_q_len = 0;
}

static inline void reset_tracked_le_conns(void)
{
	size_t i;

	for (i = 0; i < ARRAY_SIZE(hci_le_splitter_tracked_le_conns); ++i) {
		hci_le_splitter_tracked_le_conns[i].conn_id = INVALID_CONN_ID;
		hci_le_splitter_tracked_le_conns[i].tx_in_flight = 0;
	}
	hci_le_splitter_cur_tx_in_flight = 0;
}

static bool hci_le_splitter_is_our_dev(struct hci_dev *hdev) /* always called with hci_state_lock held */
{
	if (!cur_dev) {

		LOGI("HCI splitter registered on dev %p\n", hdev);
		cur_dev = hdev;

		local_lmp_ver = -1;
		hci_le_splitter_max_tx_in_flight = 0;
		le_waiting_on_opcode = 0;
		reset_tracked_le_conns();
	}

	return cur_dev == hdev;
}

int hci_le_splitter_init_done(struct hci_dev *hdev)
{
	mutex_lock(&hci_state_lock);

	if (hci_le_splitter_is_our_dev(hdev))
		LOGI("HCI splitter inited on %p\n", hdev);
	else
		LOGI("HCI splitter ignoring dev %p\n", hdev);

	mutex_unlock(&hci_state_lock);

	return 0;
}

static ssize_t hci_le_splitter_read(struct file *file, char __user *userbuf, size_t bytes, loff_t *off)
{
	struct sk_buff *skb;
	ssize_t ret;


	mutex_lock(&usr_msg_q_lock);

	do {
		while (!usr_msg_q_len) {
			if (file->f_flags & O_NONBLOCK) {
				ret = -EAGAIN;
				goto bailout;
			}
			mutex_unlock(&usr_msg_q_lock);
			if (wait_event_interruptible(usr_msg_wait_q, usr_msg_q_len)) {
				ret = -EINTR;
				goto bailout_q_unlocked;
			}
			mutex_lock(&usr_msg_q_lock);
		}

		skb = skb_dequeue(&usr_msg_q);

	} while (!skb);

	if (bytes > skb->len)
		bytes = skb->len;

	if (skb->len > bytes) {
		ret = -ETOOSMALL;
	} else if (copy_to_user(userbuf, skb->data, bytes)) {
		ret = -EFAULT;
	} else {
		usr_msg_q_len -= bytes;
		kfree_skb(skb);
		ret = (ssize_t)bytes;
	}

	if (ret < 0)
		skb_queue_head(&usr_msg_q, skb);

bailout:
	mutex_unlock(&usr_msg_q_lock);

bailout_q_unlocked:
	return ret;
}

static ssize_t hci_le_splitter_write(struct file *file, const char __user *userbuf, size_t bytes, loff_t *off)
{
	struct hci_acl_hdr acl_hdr;
	struct sk_buff *skb;
	uint8_t pkt_typ;

	if (bytes < 1)
		return -EINVAL;

	if (copy_from_user(&pkt_typ, userbuf, sizeof(pkt_typ)))
		return -EFAULT;

	bytes -= sizeof(pkt_typ);
	userbuf += sizeof(pkt_typ);

	//figure out the size and do some sanity checks
	if (pkt_typ == HCI_ACLDATA_PKT) {


		if (bytes < HCI_ACL_HDR_SIZE)
			return -EFAULT;

		if (copy_from_user(&acl_hdr, userbuf, HCI_ACL_HDR_SIZE))
			return -EFAULT;

		//verify length
		if (bytes - __le16_to_cpu(acl_hdr.dlen) - HCI_ACL_HDR_SIZE)
			return -EINVAL;

	} else if (pkt_typ == HCI_COMMAND_PKT) {

		struct hci_command_hdr cmd_hdr;

		if (bytes < HCI_COMMAND_HDR_SIZE)
			return -EFAULT;

		if (copy_from_user(&cmd_hdr, userbuf, HCI_COMMAND_HDR_SIZE))
			return -EFAULT;

		//verify length
		if (bytes - cmd_hdr.plen - HCI_COMMAND_HDR_SIZE)
			return -EINVAL;

	} else {
		return -EINVAL;
	}

	skb = bt_skb_alloc(bytes, GFP_KERNEL);
	if (!skb)
		return -ENOMEM;

	hci_skb_pkt_type(skb) = pkt_typ;
	if (copy_from_user(skb->data, userbuf, bytes)) {
		kfree_skb(skb);
		return -EFAULT;
	}

	//perform appropriate actions-before-sending
	if (pkt_typ == HCI_COMMAND_PKT) {

		//commands require the semaphore
		down(&cmd_sem);

	} else {
		//ACL data is not allowed without credits (stack should be keeping track of this)

		struct hci_le_splitter_le_conn *conn;

		if (hci_le_splitter_max_tx_in_flight == hci_le_splitter_cur_tx_in_flight) {
			kfree_skb(skb);
			return -ENOSPC;
		}

		//find conn & increment its inflight packet counter
		conn = cid_find_le_conn(hci_handle(__le16_to_cpu(acl_hdr.handle)));
		if (!conn) {
			kfree_skb(skb);
			return -ENOENT;
		}

		conn->tx_in_flight++;
		hci_le_splitter_cur_tx_in_flight++;
	}

	//perform the actual transmission
	__net_timestamp(skb);
	mutex_lock(&hci_state_lock);
	hci_send_to_monitor(cur_dev, skb);
	skb_orphan(skb);
	if (cur_dev->send(cur_dev, skb) < 0) {
		kfree_skb(skb);

		if (pkt_typ == HCI_COMMAND_PKT)
			up(&cmd_sem);

		return -EIO;
	}
	mutex_unlock(&hci_state_lock);

	return bytes + sizeof(pkt_typ);
}

static long hci_le_splitter_ioctl(struct file *handle, unsigned int cmd, unsigned long arg)
{
	//reserved for future use

	return -ENOIOCTLCMD;
}

static unsigned int hci_le_splitter_poll(struct file *file, struct poll_table_struct *wait)
{
	int ret = 0;

	mutex_lock(&usr_msg_q_lock);

	poll_wait(file, &usr_msg_wait_q, wait);
	if (usr_msg_q_len)
		ret |= (POLLIN | POLLRDNORM);
	mutex_unlock(&usr_msg_q_lock);

	poll_wait(file, &tx_has_room_wait_q, wait);	//poll for POLLOUT only indicates data TX ability. commands can always be sent and will block!
	if (hci_le_splitter_max_tx_in_flight > hci_le_splitter_cur_tx_in_flight)
		ret |= (POLLOUT | POLLWRNORM);

	return ret;
}

static int hci_le_splitter_open(struct inode *inode, struct file *file)
{
	int ret = 0;

	mutex_lock(&api_lock);
	if (usr_connected)
		ret = -EISCONN;
	else
		usr_connected = true;

	mutex_unlock(&api_lock);

	mutex_lock(&usr_state_lock);
	mutex_lock(&usr_msg_q_lock);
	if (!ret) {
		hci_le_splitter_usr_purge_rx_q();
		if (usr_stack_rdy)
			hci_le_splitter_usr_queue_ready_message();
	}
	mutex_unlock(&usr_msg_q_lock);
	mutex_unlock(&usr_state_lock);

	return ret;
}

static int hci_le_splitter_release(struct inode *inode, struct file *file)
{
	mutex_lock(&api_lock);
	usr_connected = false;
	mutex_lock(&usr_msg_q_lock);
	hci_le_splitter_usr_purge_rx_q();
	mutex_unlock(&usr_msg_q_lock);
	mutex_unlock(&api_lock);
	return 0;
}

static const struct file_operations hci_le_splitter_fops =
{
	.read	        = hci_le_splitter_read,
	.write	        = hci_le_splitter_write,
	.open	        = hci_le_splitter_open,
	.poll	        = hci_le_splitter_poll,
	.unlocked_ioctl = hci_le_splitter_ioctl,
	.compat_ioctl   = hci_le_splitter_ioctl,
	.release	= hci_le_splitter_release,
};

static struct miscdevice mdev =
{
	.minor = MISC_DYNAMIC_MINOR,
	.name  = "hci_le",
	.fops  = &hci_le_splitter_fops
};

static void hci_le_splitter_stack_shutdown(void) /* always called with usr_msg_q_lock held */
{
	mutex_lock(&usr_state_lock);
	if (usr_inited) {

		usr_inited = false;

		hci_le_splitter_usr_purge_rx_q();
		misc_deregister(&mdev);
	}

	if (usr_stack_rdy) {

		usr_stack_rdy = false;	//will be checked by woken tasks

		wake_up_interruptible(&usr_msg_wait_q);
		wake_up_interruptible(&tx_has_room_wait_q);
	}
	mutex_unlock(&usr_state_lock);
}

int hci_le_splitter_deinit(struct hci_dev *hdev)
{
	mutex_lock(&hci_state_lock);
	if (hci_le_splitter_is_our_dev(hdev)) {
		cur_dev = NULL;
		LOGI("HCI splitter unregistered on dev %p\n", hdev);
	}
	mutex_unlock(&hci_state_lock);

	mutex_lock(&usr_msg_q_lock);
	hci_le_splitter_stack_shutdown();
	mutex_unlock(&usr_msg_q_lock);

	return 0;
}

int hci_le_splitter_init_fail(struct hci_dev *hdev)
{
	return hci_le_splitter_deinit(hdev);
}

static bool hci_le_splitter_stack_prepare(void)
{
	bool ret;

	mutex_lock(&usr_state_lock);
	if (!usr_inited) {

		skb_queue_head_init(&usr_msg_q);
		usr_inited = !misc_register(&mdev);
	}
	ret = usr_inited;
	mutex_unlock(&usr_state_lock);

	return ret;
}

static void hci_le_splitter_reset(void)
{
	mutex_lock(&usr_msg_q_lock);
	hci_le_splitter_stack_shutdown();
	mutex_unlock(&usr_msg_q_lock);
	reset_tracked_le_conns();
}

bool hci_le_splitter_tx(struct hci_dev *hdev, struct sk_buff *skb)
{
	bool ret = true, skipsem = true;


	LOGV("**** tx type = %u, op=0x%04X count=%u\n", bt_cb(skb)->pkt_type, bt_cb(skb)->pkt_type == HCI_COMMAND_PKT ? hci_skb_opcode(skb) : 0, cmd_sem.count);

	mutex_lock(&hci_state_lock);

	if (hci_le_splitter_is_our_dev(hdev) && bt_cb(skb)->pkt_type == HCI_COMMAND_PKT) {

		uint16_t opcode = hci_skb_opcode(skb);
		void *cmdParams = ((uint8_t*)skb->data) + HCI_COMMAND_HDR_SIZE;

		skipsem = false;

		if (opcode == HCI_OP_RESET) {

			static bool first = true;
			if (!first)
				LOGW("unexpected chip reset\n");
			first = false;
			hci_le_splitter_reset();
			skipsem = true;

		} else if (opcode == HCI_OP_WRITE_LE_HOST_SUPPORTED) {

			struct hci_cp_write_le_host_supported *params = (struct hci_cp_write_le_host_supported*)cmdParams;

			if (params->le)
				LOGW("EDR stack enabling LE  -> bad\n");
			if (params->simul)
				LOGW("EDR stack enabling simul -> bad\n");

			params->le = 1;
			params->simul = 1;

		} else if (opcode == HCI_OP_SET_EVENT_MASK) {

			struct hci_cp_le_set_event_mask *params = (struct hci_cp_le_set_event_mask*)cmdParams;
			uint64_t *mask_loc, mask, oldmask;

			mask_loc = (uint64_t*)params->mask;
			oldmask = mask = __le64_to_cpu(*mask_loc);

			if ((mask & evtsNeeded) != evtsNeeded) {
				LOGW("EDR stack blocked some vital events - BAD - fixing\n");
				mask |= evtsNeeded;
			}
			if (mask & evtsLE) {
				LOGI("EDR stack unmasked some events unexpectedly - OK, just weird\n");
			}
			mask |= evtsLE;
			*mask_loc = __cpu_to_le64(mask);
			LOGV("modified event mask 0x%08X%08X -> 0x%08X%08X\n",
				(uint32_t)(oldmask >> 32), (uint32_t)oldmask,
				(uint32_t)(mask >> 32), (uint32_t)mask);

			/* it is now safe to prepare our stack */
			if (!hci_le_splitter_stack_prepare())
				LOGE("Failed to prepare LE stack interface. Sorry\n");

		} else if (hci_opcode_ogf(opcode) == HCI_OGF_LE) {

			LOGW("LE command (0x%x) from EDR stack!\n", hci_opcode_ocf(opcode));
			ret = false;
		}
	}

	mutex_unlock(&hci_state_lock);

	if (ret && !skipsem && bt_cb(skb)->pkt_type == HCI_COMMAND_PKT)
		down(&cmd_sem);

	return ret;
}

static struct hci_le_splitter_le_conn *cid_find_le_conn(uint16_t cid)
{
	size_t i;
	for (i = 0; i < ARRAY_SIZE(hci_le_splitter_tracked_le_conns); i++)
		if (cid == hci_le_splitter_tracked_le_conns[i].conn_id)
			return hci_le_splitter_tracked_le_conns + i;
	return NULL;
}

static bool cid_is_le_conn(uint16_t cid)
{
	return !!cid_find_le_conn(cid);
}

static void hci_le_splitter_enq_packet(struct sk_buff *skb)
{
	mutex_lock(&usr_msg_q_lock);
	if (MAX_RX_QUEUE_SZ - usr_msg_q_len < skb->len) {

		LOGE("enqueue failed - not enough space to enqueue %u bytes over %u\n", skb->len, usr_msg_q_len);
		kfree_skb(skb);
	} else {
		usr_msg_q_len += skb->len;
		skb_queue_tail(&usr_msg_q, skb);
	}
	mutex_unlock(&usr_msg_q_lock);

	//wake up userspace in either case as we have data
	wake_up_interruptible(&usr_msg_wait_q);
}

static void hci_le_splitter_usr_queue_ready_message(void)
{
	struct sk_buff *skb = bt_skb_alloc(HCI_EVENT_HDR_SIZE + sizeof(struct hci_ev_cmd_complete), GFP_KERNEL);
	struct hci_ev_cmd_complete *cc;
	struct hci_event_hdr *ev;

	if (!skb)
		return;

	ev = (struct hci_event_hdr*)skb->data;
	cc = (struct hci_ev_cmd_complete*)(ev + 1);

	hci_skb_pkt_type(skb) = HCI_EVENT_PKT;
	ev->evt = HCI_EV_CMD_COMPLETE;
	ev->plen = sizeof(struct hci_ev_cmd_complete);

	cc->ncmd = 1;
	cc->opcode = 0;	//spec explicitly allows this sort of thing

	hci_le_splitter_enq_packet(skb);
}

static bool hci_le_splitter_filter_le_meta(const struct hci_ev_le_meta *meta)
{
	const struct hci_ev_le_conn_complete *evt;

	/* We always pass LE meta events to the LE half of things. This
	 * filter's main job is to look for successful LE connection completed
	 * events and record the connection ID in the hci_le_splitter_tracked_le_conns
	 * array used for filtering subsequent messages.
	 */
	if (HCI_EV_LE_CONN_COMPLETE != meta->subevent)
		return true;

	evt = (struct hci_ev_le_conn_complete *)(meta + 1);
	if (!evt->status) {
		uint16_t cid = __le16_to_cpu(evt->handle);
		size_t i;

		for (i = 0; i < ARRAY_SIZE(hci_le_splitter_tracked_le_conns); i++) {
			struct hci_le_splitter_le_conn *c = hci_le_splitter_tracked_le_conns + i;

			if (c->conn_id == INVALID_CONN_ID) {
				c->conn_id = cid;
				BUG_ON(c->tx_in_flight);
				break;
			}
		}

		/* At the point where we are receiving a connection completed
		 * event, we should always have room in our tracked array.  If
		 * we don't it can only be because of a bookkeeping bug.
		 */
		BUG_ON(i >= ARRAY_SIZE(hci_le_splitter_tracked_le_conns));
	}
	return true;
}

static bool hci_le_splitter_filter_disconn(const struct hci_ev_disconn_complete *evt)
{
	uint16_t cid = __le16_to_cpu(evt->handle);
	struct hci_le_splitter_le_conn *c = cid_find_le_conn(cid);

	if (!c)
		return false;

	BUG_ON(hci_le_splitter_cur_tx_in_flight < c->tx_in_flight);

	c->conn_id = INVALID_CONN_ID;
	hci_le_splitter_cur_tx_in_flight -= c->tx_in_flight;
	c->tx_in_flight = 0;

	return true;
}

static bool hci_le_splitter_is_our_reply(uint16_t opcode)
{
	if (!le_waiting_on_opcode || le_waiting_on_opcode != opcode)
		return false;

	le_waiting_on_opcode = 0;
	return true;
}

static void hci_le_splitter_filter_ftr_page_0(uint8_t *features)
{
	if (features[4] & 0x40) {
		LOGV("features[0]: clearing 4,6 - LE supported\n");
		features[4] &= ~0x40;
	}
	if (features[6] & 0x02) {
		LOGV("features[0]: clearing 6,1 - EDR/LE simult\n");
		features[4] &= ~0x02;
	}
}

static bool hci_le_splitter_filter_cmd_complete(const struct hci_ev_cmd_complete *evt)
{
	uint16_t opcode = __le16_to_cpu(evt->opcode);
	bool ours = hci_le_splitter_is_our_reply(opcode);
	int i;

	if (opcode == HCI_OP_LE_READ_BUFFER_SIZE) {

		struct hci_rp_le_read_buffer_size *le_buf_sz = (struct hci_rp_le_read_buffer_size*)(evt + 1);

		if (!le_buf_sz->status && le_buf_sz->le_max_pkt && le_buf_sz->le_mtu)
			hci_le_splitter_max_tx_in_flight = le_buf_sz->le_max_pkt;
	} else if (opcode == HCI_OP_RESET) {
		/*	Any and all command credits we have/had go out the
		 *	window after a reset, and we instead have one. This
		 *	code assures our semaphore acts that way too.
		 */
		while(!down_trylock(&cmd_sem));
		up(&cmd_sem);
	 } else if (opcode == HCI_OP_READ_LE_HOST_SUPPORTED && !ours) {
		struct hci_rp_read_le_host_supported *repl = (struct hci_rp_read_le_host_supported*)(evt + 1);

		if (repl->le)
			LOGV("host_support: clearing le\n");
		if (repl->simul)
			LOGV("host_support: clearing simul\n");
		repl->le = 0;
		repl->simul = 0;
	} else if (opcode == HCI_OP_READ_LOCAL_VERSION && !ours) {
		struct hci_rp_read_local_version *repl = (struct hci_rp_read_local_version*)(evt + 1);

		if (!repl->status) {

			local_lmp_ver = repl->lmp_ver;

			if (repl->hci_ver > BT_HCI_VERSION_3) {
				LOGV("Downgrading BT HCI version from %d\n", repl->hci_ver);
				repl->hci_ver = BT_HCI_VERSION_3;
			}
			if (repl->lmp_ver > BT_LMP_VERSION_3) {
				LOGV("Downgrading BT LMP version from %d\n", repl->lmp_ver);
				repl->lmp_ver = BT_LMP_VERSION_3;
			}
		}
	} else if (opcode == HCI_OP_READ_LOCAL_COMMANDS && !ours) {
		struct hci_rp_read_local_commands *repl = (struct hci_rp_read_local_commands*)(evt + 1);

		if (repl->commands[24] & 0x60) {
			LOGV("supported commands: ~LE in byte 24\n");
			repl->commands[24] &= ~0x60;
		}
		/* these are LE commands */
		for (i = 25; i <= 28; i++) {
			if (repl->commands[i])
				LOGV("supported commands: clearing byte %d\n", i);
			repl->commands[i] = 0;
		}
	} else if (opcode == HCI_OP_READ_LOCAL_FEATURES && !ours) {
		struct hci_rp_read_local_features *repl = (struct hci_rp_read_local_features*)(evt + 1);

		hci_le_splitter_filter_ftr_page_0(repl->features);
	} else if (opcode == HCI_OP_READ_LOCAL_EXT_FEATURES && !ours) {
		struct hci_rp_read_local_ext_features *repl = (struct hci_rp_read_local_ext_features*)(evt + 1);

		if (repl->page == 0) {
			hci_le_splitter_filter_ftr_page_0(repl->features);
		} else if (repl->page == 1) {
			if (repl->features[0] & 0x02) {
				LOGV("features[1]: clearing 0,1 - LE supported\n");
				repl->features[4] &= ~0x02;
			}
			if (repl->features[0] & 0x04) {
				LOGV("features[1]: clearing 0,2 - EDR/LE simult\n");
				repl->features[4] &= ~0x04;
			}
		}
	} else if (opcode == HCI_OP_READ_BUFFER_SIZE) {
		struct hci_rp_read_buffer_size *repl = (struct hci_rp_read_buffer_size*)(evt + 1);
		uint16_t pkts, edr_pkts, le_pkts, reported_pkts;

		pkts = __le16_to_cpu(repl->acl_max_pkt);
		/* If we cannot hit our target number of payloads and
		 * leave at least that many payloads for the EDR
		 * stack, then give 1/2 rounded up to the normal stack,
		 * and 1/2 rounded down to LE.
		 */
		if (pkts < (2 * HCI_LE_SPLITTER_BUFFER_TARGET))
			le_pkts = pkts >> 1;
		else
			le_pkts = HCI_LE_SPLITTER_BUFFER_TARGET;
		edr_pkts = pkts - le_pkts;
		reported_pkts = ours ? le_pkts : edr_pkts;
		LOGI("Chip has %hu buffers, telling %s that it may have %hu buffers.\n", pkts, ours ? "LE" : "EDR", reported_pkts);
		repl->acl_max_pkt = __cpu_to_le64(reported_pkts);

		if (!hci_le_splitter_max_tx_in_flight)
			hci_le_splitter_max_tx_in_flight = le_pkts;
	} else if (hci_opcode_ogf(opcode) == HCI_OGF_LE && !ours) {

		LOGW("unexpected LE cmd complete");
	}

	return ours;
}

static bool hci_le_splitter_filter_cmd_status(const struct hci_ev_cmd_status *evt)
{
	uint16_t opcode = __le16_to_cpu(evt->opcode);
	bool ours = hci_le_splitter_is_our_reply(opcode);

	if (hci_opcode_ogf(opcode) == HCI_OGF_LE && !ours)
		LOGW("unexpected LE status");

	return ours;
}

static bool hci_le_splitter_filter_num_comp_pkt(struct hci_ev_num_comp_pkts *evt, int *len_chng)
{
	int le_pkts = 0, edr_pkts = 0, le_conns = 0, edr_conns = 0, le_nonzero_conns = 0, edr_nonzero_conns = 0, pkts, i, j;

	//first see how many of each packets there are (ours and bluez's)
	for (i = 0; i < evt->num_hndl; i++) {

		struct hci_le_splitter_le_conn *le_conn = cid_find_le_conn(__le16_to_cpu(evt->handles[i].handle));
		pkts = __le16_to_cpu(evt->handles[i].count);

		if (le_conn) {
			le_conns++;
			le_pkts += pkts;
			if (pkts) {
				le_nonzero_conns++;
				BUG_ON(le_conn->tx_in_flight < pkts);
				BUG_ON(hci_le_splitter_cur_tx_in_flight < pkts);
				le_conn->tx_in_flight -= pkts;
				hci_le_splitter_cur_tx_in_flight -= pkts;
			}
		} else {
			edr_conns++;
			edr_pkts += pkts;
			if (pkts)
				edr_nonzero_conns++;
		}
	}

	//if we have le packets, send an event to LE stack
	if (le_nonzero_conns) {

		uint32_t plen = sizeof(struct hci_ev_num_comp_pkts) + sizeof(struct hci_comp_pkts_info) * le_nonzero_conns;
		struct sk_buff *le_evt = bt_skb_alloc(HCI_EVENT_HDR_SIZE + plen, GFP_KERNEL);
		if (le_evt) {	//if this fails, you have bigger problems...

			struct hci_event_hdr *new_hdr = (void *) le_evt->data;
			struct hci_ev_num_comp_pkts *new_evt = (struct hci_ev_num_comp_pkts*)(((uint8_t *) le_evt->data) + HCI_EVENT_HDR_SIZE);

			hci_skb_pkt_type(le_evt) = HCI_EVENT_PKT;
			new_hdr->evt = HCI_EV_NUM_COMP_PKTS;

			new_evt->num_hndl = 0;
			for (i = 0; i < evt->num_hndl; i++) {

				pkts = __le16_to_cpu(evt->handles[i].count);

				if (pkts && cid_is_le_conn(__le16_to_cpu(evt->handles[i].handle))) {

					new_evt->handles[new_evt->num_hndl].handle = evt->handles[i].handle;
					new_evt->handles[new_evt->num_hndl].count = evt->handles[i].count;
					new_evt->num_hndl++;
				}
			}

			new_hdr->plen = plen;
			hci_le_splitter_enq_packet(le_evt);
		}
	}

	//if we had le conns at all, shrink the packet to remove them
	if (le_conns) {

		for (i = 0, j = 0; i < evt->num_hndl; i++) {
			if (cid_is_le_conn(__le16_to_cpu(evt->handles[i].handle)))
				continue;
			evt->handles[j].handle = evt->handles[i].handle;
			evt->handles[j].count = evt->handles[i].count;
			j++;
		}

		//record how many bytes we shed
		*len_chng = (j - i) * sizeof(struct hci_comp_pkts_info);

		//adjust counter
		evt->num_hndl = j;
	}

	//if any LE packets got freed, signal user
	if (le_pkts)
		wake_up_interruptible(&tx_has_room_wait_q);

	//if any EDR packets left in the event, it is not ours to claim
	return !evt->num_hndl;
}

static bool hci_le_splitter_rx_evt(struct sk_buff *skb) /* called with lock held, return true to let bluez have the event */
{
	struct hci_event_hdr *hdr = (void *) skb->data;
	uint8_t *evt_data = ((uint8_t *) skb->data) + HCI_EVENT_HDR_SIZE;
	struct hci_ev_le_meta *le_meta = (struct hci_ev_le_meta *)evt_data;
	struct hci_ev_cmd_status *cmd_status = (struct hci_ev_cmd_status*)evt_data;
	struct hci_ev_cmd_complete *cmd_complete = (struct hci_ev_cmd_complete*)evt_data;
	struct hci_ev_encrypt_change *encr_chg = (struct hci_ev_encrypt_change*)evt_data;
	struct hci_ev_disconn_complete *disconn = (struct hci_ev_disconn_complete*)evt_data;
	struct hci_ev_num_comp_pkts *num_comp_pkts = (struct hci_ev_num_comp_pkts*)evt_data;
	struct hci_ev_key_refresh_complete *key_refr = (struct hci_ev_key_refresh_complete*)evt_data;
	bool isours = false, enq_if_ours = true;
	int len_chng = 0;

	LOGV("**** rx evt 0x%04X count=%u\n", hdr->evt, cmd_sem.count);

	switch (hdr->evt) {
	case HCI_EV_DISCONN_COMPLETE:
		isours = hci_le_splitter_filter_disconn(disconn);
		break;
	case HCI_EV_ENCRYPT_CHANGE:
		isours = cid_is_le_conn(__le16_to_cpu(encr_chg->handle));
		break;
	case HCI_EV_CMD_COMPLETE:
		if (cmd_complete->ncmd)
			up(&cmd_sem);
		isours = hci_le_splitter_filter_cmd_complete(cmd_complete);
		break;
	case HCI_EV_CMD_STATUS:
		if (cmd_status->ncmd)
			up(&cmd_sem);
		isours = hci_le_splitter_filter_cmd_status(cmd_status);
		break;
	case HCI_EV_NUM_COMP_PKTS:
		isours = hci_le_splitter_filter_num_comp_pkt(num_comp_pkts, &len_chng);
		enq_if_ours = false;
		break;
	case HCI_EV_KEY_REFRESH_COMPLETE:
		isours = cid_is_le_conn(__le16_to_cpu(key_refr->handle));
		break;
	case HCI_EV_LE_META:
		isours = hci_le_splitter_filter_le_meta(le_meta);
		break;
	}

	skb->len += len_chng;

	if (isours && enq_if_ours)
		hci_le_splitter_enq_packet(skb);

	return !isours;
}

bool hci_le_splitter_rx(struct hci_dev *hdev, struct sk_buff *skb) /* return true to let bluez have the packet */
{
	__u16 acl_handle, acl_flags;
	bool ret = true;

	LOGV("**** rx %u count=%u\n", hci_skb_pkt_type(skb), cmd_sem.count);

	mutex_lock(&hci_state_lock);
	if (hci_le_splitter_is_our_dev(hdev)) {

		switch (hci_skb_pkt_type(skb)) {
		case HCI_EVENT_PKT:
			if (HCI_EVENT_HDR_SIZE > skb->len)	//invalid (too small) packet - let bluez handle it
				break;

			ret = hci_le_splitter_rx_evt(skb);
			break;

		case HCI_ACLDATA_PKT:
			//data - could be ours. look into it

			if (HCI_ACL_HDR_SIZE > skb->len)	//invalid (too small) packet - let bluez handle it
				break;

			acl_handle = __le16_to_cpu(((struct hci_acl_hdr*)skb->data)->handle);
			acl_flags  = hci_flags(acl_handle);
			acl_handle = hci_handle(acl_handle);

			if (cid_is_le_conn(acl_handle)) {
				hci_le_splitter_enq_packet(skb);
				ret = false;
			}
			break;

		case HCI_SCODATA_PKT:
			//SCO data is never for LE
			break;

		default:
			//let weird things go to bluez
			break;
		}
	}
	mutex_unlock(&hci_state_lock);

	return ret;
}

