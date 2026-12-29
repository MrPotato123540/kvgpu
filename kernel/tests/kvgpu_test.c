// SPDX-License-Identifier: GPL-2.0-only
/*
 * Tests of the driver on its fake device: "insmod kvgpu.ko fake=1", then run
 * this as root. Nothing is drawn; what counts is what the driver accepts,
 * refuses and survives.
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "../kvgpu_drm.h"
#include "../kvgpu_regs.h"

static int failures;
#define CHECK(ok) do { if (!(ok)) { \
	printf("  FAILED line %d: %s (errno %d)\n", __LINE__, #ok, errno); __sync_fetch_and_add(&failures, 1); } } while (0)

struct buffer { uint32_t handle; uint64_t address, size, offset; uint32_t *cpu; };
struct list { uint32_t words[2048]; uint32_t count; };

static int open_device(void)
{
	char path[32];

	for (int i = 128; i < 192; i++) {
		struct drm_kvgpu_info info;
		int fd;

		snprintf(path, sizeof(path), "/dev/dri/renderD%d", i);
		fd = open(path, O_RDWR | O_CLOEXEC);
		if (fd < 0)
			continue;
		if (!ioctl(fd, DRM_IOCTL_KVGPU_INFO, &info) && info.id == 0x4b564750 && info.flags & KVGPU_INFO_FAKE)
			return fd;
		close(fd);
	}
	return -1;
}

static bool create(int fd, uint64_t size, uint32_t flags, struct buffer *b)
{
	struct drm_kvgpu_gem_create c = { .size = size, .flags = flags };

	if (ioctl(fd, DRM_IOCTL_KVGPU_GEM_CREATE, &c))
		return false;
	*b = (struct buffer) { c.handle, c.address, c.size, c.mmap_offset, NULL };
	b->cpu = mmap(NULL, c.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)c.mmap_offset);
	return b->cpu != MAP_FAILED;
}

static void destroy(int fd, struct buffer *b)
{
	struct drm_gem_close c = { .handle = b->handle };

	CHECK(!munmap(b->cpu, b->size));
	CHECK(!ioctl(fd, DRM_IOCTL_GEM_CLOSE, &c));
}

static void put(struct list *l, uint32_t word) { l->words[l->count++] = word; }
static void set(struct list *l, uint32_t start, int count, const uint32_t *values)
{
	put(l, KVGPU_PKT_SET | start << KVGPU_PKT_SET_START_SHIFT | (uint32_t)count);
	for (int i = 0; i < count; i++)
		put(l, values[i]);
}
static void set1(struct list *l, uint32_t start, uint32_t value) { set(l, start, 1, &value); }

static int submit(int fd, const struct list *l, uint32_t *fence, uint32_t *bad)
{
	struct drm_kvgpu_submit s = { .words = (uintptr_t)l->words, .count = l->count };
	const int ret = ioctl(fd, DRM_IOCTL_KVGPU_SUBMIT, &s) ? errno : 0;

	if (fence)
		*fence = s.fence;
	if (bad)
		*bad = s.bad_word;
	return ret;
}

static int wait_for(int fd, uint32_t fence, int64_t ns, uint32_t *error)
{
	struct drm_kvgpu_wait w = { .fence = fence, .timeout_ns = ns };
	const int ret = ioctl(fd, DRM_IOCTL_KVGPU_WAIT, &w) ? errno : 0;

	if (error)
		*error = w.error;
	return ret;
}

#define SECOND 1000000000ll

/* A 64x64 tile, one RGBA8 texture of 64x64 with 7 levels, a small mesh. */
static void scene(struct list *l, const struct buffer *b)
{
	const uint32_t base = (uint32_t)(b->address >> 6);
	const uint32_t tile[4] = { 0, 64 | 64 << 16, 0, 64 | 64 << 16 };
	const uint32_t target[4] = { base, 64 * 16, base + 256, 64 * 16 };	/* 16 rows of 1024 bytes each */
	const uint32_t mesh[3] = { base + 1024, base + 1100, 24 };
	uint32_t texture[16] = { base + 512, 63 | 63 << 12 | 6 << 24, KVGPU_FORMAT_RGBA8, 0, 0, 256, 320, 336, 340, 341, 342 };

	l->count = 0;
	set(l, KVGPU_ST_TILE_POS, 4, tile);
	set(l, KVGPU_ST_COLOR_BASE, 4, target);
	set(l, KVGPU_ST_VERTEX_BASE, 3, mesh);
	set1(l, KVGPU_ST_RASTER, 0);
	set1(l, KVGPU_ST_SHADE, 1u << KVGPU_SHADE_TEX0_SHIFT);
	set(l, KVGPU_ST_TEX0_BASE, 16, texture);
	put(l, KVGPU_PKT_CLEAR | 3);
	put(l, KVGPU_PKT_DRAW | 36);
	put(l, KVGPU_PKT_STORE | 3);
	put(l, KVGPU_PKT_INVALIDATE);
}
#define SCENE_BYTES (512 * 1024)

/* Every change of this list must be refused, without harm for the next one. */
static void refused(int fd, const struct buffer *b, const char *what, uint32_t start, uint32_t value)
{
	struct list l, extra = { .count = 0 };
	uint32_t fence;

	scene(&l, b);
	l.count -= 4;	/* the state, then the change, then the work again */
	set1(&extra, start, value);
	memcpy(l.words + l.count, extra.words, extra.count * 4);
	l.count += extra.count;
	put(&l, KVGPU_PKT_CLEAR | 3);
	put(&l, KVGPU_PKT_DRAW | 36);
	put(&l, KVGPU_PKT_STORE | 3);
	if (submit(fd, &l, &fence, NULL) != EINVAL) {
		printf("  FAILED: %s was accepted\n", what);
		failures++;
	}
	CHECK(fence == 0);
	scene(&l, b);
	CHECK(submit(fd, &l, &fence, NULL) == 0);
	CHECK(wait_for(fd, fence, SECOND, NULL) == 0);
}

static void test_buffers(int fd)
{
	struct buffer kept[8] = { 0 }, b;
	struct drm_kvgpu_gem_create c = { .size = 0 };

	for (int i = 0; i < 1000; i++) {
		struct buffer *slot = &kept[i % 8];

		if (slot->cpu)
			destroy(fd, slot);
		CHECK(create(fd, 1 + (uint64_t)(i * 7919) % 300000, i & 1 ? KVGPU_GEM_CACHED : 0, slot));
		CHECK(slot->address % 4096 == 0);
		CHECK(slot->cpu[0] == 0 && slot->cpu[slot->size / 4 - 1] == 0);
		slot->cpu[0] = slot->cpu[slot->size / 4 - 1] = (uint32_t)i;
		struct drm_kvgpu_gem_sync s = { slot->handle, KVGPU_SYNC_WRITE, 0, slot->size };
		CHECK(!ioctl(fd, DRM_IOCTL_KVGPU_GEM_SYNC, &s));
		s.flags = KVGPU_SYNC_READ;
		CHECK(!ioctl(fd, DRM_IOCTL_KVGPU_GEM_SYNC, &s));
		CHECK(slot->cpu[0] == (uint32_t)i);
	}
	for (int i = 0; i < 8; i++)
		destroy(fd, &kept[i]);
	CHECK(ioctl(fd, DRM_IOCTL_KVGPU_GEM_CREATE, &c) && errno == EINVAL);
	c.size = 4096;
	c.flags = 0x80;
	CHECK(ioctl(fd, DRM_IOCTL_KVGPU_GEM_CREATE, &c) && errno == EINVAL);
	CHECK(create(fd, 4096, 0, &b));
	struct drm_kvgpu_gem_sync s = { b.handle, KVGPU_SYNC_READ, 4096, 1 };
	CHECK(ioctl(fd, DRM_IOCTL_KVGPU_GEM_SYNC, &s) && errno == EINVAL);
	s.handle = 77777;
	CHECK(ioctl(fd, DRM_IOCTL_KVGPU_GEM_SYNC, &s) && errno == ENOENT);
	destroy(fd, &b);
}

static void test_addresses(int fd, int other)
{
	struct buffer b, foreign;
	struct list l;
	uint32_t fence, bad;

	CHECK(create(fd, SCENE_BYTES, 0, &b));
	CHECK(create(other, SCENE_BYTES, 0, &foreign));
	const uint32_t base = (uint32_t)(b.address >> 6), end = base + SCENE_BYTES / 64, strange = (uint32_t)(foreign.address >> 6);

	scene(&l, &b);
	CHECK(submit(fd, &l, &fence, NULL) == 0);
	CHECK(wait_for(fd, fence, SECOND, NULL) == 0);

	static const struct { const char *name; uint32_t word; } places[] = {
		{ "color address", KVGPU_ST_COLOR_BASE }, { "depth address", KVGPU_ST_DEPTH_BASE }, { "texture address", KVGPU_ST_TEX0_BASE },
		{ "vertex address", KVGPU_ST_VERTEX_BASE }, { "index address", KVGPU_ST_INDEX_BASE },
	};
	for (unsigned int i = 0; i < sizeof(places) / sizeof(places[0]); i++) {
		refused(fd, &b, places[i].name, places[i].word, 0);
		refused(fd, &b, places[i].name, places[i].word, ~0u);
		refused(fd, &b, places[i].name, places[i].word, base - 1);
		refused(fd, &b, places[i].name, places[i].word, end);
		refused(fd, &b, places[i].name, places[i].word, end - 1);
		refused(fd, &b, places[i].name, places[i].word, strange);
	}
	refused(fd, &b, "color stride", KVGPU_ST_COLOR_STRIDE, 0xffffffc0);
	refused(fd, &b, "depth stride", KVGPU_ST_DEPTH_STRIDE, 0x10000);
	refused(fd, &b, "vertex count", KVGPU_ST_VERTEX_COUNT, 65536);
	refused(fd, &b, "vertex count 0", KVGPU_ST_VERTEX_COUNT, 0);
	refused(fd, &b, "texture size", KVGPU_ST_TEX0_SIZE, 4095 | 4095 << 12);
	refused(fd, &b, "texture levels", KVGPU_ST_TEX0_SIZE, 63 | 63 << 12 | 15u << 24);
	refused(fd, &b, "level offset", KVGPU_ST_TEX0_LEVEL + 3, 0xffffff);
	refused(fd, &b, "tile size", KVGPU_ST_TILE_SIZE, 648 | 64 << 16);
	refused(fd, &b, "cull mode", KVGPU_ST_RASTER, 3);
	/* Cube faces far apart. */
	scene(&l, &b);
	l.count -= 4;
	set1(&l, KVGPU_ST_TEX0_MODE, 1u << KVGPU_TEX0_MODE_CUBE_SHIFT);
	set1(&l, KVGPU_ST_TEX0_FACE, 0x100000);
	bad = l.count;
	put(&l, KVGPU_PKT_DRAW | 36);
	uint32_t at;
	CHECK(submit(fd, &l, NULL, &at) == EINVAL && at == bad);

	/* Packets. */
	static const uint32_t wrong[] = { 0x0a000000, 0xff000000, KVGPU_PKT_FENCE, KVGPU_PKT_SET, KVGPU_PKT_SET | 127 << 12 | 2, KVGPU_PKT_SET | 5,
		KVGPU_PKT_LUT, KVGPU_PKT_LUT | 3u << 22 | 257, KVGPU_PKT_CALL | 4 };
	for (unsigned int i = 0; i < sizeof(wrong) / sizeof(wrong[0]); i++) {
		scene(&l, &b);
		put(&l, wrong[i]);
		put(&l, 0);
		put(&l, 0);
		CHECK(submit(fd, &l, NULL, NULL) == EINVAL);
	}
	l.count = 0;
	CHECK(submit(fd, &l, NULL, NULL) == EINVAL);
	struct drm_kvgpu_submit s = { .words = 4096, .count = 16 };
	CHECK(ioctl(fd, DRM_IOCTL_KVGPU_SUBMIT, &s) && errno == EFAULT);

	/* Called lists: read from the buffer, checked like the others. */
	scene(&l, &b);
	uint32_t *called = b.cpu + SCENE_BYTES / 8;
	memcpy(called, l.words, l.count * 4);
	struct list call = { { KVGPU_PKT_CALL | l.count, base + SCENE_BYTES / 128 }, 2 };
	CHECK(submit(fd, &call, &fence, NULL) == 0);
	CHECK(wait_for(fd, fence, SECOND, NULL) == 0);
	called[l.count] = KVGPU_PKT_CALL | 1;
	called[l.count + 1] = base;
	call.words[0] = KVGPU_PKT_CALL | (l.count + 2);
	CHECK(submit(fd, &call, NULL, NULL) == EINVAL);
	call.words[0] = KVGPU_PKT_CALL | (SCENE_BYTES / 4);
	CHECK(submit(fd, &call, NULL, NULL) == E2BIG || errno == EINVAL);
	call.words[0] = KVGPU_PKT_CALL | l.count;
	call.words[1] = strange;
	CHECK(submit(fd, &call, NULL, NULL) == EINVAL);
	/* The buffer is gone, its address with it. */
	scene(&l, &b);
	destroy(fd, &b);
	CHECK(submit(fd, &l, NULL, NULL) == EINVAL);
	destroy(other, &foreign);
}

static void parameter(const char *name, int value)
{
	char path[80];
	FILE *f;

	snprintf(path, sizeof(path), "/sys/module/kvgpu/parameters/%s", name);
	f = fopen(path, "w");
	CHECK(f);
	if (f) {
		fprintf(f, "%d\n", value);
		fclose(f);
	}
}

static void test_recovery(int fd, int other)
{
	struct buffer b;
	struct list l;
	uint32_t fence, second, error;

	CHECK(create(fd, SCENE_BYTES, 0, &b));
	scene(&l, &b);
	parameter("job_timeout_ms", 200);
	parameter("fake_fault", 2);
	CHECK(submit(fd, &l, &fence, NULL) == 0);
	CHECK(wait_for(fd, fence, 5 * SECOND, &error) == EIO && error == KVGPU_ERR_BUS);
	CHECK(submit(fd, &l, &fence, NULL) == 0);
	CHECK(wait_for(fd, fence, 5 * SECOND, NULL) == 0);

	parameter("fake_fault", 1);
	CHECK(submit(fd, &l, &fence, NULL) == 0);
	CHECK(submit(fd, &l, &second, NULL) == 0);
	CHECK(wait_for(fd, fence, 0, NULL) == ETIME);
	CHECK(wait_for(fd, second, 5 * SECOND, &error) == EIO && error == KVGPU_ERR_TIMEOUT);
	CHECK(wait_for(fd, second, 5 * SECOND, NULL) == 0);	/* told once */
	CHECK(wait_for(other, second, SECOND, NULL) == 0);
	CHECK(wait_for(fd, second + 1000, SECOND, NULL) == EINVAL);
	CHECK(submit(fd, &l, &fence, NULL) == 0);
	CHECK(wait_for(fd, fence, 5 * SECOND, NULL) == 0);
	destroy(fd, &b);
	parameter("job_timeout_ms", 3000);
}

static void test_sharing(int fd, int other)
{
	struct buffer b;
	struct drm_prime_handle p = { .flags = DRM_CLOEXEC | DRM_RDWR };
	struct list l;
	uint32_t fence;

	CHECK(create(fd, SCENE_BYTES, 0, &b));
	scene(&l, &b);
	CHECK(submit(other, &l, NULL, NULL) == EINVAL);
	p.handle = b.handle;
	CHECK(!ioctl(fd, DRM_IOCTL_PRIME_HANDLE_TO_FD, &p));
	CHECK(!ioctl(other, DRM_IOCTL_PRIME_FD_TO_HANDLE, &p));
	struct drm_kvgpu_gem_info info = { .handle = p.handle };
	CHECK(!ioctl(other, DRM_IOCTL_KVGPU_GEM_INFO, &info));
	CHECK(info.address == b.address && info.size == b.size);
	CHECK(submit(other, &l, &fence, NULL) == 0);
	CHECK(wait_for(other, fence, SECOND, NULL) == 0);
	struct drm_gem_close c = { .handle = p.handle };
	CHECK(!ioctl(other, DRM_IOCTL_GEM_CLOSE, &c));
	CHECK(submit(other, &l, NULL, NULL) == EINVAL);
	close(p.fd);
	destroy(fd, &b);
}

/* Several clients at once, some of which leave without waiting. */
static void *client(void *arg)
{
	unsigned int seed = (unsigned int)(uintptr_t)arg;

	for (int round = 0; round < 6; round++) {
		const int fd = open_device();
		struct buffer b;
		struct list l;
		uint32_t fence = 0;

		CHECK(fd >= 0 && create(fd, SCENE_BYTES, 0, &b));
		scene(&l, &b);
		for (int i = 0; i < 300; i++) {
			CHECK(submit(fd, &l, &fence, NULL) == 0);
			if (rand_r(&seed) % 16 == 0)
				CHECK(wait_for(fd, fence, 10 * SECOND, NULL) == 0);
		}
		if (round & 1)
			CHECK(wait_for(fd, fence, 10 * SECOND, NULL) == 0);
		munmap(b.cpu, b.size);
		close(fd);
	}
	return NULL;
}

static void test_clients(void)
{
	pthread_t threads[4];

	parameter("fake_delay_us", 20);
	for (uintptr_t i = 0; i < 4; i++)
		CHECK(!pthread_create(&threads[i], NULL, client, (void *)(i + 1)));
	for (int i = 0; i < 4; i++)
		pthread_join(threads[i], NULL);
	parameter("fake_delay_us", 0);
}

static void test_long_lists(int fd)
{
	const uint32_t count = 200000;
	uint32_t *words = calloc(count + 100000, 4), fence;
	struct drm_kvgpu_submit s = { .words = (uintptr_t)words, .count = count };

	for (uint32_t i = 0; i < count; i += 4000)
		words[i] = KVGPU_PKT_NOP | 3999;
	for (int i = 0; i < 40; i++) {	/* more than the pool holds */
		CHECK(!ioctl(fd, DRM_IOCTL_KVGPU_SUBMIT, &s));
		fence = s.fence;
	}
	CHECK(wait_for(fd, fence, 10 * SECOND, NULL) == 0);
	s.count = count + 100000;
	CHECK(ioctl(fd, DRM_IOCTL_KVGPU_SUBMIT, &s) && errno == E2BIG);
	free(words);
}

static void test_removal(int fd)
{
	struct drm_kvgpu_counters c = { 0 };
	struct buffer b;
	struct list l;
	FILE *f;

	CHECK(!ioctl(fd, DRM_IOCTL_KVGPU_COUNTERS, &c));
	CHECK(create(fd, SCENE_BYTES, 0, &b));
	scene(&l, &b);
	parameter("fake_fault", 3);
	CHECK(submit(fd, &l, NULL, NULL) == 0);
	f = fopen("/sys/bus/platform/drivers/kvgpu/unbind", "w");
	CHECK(f && fputs("kvgpu", f) >= 0);
	if (f)
		CHECK(!fclose(f));
	CHECK(submit(fd, &l, NULL, NULL) == ENODEV);
	munmap(b.cpu, b.size);
}

int main(void)
{
	const int fd = open_device(), other = open_device();

	if (fd < 0 || other < 0) {
		printf("no fake kvgpu device\n");
		return 1;
	}
	printf("buffers\n");
	test_buffers(fd);
	printf("addresses and packets\n");
	test_addresses(fd, other);
	printf("errors and timeouts\n");
	test_recovery(fd, other);
	printf("shared buffers\n");
	test_sharing(fd, other);
	printf("long lists\n");
	test_long_lists(fd);
	printf("several clients\n");
	test_clients();
	printf("removal with an open file\n");
	test_removal(fd);
	close(fd);
	close(other);
	printf(failures ? "%d FAILURES\n" : "all tests passed\n", failures);
	return failures != 0;
}
