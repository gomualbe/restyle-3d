#include "doctest/doctest.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "fabstyle/cpu_context.h"
#include "fabstyle/mem.h"
#include "hle/ipc.hpp"
#include "hle/dsp.hpp"
#include "hle/misc_services.hpp"
#include "hle/service.hpp"
#include "runtime/kernel/handles.hpp"
#include "runtime/kernel/memory_mgr.hpp"
#include "runtime/kernel/objects.hpp"
#include "runtime/kernel/scheduler.hpp"
#include "runtime/kernel/svc.hpp"
#include "runtime/memory.hpp"

using fab::kern::reset_memory_for_tests;
using fab::kern::reset_objects_for_tests;
using fab::hle::make_header;

namespace {

constexpr uint32_t kGuestBuf = 0x00100000u;
constexpr uint32_t kTls      = 0x1FF82000u;

void hle_setup() {
    fab::mem_init();
    if (!fab::mem_is_mapped(kGuestBuf)) {
        fab::mem_map(kGuestBuf, 0x1000u, true);
    }
    if (!fab::mem_is_mapped(kTls)) {
        fab::mem_map(kTls, 0x1000u, true);
    }
    reset_objects_for_tests();
    reset_memory_for_tests();
    fab::kern::reset_svc_for_tests();
    fab::hle::reset_for_tests();
    fab::hle::dsp_reset_for_tests();
    fab::hle::install_misc_services();
    fab::kern::set_log_sink(nullptr);
    fab::kern::g_trace_svc = false;
}

}  // namespace

namespace {

bool run_as_driver(std::function<void(fab::kern::KThread*)> body, std::chrono::milliseconds limit) {
    fab::kern::Scheduler::get().reset_for_tests();

    auto done = std::make_shared<std::promise<void>>();
    std::future<void> fut = done->get_future();

    std::thread driver([body, done]() {
        auto d = std::make_shared<fab::kern::KThread>();
        d->id = 0u;
        d->priority = 0x3F;
        d->processor = 0;
        d->ctx = CPUContext{};
        d->ctx.tls = kTls;
        d->mxcsr = 0x1F80u;

        fab::kern::Scheduler::get().adopt_current(d.get());
        body(d.get());
        fab::kern::Scheduler::get().exit_current();
        done->set_value();
    });

    driver.detach();

    return fut.wait_for(limit) == std::future_status::ready;
}

}  // namespace

static uint32_t send_ipc(uint32_t port, uint32_t cmd, const std::vector<uint32_t>& normal, const std::vector<uint32_t>& trans) {
    const uint32_t base = kTls + 0x80u;

    MEM_WRITE32(base, make_header(cmd, static_cast<uint32_t>(normal.size()), static_cast<uint32_t>(trans.size())));

    for (size_t i = 0; i < normal.size(); ++i) {
        MEM_WRITE32(base + 4u * (1u + static_cast<uint32_t>(i)), normal[i]);
    }

    for (size_t i = 0; i < trans.size(); ++i) {
        MEM_WRITE32(base + 4u * (1u + static_cast<uint32_t>(normal.size()) + static_cast<uint32_t>(i)), trans[i]);
    }

    return fab::hle::ipc_request(port);
}

static uint32_t resp_word(uint32_t index) {
    return static_cast<uint32_t>(MEM_READ32(kTls + 0x80u + 4u * index));
}

static void put_static_desc(std::vector<uint32_t>& trans, uint32_t id, uint32_t addr, uint32_t size) {
    trans.push_back((size << 14) | (id << 10) | 0x2u);
    trans.push_back(addr);
}

TEST_CASE("dsp init reply bytes describe count and addresses") {
    auto b = fab::hle::dsp_init_reply_bytes();

    CHECK(b.size() >= 2);
    if (b.size() < 2) return;

    uint32_t count = static_cast<uint32_t>(b[0]) | (static_cast<uint32_t>(b[1]) << 8);
    CHECK(count > 0u);
    CHECK(b.size() == 2u + 2u * count);

    for (uint32_t i = 0; i < count; ++i) {
        uint32_t addr = static_cast<uint32_t>(b[2u + 2u * i]) |
                        (static_cast<uint32_t>(b[3u + 2u * i]) << 8);
        CHECK(addr >= 0x8000u);
        CHECK(addr < 0x10000u);
    }
}

TEST_CASE("dsp initialize command on the audio pipe queues the reply and signals the pipe event") {
    hle_setup();

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("dsp::DSP", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        auto ev = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::OneShot);
        uint32_t h = fab::kern::process_handle_table().add(ev);

        // Register the event for interrupt 2 on channel 2 (the audio pipe).
        CHECK(send_ipc(port, 0x0015u, {2u, 2u}, {0x00000000u, h}) == 0u);
        CHECK(!ev->signaled());

        // WriteProcessPipe: the 2-byte initialize command (0x0000) on channel 2.
        MEM_WRITE16(kGuestBuf, 0x0000u);
        std::vector<uint32_t> trans;
        put_static_desc(trans, 1u, kGuestBuf, 2u);
        CHECK(send_ipc(port, 0x000Du, {2u, 2u}, trans) == 0u);

        // The command is accepted and the reply event fires.
        CHECK(resp_word(1) == 0u);
        CHECK(ev->signaled());

        const std::vector<uint8_t> expected = fab::hle::dsp_init_reply_bytes();
        REQUIRE(!expected.empty());

        // The whole reply is queued on channel 2.
        CHECK(send_ipc(port, 0x000Fu, {2u, 0u}, {}) == 0u);
        CHECK(resp_word(1) == 0u);
        CHECK(static_cast<uint32_t>(resp_word(2)) == static_cast<uint32_t>(expected.size()));

        // ReadPipe: drain the reply into a scratch buffer at kGuestBuf + 0x100.
        const uint32_t outAddr = kGuestBuf + 0x100u;
        MEM_WRITE32(kTls + 0x180u, (static_cast<uint32_t>(expected.size()) << 14) | 2u);
        MEM_WRITE32(kTls + 0x184u, outAddr);

        CHECK(send_ipc(port, 0x000Eu, {2u, 0u, static_cast<uint32_t>(expected.size())}, {}) == 0u);
        CHECK(resp_word(1) == 0u);
        CHECK(static_cast<uint32_t>(resp_word(2)) == static_cast<uint32_t>(expected.size()));

        for (size_t i = 0; i < expected.size(); ++i) {
            CAPTURE(i);
            CHECK(MEM_READ8(outAddr + static_cast<uint32_t>(i)) == expected[i]);
        }

        // The pipe is drained again.
        CHECK(send_ipc(port, 0x000Fu, {2u, 0u}, {}) == 0u);
        CHECK(resp_word(1) == 0u);
        CHECK(static_cast<uint32_t>(resp_word(2)) == 0u);
        for (uint32_t i = 0; i < expected.size(); ++i) {
            MEM_WRITE8(outAddr + i, 0u);   // leave guest scratch memory clean for other test files
        }
        MEM_WRITE32(kTls + 0x180u, 0u);
        MEM_WRITE32(kTls + 0x184u, 0u);
        fab::hle::dsp_stop_audio_ticker();
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
}

TEST_CASE("dsp unregistering an interrupt event stops its signals") {
    hle_setup();
    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("dsp::DSP", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        auto ev = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::OneShot);
        uint32_t h = fab::kern::process_handle_table().add(ev);
        CHECK(h != 0u);

        // Register the event for interrupt 2 / channel 2.
        send_ipc(port, 0x0015u, {2u, 2u}, {0x00000000u, h});

        // Unregister it again (handle 0).
        send_ipc(port, 0x0015u, {2u, 2u}, {0x00000000u, 0u});
        CHECK(resp_word(1) == 0u);

        // Initialize command on channel 2: the reply is queued, but no signal.
        MEM_WRITE16(kGuestBuf, static_cast<uint16_t>(0x0000));
        std::vector<uint32_t> trans;
        put_static_desc(trans, 1u, kGuestBuf, 2u);
        send_ipc(port, 0x000Du, {2u, 2u}, trans);

        CHECK(!ev->signaled());

        // The initialize reply is still queued on the channel.
        send_ipc(port, 0x000Fu, {2u, 0u}, {});
        CHECK(resp_word(2) > 0u);
        fab::hle::dsp_stop_audio_ticker();
    }, std::chrono::milliseconds(2000));
    CHECK(finished);
}

TEST_CASE("dsp shutdown, wakeup and sleep commands signal once and queue nothing") {
    for (uint32_t cmd : {1u, 2u, 3u}) {
        CAPTURE(cmd);
        hle_setup();
        bool finished = run_as_driver([&](fab::kern::KThread*) {
            uint32_t port = 0;
            fab::hle::ipc_connect("dsp::DSP", &port);
            CHECK(port != 0u);
            if (port == 0u) return;

            auto ev = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::OneShot);
            uint32_t h = fab::kern::process_handle_table().add(ev);
            CHECK(h != 0u);

            send_ipc(port, 0x0015u, {2u, 2u}, {0x00000000u, h});

            MEM_WRITE16(kGuestBuf, static_cast<uint16_t>(cmd));
            std::vector<uint32_t> trans;
            put_static_desc(trans, 1u, kGuestBuf, 2u);
            send_ipc(port, 0x000Du, {2u, 2u}, trans);

            CHECK(resp_word(1) == 0u);
            CHECK(ev->signaled());

            send_ipc(port, 0x000Fu, {2u, 0u}, {});
            CHECK(resp_word(2) == 0u);
        }, std::chrono::milliseconds(2000));
        CHECK(finished);
    }
}

TEST_CASE("dsp periodic audio tick signals the pipe event until stopped") {
    hle_setup();
    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("dsp::DSP", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        CHECK(fab::hle::dsp_audio_tick_count() == 0u);

        auto event = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::OneShot);
        uint32_t handle = fab::kern::process_handle_table().add(event);

        CHECK(send_ipc(port, 0x0015u, {2u, 2u}, {0x00000000u, handle}) == 0u);

        MEM_WRITE16(kGuestBuf, 0);
        std::vector<uint32_t> trans;
        put_static_desc(trans, 1u, kGuestBuf, 2u);
        CHECK(send_ipc(port, 0x000Du, {2u, 2u}, trans) == 0u);

        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1500);
        while (fab::hle::dsp_audio_tick_count() < 5u && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        CHECK(fab::hle::dsp_audio_tick_count() >= 5u);

        fab::hle::dsp_stop_audio_ticker();
        const uint32_t after = fab::hle::dsp_audio_tick_count();
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        CHECK(fab::hle::dsp_audio_tick_count() == after);

        CHECK_NOTHROW(fab::hle::dsp_stop_audio_ticker());
    }, std::chrono::milliseconds(4000));
    CHECK(finished);
}

TEST_CASE("dsp ConvertProcessAddressFromDspDram returns addresses backed by DSP RAM") {
    hle_setup();
    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("dsp::DSP", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        const std::vector<uint32_t> dsp_addrs{
            0x0000u,
            0x8000u,
            0x8000u + 14u * 0x400u,
            0x3FFFFu,
        };

        for (const uint32_t dsp_addr : dsp_addrs) {
            CAPTURE(dsp_addr);

            send_ipc(port, 0x000Cu, {dsp_addr}, {});
            CHECK(resp_word(1) == 0u);

            const uint32_t addr = resp_word(2);
            CHECK(addr == 0x1FF00000u + 2u * dsp_addr);
            CHECK(fab::mem_is_mapped(addr));

            MEM_WRITE16(addr, 0xBEEFu);
            CHECK(MEM_READ16(addr) == 0xBEEFu);

            MEM_WRITE16(addr, 0u);
        }
    }, std::chrono::milliseconds(2000));
    CHECK(finished);
}

TEST_CASE("dsp init reply lays the shared structures out back to back without overlap") {
    const std::vector<uint8_t> bytes = fab::hle::dsp_init_reply_bytes();
    const std::vector<uint32_t> sizes = fab::hle::dsp_struct_sizes_words();

    REQUIRE(bytes.size() >= 2u);
    const uint32_t count = static_cast<uint32_t>(bytes[0]) | (static_cast<uint32_t>(bytes[1]) << 8);
    CHECK(count == 15u);
    CHECK(sizes.size() == count);

    REQUIRE(bytes.size() >= 2u + 2u * count);
    std::vector<uint32_t> addrs;
    addrs.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        const size_t off = 2u + 2u * static_cast<size_t>(i);
        addrs.push_back(static_cast<uint32_t>(bytes[off]) | (static_cast<uint32_t>(bytes[off + 1u]) << 8));
    }

    for (uint32_t i = 0; i < count; ++i) {
        CHECK(sizes[i] > 0u);
    }

    CHECK(addrs[0] == 0x8000u);

    for (uint32_t i = 0; i + 1u < count; ++i) {
        CHECK(addrs[i] + sizes[i] <= addrs[i + 1]);   // ascending order, no overlap
        CHECK(addrs[i] + sizes[i] == addrs[i + 1]);   // back to back
    }

    CHECK(addrs[count - 1u] + sizes[count - 1u] <= 0x10000u); // fits region 0
}
