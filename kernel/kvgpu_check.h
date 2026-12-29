/* SPDX-License-Identifier: GPL-2.0-only */
/* Command list validation. Also built in user space by the tests. */
#ifndef KVGPU_CHECK_H
#define KVGPU_CHECK_H

#ifdef __KERNEL__
#include <linux/types.h>
#else
#include <stdbool.h>
#include <stdint.h>
typedef uint32_t u32;
typedef uint64_t u64;
#endif
#include "kvgpu_regs.h"

/* What a client has set up on the GPU, needed after another one used it. */
struct kvgpu_state {
	u32 word[KVGPU_STATE_WORDS];
	u32 lut[4][1024];
};

struct kvgpu_check {
	struct kvgpu_state *state;	/* before the list, changed along it */
	void *data;			/* for the two callbacks */
	/* Is [start, end) inside one buffer of the client? */
	bool (*range)(void *data, u64 start, u64 end, bool write);
	/* Copies a called list out of a buffer of the client. */
	bool (*fetch)(void *data, u64 address, u32 *to, u32 words);
	u32 *out;			/* the list for the GPU, calls written out */
	u32 room, used;			/* words */
	u32 at;				/* packet being looked at */
};

/* Words that the output needs at most, 0 if the list is broken. */
u64 kvgpu_check_size(const u32 *words, u32 count);
/* True if the list can only touch buffers of the client. */
bool kvgpu_check(struct kvgpu_check *c, const u32 *words, u32 count);

#endif
