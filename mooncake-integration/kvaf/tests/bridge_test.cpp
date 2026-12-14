// SPDX-License-Identifier: Apache-2.0
// Real TENT (including transport selection and batch status), no URMA device.
#include <cassert>
#include <cstring>
#include "tent/kvaf_bridge.h"

struct FakeMemory {
    char hbm[8] = "1234567";
    char ddr[8]{};
    int result = MC_KVAF_DONE;
    unsigned submissions = 0;
};

int copyPlan(void* ctx, const mc_kvaf_span* spans, uint32_t n) {
    auto& m = *static_cast<FakeMemory*>(ctx);
    ++m.submissions;
    if (m.result == MC_KVAF_DONE) {
        for (uint32_t i = 0; i < n; ++i)
            std::memcpy(m.ddr + spans[i].destination, m.hbm + spans[i].source,
                        spans[i].bytes);
    }
    return m.result;
}

int main() {
    FakeMemory m;
    mc_kvaf_span ranges[] = {{2, 1, 2}, {0, 5, 2}};
    auto run = [&] {
        return mc_kvaf_read_v1(reinterpret_cast<uintptr_t>(m.hbm),
                               sizeof(m.hbm),
                               reinterpret_cast<uintptr_t>(m.ddr),
                               sizeof(m.ddr), ranges, 2, copyPlan, &m);
    };
    assert(run() == MC_KVAF_DONE && m.submissions == 1);
    assert(std::memcmp(m.ddr,
                       "\0"
                       "34"
                       "\0\0"
                       "12"
                       "\0",
                       8) == 0);
    ranges[1].destination = 2;
    assert(run() == MC_KVAF_FAILED && m.submissions == 1);
    ranges[1].destination = 5;
    m.result = MC_KVAF_FAILED;
    assert(run() == MC_KVAF_FAILED && m.submissions == 2);
    m.result = MC_KVAF_IN_DOUBT;
    assert(run() == MC_KVAF_IN_DOUBT && m.submissions == 3);
}
