// src/hle/gsp.hpp
#ifndef FABSTYLE_HLE_GSP_HPP
#define FABSTYLE_HLE_GSP_HPP

#include <cstdint>
#include <memory>

#include "hle/service.hpp"

namespace fab::hle {

// Creates the emulated "gsp::Gpu" service object (GPU/PICA command submission,
// shared memory setup and VBlank interrupt delivery to registered clients).
std::shared_ptr<Service> make_gsp_gpu_service();

// Registers make_gsp_gpu_service() with the kernel's service manager under the
// name "gsp::Gpu". Idempotent: safe to call more than once.
void install_gsp_gpu();

// Host-side VBlank source (no guest thread is spawned). For every registered
// client it writes interrupt IDs 2 (VBlank0) and 3 (VBlank1) into the client's
// interrupt queue and signals its interrupt event. Acquires the kernel lock
// internally via with_kernel_lock, so callers must not hold it.
void gsp_vblank();

// Returns true when `handle` is the interrupt event of a registered GSP client.
bool gsp_is_interrupt_event(uint32_t handle);

// Test hook: clears all GSP state (registered clients, shared memory and the
// hardware register store). Intended for use between unit tests only.
void gsp_reset_for_tests();

}  // namespace fab::hle

#endif  // FABSTYLE_HLE_GSP_HPP
