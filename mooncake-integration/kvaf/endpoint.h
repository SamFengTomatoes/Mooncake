// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cpu_pull_urma.h"

namespace kvaf::offload {
// Borrow a caller-owned DDR range. The lease must also keep the URMA context
// alive. Pass an empty destination to register on Open, or reuse a shared MR.
// Serialize Open / AddSource / SelectSource / Read / Close on each endpoint.
std::unique_ptr<Backend> CreateMooncakeUrmaBackend(
    urma_context_t* context, void* memory, uint64_t bytes, uint32_t token,
    std::shared_ptr<void> lease,
    std::shared_ptr<UrmaDestination> destination = {});
}  // namespace kvaf::offload
