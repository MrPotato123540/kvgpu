// SPDX-License-Identifier: Apache-2.0
// Helpers shared by the test benches.
#ifndef KVGPU_TB_H
#define KVGPU_TB_H

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <random>

#include "verilated.h"

namespace tb {

inline std::mt19937_64& engine() { static std::mt19937_64 e(12345); return e; }
inline uint64_t bits(int n) { return n >= 64 ? engine()() : engine()() & ((uint64_t(1) << n) - 1); }
inline int range(int lo, int hi) { return lo + static_cast<int>(engine()() % static_cast<uint64_t>(hi - lo + 1)); } // both included
inline bool chance(int percent) { return range(0, 99) < percent; }

// First argument: how many inputs, as "+count=N".
inline long count(int argc, char** argv, long standard)
{
	for(int i = 1; i < argc; ++i) if(sscanf(argv[i], "+count=%ld", &standard) == 1) break;
	return standard;
}

inline int errors = 0;
inline void check(bool ok, const char* what, long at)
{
	if(ok) return;
	if(++errors <= 10) fprintf(stderr, "difference: %s, input %ld\n", what, at);
}
inline int finish(const char* name, long inputs)
{
	printf("%s: %ld inputs, %d differences\n", name, inputs, errors);
	return errors ? 1 : 0;
}

} // namespace tb
#endif
