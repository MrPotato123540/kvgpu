// SPDX-License-Identifier: Apache-2.0
// The RTL, translated by Verilator, behind the register interface of the
// software models: a memory with an AXI4 port and the AXI4-Lite accesses.
#ifndef KVGPU_RTL_GPU_H
#define KVGPU_RTL_GPU_H

#include "../model/gpu.h"

namespace kv {

struct RtlOptions
{
	int latency = 40;    // clocks from a read address to its first word
	int stall = 0;       // percent of clocks in which a channel waits
	uint32_t seed = 1;
	long limit = 20000000;  // clocks a register write may keep the GPU busy
};
extern RtlOptions rtl_options; // for the next GPU made; KVGPU_SIM_LATENCY and KVGPU_SIM_STALL set the defaults
extern long rtl_clocks;        // simulated so far, all GPUs

std::unique_ptr<Gpu> make_rtl_gpu(Memory& memory);

} // namespace kv
#endif
