// SPDX-License-Identifier: GPL-2.0-only
/*
 * DRM render driver of the kvgpu FPGA core: device, buffers and the ioctls
 * of kvgpu_drm.h.
 */
#include <linux/clk.h>
#include <linux/dma-buf.h>
#include <linux/dma-mapping.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/slab.h>

#include <drm/drm_drv.h>
#include <drm/drm_file.h>
#include <drm/drm_gem.h>
#include <drm/drm_ioctl.h>
#include <drm/drm_print.h>

#include "kvgpu.h"

#define KVGPU_ID	0x4b564750
#define DRIVER_NAME	"kvgpu"

static bool fake;
module_param(fake, bool, 0444);
MODULE_PARM_DESC(fake, "Add a device without hardware, for tests of this driver");

u32 kvgpu_read(struct kvgpu_device *kv, u32 offset)
{
	return kv->regs ? readl(kv->regs + offset) : kvgpu_fake_read(kv->fake, offset);
}

void kvgpu_write(struct kvgpu_device *kv, u32 offset, u32 value)
{
	if (kv->regs)
		writel(value, kv->regs + offset);
	else
		kvgpu_fake_write(kv->fake, offset, value);
}

/* ---- Buffers ---- */

/* The bus addresses that this file may use. */
static int kvgpu_gem_open(struct drm_gem_object *object, struct drm_file *drm_file)
{
	struct kvgpu_file *file = drm_file->driver_priv;
	struct drm_gem_dma_object *bo = to_drm_gem_dma_obj(object);

	if (!PAGE_ALIGNED(bo->dma_addr))
		return -EINVAL;
	return mtree_insert_range(&file->buffers, bo->dma_addr >> PAGE_SHIFT,
				  (bo->dma_addr + object->size - 1) >> PAGE_SHIFT, bo, GFP_KERNEL);
}

static void kvgpu_gem_close(struct drm_gem_object *object, struct drm_file *drm_file)
{
	struct kvgpu_file *file = drm_file->driver_priv;
	struct drm_gem_dma_object *bo = to_drm_gem_dma_obj(object);

	/* Not while a list is being checked. */
	mutex_lock(&file->lock);
	mtree_erase(&file->buffers, bo->dma_addr >> PAGE_SHIFT);
	mutex_unlock(&file->lock);
}

static void kvgpu_gem_free(struct drm_gem_object *object)
{
	struct drm_gem_dma_object *bo = to_drm_gem_dma_obj(object);

	if (!bo->map_noncoherent) {
		drm_gem_dma_object_free(object);
		return;
	}
	if (bo->vaddr)
		dma_free_noncoherent(object->dev->dev, object->size, bo->vaddr, bo->dma_addr, DMA_BIDIRECTIONAL);
	drm_gem_object_release(object);
	kfree(bo);
}

static const struct drm_gem_object_funcs kvgpu_gem_funcs = {
	.free = kvgpu_gem_free,
	.open = kvgpu_gem_open,
	.close = kvgpu_gem_close,
	.print_info = drm_gem_dma_object_print_info,
	.get_sg_table = drm_gem_dma_object_get_sg_table,
	.vmap = drm_gem_dma_object_vmap,
	.mmap = drm_gem_dma_object_mmap,
	.vm_ops = &drm_gem_dma_vm_ops,
};

static struct drm_gem_object *kvgpu_gem_create_object(struct drm_device *drm, size_t size)
{
	struct drm_gem_dma_object *bo = kzalloc(sizeof(*bo), GFP_KERNEL);

	if (!bo)
		return ERR_PTR(-ENOMEM);
	bo->base.funcs = &kvgpu_gem_funcs;
	return &bo->base;
}

/* The helper's cached buffers can only go from the CPU to the device. */
static struct drm_gem_dma_object *kvgpu_gem_create_cached(struct drm_device *drm, size_t size)
{
	struct drm_gem_object *object = kvgpu_gem_create_object(drm, size);
	struct drm_gem_dma_object *bo;
	int ret;

	if (IS_ERR(object))
		return ERR_CAST(object);
	bo = to_drm_gem_dma_obj(object);
	bo->map_noncoherent = true;
	ret = drm_gem_object_init(drm, object, size);
	if (ret) {
		kfree(bo);
		return ERR_PTR(ret);
	}
	bo->vaddr = dma_alloc_noncoherent(drm->dev, size, &bo->dma_addr, DMA_BIDIRECTIONAL, GFP_KERNEL | __GFP_NOWARN);
	/* The kernel's DMA checks count such memory as a mapping. */
	if (!bo->vaddr || dma_mapping_error(drm->dev, bo->dma_addr)) {
		drm_gem_object_put(object);
		return ERR_PTR(-ENOMEM);
	}
	return bo;
}

static int kvgpu_ioctl_gem_create(struct drm_device *drm, void *data, struct drm_file *drm_file)
{
	struct drm_kvgpu_gem_create *args = data;
	struct drm_gem_dma_object *bo;
	int ret;

	if (args->flags & ~KVGPU_GEM_CACHED || !args->size || args->size > SZ_1G)
		return -EINVAL;
	args->size = PAGE_ALIGN(args->size);
	if (args->flags & KVGPU_GEM_CACHED)
		bo = kvgpu_gem_create_cached(drm, args->size);
	else
		bo = drm_gem_dma_create(drm, args->size);
	if (IS_ERR(bo))
		return PTR_ERR(bo);

	ret = drm_gem_create_mmap_offset(&bo->base);
	if (!ret)
		ret = drm_gem_handle_create(drm_file, &bo->base, &args->handle);
	if (!ret) {
		args->address = bo->dma_addr;
		args->mmap_offset = drm_vma_node_offset_addr(&bo->base.vma_node);
	}
	drm_gem_object_put(&bo->base);
	return ret;
}

static int kvgpu_ioctl_gem_info(struct drm_device *drm, void *data, struct drm_file *drm_file)
{
	struct drm_kvgpu_gem_info *args = data;
	struct drm_gem_object *object = drm_gem_object_lookup(drm_file, args->handle);
	struct drm_gem_dma_object *bo;
	int ret;

	if (!object)
		return -ENOENT;
	bo = to_drm_gem_dma_obj(object);
	ret = drm_gem_create_mmap_offset(object);
	args->flags = bo->map_noncoherent ? KVGPU_GEM_CACHED : 0;
	args->size = object->size;
	args->address = bo->dma_addr;
	args->mmap_offset = drm_vma_node_offset_addr(&object->vma_node);
	drm_gem_object_put(object);
	return ret;
}

static int kvgpu_ioctl_gem_sync(struct drm_device *drm, void *data, struct drm_file *drm_file)
{
	struct drm_kvgpu_gem_sync *args = data;
	struct drm_gem_object *object;
	struct drm_gem_dma_object *bo;
	long left = 1;
	int ret = 0;

	if (args->flags != KVGPU_SYNC_READ && args->flags != KVGPU_SYNC_WRITE)
		return -EINVAL;
	object = drm_gem_object_lookup(drm_file, args->handle);
	if (!object)
		return -ENOENT;
	bo = to_drm_gem_dma_obj(object);
	if (args->offset > object->size || args->size > object->size - args->offset) {
		ret = -EINVAL;
		goto out;
	}
	if (args->flags == KVGPU_SYNC_READ)
		left = dma_resv_wait_timeout(object->resv, DMA_RESV_USAGE_WRITE, true, 10 * HZ);
	if (left <= 0) {
		ret = left ? left : -ETIME;
		goto out;
	}
	if (!bo->map_noncoherent || !args->size)
		goto out;
	if (args->flags == KVGPU_SYNC_READ)
		dma_sync_single_range_for_cpu(drm->dev, bo->dma_addr, args->offset, args->size, DMA_BIDIRECTIONAL);
	else
		dma_sync_single_range_for_device(drm->dev, bo->dma_addr, args->offset, args->size, DMA_BIDIRECTIONAL);
out:
	drm_gem_object_put(object);
	return ret;
}

/* ---- Jobs and registers ---- */

static int kvgpu_ioctl_info(struct drm_device *drm, void *data, struct drm_file *drm_file)
{
	struct kvgpu_device *kv = to_kvgpu(drm);
	struct drm_kvgpu_info *args = data;

	*args = (struct drm_kvgpu_info) {
		.id = kv->id, .version = kv->version, .caps = kv->caps,
		.max_words = KVGPU_MAX_WORDS,
		.flags = kv->regs ? 0 : KVGPU_INFO_FAKE,
	};
	return 0;
}

static int kvgpu_ioctl_submit(struct drm_device *drm, void *data, struct drm_file *drm_file)
{
	struct drm_kvgpu_submit *args = data;
	u32 *words;
	int ret, idx;

	args->fence = 0;
	args->bad_word = 0;
	if (args->pad || !args->count)
		return -EINVAL;
	if (args->count > KVGPU_MAX_WORDS)
		return -E2BIG;
	words = kvmalloc_array(args->count, sizeof(*words), GFP_KERNEL);
	if (!words)
		return -ENOMEM;
	ret = -EFAULT;
	if (copy_from_user(words, u64_to_user_ptr(args->words), args->count * sizeof(*words)))
		goto out;
	ret = -ENODEV;
	if (drm_dev_enter(drm, &idx)) {
		ret = kvgpu_job_submit(drm_file->driver_priv, words, args->count, &args->fence, &args->bad_word);
		drm_dev_exit(idx);
	}
out:
	kvfree(words);
	return ret;
}

static int kvgpu_ioctl_wait(struct drm_device *drm, void *data, struct drm_file *drm_file)
{
	return kvgpu_job_wait(drm_file->driver_priv, data);
}

static int kvgpu_ioctl_counters(struct drm_device *drm, void *data, struct drm_file *drm_file)
{
	struct kvgpu_device *kv = to_kvgpu(drm);
	struct drm_kvgpu_counters *args = data;
	int i, idx;

	if (args->flags & ~KVGPU_COUNTERS_CLEAR)
		return -EINVAL;
	if (!drm_dev_enter(drm, &idx))
		return -ENODEV;
	for (i = 0; i < KVGPU_COUNTERS; i++)
		args->values[i] = kvgpu_read(kv, KVGPU_REG_PERF_CYCLES + 4 * i);
	if (args->flags & KVGPU_COUNTERS_CLEAR)
		kvgpu_write(kv, KVGPU_REG_PERF_CTRL, 1);
	drm_dev_exit(idx);
	return 0;
}

static const struct drm_ioctl_desc kvgpu_ioctls[] = {
	DRM_IOCTL_DEF_DRV(KVGPU_INFO, kvgpu_ioctl_info, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(KVGPU_GEM_CREATE, kvgpu_ioctl_gem_create, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(KVGPU_GEM_INFO, kvgpu_ioctl_gem_info, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(KVGPU_GEM_SYNC, kvgpu_ioctl_gem_sync, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(KVGPU_SUBMIT, kvgpu_ioctl_submit, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(KVGPU_WAIT, kvgpu_ioctl_wait, DRM_RENDER_ALLOW),
	DRM_IOCTL_DEF_DRV(KVGPU_COUNTERS, kvgpu_ioctl_counters, DRM_RENDER_ALLOW),
};

static int kvgpu_open(struct drm_device *drm, struct drm_file *drm_file)
{
	struct kvgpu_file *file = kzalloc(sizeof(*file), GFP_KERNEL);

	if (!file)
		return -ENOMEM;
	file->kv = to_kvgpu(drm);
	file->state = kvzalloc(sizeof(*file->state), GFP_KERNEL);
	file->next = kvzalloc(sizeof(*file->next), GFP_KERNEL);
	if (!file->state || !file->next) {
		kvfree(file->state);
		kvfree(file->next);
		kfree(file);
		return -ENOMEM;
	}
	mutex_init(&file->lock);
	mt_init(&file->buffers);
	drm_file->driver_priv = file;
	return 0;
}

static void kvgpu_postclose(struct drm_device *drm, struct drm_file *drm_file)
{
	struct kvgpu_file *file = drm_file->driver_priv;

	kvgpu_job_close(file);
	mtree_destroy(&file->buffers);
	mutex_destroy(&file->lock);
	kvfree(file->state);
	kvfree(file->next);
	kfree(file);
}

DEFINE_DRM_GEM_DMA_FOPS(kvgpu_fops);

static const struct drm_driver kvgpu_driver = {
	.driver_features = DRIVER_GEM | DRIVER_RENDER,
	.open = kvgpu_open,
	.postclose = kvgpu_postclose,
	.gem_create_object = kvgpu_gem_create_object,
	.gem_prime_import_sg_table = drm_gem_dma_prime_import_sg_table,
	.ioctls = kvgpu_ioctls,
	.num_ioctls = ARRAY_SIZE(kvgpu_ioctls),
	.fops = &kvgpu_fops,
	.name = DRIVER_NAME,
	.desc = "kvgpu fixed function GPU",
	.date = "20261229",
	.major = 1,
};

/* ---- Device ---- */

static irqreturn_t kvgpu_irq(int irq, void *data)
{
	struct kvgpu_device *kv = data;

	if (!kvgpu_read(kv, KVGPU_REG_IRQ_STATUS))
		return IRQ_NONE;
	kvgpu_interrupt(kv);
	return IRQ_HANDLED;
}

static int kvgpu_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct kvgpu_device *kv;
	struct clk *clk;
	int ret;

	/* The core has 40 address bits, the board's upper memory needs 36. */
	ret = dma_set_mask_and_coherent(dev, DMA_BIT_MASK(40));
	if (ret)
		return ret;
	kv = devm_drm_dev_alloc(dev, &kvgpu_driver, struct kvgpu_device, drm);
	if (IS_ERR(kv))
		return PTR_ERR(kv);
	platform_set_drvdata(pdev, kv);

	if (dev->of_node) {
		kv->regs = devm_platform_ioremap_resource(pdev, 0);
		if (IS_ERR(kv->regs))
			return PTR_ERR(kv->regs);
		clk = devm_clk_get_optional_enabled(dev, NULL);
		if (IS_ERR(clk))
			return dev_err_probe(dev, PTR_ERR(clk), "no clock\n");
	} else {
		kv->fake = kvgpu_fake_create(kv);
		if (IS_ERR(kv->fake))
			return PTR_ERR(kv->fake);
	}
	kv->id = kvgpu_read(kv, KVGPU_REG_ID);
	kv->version = kvgpu_read(kv, KVGPU_REG_VERSION);
	kv->caps = kvgpu_read(kv, KVGPU_REG_CAPS);
	if (kv->id != KVGPU_ID || kv->version != KVGPU_INTERFACE_VERSION) {
		ret = dev_err_probe(dev, -ENODEV, "ID 0x%08x, version %u: not the GPU this driver knows\n", kv->id, kv->version);
		goto fail_fake;
	}
	ret = kvgpu_job_init(kv);
	if (ret)
		goto fail_fake;
	mutex_lock(&kv->submit_lock);
	ret = kvgpu_job_start(kv);
	mutex_unlock(&kv->submit_lock);
	if (ret)
		goto fail_job;
	if (kv->regs) {
		kv->irq = platform_get_irq(pdev, 0);
		ret = kv->irq < 0 ? kv->irq : request_irq(kv->irq, kvgpu_irq, 0, DRIVER_NAME, kv);
		if (ret)
			goto fail_job;
	}
	ret = drm_dev_register(&kv->drm, 0);
	if (ret)
		goto fail_irq;
	drm_info(&kv->drm, "%s, interface %u, tiles up to %ux%u\n", kv->regs ? "GPU found" : "fake GPU", kv->version,
		 kv->caps & KVGPU_CAPS_WIDTH_MASK, (kv->caps >> KVGPU_CAPS_HEIGHT_SHIFT) & KVGPU_CAPS_HEIGHT_MASK);
	return 0;

fail_irq:
	if (kv->regs)
		free_irq(kv->irq, kv);
fail_job:
	kvgpu_job_fini(kv);
fail_fake:
	kvgpu_fake_destroy(kv->fake);
	return ret;
}

static int kvgpu_remove(struct platform_device *pdev)
{
	struct kvgpu_device *kv = platform_get_drvdata(pdev);

	/* Files may stay open; from here on their ioctls fail. */
	drm_dev_unplug(&kv->drm);
	kvgpu_job_fini(kv);
	if (kv->regs)
		free_irq(kv->irq, kv);
	kvgpu_fake_destroy(kv->fake);
	return 0;
}

static const struct of_device_id kvgpu_of_match[] = {
	{ .compatible = "kvgpu,kvgpu-1" },
	{ }
};
MODULE_DEVICE_TABLE(of, kvgpu_of_match);

static struct platform_driver kvgpu_platform_driver = {
	.probe = kvgpu_probe,
	.remove = kvgpu_remove,
	.driver = { .name = DRIVER_NAME, .of_match_table = kvgpu_of_match },
};
static struct platform_device *fake_device;

static int __init kvgpu_init(void)
{
	int ret = platform_driver_register(&kvgpu_platform_driver);

	if (ret || !fake)
		return ret;
	fake_device = platform_device_register_simple(DRIVER_NAME, PLATFORM_DEVID_NONE, NULL, 0);
	if (IS_ERR(fake_device)) {
		platform_driver_unregister(&kvgpu_platform_driver);
		return PTR_ERR(fake_device);
	}
	return 0;
}
module_init(kvgpu_init);

static void __exit kvgpu_exit(void)
{
	if (fake)
		platform_device_unregister(fake_device);
	platform_driver_unregister(&kvgpu_platform_driver);
}
module_exit(kvgpu_exit);

MODULE_DESCRIPTION("DRM driver of the kvgpu FPGA core");
MODULE_LICENSE("GPL");
MODULE_IMPORT_NS(DMA_BUF);
