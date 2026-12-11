#include "doctest/doctest.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "fabstyle/cpu_context.h"
#include "fabstyle/mem.h"
#include "hle/hid.hpp"
#include "hle/ipc.hpp"
#include "hle/service.hpp"
#include "runtime/kernel/handles.hpp"
#include "runtime/kernel/memory_mgr.hpp"
#include "runtime/kernel/objects.hpp"
#include "runtime/kernel/scheduler.hpp"
#include "runtime/kernel/svc.hpp"
#include "runtime/memory.hpp"

namespace {

void hid_test_setup()
{
    fab::mem_init();

    if (!fab::mem_is_mapped(0x00100000u)) {
        fab::mem_map(0x00100000u, 0x1000u, true);
    }
    if (!fab::mem_is_mapped(0x1FF82000u)) {
        fab::mem_map(0x1FF82000u, 0x1000u, true);
    }
    if (!fab::mem_is_mapped(0x00101000u)) {
        fab::mem_map(0x00101000u, 0x1000u, true);
    }

    fab::kern::reset_objects_for_tests();
    fab::kern::reset_memory_for_tests();
    fab::kern::reset_svc_for_tests();

    fab::hle::reset_for_tests();
    fab::hle::hid_reset_for_tests();
    fab::hle::install_hid_service();

    fab::kern::set_log_sink(nullptr);
    fab::kern::g_trace_svc = false;
}

bool run_as_driver(std::function<void(fab::kern::KThread*)> body, std::chrono::milliseconds limit) {
    fab::kern::Scheduler::get().reset_for_tests();

    auto done = std::make_shared<std::promise<void>>();
    auto fut = done->get_future();

    std::thread driver([body, done]() {
        auto d = std::make_shared<fab::kern::KThread>();
        d->id = 0u;
        d->priority = 0x3F;
        d->processor = 0;
        d->ctx = CPUContext{};
        d->ctx.tls = 0x1FF82000u;
        d->mxcsr = 0x1F80u;

        fab::kern::Scheduler::get().adopt_current(d.get());
        body(d.get());
        fab::kern::Scheduler::get().exit_current();

        done->set_value();
    });

    driver.detach();

    return fut.wait_for(limit) == std::future_status::ready;
}

} // namespace

static uint32_t send_ipc(uint32_t port, uint32_t cmd, const std::vector<uint32_t>& normal, const std::vector<uint32_t>& trans) {
    const uint32_t base = 0x1FF82000u + 0x80u;

    MEM_WRITE32(base, fab::hle::make_header(cmd, (uint32_t)normal.size(), (uint32_t)trans.size()));

    for (size_t i = 0; i < normal.size(); ++i) {
        MEM_WRITE32((uint32_t)(base + 4u * (1u + (uint32_t)i)), normal[i]);
    }

    const uint32_t offset = 1u + (uint32_t)normal.size();
    for (size_t i = 0; i < trans.size(); ++i) {
        MEM_WRITE32((uint32_t)(base + 4u * (offset + (uint32_t)i)), trans[i]);
    }

    return fab::hle::ipc_request(port);
}

static uint32_t resp_word(uint32_t index)
{
    return (uint32_t)MEM_READ32((uint32_t)(0x1FF82000u + 0x80u + 4u * index));
}

TEST_CASE("hid GetIPCHandles returns the shared memory and five events in one copy descriptor") {
    hid_test_setup();

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("hid:USER", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        send_ipc(port, 0x000Au, {}, {});
        CHECK(resp_word(1) == 0u);
        CHECK(resp_word(2) == 0x14000000u);

        uint32_t h[6];
        for (int i = 0; i < 6; ++i) {
            h[i] = resp_word(static_cast<uint32_t>(3 + i));
        }

        CHECK(static_cast<bool>(std::dynamic_pointer_cast<fab::kern::KSharedMemory>(
                  fab::kern::process_handle_table().get(h[0]))));
        for (int i = 1; i <= 5; ++i) {
            CHECK(static_cast<bool>(std::dynamic_pointer_cast<fab::kern::KEvent>(
                      fab::kern::process_handle_table().get(h[i]))));
        }
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
}

TEST_CASE("hid update writes the pad header and ring entry with circle pad and signals PAD0") {
    hid_test_setup();
    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("hid:USER", &port);
        CHECK(port != 0u);
        if (port == 0u) return;
        send_ipc(port, 0x000Au, {}, {});
        uint32_t h_shm = resp_word(3);
        uint32_t h_pad0 = resp_word(4);
        auto shm = std::dynamic_pointer_cast<fab::kern::KSharedMemory>(fab::kern::process_handle_table().get(h_shm));
        CHECK(static_cast<bool>(shm));
        if (shm == nullptr) return;
        auto pad0 = std::dynamic_pointer_cast<fab::kern::KEvent>(fab::kern::process_handle_table().get(h_pad0));
        CHECK(static_cast<bool>(pad0));
        shm->set_guest_addr(0x00101000u);
        fab::hle::set_pad_source([]() { fab::hle::PadSnapshot p; p.buttons = 1u; p.circle_x = 0x10; p.circle_y = -0x20; return p; });
        fab::hle::hid_update(100u);
        fab::hle::hid_update(200u);

        constexpr uint32_t B = 0x00101000u;

        // Header: latest tick (s64) at +0x00, previous tick (s64) at +0x08.
        CHECK(MEM_READ32(B + 0x00u) == 200u);
        CHECK(MEM_READ32(B + 0x08u) == 100u);

        // Ring index and raw circle pad.
        CHECK(MEM_READ32(B + 0x10u) == 2u);
        CHECK(MEM_READ16(B + 0x1Cu) == 0x0010u);
        CHECK(MEM_READ16(B + 0x1Eu) == (uint16_t)-0x20);

        // Ring entry: 8 entries of 0x10 bytes starting at B+0x28.
        const uint32_t e = B + 0x28u + 2u * 0x10u;
        CHECK(MEM_READ32(e + 0x00u) == 1u);   // current
        CHECK(MEM_READ32(e + 0x04u) == 0u);   // pressed (no new press on second sample)
        CHECK(MEM_READ32(e + 0x08u) == 0u);   // released
        CHECK(MEM_READ16(e + 0x0Cu) == 0x0010u);
        CHECK(MEM_READ16(e + 0x0Eu) == (uint16_t)-0x20);

        CHECK(pad0->signaled());
    }, std::chrono::milliseconds(2000));
    CHECK(finished);
}

TEST_CASE("hid pressed and released are edges between consecutive samples") {
    hid_test_setup();
    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0u;
        fab::hle::ipc_connect("hid:USER", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        send_ipc(port, 0x000Au, {}, {});
        uint32_t h_shm = resp_word(3);
        auto shm = std::dynamic_pointer_cast<fab::kern::KSharedMemory>(
            fab::kern::process_handle_table().get(h_shm));
        CHECK(static_cast<bool>(shm));
        if (shm == nullptr) return;
        shm->set_guest_addr(0x00101000u);

        auto held = std::make_shared<uint32_t>(0u);
        fab::hle::set_pad_source([held]() {
            fab::hle::PadSnapshot p;
            p.buttons = *held;
            return p;
        });

        const uint32_t B = 0x00101000u;

        *held = 1u;
        fab::hle::hid_update(100u);
        *held = 1u;
        fab::hle::hid_update(200u);
        *held = 0u;
        fab::hle::hid_update(300u);

        CHECK(MEM_READ32(B + 0x10u) == 3u);

        const uint32_t e1 = B + 0x28u + 1u * 0x10u;
        CHECK(MEM_READ32(e1 + 0x00u) == 1u);
        CHECK(MEM_READ32(e1 + 0x04u) == 1u);
        CHECK(MEM_READ32(e1 + 0x08u) == 0u);

        const uint32_t e2 = B + 0x28u + 2u * 0x10u;
        CHECK(MEM_READ32(e2 + 0x00u) == 1u);
        CHECK(MEM_READ32(e2 + 0x04u) == 0u);
        CHECK(MEM_READ32(e2 + 0x08u) == 0u);

        const uint32_t e3 = B + 0x28u + 3u * 0x10u;
        CHECK(MEM_READ32(e3 + 0x00u) == 0u);
        CHECK(MEM_READ32(e3 + 0x04u) == 0u);
        CHECK(MEM_READ32(e3 + 0x08u) == 1u);
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
}

TEST_CASE("hid update writes the touch header and ring entry for a touching pad") {
    hid_test_setup();

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0u;
        fab::hle::ipc_connect("hid:USER", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        send_ipc(port, 0x000Au, {}, {});
        uint32_t h_shm = resp_word(3);
        auto shm = std::dynamic_pointer_cast<fab::kern::KSharedMemory>(
            fab::kern::process_handle_table().get(h_shm));
        CHECK(static_cast<bool>(shm));
        if (shm == nullptr) return;
        shm->set_guest_addr(0x00101000u);

        fab::hle::set_pad_source([]() {
            fab::hle::PadSnapshot p;
            p.touching = true;
            p.touch_x = 100u;
            p.touch_y = 50u;
            return p;
        });

        fab::hle::hid_update(100u);

        constexpr uint32_t B = 0x00101000u;

        CHECK(MEM_READ32(B + 0xA8) == 100u);
        CHECK(MEM_READ32(B + 0xB0) == 0u);
        CHECK(MEM_READ32(B + 0xB8) == 1u);
        CHECK(MEM_READ16(B + 0xBC) == 100u);
        CHECK(MEM_READ16(B + 0xBE) == 50u);

        uint32_t e = B + 0xC8 + 1 * 8;
        CHECK(MEM_READ16(e + 0) == 100u);
        CHECK(MEM_READ16(e + 2) == 50u);
        CHECK(MEM_READ32(e + 4) == 1u);

        CHECK(MEM_READ32(B + 0xC8 + 4) == 0u);

        fab::hle::set_pad_source([]() { return fab::hle::PadSnapshot{}; });
        fab::hle::hid_update(200u);

        CHECK(MEM_READ32(B + 0xB8) == 2u);
        CHECK(MEM_READ32(B + 0xC8 + 2 * 8 + 4) == 0u);
        CHECK(MEM_READ32(B + 0xB0) == 100u);
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
}

TEST_CASE("hid touch ring entries persist across updates") {
    hid_test_setup();
    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0u;
        fab::hle::ipc_connect("hid:USER", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        send_ipc(port, 0x000Au, {}, {});
        uint32_t h_shm = resp_word(3);
        auto shm = std::dynamic_pointer_cast<fab::kern::KSharedMemory>(
            fab::kern::process_handle_table().get(h_shm));
        CHECK(static_cast<bool>(shm));
        if (shm == nullptr) return;
        shm->set_guest_addr(0x00101000u);

        auto touching = std::make_shared<bool>(true);
        fab::hle::set_pad_source([touching]() {
            fab::hle::PadSnapshot p;
            p.touching = *touching;
            p.touch_x = 100u;
            p.touch_y = 50u;
            return p;
        });

        constexpr uint32_t B = 0x00101000u;

        *touching = true;
        fab::hle::hid_update(100u);

        *touching = false;
        fab::hle::hid_update(200u);

        CHECK(MEM_READ32(B + 0xB8) == 2u);
        CHECK(MEM_READ32(B + 0xA8) == 200u);
        CHECK(MEM_READ32(B + 0xB0) == 100u);

        const uint32_t e1 = B + 0xC8 + 1 * 8;
        CHECK(MEM_READ16(e1 + 0) == 100u);
        CHECK(MEM_READ16(e1 + 2) == 50u);
        CHECK(MEM_READ32(e1 + 4) == 1u);

        const uint32_t e2 = B + 0xC8 + 2 * 8;
        CHECK(MEM_READ32(e2 + 4) == 0u);
    }, std::chrono::milliseconds(2000));
    CHECK(finished);
}

TEST_CASE("hid sensor enable and disable commands return success and hid:SPVR is registered") {
    hid_test_setup();

    CHECK(static_cast<bool>(fab::hle::find_service("hid:SPVR")));
    CHECK(static_cast<bool>(fab::hle::find_service("hid:USER")));

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("hid:USER", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        for (uint32_t cmd : {0x0011u, 0x0012u, 0x0013u, 0x0014u}) {
            send_ipc(port, cmd, {}, {});
            CHECK(resp_word(1) == 0u);
        }
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
}
