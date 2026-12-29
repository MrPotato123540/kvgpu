// SPDX-License-Identifier: GPL-2.0-only
/*
 * Registers without a GPU behind them, to test the driver in a virtual
 * machine. Follows the packets of the ring and passes the fences; draws
 * nothing. /sys/module/kvgpu/parameters/fake_fault makes the next list fail.
 */
#include <linux/delay.h>
#include <linux/module.h>
#include <linux/slab.h>

#include "kvgpu.h"

enum { FAULT_NONE, FAULT_HANG, FAULT_BUS, FAULT_STUCK };
static int fake_fault;
module_param(fake_fault, int, 0644);
MODULE_PARM_DESC(fake_fault, "Next list on the fake device: 1 hangs, 2 ends with a bus error, 3 hangs and survives a reset");
static unsigned int fake_delay_us;
module_param(fake_delay_us, uint, 0644);
MODULE_PARM_DESC(fake_delay_us, "Time a list takes on the fake device");

struct kvgpu_fake {
	struct kvgpu_device *kv;
	spinlock_t lock;
	struct work_struct work;
	struct workqueue_struct *queue;
	u32 regs[0x100 / 4];
	bool stopped, stuck;
	u32 lists, words;
};

#define REG(fake, name) ((fake)->regs[KVGPU_REG_##name / 4])

static void kvgpu_fake_interrupt(struct kvgpu_fake *fake)
{
	bool raise;

	spin_lock_irq(&fake->lock);
	raise = REG(fake, IRQ_STATUS) & REG(fake, IRQ_ENABLE);
	spin_unlock_irq(&fake->lock);
	if (raise) {
		local_irq_disable();
		kvgpu_interrupt(fake->kv);
		local_irq_enable();
	}
}

static void kvgpu_fake_work(struct work_struct *work)
{
	struct kvgpu_fake *fake = container_of(work, struct kvgpu_fake, work);
	struct kvgpu_device *kv = fake->kv;

	for (;;) {
		u32 head, header, payload;
		bool raise = false;

		spin_lock_irq(&fake->lock);
		head = REG(fake, RING_HEAD);
		if (fake->stopped || !(REG(fake, CTRL) & 1) || head == REG(fake, RING_TAIL)) {
			spin_unlock_irq(&fake->lock);
			return;
		}
		spin_unlock_irq(&fake->lock);
		header = READ_ONCE(kv->ring[head]);
		payload = READ_ONCE(kv->ring[(head + 1) % KVGPU_RING_WORDS]);
		if ((header & 0xff000000) == KVGPU_PKT_CALL && fake_delay_us)
			usleep_range(fake_delay_us, fake_delay_us + 10);

		spin_lock_irq(&fake->lock);
		/* A reset may have come in between. */
		if (REG(fake, RING_HEAD) != head || !(REG(fake, CTRL) & 1)) {
			spin_unlock_irq(&fake->lock);
			continue;
		}
		if ((header & 0xff000000) == KVGPU_PKT_CALL) {
			const int fault = xchg(&fake_fault, FAULT_NONE);

			fake->lists++;
			fake->words += header & KVGPU_PKT_CALL_COUNT_MASK;
			fake->stopped = fault != FAULT_NONE;
			fake->stuck = fault == FAULT_STUCK;
			if (fault == FAULT_BUS) {
				REG(fake, STATUS) |= 1u << KVGPU_STATUS_ERROR_SHIFT;
				REG(fake, ERROR_CODE) = KVGPU_ERR_BUS;
				REG(fake, ERROR_INFO) = payload;
				REG(fake, IRQ_STATUS) |= 1u << KVGPU_IRQ_STATUS_ERROR_SHIFT;
				raise = true;
			}
		} else {
			REG(fake, FENCE) = payload;
			REG(fake, IRQ_STATUS) |= 1u << KVGPU_IRQ_STATUS_FENCE_SHIFT;
			raise = true;
		}
		if (!fake->stopped)
			REG(fake, RING_HEAD) = (head + 2) % KVGPU_RING_WORDS;
		spin_unlock_irq(&fake->lock);
		if (raise)
			kvgpu_fake_interrupt(fake);
	}
}

u32 kvgpu_fake_read(struct kvgpu_fake *fake, u32 offset)
{
	unsigned long flags;
	u32 value;

	spin_lock_irqsave(&fake->lock, flags);
	value = fake->regs[offset / 4];
	spin_unlock_irqrestore(&fake->lock, flags);
	return value;
}

void kvgpu_fake_write(struct kvgpu_fake *fake, u32 offset, u32 value)
{
	unsigned long flags;

	spin_lock_irqsave(&fake->lock, flags);
	switch (offset) {
	case KVGPU_REG_IRQ_STATUS:
		REG(fake, IRQ_STATUS) &= ~value;
		break;
	case KVGPU_REG_CTRL:
		REG(fake, CTRL) = value;
		if (value >> KVGPU_CTRL_RESET_SHIFT & 1 && !fake->stuck) {
			REG(fake, CTRL) = value & 1;
			REG(fake, RING_HEAD) = 0;
			REG(fake, RING_TAIL) = 0;
			REG(fake, STATUS) = 0;
			REG(fake, IRQ_STATUS) = 0;
			REG(fake, ERROR_CODE) = 0;
			REG(fake, ERROR_INFO) = 0;
			fake->stopped = false;
		}
		break;
	default:
		fake->regs[offset / 4] = value;
		break;
	}
	spin_unlock_irqrestore(&fake->lock, flags);
	if (offset == KVGPU_REG_RING_TAIL)
		queue_work(fake->queue, &fake->work);
}

struct kvgpu_fake *kvgpu_fake_create(struct kvgpu_device *kv)
{
	struct kvgpu_fake *fake = kzalloc(sizeof(*fake), GFP_KERNEL);

	if (!fake)
		return ERR_PTR(-ENOMEM);
	fake->kv = kv;
	spin_lock_init(&fake->lock);
	INIT_WORK(&fake->work, kvgpu_fake_work);
	fake->queue = alloc_ordered_workqueue("kvgpu-fake", WQ_MEM_RECLAIM);
	if (!fake->queue) {
		kfree(fake);
		return ERR_PTR(-ENOMEM);
	}
	REG(fake, ID) = 0x4b564750;
	REG(fake, VERSION) = KVGPU_INTERFACE_VERSION;
	REG(fake, CAPS) = 640 | 360 << KVGPU_CAPS_HEIGHT_SHIFT;
	return fake;
}

void kvgpu_fake_destroy(struct kvgpu_fake *fake)
{
	if (IS_ERR_OR_NULL(fake))
		return;
	destroy_workqueue(fake->queue);
	kfree(fake);
}
