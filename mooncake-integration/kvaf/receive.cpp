// SPDX-License-Identifier: Apache-2.0
#include "demo.h"
#include "endpoint.h"
#include <chrono>
#include <random>
#include <string>

int main(int argc, char** argv) try {
    using namespace demo;
    using namespace kvaf::offload;
    const int out = controlOutput();
    check(argc == 5,
          "kvaf_receive URMA_DEVICE EID_INDEX ITERATIONS tent|native");
    const int repeats = std::stoi(argv[3]);
    const std::string mode = argv[4];
    check(repeats > 0 && repeats <= 100000 &&
              (mode == "tent" || mode == "native"),
          "invalid iterations or backend");
    urma_init_attr_t init{};
    check(urma_init(&init) == URMA_SUCCESS, "urma_init");
    auto* device = urma_get_device_by_name(argv[1]);
    check(device != nullptr, "unknown URMA device");
    auto* ctx = urma_create_context(device, std::stoul(argv[2]));
    check(ctx != nullptr, "urma_create_context");
    const size_t capacity = bytes + 2 * guard;
    void* ddr = nullptr;
    check(posix_memalign(&ddr, guard, capacity) == 0, "allocate DDR");
    std::shared_ptr<void> lease(ddr, std::free);
    std::memset(ddr, 0xa5, capacity);
    ConnectionDesc hello{};
    std::memcpy(hello.eid, ctx->eid.raw, sizeof(hello.eid));
    std::random_device random;
    do {
        hello.token = random();
    } while (!hello.token);
    auto create =
        mode == "tent" ? CreateMooncakeUrmaBackend : CreateBorrowedUrmaBackend;
    auto rx = create(ctx, ddr, capacity, hello.token, lease, {});
    check(bool(rx), "create DDR endpoint");
    send(out, hello);
    auto peer = receive<ConnectionDesc>();
    auto mr = receive<MemoryDesc>();
    check(mr.bytes == bytes && mr.token == hello.token,
          "invalid HBM descriptor");
    ConnectionDesc local{};
    check(rx->Open(peer, mr, &local));
    send(out, local);
    check(receive<uint32_t>() == ready, "HBM producer not ready");
    // A real, two-span READ. Neither the guard pages nor the payload are sent
    // through the control pipe. Check every byte after every completion.
    const std::vector<Span> plan{{0, guard, bytes / 2},
                                 {bytes / 2, guard + bytes / 2, bytes / 2}};
    auto* p = static_cast<unsigned char*>(ddr);
    std::vector<double> us;
    for (int i = 0; i <= repeats; ++i) {
        std::memset(p + guard, 0, bytes);
        auto start = std::chrono::steady_clock::now();
        auto s = rx->Read(plan);
        if (s.code() == kvaf::StatusCode::kInDoubt) {
            std::fprintf(stderr,
                         "READ unresolved; holding both leases. Quiesce "
                         "devices before terminating.\n");
            for (;;) pause();
        }
        check(s);
        auto elapsed = std::chrono::steady_clock::now() - start;
        if (i)
            us.push_back(
                std::chrono::duration<double, std::micro>(elapsed).count());
        for (size_t j = 0; j < bytes; ++j)
            check(p[guard + j] == pattern(j), "payload mismatch");
        for (size_t j = 0; j < guard; ++j)
            check(p[j] == 0xa5 && p[guard + bytes + j] == 0xa5,
                  "guard modified");
    }
    check(rx->Close());
    rx.reset();
    send(out, done);
    lease.reset();
    check(urma_delete_context(ctx) == URMA_SUCCESS, "urma_delete_context");
    check(urma_uninit() == URMA_SUCCESS, "urma_uninit");
    std::sort(us.begin(), us.end());
    double median = (us[(us.size() - 1) / 2] + us[us.size() / 2]) / 2;
    std::fprintf(
        stderr,
        "D2RH_OK mode=%s bytes=%zu iterations=%d p50_us=%.3f GBps=%.3f\n",
        mode.c_str(), bytes, repeats, median, bytes / (median * 1000));
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "receiver failed: %s\n", e.what());
    return 1;
}
