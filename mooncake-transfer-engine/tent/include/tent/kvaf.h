// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <limits>
#include <utility>
#include <vector>

#include "tent/common/types.h"

namespace mooncake::tent {

// The KVAF registration handshake owns these regions. No addresses or callback
// pointers are imported from other TENT peers. Offsets are relative to the MRs.
struct KvafSpan {
    uint64_t source, destination, bytes;
};

enum class KvafResult { Done, Failed, InDoubt };

struct KvafRegion {
    uint64_t hbm, hbm_bytes, ddr, ddr_bytes;
    std::function<KvafResult(const std::vector<KvafSpan>&)> read;

    bool valid() const {
        return read && hbm && ddr && hbm_bytes && ddr_bytes &&
               hbm_bytes <= UINT64_MAX - hbm && ddr_bytes <= UINT64_MAX - ddr;
    }
};

// KVRP v8 permits at most 4096 non-overlapping destinations. Validate the
// entire sub-batch before invoking the callback. Never dereference HBM here.
inline bool planKvafRead(const KvafRegion& region, SegmentID peer,
                         const std::vector<Request>& requests,
                         std::vector<KvafSpan>& spans) {
    if (!region.valid() || !peer || requests.empty() || requests.size() > 4096)
        return false;
    std::vector<KvafSpan> plan;
    std::vector<std::pair<uint64_t, uint64_t>> ranges;
    plan.reserve(requests.size());
    ranges.reserve(requests.size());
    for (const auto& r : requests) {
        auto dst = reinterpret_cast<uintptr_t>(r.source);
        if (r.target_id != peer || r.opcode != Request::READ ||
            r.transport_hint != KVAF || r.producer_event || !r.length ||
            r.target_offset < region.hbm || dst < region.ddr ||
            r.length > region.hbm_bytes || r.length > region.ddr_bytes ||
            r.target_offset - region.hbm > region.hbm_bytes - r.length ||
            dst - region.ddr > region.ddr_bytes - r.length)
            return false;
        plan.push_back(
            {r.target_offset - region.hbm, dst - region.ddr, r.length});
        ranges.emplace_back(dst, dst + r.length);
    }
    std::sort(ranges.begin(), ranges.end());
    for (size_t i = 1; i < ranges.size(); ++i)
        if (ranges[i].first < ranges[i - 1].second) return false;
    spans.swap(plan);
    return true;
}
}  // namespace mooncake::tent
