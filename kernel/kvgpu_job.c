// SPDX-License-Identifier: GPL-2.0-only
/*
 * Jobs: a checked command list, its place in the pool and the ring, and what
 * happens when it ends well, badly or not at all.
 *
 * The GPU runs one list after the other. Each job is a CALL of a list in the
 * pool followed by a FENCE with an interrupt. Lists never lie in memory that a
 * client can write, so what was checked is what runs.
 */
#include <linux/dma-mapping.h>
#include <linux/dma-resv.h>
#include <linux/iopoll.h>
#include <linux/moduleparam.h>
#include <linux/overflow.h>
#include <linux/slab.h>

#include <drm/drm_gem.h>
#include <drm/drm_print.h>

#include "kvgpu.h"

static unsigned int job_timeout_ms = 3000;
module_param(job_timeout_ms, uint, 0644);
MODULE_PARM_DESC(job_timeout_ms, "Reset the GPU when one job takes longer than this");

static bool after_or_same(u32 a, u32 b)
{
	return (s32)(a - b) >= 0;
}

static const char *kvgpu_fence_driver(struct dma_fence *fence)
{
	return "kvgpu";
}

static const char *kvgpu_fence_timeline(struct dma_fence *fence)
{
	return "ring";
}

/* Without a release function the fence is freed as a whole: it is the start of the job. */
static_assert(offsetof(struct kvgpu_job, base) == 0);
static const struct dma_fence_ops kvgpu_fence_ops = {
	.get_driver_name = kvgpu_fence_driver,
	.get_timeline_name = kvgpu_fence_timeline,
};

/* Drops what a job holds and that needs a sleeping context. */
static void kvgpu_job_drop(struct kvgpu_job *job)
{
	unsigned int i;

	for (i = 0; i < job->count; i++)
		drm_gem_object_put(job->objects[i]);
	kvfree(job->objects);
	kvfree(job->writes);
	job->objects = NULL;
	job->count = 0;
	dma_fence_put(&job->base);
}

static void kvgpu_retire_work(struct work_struct *work)
{
	struct kvgpu_device *kv = container_of(work, struct kvgpu_device, retire_work);
	struct kvgpu_job *job, *next;
	LIST_HEAD(list);

	spin_lock_irq(&kv->job_lock);
	list_splice_init(&kv->finished, &list);
	spin_unlock_irq(&kv->job_lock);
	list_for_each_entry_safe(job, next, &list, link)
		kvgpu_job_drop(job);
}

/* Under job_lock. */
static void kvgpu_job_finish(struct kvgpu_job *job, int error)
{
	struct kvgpu_device *kv = job->kv;

	kv->ring_done = job->ring_end;
	kv->pool_done = job->pool_end;
	kv->started = jiffies;
	if (error)
		dma_fence_set_error(&job->base, error);
	dma_fence_signal(&job->base);
	list_move_tail(&job->link, &kv->finished);
}

/* Under job_lock: everything the GPU has passed. */
static void kvgpu_job_collect(struct kvgpu_device *kv)
{
	const u32 passed = kvgpu_read(kv, KVGPU_REG_FENCE);
	struct kvgpu_job *job, *next;
	bool any = false;

	list_for_each_entry_safe(job, next, &kv->jobs, link) {
		if (!after_or_same(passed, job->fence))
			break;
		kvgpu_job_finish(job, 0);
		any = true;
	}
	if (any) {
		queue_work(kv->queue, &kv->retire_work);
		wake_up_all(&kv->room);
	}
}

void kvgpu_interrupt(struct kvgpu_device *kv)
{
	const u32 status = kvgpu_read(kv, KVGPU_REG_IRQ_STATUS);
	unsigned long flags;

	kvgpu_write(kv, KVGPU_REG_IRQ_STATUS, status);
	spin_lock_irqsave(&kv->job_lock, flags);
	kvgpu_job_collect(kv);
	spin_unlock_irqrestore(&kv->job_lock, flags);
	if (status & BIT(KVGPU_IRQ_STATUS_ERROR_SHIFT))
		queue_work(kv->queue, &kv->reset_work);
}

/* Resets the GPU and gives it the empty ring. Under submit_lock. */
int kvgpu_job_start(struct kvgpu_device *kv)
{
	u32 value;
	int ret;

	kvgpu_write(kv, KVGPU_REG_IRQ_ENABLE, 0);
	kvgpu_write(kv, KVGPU_REG_CTRL, BIT(KVGPU_CTRL_RESET_SHIFT));
	/* Waits for the memory to answer everything that is on its way. */
	ret = read_poll_timeout(kvgpu_read, value, !(value & BIT(KVGPU_CTRL_RESET_SHIFT)), 10, 200000, false,
				kv, KVGPU_REG_CTRL);
	if (ret) {
		kv->dead = true;
		drm_err(&kv->drm, "the GPU does not reset, it stays off\n");
		return ret;
	}
	kv->ring_at = 0;
	kv->pool_at = 0;
	kv->ring_done = 0;
	kv->pool_done = 0;
	kv->current_file = NULL;
	kvgpu_write(kv, KVGPU_REG_RING_BASE, kv->ring_address >> 6);
	kvgpu_write(kv, KVGPU_REG_RING_SIZE, KVGPU_RING_WORDS);
	kvgpu_write(kv, KVGPU_REG_IRQ_STATUS, ~0u);
	kvgpu_write(kv, KVGPU_REG_IRQ_ENABLE, BIT(KVGPU_IRQ_ENABLE_FENCE_SHIFT) | BIT(KVGPU_IRQ_ENABLE_ERROR_SHIFT));
	kvgpu_write(kv, KVGPU_REG_CTRL, BIT(KVGPU_CTRL_ENABLE_SHIFT));
	return 0;
}

/* Under job_lock. */
static bool kvgpu_late(struct kvgpu_device *kv)
{
	return !list_empty(&kv->jobs) && time_after(jiffies, kv->started + msecs_to_jiffies(job_timeout_ms));
}

/*
 * The oldest unfinished job failed or hangs. All jobs behind it are lost too,
 * they may need what it should have drawn.
 */
static void kvgpu_reset_work(struct work_struct *work)
{
	struct kvgpu_device *kv = container_of(work, struct kvgpu_device, reset_work);
	struct kvgpu_job *job, *next;
	u32 code, info, status;
	bool late;

	mutex_lock(&kv->submit_lock);
	status = kvgpu_read(kv, KVGPU_REG_STATUS);
	code = kvgpu_read(kv, KVGPU_REG_ERROR_CODE);
	info = kvgpu_read(kv, KVGPU_REG_ERROR_INFO);

	spin_lock_irq(&kv->job_lock);
	kvgpu_job_collect(kv);
	job = list_first_entry_or_null(&kv->jobs, struct kvgpu_job, link);
	late = kvgpu_late(kv);
	spin_unlock_irq(&kv->job_lock);
	/* The watchdog and the interrupt can both ask for the same reset. */
	if (kv->dead || (!late && !(status & BIT(KVGPU_STATUS_ERROR_SHIFT))))
		goto out;

	drm_warn(&kv->drm, "job %u failed: error %u, info 0x%08x\n", job ? job->fence : 0, code, info);
	kvgpu_job_start(kv);

	spin_lock_irq(&kv->job_lock);
	list_for_each_entry_safe(job, next, &kv->jobs, link) {
		struct kvgpu_file *file = job->file;

		if (file && !file->failed) {
			file->failed = job->fence;
			file->error = code ? code : KVGPU_ERR_TIMEOUT;
			file->info = info;
		}
		kvgpu_job_finish(job, -EIO);
	}
	kv->ring_done = 0;
	kv->pool_done = 0;
	spin_unlock_irq(&kv->job_lock);
	queue_work(kv->queue, &kv->retire_work);
	wake_up_all(&kv->room);
out:
	mutex_unlock(&kv->submit_lock);
}

static void kvgpu_watchdog(struct work_struct *work)
{
	struct kvgpu_device *kv = container_of(to_delayed_work(work), struct kvgpu_device, watchdog);
	bool busy, late;

	spin_lock_irq(&kv->job_lock);
	kvgpu_job_collect(kv);
	busy = !list_empty(&kv->jobs);
	late = kvgpu_late(kv);
	spin_unlock_irq(&kv->job_lock);
	if (late)
		queue_work(kv->queue, &kv->reset_work);
	if (busy)
		mod_delayed_work(kv->queue, &kv->watchdog, msecs_to_jiffies(job_timeout_ms) / 4 + 1);
}

/*
 * What the check needs to know about the caller's buffers. Used under
 * file->lock, objects cannot leave the file's tree meanwhile.
 */
struct kvgpu_references {
	struct kvgpu_file *file;
	struct drm_gem_object **objects;
	bool *writes;
	unsigned int count, room;
	bool no_memory;
};

static struct drm_gem_dma_object *kvgpu_find(struct kvgpu_file *file, u64 start, u64 end)
{
	struct drm_gem_dma_object *bo;

	if (end < start)
		return NULL;
	bo = mtree_load(&file->buffers, start >> PAGE_SHIFT);
	if (!bo || start < bo->dma_addr || end > bo->dma_addr + bo->base.size)
		return NULL;
	return bo;
}

static bool kvgpu_reference(struct kvgpu_references *r, struct drm_gem_object *object, bool write)
{
	unsigned int i;

	/* Most lists use the same few buffers again and again. */
	for (i = r->count; i-- > 0;)
		if (r->objects[i] == object) {
			r->writes[i] |= write;
			return true;
		}
	if (r->count == r->room) {
		const unsigned int room = r->room ? r->room * 2 : 64;
		struct drm_gem_object **objects = kvmalloc_array(room, sizeof(*objects), GFP_KERNEL);
		bool *writes = kvmalloc_array(room, sizeof(*writes), GFP_KERNEL);

		if (!objects || !writes) {
			kvfree(objects);
			kvfree(writes);
			r->no_memory = true;
			return false;
		}
		if (r->count) {
			memcpy(objects, r->objects, r->count * sizeof(*objects));
			memcpy(writes, r->writes, r->count * sizeof(*writes));
		}
		kvfree(r->objects);
		kvfree(r->writes);
		r->objects = objects;
		r->writes = writes;
		r->room = room;
	}
	drm_gem_object_get(object);
	r->objects[r->count] = object;
	r->writes[r->count++] = write;
	return true;
}

static bool kvgpu_range(void *data, u64 start, u64 end, bool write)
{
	struct kvgpu_references *r = data;
	struct drm_gem_dma_object *bo = kvgpu_find(r->file, start, end);

	return bo && kvgpu_reference(r, &bo->base, write);
}

static bool kvgpu_fetch(void *data, u64 address, u32 *to, u32 words)
{
	struct kvgpu_references *r = data;
	struct drm_gem_dma_object *bo = kvgpu_find(r->file, address, address + words * 4ull);

	/* Imported memory has no kernel mapping; nobody needs lists there. */
	if (!bo || !bo->vaddr || bo->base.import_attach)
		return false;
	memcpy(to, bo->vaddr + (address - bo->dma_addr), words * 4ull);
	return true;
}

/* A client never sees pictures, tables or cached texels of another one. */
static u32 kvgpu_restore(const struct kvgpu_state *s, u32 *out)
{
	const u32 set_tile = KVGPU_PKT_SET | KVGPU_ST_TILE_POS << KVGPU_PKT_SET_START_SHIFT | 4;
	const u32 whole[4] = { 0, 640 | 360 << KVGPU_TILE_SIZE_H_SHIFT, 0, 640 | 360 << KVGPU_SCISSOR_MAX_Y_SHIFT };
	u32 at = 0, table;

	out[at++] = KVGPU_PKT_INVALIDATE;
	out[at++] = KVGPU_PKT_SET | KVGPU_STATE_WORDS;
	memcpy(out + at, s->word, sizeof(s->word));
	at += KVGPU_STATE_WORDS;
	out[at++] = set_tile;
	memcpy(out + at, whole, sizeof(whole));
	at += 4;
	out[at++] = KVGPU_PKT_CLEAR | 1u << KVGPU_PKT_CLEAR_COLOR_SHIFT | 1u << KVGPU_PKT_CLEAR_DEPTH_SHIFT;
	out[at++] = set_tile;
	memcpy(out + at, &s->word[KVGPU_ST_TILE_POS], sizeof(whole));
	at += 4;
	for (table = 0; table < 4; table++) {
		const u32 entries = table == KVGPU_LUT_GAMMA ? 256 : 1024;

		out[at++] = KVGPU_PKT_LUT | table << KVGPU_PKT_LUT_TABLE_SHIFT | entries;
		memcpy(out + at, s->lut[table], entries * 4);
		at += entries;
	}
	return at;
}

/* Pool words that are free in one piece from pool_at, which may skip the rest of the pool. */
static bool kvgpu_room(struct kvgpu_device *kv, u32 words, u32 *start)
{
	const u32 at = kv->pool_at, offset = at % KVGPU_POOL_WORDS;
	unsigned long flags;
	bool ok;

	words = ALIGN(words, 16);
	*start = offset + words <= KVGPU_POOL_WORDS ? at : at + KVGPU_POOL_WORDS - offset;
	spin_lock_irqsave(&kv->job_lock, flags);
	ok = *start + words - kv->pool_done <= KVGPU_POOL_WORDS &&
	     kv->ring_at + KVGPU_JOB_RING_WORDS - kv->ring_done < KVGPU_RING_WORDS;
	spin_unlock_irqrestore(&kv->job_lock, flags);
	return ok;
}

static void kvgpu_ring(struct kvgpu_device *kv, u32 word)
{
	WRITE_ONCE(kv->ring[kv->ring_at++ % KVGPU_RING_WORDS], word);
}

/* Fences of other drivers on our buffers, for example of a display. */
static int kvgpu_wait_others(struct kvgpu_job *job)
{
	unsigned int i;
	int ret;

	for (i = 0; i < job->count; i++) {
		struct dma_resv_iter cursor;
		struct dma_fence *fence;

		dma_resv_for_each_fence(&cursor, job->objects[i]->resv, dma_resv_usage_rw(job->writes[i]), fence) {
			if (fence->ops == &kvgpu_fence_ops)
				continue;
			ret = dma_fence_wait(fence, true);
			if (ret)
				return ret;
		}
	}
	return 0;
}

int kvgpu_job_submit(struct kvgpu_file *file, const u32 *words, u32 count, u32 *fence, u32 *bad)
{
	struct kvgpu_device *kv = file->kv;
	struct kvgpu_references r = { .file = file };
	struct kvgpu_check check = { .data = &r, .range = kvgpu_range, .fetch = kvgpu_fetch };
	struct ww_acquire_ctx ticket;
	struct kvgpu_job *job = NULL;
	u32 start, used, i;
	u64 size;
	int ret;

	size = kvgpu_check_size(words, count);
	if (!size)
		return -EINVAL;
	if (size > KVGPU_MAX_WORDS)
		return -E2BIG;
	check.out = kvmalloc_array(KVGPU_RESTORE_WORDS + size, 4, GFP_KERNEL);
	if (!check.out)
		return -ENOMEM;
	check.room = size;

	mutex_lock(&file->lock);
	memcpy(file->next, file->state, sizeof(*file->next));
	check.state = file->next;
	check.out += KVGPU_RESTORE_WORDS;
	if (!kvgpu_check(&check, words, count)) {
		*bad = check.at;
		ret = r.no_memory ? -ENOMEM : -EINVAL;
		goto out_unlock;
	}
	job = kzalloc(sizeof(*job), GFP_KERNEL);
	if (!job) {
		ret = -ENOMEM;
		goto out_unlock;
	}
	job->kv = kv;
	job->file = file;
	job->count = r.count;
	job->objects = r.objects;
	job->writes = r.writes;

	if (job->count) {
		ret = drm_gem_lock_reservations(job->objects, job->count, &ticket);
		if (ret)
			goto out_unlock;
	}
	for (i = 0; i < job->count; i++) {
		ret = dma_resv_reserve_fences(job->objects[i]->resv, 1);
		if (ret)
			goto out_unreserve;
	}
	ret = kvgpu_wait_others(job);
	if (ret)
		goto out_unreserve;

again:
	ret = mutex_lock_interruptible(&kv->submit_lock);
	if (ret)
		goto out_unreserve;
	if (kv->dead) {
		ret = -EIO;
		goto out_submit;
	}
	used = check.used + (kv->current_file != file ? KVGPU_RESTORE_WORDS : 0);
	if (!kvgpu_room(kv, used, &start)) {
		mutex_unlock(&kv->submit_lock);
		ret = wait_event_interruptible(kv->room, kvgpu_room(kv, used, &start) || kv->dead);
		if (ret)
			goto out_unreserve;
		goto again;
	}

	/* Nothing below may fail or allocate: the fence is seen by others. */
	{
		u32 *to = kv->pool + start % KVGPU_POOL_WORDS;

		used = 0;
		if (kv->current_file != file) {
			used = kvgpu_restore(file->state, check.out - KVGPU_RESTORE_WORDS);
			memcpy(to, check.out - KVGPU_RESTORE_WORDS, used * 4);
		}
		memcpy(to + used, check.out, check.used * 4);
		used += check.used;
	}
	kv->pool_at = start + ALIGN(used, 16);
	kv->current_file = file;
	swap(file->state, file->next);
	if (++kv->last_fence == 0)
		kv->last_fence = 1;
	job->fence = kv->last_fence;
	*fence = job->fence;
	dma_fence_init(&job->base, &kvgpu_fence_ops, &kv->fence_lock, kv->fence_context, job->fence);

	kvgpu_ring(kv, KVGPU_PKT_CALL | used);
	kvgpu_ring(kv, (kv->pool_address >> 6) + (start % KVGPU_POOL_WORDS) / 16);
	kvgpu_ring(kv, KVGPU_PKT_FENCE | 1u << KVGPU_PKT_FENCE_IRQ_SHIFT);
	kvgpu_ring(kv, job->fence);
	job->ring_end = kv->ring_at;
	job->pool_end = kv->pool_at;
	for (i = 0; i < job->count; i++)
		dma_resv_add_fence(job->objects[i]->resv, &job->base, job->writes[i] ? DMA_RESV_USAGE_WRITE : DMA_RESV_USAGE_READ);

	/* Once it is in the list the job may end, and its array with it. */
	if (job->count)
		drm_gem_unlock_reservations(job->objects, job->count, &ticket);
	spin_lock_irq(&kv->job_lock);
	if (list_empty(&kv->jobs))
		kv->started = jiffies;
	list_add_tail(&job->link, &kv->jobs);
	spin_unlock_irq(&kv->job_lock);
	dma_wmb();	/* list and ring before the register */
	kvgpu_write(kv, KVGPU_REG_RING_TAIL, kv->ring_at % KVGPU_RING_WORDS);
	queue_delayed_work(kv->queue, &kv->watchdog, msecs_to_jiffies(job_timeout_ms) / 4 + 1);
	mutex_unlock(&kv->submit_lock);

	mutex_unlock(&file->lock);
	kvfree(check.out - KVGPU_RESTORE_WORDS);
	return 0;

out_submit:
	mutex_unlock(&kv->submit_lock);
out_unreserve:
	if (job->count)
		drm_gem_unlock_reservations(job->objects, job->count, &ticket);
out_unlock:
	mutex_unlock(&file->lock);
	for (i = 0; i < r.count; i++)
		drm_gem_object_put(r.objects[i]);
	kvfree(r.objects);
	kvfree(r.writes);
	kfree(job);
	kvfree(check.out - KVGPU_RESTORE_WORDS);
	return ret;
}

int kvgpu_job_wait(struct kvgpu_file *file, struct drm_kvgpu_wait *args)
{
	struct kvgpu_device *kv = file->kv;
	struct dma_fence *fence = NULL;
	struct kvgpu_job *job;
	long left = 1;

	spin_lock_irq(&kv->job_lock);
	if (!after_or_same(kv->last_fence, args->fence)) {
		spin_unlock_irq(&kv->job_lock);
		return -EINVAL;
	}
	list_for_each_entry(job, &kv->jobs, link)
		if (job->fence == args->fence) {
			fence = dma_fence_get(&job->base);
			break;
		}
	spin_unlock_irq(&kv->job_lock);
	if (fence) {
		left = args->timeout_ns <= 0 ? dma_fence_is_signaled(fence) :
			dma_fence_wait_timeout(fence, true, min_t(u64, nsecs_to_jiffies64(args->timeout_ns) + 1, MAX_SCHEDULE_TIMEOUT));
		dma_fence_put(fence);
	}
	if (left < 0)
		return left;
	if (left == 0)
		return -ETIME;

	spin_lock_irq(&kv->job_lock);
	args->failed = file->failed;
	args->error = file->error;
	args->info = file->info;
	file->failed = 0;
	spin_unlock_irq(&kv->job_lock);
	/* The IOCTL copies its arguments back also with an error. */
	return args->failed ? -EIO : 0;
}

/* Jobs of a closed file go on, but nobody is told how they end. */
void kvgpu_job_close(struct kvgpu_file *file)
{
	struct kvgpu_device *kv = file->kv;
	struct kvgpu_job *job;

	mutex_lock(&kv->submit_lock);
	if (kv->current_file == file)
		kv->current_file = NULL;
	spin_lock_irq(&kv->job_lock);
	list_for_each_entry(job, &kv->jobs, link)
		if (job->file == file)
			job->file = NULL;
	spin_unlock_irq(&kv->job_lock);
	mutex_unlock(&kv->submit_lock);
}

int kvgpu_job_init(struct kvgpu_device *kv)
{
	struct device *dev = kv->drm.dev;

	mutex_init(&kv->submit_lock);
	spin_lock_init(&kv->job_lock);
	spin_lock_init(&kv->fence_lock);
	INIT_LIST_HEAD(&kv->jobs);
	INIT_LIST_HEAD(&kv->finished);
	init_waitqueue_head(&kv->room);
	INIT_WORK(&kv->retire_work, kvgpu_retire_work);
	INIT_WORK(&kv->reset_work, kvgpu_reset_work);
	INIT_DELAYED_WORK(&kv->watchdog, kvgpu_watchdog);
	kv->fence_context = dma_fence_context_alloc(1);

	kv->ring = dmam_alloc_coherent(dev, KVGPU_RING_WORDS * 4, &kv->ring_address, GFP_KERNEL);
	kv->pool = dmam_alloc_coherent(dev, KVGPU_POOL_WORDS * 4, &kv->pool_address, GFP_KERNEL);
	if (!kv->ring || !kv->pool)
		return -ENOMEM;
	kv->queue = alloc_ordered_workqueue("kvgpu", WQ_MEM_RECLAIM);
	return kv->queue ? 0 : -ENOMEM;
}

/* After the last file is closed or the device is unplugged. */
void kvgpu_job_fini(struct kvgpu_device *kv)
{
	struct kvgpu_job *job, *next;

	cancel_delayed_work_sync(&kv->watchdog);
	cancel_work_sync(&kv->reset_work);
	mutex_lock(&kv->submit_lock);
	kvgpu_job_start(kv);
	kvgpu_write(kv, KVGPU_REG_CTRL, 0);
	kvgpu_write(kv, KVGPU_REG_IRQ_ENABLE, 0);
	kv->dead = true;
	spin_lock_irq(&kv->job_lock);
	list_for_each_entry_safe(job, next, &kv->jobs, link)
		kvgpu_job_finish(job, -ENODEV);
	spin_unlock_irq(&kv->job_lock);
	mutex_unlock(&kv->submit_lock);
	wake_up_all(&kv->room);
	queue_work(kv->queue, &kv->retire_work);
	destroy_workqueue(kv->queue);
}
