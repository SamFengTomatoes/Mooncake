// SPDX-License-Identifier: Apache-2.0
#include "tent/kvaf_bridge.h"

#include <atomic>
#include <cstdio>

#include "tent/common/config.h"
#include "tent/kvaf.h"
#include "tent/transfer_engine.h"

namespace {
using namespace mooncake::tent;

std::shared_ptr<Config> kConfig() {
    auto c = std::make_shared<Config>();
    c->set("transports/kvaf/enable", true);
    c->set("rpc_server_hostname", std::string("127.0.0.1"));
    c->set("merge_requests", false);
    c->set("enable_runtime_queue", false);
    c->set("enable_progress_worker", false);
    for (const char* name :
         {"rdma", "tcp", "io_uring", "ascend_direct", "fabric"})
        c->set(std::string("transports/") + name + "/enable", false);
    return c;
}

struct ScopedRead {
    TransferEngine& engine;
    SegmentID peer = 0;
    BatchID batch = 0;
    ~ScopedRead() {
        if (batch && !engine.freeBatch(batch).ok())
            std::fprintf(stderr, "KVAF: freeBatch failed\n");
        if (peer && !engine.closeSegment(peer).ok())
            std::fprintf(stderr, "KVAF: closeSegment failed\n");
    }
};

struct Invocation {
    mc_kvaf_read_fn read;
    void* context;
    std::vector<mc_kvaf_span> expected;
    bool called = false;
    int result = MC_KVAF_IN_DOUBT;

    KvafResult invoke(const std::vector<KvafSpan>& plan) {
        // The endpoint supplied one indivisible READ plan. Refuse partial,
        // reordered or duplicated submissions before posting a single WQE.
        if (called || plan.size() != expected.size()) return KvafResult::Failed;
        for (size_t i = 0; i < plan.size(); ++i) {
            if (plan[i].source != expected[i].source ||
                plan[i].destination != expected[i].destination ||
                plan[i].bytes != expected[i].bytes)
                return KvafResult::Failed;
        }
        called = true;
        result =
            read(context, expected.data(), static_cast<uint32_t>(plan.size()));
        if (result == MC_KVAF_DONE) return KvafResult::Done;
        if (result == MC_KVAF_FAILED) return KvafResult::Failed;
        return KvafResult::InDoubt;
    }
};
}  // namespace

extern "C" int mc_kvaf_read_v1(uint64_t hbm, uint64_t hbm_bytes, uint64_t ddr,
                               uint64_t ddr_bytes, const mc_kvaf_span* spans,
                               uint32_t count, mc_kvaf_read_fn read,
                               void* context) {
    using namespace mooncake::tent;
    if (!read || !spans || !count || count > 4096) return MC_KVAF_FAILED;
    try {
        static TransferEngine engine(kConfig());
        if (!engine.available()) return MC_KVAF_FAILED;
        auto call = std::make_shared<Invocation>();
        call->read = read;
        call->context = context;
        call->expected.assign(spans, spans + count);
        auto region = std::make_shared<KvafRegion>(KvafRegion{
            hbm, hbm_bytes, ddr, ddr_bytes,
            [call](const auto& plan) { return call->invoke(plan); }});
        ScopedRead scoped{engine};
        if (!engine.bindKvafRegion(scoped.peer, region).ok())
            return MC_KVAF_FAILED;
        std::vector<Request> requests(count);
        uint64_t bytes = 0;
        for (size_t i = 0; i < count; ++i) {
            const auto& s = spans[i];
            if (!s.bytes || s.bytes > hbm_bytes || s.bytes > ddr_bytes ||
                s.source > hbm_bytes - s.bytes ||
                s.destination > ddr_bytes - s.bytes)
                return MC_KVAF_FAILED;
            auto& r = requests[i];
            r.opcode = Request::READ;
            r.source = reinterpret_cast<void*>(ddr + s.destination);
            r.target_id = scoped.peer;
            r.target_offset = hbm + s.source;
            r.length = s.bytes;
            r.transport_hint = KVAF;
            bytes += s.bytes;
        }
        scoped.batch = engine.allocateBatch(count);
        if (!scoped.batch) return MC_KVAF_FAILED;
        auto submitted = engine.submitTransfer(scoped.batch, requests);
        if (!submitted.ok()) {
            std::fprintf(stderr, "KVAF: submit failed: %s\n",
                         submitted.ToString().c_str());
            return call->called ? MC_KVAF_IN_DOUBT : MC_KVAF_FAILED;
        }
        TransferStatus status{};
        if (!engine.getTransferStatus(scoped.batch, status).ok())
            return MC_KVAF_IN_DOUBT;
        if (!call->called || call->result == MC_KVAF_FAILED)
            return MC_KVAF_FAILED;
        if (status.s != COMPLETED || call->result != MC_KVAF_DONE)
            return MC_KVAF_IN_DOUBT;
        static std::atomic<uint64_t> completions{0};
        if ((completions.fetch_add(1, std::memory_order_relaxed) % 1024) == 0)
            std::fprintf(stderr,
                         "MC_KVAF_READ_DONE direction=d2rh backend=tent_kvaf "
                         "spans=%u bytes=%llu\n",
                         count, static_cast<unsigned long long>(bytes));
        return MC_KVAF_DONE;
    } catch (...) {
        std::fprintf(stderr,
                     "KVAF: exception during TENT READ, retain region\n");
        return MC_KVAF_IN_DOUBT;
    }
}
