// SPDX-License-Identifier: Apache-2.0
#include "../endpoint.h"
#include "tent/kvaf_bridge.h"

#include <array>
#include <cassert>

namespace {
uint64_t source_base, destination_base;
int posts = 0;
bool uncertain = false;
bool reject = false;
}  // namespace

// Replace the two hardware boundaries, not the endpoint under test.
extern "C" int mc_kvaf_read_v1(uint64_t src, uint64_t, uint64_t dst, uint64_t,
                               const mc_kvaf_span* spans, uint32_t count,
                               mc_kvaf_read_fn fn, void* ctx) {
    assert(src == source_base && dst == destination_base);
    if (reject) return MC_KVAF_FAILED;
    return fn(ctx, spans, count);
}
namespace kvaf::offload {
struct FakeProvider : Backend {
    std::shared_ptr<void> lease;
    Status Allocate(uint64_t, MemoryDesc*) override { std::abort(); }
    Status Open(const ConnectionDesc&, const MemoryDesc&,
                ConnectionDesc*) override {
        return Status::OK();
    }
    Status AddSource(uint64_t, const MemoryDesc&) override {
        return Status::OK();
    }
    Status SelectSource(uint64_t) override { return Status::OK(); }
    Status Read(const std::vector<Span>& spans) override {
        ++posts;
        if (uncertain) return Status::InDoubt("pending");
        for (const auto& s : spans)
            std::memcpy(
                reinterpret_cast<void*>(destination_base + s.destination),
                reinterpret_cast<void*>(source_base + s.source), s.bytes);
        return Status::OK();
    }
    Status ReleaseSource() override { return Status::OK(); }
    Status Close() override { return Status::OK(); }
    uint64_t Checksum(const std::vector<Span>&) const override { return 0; }
};
std::unique_ptr<Backend> CreateBorrowedUrmaBackend(
    urma_context_t*, void*, uint64_t, uint32_t, std::shared_ptr<void> lease,
    std::shared_ptr<UrmaDestination>) {
    auto b = std::make_unique<FakeProvider>();
    b->lease = std::move(lease);
    return b;
}
}  // namespace kvaf::offload

int main() {
    using namespace kvaf::offload;
    urma_context_t ctx{};
    auto dst = std::make_shared<std::array<char, 8>>();
    destination_base = reinterpret_cast<uintptr_t>(dst->data());
    assert(!CreateMooncakeUrmaBackend(&ctx, dst->data(), dst->size(), 1, {}));
    auto ep = CreateMooncakeUrmaBackend(&ctx, dst->data(), dst->size(), 1, dst);
    assert(ep && dst.use_count() == 2);
    const char a[] = "abcd", b[] = "xy";
    source_base = reinterpret_cast<uintptr_t>(a);
    ConnectionDesc conn{};
    assert(!ep->Read({{0, 0, 1}}).ok());
    assert(ep->Open({}, {source_base, 4}, &conn).ok());
    assert(!ep->Read({{0, 7, 2}}).ok());
    assert(!ep->Read({{0, 1, 2}, {2, 2, 2}}).ok());
    reject = true;
    assert(!ep->Read({{0, 1, 2}}).ok() && posts == 0);
    reject = false;
    assert(ep->Read({{2, 1, 2}, {0, 5, 2}}).ok());
    assert(std::memcmp(dst->data(), "\0cd\0\0ab\0", 8) == 0);
    assert(!ep->SelectSource(2).ok());
    source_base = reinterpret_cast<uintptr_t>(b);
    assert(ep->AddSource(2, {source_base, 2}).ok() && ep->SelectSource(2).ok());
    assert(!ep->Read({{1, 2, 2}}).ok());
    assert(ep->Read({{0, 0, 2}}).ok() && (*dst)[0] == 'x' && posts == 2);
    uncertain = true;
    assert(ep->Read({{0, 0, 1}}).code() == kvaf::StatusCode::kInDoubt);
    assert(!ep->Read({{0, 0, 1}}).ok() && posts == 3);
    assert(!ep->SelectSource(1).ok() && !ep->Close().ok() &&
           !ep->ReleaseSource().ok());
}
