// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "tent/kvaf.h"
#include "tent/runtime/transport.h"

namespace mooncake::tent {

// A synchronous READ must finish on the submitting thread. No extra queue
// may retain borrowed local or remote addresses after this call.
class KvafTransport final : public Transport {
    struct Batch final : SubBatch {
        explicit Batch(size_t n) : limit(n) { results.reserve(n); }
        size_t size() const override { return results.size(); }
        size_t limit;
        std::vector<TransferStatus> results;
    };

    std::shared_ptr<ControlService> control_;

   public:
    const char* getName() const override { return "kvaf"; }

    Status install(std::string&, std::shared_ptr<ControlService> metadata,
                   std::shared_ptr<Topology>,
                   std::shared_ptr<Config>) override {
        control_ = std::move(metadata);
        caps.dram_to_gpu = true;  // K local DDR, P remote HBM
        return Status::OK();
    }

    Status allocateSubBatch(SubBatchRef& batch, size_t size) override {
        // TENT returns this opaque handle through freeSubBatch.
        batch = std::make_unique<Batch>(size).release();
        return Status::OK();
    }

    Status freeSubBatch(SubBatchRef batch) override {
        std::unique_ptr<SubBatch> release(batch);
        return Status::OK();
    }

    Status submitTransferTasks(SubBatchRef batch,
                               const std::vector<Request>& requests) override {
        auto* b = static_cast<Batch*>(batch);
        if (!b || requests.empty() || requests.size() > b->limit - b->size())
            return Status::InvalidArgument("invalid KVAF sub-batch");
        auto peer = requests.front().target_id;
        auto region = control_->segmentManager().kvafRegion(peer);
        std::vector<KvafSpan> spans;
        if (!region || !planKvafRead(*region, peer, requests, spans))
            return Status::InvalidArgument(
                "KVAF requires a bound CPU Pull READ");
        KvafResult result = KvafResult::InDoubt;
        try {
            result = region->read(spans);
        } catch (...) {
            LOG(ERROR) << "KVAF READ completion unknown, peer=" << peer;
        }
        // An accepted prefix must never be retried as a submission failure.
        const auto state = result == KvafResult::Done     ? COMPLETED
                           : result == KvafResult::Failed ? FAILED
                                                          : TIMEOUT;
        for (const auto& r : requests)
            b->results.push_back({state, state == COMPLETED ? r.length : 0});
        return Status::OK();
    }

    Status getTransferStatus(SubBatchRef batch, int task_id,
                             TransferStatus& status) override {
        auto* b = static_cast<Batch*>(batch);
        if (!b || task_id < 0 || static_cast<size_t>(task_id) >= b->size())
            return Status::InvalidArgument("invalid KVAF task id");
        status = b->results[task_id];
        return Status::OK();
    }
};
}  // namespace mooncake::tent
