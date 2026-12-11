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

TEST_CASE("hid update writes the pad ring entry, circle pad, zero touch and signals PAD0") {
    hid_test_setup();

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("hid:USER", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        send_ipc(port, 0x000Au, {}, {});
        uint32_t h_shm = resp_word(3);
        uint32_t h_pad0 = resp_word(4);

        auto shm = std::dynamic_pointer_cast<fab::kern::KSharedMemory>(
            fab::kern::process_handle_table().get(h_shm));
        CHECK(static_cast<bool>(shm));
        if (shm == nullptr) return;

        auto pad0 = std::dynamic_pointer_cast<fab::kern::KEvent>(
            fab::kern::process_handle_table().get(h_pad0));
        CHECK(static_cast<bool>(pad0));

        shm->set_guest_addr(0x00101000u);

        fab::hle::set_pad_source([]() {
            fab::hle::PadSnapshot p;
            p.buttons = 1u;
            p.circle_x = 0x10;
            p.circle_y = -0x20;
            return p;
        });

        fab::hle::hid_update(100u);
        fab::hle::hid_update(200u);

        CHECK(MEM_READ32(0x00101000u) == 2u);

        const uint32_t e = 0x00101000u + 8u + 2u * 20u;
        CHECK(MEM_READ32(e + 8u) == 1u);
        CHECK(MEM_READ32(e + 12u) == 1u);
        CHECK(MEM_READ16(e + 16u) == 0x0010u);
        CHECK(MEM_READ16(e + 18u) == (uint16_t)-0x20);

        CHECK(MEM_READ32(0x00101000u + 0xC0u) == 0u);
        CHECK(MEM_READ32(0x00101000u + 0xC0u + 0x9Cu) == 0u);

        CHECK(pad0->signaled());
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
