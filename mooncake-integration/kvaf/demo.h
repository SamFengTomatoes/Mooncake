// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <type_traits>
#include <unistd.h>

#include "offload_protocol.h"
#include "status.h"

namespace demo {
// A trusted, dedicated full-duplex pipe carries only provider descriptors,
// readiness and retirement acknowledgments. Both peers use the same SDK ABI.
constexpr size_t bytes = 4 * 1024 * 1024;
constexpr size_t guard = 4096;
constexpr uint32_t ready = 0x4b560301;
constexpr uint32_t done = 0x4b560302;
inline unsigned char pattern(size_t i) {
    return (i * 31 + (i >> 9) + 19) & 255;
}

inline void check(bool ok, const char* msg) {
    if (!ok) throw std::runtime_error(msg);
}
inline void check(const kvaf::Status& s) {
    if (!s.ok()) throw std::runtime_error(s.message());
}
inline int controlOutput() {
    int out = dup(STDOUT_FILENO);
    check(out >= 0 && dup2(STDERR_FILENO, STDOUT_FILENO) >= 0, "control pipe");
    return out;
}
template <typename T>
void send(int fd, const T& msg) {
    static_assert(std::is_trivially_copyable_v<T>);
    for (size_t pos = 0; pos < sizeof(T);) {
        auto n = write(fd, reinterpret_cast<const char*>(&msg) + pos,
                       sizeof(T) - pos);
        if (n < 0 && errno == EINTR) continue;
        check(n > 0, "control write failed");
        pos += n;
    }
}
template <typename T>
T receive() {
    static_assert(std::is_trivially_copyable_v<T>);
    T msg{};
    for (size_t pos = 0; pos < sizeof(T);) {
        auto n = read(STDIN_FILENO, reinterpret_cast<char*>(&msg) + pos,
                      sizeof(T) - pos);
        if (n < 0 && errno == EINTR) continue;
        check(n > 0, "control channel closed");
        pos += n;
    }
    return msg;
}
}  // namespace demo
