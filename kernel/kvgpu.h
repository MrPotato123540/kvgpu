/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef KVGPU_H
#define KVGPU_H

#include <linux/dma-fence.h>
#include <linux/maple_tree.h>
#include <linux/mutex.h>
#include <linux/spinlock.h>
#include <linux/wait.h>
#include <linux/workqueue.h>

#include <drm/drm_device.h>
#include <drm/drm_gem_dma_helper.h>

#include "kvgpu_check.h"
#include "kvgpu_drm.h"

struct kvgpu_device;

struct kvgpu_file {
	struct kvgpu_device *kv;
	struct mutex lock;		/* everything below, one submission at a time */
	struct maple_tree buffers;	/* first to last page of a bus address -> object */
	struct kvgpu_state *state;	/* after the last accepted list */
	struct kvgpu_state *next;	/* being changed by the check */

	/* First failed job since the last report, under kv->job_lock. */
	u32 failed, error, info;
};

/* Command lists in flight, oldest first in kv->jobs. */
struct kvgpu_job {
	struct dma_fence base;
	struct list_head link;
	struct kvgpu_device *kv;
	struct kvgpu_file *file;	/* NULL once the file is closed */
	u32 fence;
	u32 pool_end;			/* free the pool up to here */
	u32 ring_end;			/* and the ring up to here */
	unsigned int count;
	struct drm_gem_object **objects;
	bool *writes;
};

struct kvgpu_fake;

struct kvgpu_device {
	struct drm_device drm;
	void __iomem *regs;		/* NULL: fake */
	struct kvgpu_fake *fake;
	int irq;
	u32 id, version, caps;

	struct mutex submit_lock;	/* ring, pool, reset */
	u32 *ring;
	dma_addr_t ring_address;
	u32 *pool;			/* lists that the GPU reads */
	dma_addr_t pool_address;
	u32 ring_at, pool_at;		/* free running, in words */
	struct kvgpu_file *current_file; /* whose state the GPU has */
	bool dead;			/* does not even reset */

	spinlock_t job_lock;
	struct list_head jobs;
	u32 ring_done, pool_done;
	u32 last_fence;
	unsigned long started;		/* of the oldest job, jiffies */
	u64 fence_context;
	spinlock_t fence_lock;

	struct workqueue_struct *queue;
	struct work_struct retire_work;	/* drops references of finished jobs */
	struct list_head finished;
	struct work_struct reset_work;
	struct delayed_work watchdog;
	wait_queue_head_t room;
};

#define to_kvgpu(d) container_of(d, struct kvgpu_device, drm)

#define KVGPU_RING_WORDS	4096
#define KVGPU_POOL_WORDS	(1u << 20)
#define KVGPU_MAX_WORDS		(KVGPU_POOL_WORDS / 4)
#define KVGPU_RESTORE_WORDS	(1 + KVGPU_STATE_WORDS + 3 * 1025 + 257 + 32)
#define KVGPU_JOB_RING_WORDS	4	/* CALL and FENCE */

u32 kvgpu_read(struct kvgpu_device *kv, u32 offset);
void kvgpu_write(struct kvgpu_device *kv, u32 offset, u32 value);

int kvgpu_job_init(struct kvgpu_device *kv);
void kvgpu_job_fini(struct kvgpu_device *kv);
int kvgpu_job_start(struct kvgpu_device *kv);
int kvgpu_job_submit(struct kvgpu_file *file, const u32 *words, u32 count, u32 *fence, u32 *bad);
int kvgpu_job_wait(struct kvgpu_file *file, struct drm_kvgpu_wait *args);
void kvgpu_job_close(struct kvgpu_file *file);
void kvgpu_interrupt(struct kvgpu_device *kv);

struct kvgpu_fake *kvgpu_fake_create(struct kvgpu_device *kv);
void kvgpu_fake_destroy(struct kvgpu_fake *fake);
u32 kvgpu_fake_read(struct kvgpu_fake *fake, u32 offset);
void kvgpu_fake_write(struct kvgpu_fake *fake, u32 offset, u32 value);

#endif
