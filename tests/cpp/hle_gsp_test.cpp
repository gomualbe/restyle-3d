#include "doctest/doctest.h"
#include <chrono>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <thread>
#include <vector>
#include "fabstyle/cpu_context.h"
#include "fabstyle/arm_exec.h"
#include "fabstyle/mem.h"
#include "hle/frame_counter.hpp"
#include "hle/gsp.hpp"
#include "hle/ipc.hpp"
#include "hle/service.hpp"
#include "runtime/kernel/handles.hpp"
#include "runtime/kernel/memory_mgr.hpp"
#include "runtime/kernel/objects.hpp"
#include "runtime/kernel/scheduler.hpp"
#include "runtime/kernel/svc.hpp"
#include "runtime/memory.hpp"

namespace {

constexpr std::uint32_t kTlsAddr = 0x1FF82000u;
constexpr std::uint32_t kGspShmAddr = 0x1FF83000u;
constexpr std::uint32_t kScratchAddr = 0x00104000u;

void gsp_test_setup() {
    fab::mem_init();

    if (!fab::mem_is_mapped(kTlsAddr)) {
        fab::mem_map(kTlsAddr, 0x1000u, true);
    }
    if (!fab::mem_is_mapped(kGspShmAddr)) {
        fab::mem_map(kGspShmAddr, 0x1000u, true);
    }
    if (!fab::mem_is_mapped(kScratchAddr)) {
        fab::mem_map(kScratchAddr, 0x1000u, true);
    }

    // Guest pages persist across tests: clear any interrupt-queue bytes a previous test left behind.
    for (uint32_t offset = 0; offset < 0x1000u; offset += 4u) {
        MEM_WRITE32(kGspShmAddr + offset, 0u);
        MEM_WRITE32(kScratchAddr + offset, 0u);
    }

    fab::kern::reset_objects_for_tests();
    fab::kern::reset_memory_for_tests();
    fab::kern::reset_svc_for_tests();
    fab::hle::reset_for_tests();
    fab::hle::gsp_reset_for_tests();
    fab::hle::install_gsp_gpu();

    fab::kern::set_log_sink(nullptr);
    fab::kern::g_trace_svc = false;
}

bool run_as_driver(std::function<void(fab::kern::KThread*)> body,
                   std::chrono::milliseconds limit) {
    fab::kern::Scheduler::get().reset_for_tests();
    auto promise = std::make_shared<std::promise<void>>();
    std::future<void> fut = promise->get_future();
    std::thread driver([body, promise]() {
        auto d = std::make_shared<fab::kern::KThread>();
        d->id = 0; d->priority = 0x3F; d->processor = 0;
        CPUContext ctx{};
        ctx.tls = kTlsAddr;
        d->ctx = ctx;
        d->mxcsr = 0x1F80u;
        fab::kern::Scheduler::get().adopt_current(d.get());
        body(d.get());
        fab::kern::Scheduler::get().exit_current();
        promise->set_value();
    });
    driver.detach();
    return fut.wait_for(limit) == std::future_status::ready;
}

std::uint32_t send_ipc(std::uint32_t port, std::uint32_t header, const std::vector<std::uint32_t>& normal, const std::vector<std::uint32_t>& trans) {
    const std::uint32_t base = kTlsAddr + 0x80u;
    MEM_WRITE32(base, header);
    for (std::size_t i = 0; i < normal.size(); ++i) { MEM_WRITE32(base + 4u * (1u + static_cast<std::uint32_t>(i)), normal[i]); }
    const std::uint32_t trans_base = base + 4u * (1u + static_cast<std::uint32_t>(normal.size()));
    for (std::size_t i = 0; i < trans.size(); ++i) { MEM_WRITE32(trans_base + 4u * static_cast<std::uint32_t>(i), trans[i]); }
    return fab::hle::ipc_request(port);
}

std::uint32_t resp_word(std::uint32_t index) {
    return MEM_READ32(kTlsAddr + 0x80u + 4u * index);
}

} // namespace

TEST_CASE("frame counter reaches N only with consecutive same-thread waits") {
    fab::hle::FrameCounter fc(3);
    CHECK(fc.target() == 3U);
    CHECK(fc.count() == 0U);

    CHECK_FALSE(fc.on_gsp_wait_wake(1, 0x100));
    CHECK(fc.count() == 1U);
    CHECK(fc.thread_id() == 1U);
    CHECK(fc.last_pc() == 0x100U);

    CHECK_FALSE(fc.on_gsp_wait_wake(1, 0x104));
    CHECK(fc.count() == 2U);
    CHECK(fc.thread_id() == 1U);
    CHECK(fc.last_pc() == 0x104U);

    CHECK(fc.on_gsp_wait_wake(1, 0x108));
    CHECK(fc.count() == 3U);
    CHECK(fc.thread_id() == 1U);
    CHECK(fc.last_pc() == 0x108U);

    fab::hle::FrameCounter fc2(3);
    CHECK_FALSE(fc2.on_gsp_wait_wake(1, 0x100));
    CHECK(fc2.count() == 1U);
    CHECK(fc2.thread_id() == 1U);

    CHECK_FALSE(fc2.on_gsp_wait_wake(2, 0x200));
    CHECK(fc2.count() == 1U);
    CHECK(fc2.thread_id() == 2U);
    CHECK(fc2.last_pc() == 0x200U);

    CHECK_FALSE(fc2.on_gsp_wait_wake(2, 0x204));
    CHECK(fc2.count() == 2U);
    CHECK(fc2.thread_id() == 2U);

    CHECK_FALSE(fc2.on_gsp_wait_wake(1, 0x100));
    CHECK(fc2.count() == 1U);
    CHECK(fc2.thread_id() == 1U);

    CHECK_FALSE(fc2.on_gsp_wait_wake(1, 0x100));
    CHECK(fc2.count() == 2U);
    CHECK(fc2.thread_id() == 1U);

    CHECK(fc2.on_gsp_wait_wake(1, 0x100));
    CHECK(fc2.count() == 3U);
    CHECK(fc2.last_pc() == 0x100U);
}

TEST_CASE("gsp RegisterInterruptRelayQueue returns first-init code thread index 0 and shared memory handle") {
    gsp_test_setup();

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("gsp::Gpu", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        auto ev = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::OneShot);
        uint32_t h_ev = fab::kern::process_handle_table().add(ev);

        send_ipc(port, 0x00130042u, {0u}, {0u, h_ev});

        CHECK(resp_word(1) == 0x2A07519Eu); // first-init code
        CHECK(resp_word(2) == 0u);          // thread index

        uint32_t h_shm = resp_word(4);      // copy handle after translate descriptor at word 3
        CHECK(static_cast<bool>(std::dynamic_pointer_cast<fab::kern::KSharedMemory>(
            fab::kern::process_handle_table().get(h_shm))));
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
}

TEST_CASE("gsp vblank writes IDs 2 and 3 into the client queue and signals its event") {
    gsp_test_setup();
    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("gsp::Gpu", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        auto ev = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::Sticky);
        uint32_t h_ev = fab::kern::process_handle_table().add(ev);
        send_ipc(port, 0x00130042u, {0u}, {0u, h_ev});

        auto shm = std::dynamic_pointer_cast<fab::kern::KSharedMemory>(
            fab::kern::process_handle_table().get(resp_word(4)));
        REQUIRE(static_cast<bool>(shm));
        shm->set_guest_addr(kGspShmAddr);

        CHECK_FALSE(ev->signaled());
        fab::hle::gsp_vblank();

        CHECK(MEM_READ8(kGspShmAddr + 0x01u) == 2u); // byte1 = count
        CHECK(MEM_READ8(kGspShmAddr + 0x0Cu) == 2u); // first ID at offset 0xC
        CHECK(MEM_READ8(kGspShmAddr + 0x0Du) == 3u); // second ID
        CHECK(ev->signaled());
    }, std::chrono::milliseconds(2000));
    CHECK(finished);
}

TEST_CASE("gsp vblank host write invalidates the guest exclusive monitor so STREX on the queue header fails") {
    gsp_test_setup();
    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("gsp::Gpu", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        auto ev = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::Sticky);
        uint32_t h_ev = fab::kern::process_handle_table().add(ev);
        send_ipc(port, 0x00130042u, {0u}, {0u, h_ev});

        auto shm = std::dynamic_pointer_cast<fab::kern::KSharedMemory>(
            fab::kern::process_handle_table().get(resp_word(4)));
        REQUIRE(static_cast<bool>(shm));
        shm->set_guest_addr(kGspShmAddr);

        CPUContext* c = fab_current_ctx();
        REQUIRE(c != nullptr);
        if (c == nullptr) return;

        // Guest takes an exclusive load on the queue header.
        c->r[1] = kGspShmAddr;
        arm_exec_excl(c, 0xE1910F9Fu, 8); // LDREX r0,[r1]

        // Host (GSP) writes the queue behind the guest's back.
        fab::hle::gsp_vblank();

        // The exclusive store must now fail and leave memory untouched.
        c->r[2] = 0x55u;
        arm_exec_excl(c, 0xE1813F92u, 8); // STREX r3,r2,[r1]
        CHECK(c->r[3] == 1u);
        CHECK(MEM_READ32(kGspShmAddr) == 0x00000200u);

        // With no intervening host write, a fresh LDREX/STREX pair succeeds.
        c->r[2] = 0x66u;
        arm_exec_excl(c, 0xE1910F9Fu, 8); // LDREX r0,[r1]
        arm_exec_excl(c, 0xE1813F92u, 8); // STREX r3,r2,[r1]
        CHECK(c->r[3] == 0u);
        CHECK(MEM_READ32(kGspShmAddr) == 0x66u);
    }, std::chrono::milliseconds(2000));
    CHECK(finished);
}

TEST_CASE("gsp TriggerCmdReqQueue MemoryFill uses the libctru GX ring layout and queues PSC0") {
    gsp_test_setup();
    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0; fab::hle::ipc_connect("gsp::Gpu", &port); CHECK(port != 0u); if (port == 0u) return;
        auto ev = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::Sticky);
        uint32_t h_ev = fab::kern::process_handle_table().add(ev);
        send_ipc(port, 0x00130042u, {0u}, {0u, h_ev});
        auto shm = std::dynamic_pointer_cast<fab::kern::KSharedMemory>(fab::kern::process_handle_table().get(resp_word(4)));
        REQUIRE(static_cast<bool>(shm));
        shm->set_guest_addr(kGspShmAddr);
        // GX queue of client 0 at kGspShmAddr + 0x800. Queue header u32: byte0 = current index, byte1 = total commands.
        // Command slot i at +0x20 + 0x20*i (ring of 15). Slot words: w0 = command id, w1 = buf0 start, w2 = buf0 value,
        // w3 = buf0 end, w4 = buf1 start, w5 = buf1 value, w6 = buf1 end, w7 = control.
        MEM_WRITE32(kGspShmAddr + 0x800u, 0x00000100u);            // index 0, count 1
        MEM_WRITE32(kGspShmAddr + 0x820u, 2u);                     // slot 0: MemoryFill
        MEM_WRITE32(kGspShmAddr + 0x824u, kScratchAddr);           // buf0 start
        MEM_WRITE32(kGspShmAddr + 0x828u, 0xAABBCCDDu);            // buf0 value
        MEM_WRITE32(kGspShmAddr + 0x82Cu, kScratchAddr + 0x40u);   // buf0 end (exclusive)
        MEM_WRITE32(kGspShmAddr + 0x830u, 0u);
        MEM_WRITE32(kGspShmAddr + 0x834u, 0u);
        MEM_WRITE32(kGspShmAddr + 0x838u, 0u);
        MEM_WRITE32(kGspShmAddr + 0x83Cu, 0u);
        send_ipc(port, 0x000C0000u, {}, {});
        CHECK(MEM_READ32(kScratchAddr) == 0xAABBCCDDu);
        CHECK(MEM_READ32(kScratchAddr + 0x3Cu) == 0xAABBCCDDu);
        CHECK(MEM_READ8(kGspShmAddr + 0x800u) == 1u);              // index advanced to (0 + 1) % 15
        CHECK(MEM_READ8(kGspShmAddr + 0x801u) == 0u);              // count drained
        CHECK(MEM_READ8(kGspShmAddr + 0x01u) == 1u);               // one interrupt queued
        CHECK(MEM_READ8(kGspShmAddr + 0x0Cu) == 0u);               // PSC0 id
    }, std::chrono::milliseconds(2000));
    CHECK(finished);
}

TEST_CASE("gsp ReadHWRegs writes the stored values into client static buffer 0") {
    gsp_test_setup();
    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0; fab::hle::ipc_connect("gsp::Gpu", &port); CHECK(port != 0u); if (port == 0u) return;
        // Client static buffer 0 descriptor at TLS+0x180: size in bits 14 and up, address at TLS+0x184.
        MEM_WRITE32(kTlsAddr + 0x180u, 8u << 14);
        MEM_WRITE32(kTlsAddr + 0x184u, kScratchAddr);
        MEM_WRITE32(kScratchAddr, 0xFFFFFFFFu);
        MEM_WRITE32(kScratchAddr + 4u, 0xFFFFFFFFu);
        // Header 0x00040080: 2 normal words (reg offset 0x10, size 8), no translate words.
        send_ipc(port, 0x00040080u, {0x10u, 8u}, {});
        CHECK(resp_word(1) == 0u);
        CHECK(MEM_READ32(kScratchAddr) == 0u);
        CHECK(MEM_READ32(kScratchAddr + 4u) == 0u);
    }, std::chrono::milliseconds(2000));
    CHECK(finished);
}
