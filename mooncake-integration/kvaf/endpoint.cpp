// SPDX-License-Identifier: Apache-2.0
#include "endpoint.h"

#include <unordered_map>
#include <utility>
#include "tent/kvaf_bridge.h"

namespace kvaf::offload {
namespace {
// The SDK supplies the URMA primitives only. The transport owns them and
// tracks the selected HBM registration for the full lifetime of a connection.
class Endpoint final : public Backend {
    std::unique_ptr<Backend> urma_;
    const uint64_t base_, bytes_;
    std::unordered_map<uint64_t, MemoryDesc> sources_;
    uint64_t selected_ = 0;
    bool unresolved_ = false;

   public:
    Endpoint(std::unique_ptr<Backend> urma, uint64_t base, uint64_t bytes)
        : urma_(std::move(urma)), base_(base), bytes_(bytes) {}

    Status Allocate(uint64_t, MemoryDesc*) override {
        return Status::InvalidState("Mooncake borrows caller-owned DDR");
    }

    Status Open(const ConnectionDesc& peer, const MemoryDesc& source,
                ConnectionDesc* local) override {
        if (selected_ || unresolved_)
            return Status::InvalidState("already open");
        auto s = urma_->Open(peer, source, local);
        if (s.ok()) {
            sources_.emplace(1, source);
            selected_ = 1;
        }
        return s;
    }

    Status AddSource(uint64_t id, const MemoryDesc& source) override {
        if (unresolved_) return Status::InDoubt("READ unresolved");
        auto s = urma_->AddSource(id, source);
        if (s.ok()) sources_[id] = source;
        return s;
    }

    Status SelectSource(uint64_t id) override {
        if (unresolved_) return Status::InDoubt("READ unresolved");
        if (!sources_.count(id))
            return Status::InvalidArgument("unknown HBM registration");
        auto s = urma_->SelectSource(id);
        if (s.ok()) selected_ = id;
        return s;
    }

    Status Read(const std::vector<Span>& spans) override {
        if (unresolved_) return Status::InDoubt("READ unresolved");
        const auto it = sources_.find(selected_);
        if (it == sources_.end() ||
            !ValidateSpans(spans, it->second.bytes, bytes_))
            return Status::InvalidArgument(
                "invalid READ range or missing source");
        std::vector<mc_kvaf_span> plan;
        plan.reserve(spans.size());
        for (const auto& s : spans)
            plan.push_back({s.source, s.destination, s.bytes});

        // Internal ABI trampoline. No caller-supplied I/O function or K
        // service.
        struct Call {
            Backend& provider;
            const std::vector<Span>& batch;
            Status result;
        } call{*urma_, spans, Status::Internal("TENT rejected READ")};
        auto post = [](void* ctx, const mc_kvaf_span*,
                       uint32_t) noexcept -> int {
            auto& call = *static_cast<Call*>(ctx);
            try {
                call.result = call.provider.Read(call.batch);
                if (call.result.ok()) return MC_KVAF_DONE;
                return call.result.code() == StatusCode::kInDoubt
                           ? MC_KVAF_IN_DOUBT
                           : MC_KVAF_FAILED;
            } catch (...) {
                return MC_KVAF_IN_DOUBT;
            }
        };
        const auto& mr = it->second;
        const int rc = mc_kvaf_read_v1(mr.base, mr.bytes, base_, bytes_,
                                       plan.data(), plan.size(), post, &call);
        if (rc == MC_KVAF_DONE && call.result.ok()) return call.result;
        if (rc == MC_KVAF_FAILED && !call.result.ok()) return call.result;
        unresolved_ = true;
        return Status::InDoubt("retain HBM and DDR until READ is resolved");
    }

    Status Probe(const std::vector<Span>& spans) override {
        if (unresolved_) return Status::InDoubt("READ unresolved");
        return urma_->Probe(spans);
    }
    Status ProbeToScratch(uint64_t offset, uint64_t bytes,
                          uint64_t* hash) override {
        if (unresolved_) return Status::InDoubt("READ unresolved");
        return urma_->ProbeToScratch(offset, bytes, hash);
    }
    uint64_t Checksum(const std::vector<Span>& spans) const override {
        return urma_->Checksum(spans);
    }
    Status ReleaseSource() override {
        if (unresolved_) return Status::InDoubt("READ unresolved");
        auto s = urma_->ReleaseSource();
        if (s.ok()) {
            sources_.clear();
            selected_ = 0;
        }
        return s;
    }
    Status Close() override {
        if (unresolved_) return Status::InDoubt("READ unresolved");
        auto s = urma_->Close();
        if (s.ok()) {
            sources_.clear();
            selected_ = 0;
        }
        return s;
    }
};
}  // namespace

std::unique_ptr<Backend> CreateMooncakeUrmaBackend(
    urma_context_t* context, void* memory, uint64_t bytes, uint32_t token,
    std::shared_ptr<void> lease, std::shared_ptr<UrmaDestination> destination) {
    const auto base = reinterpret_cast<uintptr_t>(memory);
    if (!context || !base || !bytes || bytes > UINT64_MAX - base || !token ||
        !lease)
        return nullptr;
    auto provider =
        CreateBorrowedUrmaBackend(context, memory, bytes, token,
                                  std::move(lease), std::move(destination));
    if (!provider) return nullptr;
    return std::make_unique<Endpoint>(std::move(provider), base, bytes);
}
}  // namespace kvaf::offload
