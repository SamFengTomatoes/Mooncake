// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// No C++ objects cross the libtent_shared / KVAF compiler ABI boundary.
// Inputs and callback live through the synchronous call. The caller retains
// both registered regions until DMA retirement (also after an unknown result).
struct mc_kvaf_span {
    uint64_t source, destination, bytes;
};
enum mc_kvaf_result {
    MC_KVAF_DONE = 0,
    MC_KVAF_FAILED = 1,
    MC_KVAF_IN_DOUBT = 2
};
typedef int (*mc_kvaf_read_fn)(void*, const struct mc_kvaf_span*, uint32_t);
int mc_kvaf_read_v1(uint64_t hbm, uint64_t hbm_bytes, uint64_t ddr,
                    uint64_t ddr_bytes, const struct mc_kvaf_span* spans,
                    uint32_t count, mc_kvaf_read_fn read, void* context);

#ifdef __cplusplus
}
#endif
