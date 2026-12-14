// SPDX-License-Identifier: Apache-2.0
// Standalone host test. No K service, KV allocator, URMA device or DMA.
#include "tent/kvaf.h"

#include <array>
#include <cassert>

using namespace mooncake::tent;

int main() {
    std::array<unsigned char, 256> local{};
    const auto base = reinterpret_cast<uintptr_t>(local.data());
    KvafRegion region{0x10000, 1024, base, local.size(),
                      [](const auto&) { return KvafResult::Done; }};
    Request r{};
    r.target_id = 1;
    r.opcode = Request::READ;
    r.transport_hint = KVAF;
    r.source = local.data() + 192;
    r.target_offset = region.hbm + 960;
    r.length = 64;
    std::vector<KvafSpan> plan;
    assert(planKvafRead(region, 1, {r}, plan));
    assert(plan.size() == 1 && plan[0].source == 960 &&
           plan[0].destination == 192 && plan[0].bytes == 64);
    assert(!planKvafRead(region, 2, {r}, plan));
    assert(!planKvafRead(region, 1, {r, r}, plan));
    assert(!planKvafRead(region, 1, {}, plan));
    assert(!planKvafRead(region, 1, std::vector<Request>(4097, r), plan));
    Request other = r;
    other.source = local.data() + 128;
    assert(planKvafRead(region, 1, {r, other}, plan));
    assert(plan.size() == 2 && plan[1].destination == 128);
    other.source = local.data() + 129;
    assert(!planKvafRead(region, 1, {r, other}, plan));
    assert(plan.size() == 2 && plan[1].destination == 128);
    other.source = local.data() + 193;
    assert(!planKvafRead(region, 1, {other}, plan));
    other = r;
    ++other.target_offset;
    assert(!planKvafRead(region, 1, {other}, plan));
    other = r;
    other.opcode = Request::WRITE;
    assert(!planKvafRead(region, 1, {other}, plan));
    other = r;
    other.producer_event = local.data();
    assert(!planKvafRead(region, 1, {other}, plan));
    other = r;
    other.transport_hint = UNSPEC;
    assert(!planKvafRead(region, 1, {other}, plan));
    region.ddr = UINT64_MAX - 1;
    assert(!region.valid());
}
