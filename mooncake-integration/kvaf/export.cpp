// SPDX-License-Identifier: Apache-2.0
#include "demo.h"
#include "hbm_exporter.h"
#include <vector>

int main(int argc, char** argv) try {
    using namespace demo;
    using kvaf::offload::ConnectionDesc;
    const int out = controlOutput();
    check(argc == 3, "kvaf_export DEVICE_ID NPU_EID_HEX");
    const int device = std::stoi(argv[1]);
    auto receiver = receive<ConnectionDesc>();
    check(receiver.token != 0, "missing transport token");
    check(aclInit(nullptr) == ACL_SUCCESS, "aclInit");
    check(aclrtSetDevice(device) == ACL_SUCCESS, "aclrtSetDevice");
    aclrtStream stream{};
    check(aclrtCreateStream(&stream) == ACL_SUCCESS, "aclrtCreateStream");
    void* hbm = nullptr;
    check(aclrtMalloc(&hbm, bytes, ACL_MEM_MALLOC_NORMAL_ONLY) == ACL_SUCCESS,
          "aclrtMalloc");
    std::vector<unsigned char> data(bytes);
    for (size_t i = 0; i < bytes; ++i) data[i] = pattern(i);
    check(aclrtMemcpy(hbm, bytes, data.data(), bytes,
                      ACL_MEMCPY_HOST_TO_DEVICE) == ACL_SUCCESS,
          "copy test pattern to HBM");
    kvaf::detail::Exporter tx;
    check(tx.Open({hbm, bytes, kvaf::DeviceKind::kNpu}, argv[2], receiver));
    send(out, tx.connection);
    send(out, tx.descriptor);
    check(tx.Bind(receive<ConnectionDesc>()));
    check(tx.Ready(stream));
    send(out, ready);
    check(receive<uint32_t>() == done, "receiver did not retire the source");
    check(tx.Close());
    check(aclrtFree(hbm) == ACL_SUCCESS, "aclrtFree");
    check(aclrtDestroyStream(stream) == ACL_SUCCESS, "aclrtDestroyStream");
    check(aclrtResetDevice(device) == ACL_SUCCESS, "aclrtResetDevice");
    check(aclFinalize() == ACL_SUCCESS, "aclFinalize");
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "producer failed: %s\n", e.what());
    return 1;
}
