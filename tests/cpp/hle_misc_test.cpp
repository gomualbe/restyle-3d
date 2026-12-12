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

static void put_mapped_desc(std::vector<uint32_t>& trans, uint32_t perm, uint32_t addr, uint32_t size)
{
    trans.push_back((size << 4) | 0x8u | (perm << 1));
    trans.push_back(addr);
}

TEST_CASE("apt GetLockHandle returns a copy handle to a mutex") {
    hle_setup();

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("APT:U", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        send_ipc(port, 0x0001u, {0u}, {});
        CHECK(resp_word(1) == 0u);            // result
        CHECK(resp_word(2) == 0u);            // applet attributes
        CHECK(resp_word(3) == 0u);            // APT state flags
        CHECK(resp_word(4) == 0x00000000u);   // copy handle descriptor
        const uint32_t h = resp_word(5);      // lock handle
        CHECK(h != 0u);

        auto obj = fab::kern::process_handle_table().get(h);
        CHECK(std::dynamic_pointer_cast<fab::kern::KMutex>(obj) != nullptr);
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
}

TEST_CASE("apt Initialize returns notify and resume events and signals resume") {
    hle_setup();

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("APT:U", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        send_ipc(port, 0x0002u, {0u, 0u}, {});
        CHECK(resp_word(1) == 0u);            // result
        CHECK(resp_word(2) == 0x04000000u);   // one copy descriptor covering two handles
        const uint32_t notify = resp_word(3);
        const uint32_t resume = resp_word(4);

        auto notify_obj = std::dynamic_pointer_cast<fab::kern::KEvent>(fab::kern::process_handle_table().get(notify));
        auto resume_obj = std::dynamic_pointer_cast<fab::kern::KEvent>(fab::kern::process_handle_table().get(resume));
        CHECK(notify_obj != nullptr);
        CHECK(resume_obj != nullptr);
        if (notify_obj) CHECK(!notify_obj->signaled());
        if (resume_obj) CHECK(resume_obj->signaled());
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
}

TEST_CASE("apt Enable returns success with only the result word") {
    hle_setup();

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("APT:U", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        send_ipc(port, 0x0003u, {0u}, {});

        CHECK(resp_word(0) == make_header(0x0003u, 1u, 0u));
        CHECK(resp_word(1) == 0u);
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
}

TEST_CASE("apt ReceiveParameter returns the wakeup once then no parameter") {
    hle_setup();

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("APT:U", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        MEM_WRITE32(kTls + 0x180u, 0x20u << 14);
        MEM_WRITE32(kTls + 0x184u, kGuestBuf);

        send_ipc(port, 0x000Du, {0x101u, 0x20u}, {});   // first call: ReceiveParameter

        CHECK(resp_word(1) == 0u);                      // result: success
        CHECK(resp_word(2) == 0x101u);                  // sender: home menu applet id
        CHECK(resp_word(3) == 1u);                      // command: Wakeup
        CHECK(resp_word(4) == 0u);                      // actual parameter size
        CHECK(resp_word(5) == 0x00000000u);             // copy handle descriptor
        CHECK(resp_word(6) == 0u);                      // parameter handle (none)
        CHECK(resp_word(7) == 0x00000002u);             // static buffer descriptor: size 0, id 0
        CHECK(resp_word(8) == kGuestBuf);               // static buffer address

        send_ipc(port, 0x000Du, {0x101u, 0x20u}, {});   // second call
        CHECK(resp_word(1) != 0u);                       // no parameter left
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
}

TEST_CASE("apt GlanceParameter does not consume the wakeup") {
    hle_setup();

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("APT:U", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        send_ipc(port, 0x000Eu, {0x101u, 0x20u}, {});   // glance 1
        CHECK(resp_word(1) == 0u);
        CHECK(resp_word(2) == 0x101u);
        CHECK(resp_word(3) == 1u);

        send_ipc(port, 0x000Eu, {0x101u, 0x20u}, {});   // glance 2, still there
        CHECK(resp_word(1) == 0u);
        CHECK(resp_word(2) == 0x101u);
        CHECK(resp_word(3) == 1u);

        send_ipc(port, 0x000Du, {0x101u, 0x20u}, {});   // receive consumes it
        CHECK(resp_word(1) == 0u);
        CHECK(resp_word(2) == 0x101u);

        send_ipc(port, 0x000Eu, {0x101u, 0x20u}, {});   // gone now
        CHECK(resp_word(1) != 0u);
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
}

TEST_CASE("apt InquireNotification reports no notification") {
    hle_setup();

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("APT:U", &port);
        CHECK(port != 0u);
        if (port == 0u) return;
        send_ipc(port, 0x000Bu, {0x101u}, {});   // InquireNotification for app id 0x101
        CHECK(resp_word(1) == 0u);               // result success
        CHECK(resp_word(2) == 0u);               // notification value: none
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
}

TEST_CASE("apt NotifyToWait and GetSharedFont answer without blocking") {
    hle_setup();

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("APT:U", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        send_ipc(port, 0x0043u, {0x101u}, {});   // NotifyToWait
        CHECK(resp_word(1) == 0u);               // result success
        CHECK(resp_word(2) == 0u);               // notification id: none

        send_ipc(port, 0x0044u, {}, {});         // GetSharedFont
        CHECK(resp_word(1) != 0u);               // not available
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
}

TEST_CASE("apt AppletUtility succeeds and CPU time limit round-trips") {
    hle_setup();

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("APT:U", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        std::vector<uint32_t> trans;
        put_static_desc(trans, 0u, kGuestBuf, 0x10u);
        send_ipc(port, 0x004Bu, {0u, 0u, 0u}, trans);   // AppletUtility
        CHECK(resp_word(1) == 0u);

        send_ipc(port, 0x004Fu, {1u, 0x1Eu}, {});   // SetAppCpuTimeLimit to 30
        CHECK(resp_word(1) == 0u);

        send_ipc(port, 0x0050u, {1u}, {});          // GetAppCpuTimeLimit
        CHECK(resp_word(1) == 0u);
        CHECK(resp_word(2) == 0x1Eu);               // returns the percent set
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
}

TEST_CASE("cfg GetConfigInfoBlk2 language block is Japanese") {
    hle_setup();

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("cfg:u", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        MEM_WRITE8(kGuestBuf, 0xAAu);
        std::vector<uint32_t> trans;
        put_mapped_desc(trans, 2u, kGuestBuf, 4u);
        send_ipc(port, 0x0001u, {4u, 0x000A0002u}, trans);   // GetConfigInfoBlk2, size 4, block language
        CHECK(resp_word(1) == 0u);
        CHECK(MEM_READ8(kGuestBuf) == 0u);                  // 0 = Japanese
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
}

TEST_CASE("cfg username block is UTF-16 from config.ini") {
    hle_setup();

    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "fabstyle_misc_tests" / "username";
    std::filesystem::create_directories(dir);
    const std::filesystem::path ini = dir / "config.ini";
    { std::ofstream out(ini); out << "[system]\nusername=Tester\n"; }
    fab::hle::set_cfg_username(fab::hle::read_ini_username(ini));

    for (uint32_t i = 0; i < 0x20u; ++i) MEM_WRITE8(kGuestBuf + i, 0xAAu);

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("cfg:u", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        std::vector<uint32_t> trans;
        put_mapped_desc(trans, 2u, kGuestBuf, 0x20u);
        send_ipc(port, 0x0001u, {0x20u, 0x000A0000u}, trans);   // GetConfigInfoBlk2, username block

        CHECK(resp_word(1) == 0u);

        // "Tester" as UTF-16LE then a 0x0000 terminator
        CHECK(MEM_READ8(kGuestBuf + 0) == 'T');  CHECK(MEM_READ8(kGuestBuf + 1) == 0u);
        CHECK(MEM_READ8(kGuestBuf + 2) == 'e');  CHECK(MEM_READ8(kGuestBuf + 3) == 0u);
        CHECK(MEM_READ8(kGuestBuf + 4) == 's');  CHECK(MEM_READ8(kGuestBuf + 5) == 0u);
        CHECK(MEM_READ8(kGuestBuf + 6) == 't');  CHECK(MEM_READ8(kGuestBuf + 7) == 0u);
        CHECK(MEM_READ8(kGuestBuf + 8) == 'e');  CHECK(MEM_READ8(kGuestBuf + 9) == 0u);
        CHECK(MEM_READ8(kGuestBuf + 10) == 'r'); CHECK(MEM_READ8(kGuestBuf + 11) == 0u);
        CHECK(MEM_READ8(kGuestBuf + 12) == 0u);  CHECK(MEM_READ8(kGuestBuf + 13) == 0u);
    }, std::chrono::milliseconds(2000));

    CHECK(finished);

    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

TEST_CASE("cfg username defaults to FabStyle when config.ini is missing") {
    const std::filesystem::path missing =
        std::filesystem::temp_directory_path() / "fabstyle_misc_tests" / "no_such_dir" / "config.ini";

    CHECK(fab::hle::read_ini_username(missing) == "FabStyle");
}

TEST_CASE("cfg GetConfigInfoBlk2 zero-fills blocks without a value") {
    hle_setup();

    for (uint32_t i = 0; i < 8u; ++i) MEM_WRITE8(kGuestBuf + i, 0xFFu);

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("cfg:u", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        std::vector<uint32_t> trans;
        put_mapped_desc(trans, 2u, kGuestBuf, 8u);
        send_ipc(port, 0x0001u, {8u, 0x00070001u}, trans);   // GetConfigInfoBlk2, sound mode block, size 8

        CHECK(resp_word(1) == 0u);
        for (uint32_t i = 0; i < 8u; ++i) CHECK(MEM_READ8(kGuestBuf + i) == 0u);
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
}

TEST_CASE("cfg region and model queries answer JPN, not Canada/USA, model 0") {
    hle_setup();

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("cfg:u", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        send_ipc(port, 0x0002u, {}, {});   // SecureInfoGetRegion
        CHECK(resp_word(1) == 0u);
        CHECK(resp_word(2) == 0u);         // 0 = JPN

        send_ipc(port, 0x0004u, {}, {});   // GetRegionCanadaUSA
        CHECK(resp_word(1) == 0u);
        CHECK(resp_word(2) == 0u);         // false

        send_ipc(port, 0x0005u, {}, {});   // GetSystemModel
        CHECK(resp_word(1) == 0u);
        CHECK(resp_word(2) == 0u);         // model 0
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
}

TEST_CASE("dsp interrupt events, semaphore event and semaphore mask") {
    hle_setup();

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("dsp::DSP", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        const uint32_t ev = fab::kern::process_handle_table().add(
            std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::OneShot));
        send_ipc(port, 0x0015u, {0u, 0u}, {0x00000000u, ev});   // RegisterInterruptEvents with one copy handle
        CHECK(resp_word(1) == 0u);

        send_ipc(port, 0x0016u, {}, {});                        // GetSemaphoreEventHandle
        CHECK(resp_word(1) == 0u);
        CHECK(resp_word(2) == 0x00000000u);                     // copy handle descriptor
        auto sem_ev = std::dynamic_pointer_cast<fab::kern::KEvent>(
            fab::kern::process_handle_table().get(resp_word(3)));
        CHECK(sem_ev != nullptr);

        send_ipc(port, 0x0017u, {1u}, {});                      // SetSemaphoreMask
        CHECK(resp_word(1) == 0u);
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
}

TEST_CASE("dsp LoadComponent reports loaded without running firmware") {
    hle_setup();

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("dsp::DSP", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        std::vector<uint32_t> trans;
        put_static_desc(trans, 0u, kGuestBuf, 0x10u);
        send_ipc(port, 0x0011u, {0u, 0u, 0u}, trans);   // LoadComponent
        CHECK(resp_word(1) == 0u);                      // success
        CHECK(resp_word(2) == 1u);                      // loaded = true

        send_ipc(port, 0x0012u, {}, {});                // UnloadComponent
        CHECK(resp_word(1) == 0u);
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
}

TEST_CASE("dsp cache flush, cache invalidate and headphone status succeed") {
    hle_setup();

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("dsp::DSP", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        send_ipc(port, 0x0013u, {0x0u, 0x20u}, {0x00000000u, fab::kern::kPseudoCurrentProcess});   // FlushDataCache
        CHECK(resp_word(1) == 0u);

        send_ipc(port, 0x0014u, {0x0u, 0x20u}, {0x00000000u, fab::kern::kPseudoCurrentProcess});   // InvalidateDataCache
        CHECK(resp_word(1) == 0u);

        send_ipc(port, 0x001Fu, {}, {});   // GetHeadphoneStatus
        CHECK(resp_word(1) == 0u);
        CHECK(resp_word(2) == 0u);         // not plugged
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
}

TEST_CASE("dsp address conversion, pipe write and pipe read with no data") {
    hle_setup();

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("dsp::DSP", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        send_ipc(port, 0x000Cu, {0x10u}, {});          // ConvertProcessAddressFromDspDram
        CHECK(resp_word(1) == 0u);
        CHECK(resp_word(2) == 0x1FF00000u + 2u * 0x10u);

        std::vector<uint32_t> trans;
        put_static_desc(trans, 0u, kGuestBuf, 4u);
        send_ipc(port, 0x000Du, {0u, 4u}, trans);      // WriteProcessPipe, channel 0, size 4
        CHECK(resp_word(1) == 0u);

        send_ipc(port, 0x0010u, {0u, 0u, 0u}, {});     // ReadPipeIfPossible
        CHECK(resp_word(1) == 0u);
        CHECK(resp_word(2) == 0u);                     // zero bytes read
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
}

TEST_CASE("dsp RecvData returns no data and RecvDataIsReady reports ready") {
    hle_setup();

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("dsp::DSP", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        send_ipc(port, 0x0001u, {0u}, {});   // RecvData
        CHECK(resp_word(1) == 0u);
        CHECK(resp_word(2) == 1u);           // data started (matches LoadComponent loaded)

        send_ipc(port, 0x0002u, {0u}, {});   // RecvDataIsReady
        CHECK(resp_word(1) == 0u);
        CHECK(resp_word(2) == 1u);           // ready
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
}

TEST_CASE("misc services register under their 3DS port names") {
    hle_setup();

    const char* const names[] = {"APT:U", "cfg:u", "ndm:u", "dsp::DSP", "y2r:u", "gsp::Lcd", "err:f"};
    for (const char* name : names) {
        uint32_t port = 0;
        CHECK(fab::hle::ipc_connect(name, &port) == 0u);
        CHECK(port != 0u);
    }
}

TEST_CASE("cfg GetConfigInfoBlk2 rejects a static buffer descriptor") {
    hle_setup();

    MEM_WRITE8(kGuestBuf, 0xAAu);

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("cfg:u", &port);
        CHECK(port != 0u);
        if (port == 0u) return;

        std::vector<uint32_t> trans;
        put_static_desc(trans, 0u, kGuestBuf, 4u);

        send_ipc(port, 0x0001u, {4u, 0x000A0002u}, trans);   // GetConfigInfoBlk2 with a static buffer: not the real ABI
        CHECK(resp_word(1) != 0u);                           // rejected
        CHECK(MEM_READ8(kGuestBuf) == 0xAAu);                // buffer untouched
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
}

TEST_CASE("ndm OverrideDefaultDaemons and ResetDefaultDaemons succeed through dispatch") {
    hle_setup();
    auto svc = fab::hle::find_service("ndm:u");
    REQUIRE(svc);
    CHECK(svc->has_command(0x0014u));
    CHECK(svc->has_command(0x0015u));
    CHECK_FALSE(svc->has_command(0x0001u));
    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("ndm:u", &port);
        CHECK(port != 0u);
        if (port == 0u) return;
        send_ipc(port, 0x0014u, {0u}, {});
        CHECK(resp_word(1) == 0u);
        send_ipc(port, 0x0015u, {}, {});
        CHECK(resp_word(1) == 0u);
    }, std::chrono::milliseconds(2000));
    CHECK(finished);
}

TEST_CASE("ndm SuspendDaemons and ResumeDaemons succeed through dispatch") {
    hle_setup();
    auto svc = fab::hle::find_service("ndm:u");
    REQUIRE(svc);
    CHECK(svc->has_command(0x0006u));
    CHECK(svc->has_command(0x0007u));
    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("ndm:u", &port);
        CHECK(port != 0u);
        if (port == 0u) return;
        send_ipc(port, 0x0006u, {0xFu}, {});
        CHECK(resp_word(1) == 0u);
        send_ipc(port, 0x0007u, {0xFu}, {});
        CHECK(resp_word(1) == 0u);
    }, std::chrono::milliseconds(2000));
    CHECK(finished);
}

TEST_CASE("err:f describe_fatal_error formats FatalErrInfo and registers ThrowFatalError") {
    hle_setup();

    CHECK(fab::hle::describe_fatal_error({0x00000502u, 0xC8804464u, 0x00117F34u, 0x1Fu}) ==
          "GUEST FATAL ERROR type=2 rev=5 result=0xC8804464 pc=0x00117F34 pid=0x1F");

    CHECK(fab::hle::describe_fatal_error({1u, 2u}) == "GUEST FATAL ERROR (truncated)");

    auto svc = fab::hle::find_service("err:f");
    REQUIRE(svc);
    CHECK(svc->has_command(0x0001u));
    CHECK_FALSE(svc->has_command(0x0002u));
}

TEST_CASE("dsp SetSemaphore succeeds through dispatch") {
    hle_setup();
    auto svc = fab::hle::find_service("dsp::DSP");
    REQUIRE(svc);
    CHECK(svc->has_command(0x0007u));

    bool finished = run_as_driver([&](fab::kern::KThread*) {
        uint32_t port = 0;
        fab::hle::ipc_connect("dsp::DSP", &port);
        CHECK(port != 0u);
        if (port == 0u) return;
        send_ipc(port, 0x0007u, {1u}, {});
        CHECK(resp_word(1) == 0u);
    }, std::chrono::milliseconds(2000));
    CHECK(finished);
}
