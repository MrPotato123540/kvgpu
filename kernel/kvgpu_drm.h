/* SPDX-License-Identifier: GPL-2.0-only WITH Linux-syscall-note */
/* Interface between the kvgpu driver and libkvgpu. */
#ifndef KVGPU_DRM_H
#define KVGPU_DRM_H

#if defined(__KERNEL__) || !defined(__has_include)
#include <drm/drm.h>
#elif __has_include(<drm/drm.h>)
#include <drm/drm.h>
#else
#include <libdrm/drm.h>		/* Debian: package libdrm-dev */
#endif

/*
 * GPU addresses are bus addresses: the board has no MMU between the GPU and
 * the memory. The driver therefore reads every command list and refuses it if
 * an address could leave the buffers of the caller.
 */
#define DRM_KVGPU_INFO		0x00
#define DRM_KVGPU_GEM_CREATE	0x01
#define DRM_KVGPU_GEM_INFO	0x02
#define DRM_KVGPU_GEM_SYNC	0x03
#define DRM_KVGPU_SUBMIT	0x04
#define DRM_KVGPU_WAIT		0x05
#define DRM_KVGPU_COUNTERS	0x06

struct drm_kvgpu_info {
	__u32 id;		/* register ID */
	__u32 version;		/* register VERSION */
	__u32 caps;		/* register CAPS */
	__u32 max_words;	/* longest list, with called lists written out */
	__u32 flags;		/* KVGPU_INFO_* */
	__u32 pad;
};
#define KVGPU_INFO_FAKE		0x1	/* no hardware, nothing is drawn */

#define KVGPU_GEM_CACHED	0x1	/* CPU cache on, needs GEM_SYNC */
struct drm_kvgpu_gem_create {
	__u64 size;		/* in: bytes, out: rounded up to whole pages */
	__u32 flags;		/* in: KVGPU_GEM_* */
	__u32 handle;		/* out */
	__u64 address;		/* out: for the GPU */
	__u64 mmap_offset;	/* out: for mmap() of the device file */
};

struct drm_kvgpu_gem_info {
	__u32 handle;		/* in */
	__u32 flags;		/* out: KVGPU_GEM_* */
	__u64 size;		/* out */
	__u64 address;		/* out */
	__u64 mmap_offset;	/* out */
};

#define KVGPU_SYNC_READ		0x1	/* before the CPU reads: waits for the GPU */
#define KVGPU_SYNC_WRITE	0x2	/* after the CPU has written */
struct drm_kvgpu_gem_sync {
	__u32 handle;
	__u32 flags;		/* one of KVGPU_SYNC_* */
	__u64 offset, size;	/* bytes */
};

/*
 * Runs a list of packets as in docs/SPEC.md. FENCE is refused, CALL may only
 * name lists in the caller's buffers; they are copied. State words and tables
 * stay as the last list of the same file left them.
 */
struct drm_kvgpu_submit {
	__u64 words;		/* pointer to __u32 */
	__u32 count;
	__u32 fence;		/* out: number of this job, never 0 */
	__u32 bad_word;		/* out, with EINVAL: the packet that was refused */
	__u32 pad;
};

struct drm_kvgpu_wait {
	__u32 fence;
	__u32 error;		/* out, with EIO: ERROR_CODE of the failed job */
	__u32 info;		/* out, with EIO: ERROR_INFO */
	__u32 failed;		/* out, with EIO: number of the failed job */
	__s64 timeout_ns;	/* relative, 0 only looks */
};

#define KVGPU_COUNTERS_CLEAR	0x1	/* after reading them */
#define KVGPU_COUNTERS		15	/* PERF_CYCLES to PERF_AXI_WRITE */
struct drm_kvgpu_counters {
	__u32 flags;
	__u32 values[KVGPU_COUNTERS];
};

#define DRM_IOCTL_KVGPU_INFO	   DRM_IOR(DRM_COMMAND_BASE + DRM_KVGPU_INFO, struct drm_kvgpu_info)
#define DRM_IOCTL_KVGPU_GEM_CREATE DRM_IOWR(DRM_COMMAND_BASE + DRM_KVGPU_GEM_CREATE, struct drm_kvgpu_gem_create)
#define DRM_IOCTL_KVGPU_GEM_INFO   DRM_IOWR(DRM_COMMAND_BASE + DRM_KVGPU_GEM_INFO, struct drm_kvgpu_gem_info)
#define DRM_IOCTL_KVGPU_GEM_SYNC   DRM_IOW(DRM_COMMAND_BASE + DRM_KVGPU_GEM_SYNC, struct drm_kvgpu_gem_sync)
#define DRM_IOCTL_KVGPU_SUBMIT	   DRM_IOWR(DRM_COMMAND_BASE + DRM_KVGPU_SUBMIT, struct drm_kvgpu_submit)
#define DRM_IOCTL_KVGPU_WAIT	   DRM_IOWR(DRM_COMMAND_BASE + DRM_KVGPU_WAIT, struct drm_kvgpu_wait)
#define DRM_IOCTL_KVGPU_COUNTERS   DRM_IOWR(DRM_COMMAND_BASE + DRM_KVGPU_COUNTERS, struct drm_kvgpu_counters)

#endif
