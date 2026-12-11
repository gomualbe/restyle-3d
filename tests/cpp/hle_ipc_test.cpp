#include "doctest/doctest.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <chrono>
#include <csetjmp>
#include <string>
#include <functional>
#include <future>
#include <thread>

#include "fabstyle/cpu_context.h"
#include "fabstyle/dispatch.h"
#include "fabstyle/guest_control.h"
#include "fabstyle/mem.h"
#include "hle/ipc.hpp"
#include "hle/service.hpp"
#include "runtime/kernel/handles.hpp"
#include "runtime/kernel/memory_mgr.hpp"
#include "runtime/kernel/scheduler.hpp"
#include "runtime/kernel/svc.hpp"
#include "runtime/memory.hpp"

// Test-only function table: the kernel links the dispatcher, which needs the generated table.
const FuncEntry g_func_table[] = {{0u, nullptr}};
const size_t g_func_count = 0;

using fab::hle::make_header;
using fab::kern::reset_memory_for_tests;
using fab::kern::reset_objects_for_tests;

TEST_CASE("ipc header known encodings") {
    using namespace fab::hle;
    CHECK(make_header(0x0005u, 4u, 0u) == 0x00050100u);
    CHECK(make_header(0x0001u, 0u, 2u) == 0x00010002u);
}

TEST_CASE("ipc header split inverts make") {
    using namespace fab::hle;
    const uint32_t header = make_header(0x0002u, 1u, 2u);
    uint32_t cmd_id = 0;
    uint32_t normal_words = 0;
    uint32_t translate_words = 0;
    split_header(header, &cmd_id, &normal_words, &translate_words);
    CHECK(cmd_id == 0x0002u);
    CHECK(normal_words == 1u);
    CHECK(translate_words == 2u);
}

TEST_CASE("ipc translate descriptors parsed") {
    using namespace fab::hle;

    std::vector<uint32_t> words;
    words.push_back(make_header(0x0001, 0, 11));

    // (a) copy handle descriptor + handle
    words.push_back(0x00000000u);
    words.push_back(0x7u);

    // (b) move handle descriptor (count 2) + handles
    words.push_back(0x04000010u);
    words.push_back(0x11u);
    words.push_back(0x12u);

    // (c) calling process ID descriptor + placeholder
    words.push_back(0x00000020u);
    words.push_back(0x0u);

    // (d) static buffer descriptor + address
    words.push_back((0x20u << 14) | (3u << 10) | 0x2u);
    words.push_back(0x1000u);

    // (e) mapped buffer descriptor + address
    words.push_back((0x100u << 4) | 0x8u | (3u << 1));
    words.push_back(0x2000u);

    REQUIRE(words.size() == 12u);

    IpcRequest req{};
    const bool ok = parse_request(words.data(), static_cast<uint32_t>(words.size()),
                                  0x00104B30u, &req);

    CHECK(ok);
    CHECK(req.cmd_id == 0x0001u);
    CHECK(req.handles == std::vector<uint32_t>{0x7u, 0x11u, 0x12u});
    CHECK(req.buffers.size() == 2u);

    if (req.buffers.size() == 2u) {
        CHECK(req.buffers[0].addr == 0x1000u);
        CHECK(req.buffers[0].size == 0x20u);
        CHECK(req.buffers[0].kind == 3);

        CHECK(req.buffers[1].addr == 0x2000u);
        CHECK(req.buffers[1].size == 0x100u);
        CHECK(req.buffers[1].kind == 0x103);
    }

    CHECK(req.caller_pc == 0x00104B30u);
}

namespace {

const uint32_t kGuestStr = 0x00100000u;
const uint32_t kTls      = 0x1FF82000u;

void hle_setup() {
    fab::mem_init();
    if (!fab::mem_is_mapped(kGuestStr)) {
        fab::mem_map(kGuestStr, 0x1000u, true);
    }
    if (!fab::mem_is_mapped(kTls)) {
        fab::mem_map(kTls, 0x1000u, true);
    }

    reset_objects_for_tests();
    reset_memory_for_tests();
    fab::kern::reset_svc_for_tests();
    fab::hle::reset_for_tests();
    fab::kern::set_log_sink(nullptr);
    fab::kern::g_trace_svc = false;
}

void write_guest_cstr(uint32_t addr, const char* s) {
    for (const char* p = s;; ++p) {
        MEM_WRITE8(addr, static_cast<uint8_t>(*p));
        if (*p == '\0') break;
        ++addr;
    }
}

void write_guest_word(uint32_t addr, uint32_t v) {
    MEM_WRITE32(addr, v);
}

uint32_t read_guest_word(uint32_t addr) {
    return static_cast<uint32_t>(MEM_READ32(addr));
}

bool run_as_driver(std::function<void(fab::kern::KThread*)> body,
                   std::chrono::milliseconds limit) {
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

TEST_CASE("ipc response written to command buffer") {
    using namespace fab::hle;
    IpcResponse r(0x0002u);
    r.set_result(0u);
    r.add_value(0x55u);
    r.add_copy_handle(0x9u);
    uint32_t words[16] = {};
    const uint32_t n = write_response(r, words, 16);
    CHECK(n == 5);
    CHECK(words[0] == make_header(0x0002u, 2u, 2u));
    CHECK(words[1] == 0u);
    CHECK(words[2] == 0x55u);
    CHECK(words[3] == 0x00000000u);
    CHECK(words[4] == 0x9u);
}

TEST_CASE("ipc response error result has no handles") {
    using namespace fab::hle;
    IpcResponse e(0x0005u);
    e.set_result(0xD8E06406u);
    uint32_t w2[4] = {};
    const uint32_t n2 = write_response(e, w2, 4);
    CHECK(n2 == 2);
    CHECK(w2[0] == make_header(0x0005u, 1u, 0u));
    CHECK(w2[1] == 0xD8E06406u);
}

namespace {

struct StopRecord {
  bool stopped = false;
  int kind = -1;
  int exit_code = -1;
  std::string msg;
};

StopRecord g_stop;

void record_stop(int kind, int exit_code, const char* msg, void* user) {
  (void)user;
  g_stop = StopRecord{true, kind, exit_code, msg ? msg : ""};
}

template <class F>
StopRecord run_guarded(F fn) {
  g_stop = StopRecord{};
  std::jmp_buf jb;
  if (setjmp(jb) == 0) {
    fab_stop_arm(&jb, record_stop, nullptr);
    fn();
    fab_stop_disarm();
  } else {
    fab_stop_disarm();
    g_stop.stopped = true;
  }
  return g_stop;
}

}  // namespace

namespace {

class EchoService : public fab::hle::Service {
public:
    EchoService() : Service("test:") {}

    bool has_command(uint32_t cmd_id) const override {
        return cmd_id == 0x0001u;
    }

    void handle(const fab::hle::IpcRequest& req, fab::hle::IpcResponse& resp) override {
        (void)req;
        resp.set_result(0u);
        resp.add_value(0x1234u);
    }
};
} // namespace

TEST_CASE("srv connect, GetServiceHandle and SendSyncRequest reach the service") {
    hle_setup();
    fab::hle::install();
    fab::hle::register_service(std::make_shared<EchoService>());

    uint32_t session = 0;
    uint32_t test_handle = 0;
    uint32_t srv_result = 0xFFFFFFFFu;
    uint32_t get_r0 = 0xFFFFFFFFu;
    uint32_t echo_value = 0;
    uint32_t echo_result = 0xFFFFFFFFu;
    uint32_t connect_r0 = 0xFFFFFFFFu;

    const bool finished = run_as_driver(
        [&](fab::kern::KThread* t) {
            CPUContext& c = t->ctx;
            constexpr uint32_t pc = 0x00104B30u;

            // (1) Connect to the "srv:" service.
            write_guest_cstr(kGuestStr, "srv:");
            c.r[1] = kGuestStr;
            svc_dispatch(&c, 0x2D, pc);
            connect_r0 = c.r[0];
            session = c.r[1];

            // (2) GetServiceHandle for the test service.
            write_guest_word(kTls + 0x80, make_header(0x0005u, 4u, 0u));
            write_guest_word(kTls + 0x84, 0x74736574u); // "test"
            write_guest_word(kTls + 0x88, 0x0000003Au);
            write_guest_word(kTls + 0x8C, 5u);
            write_guest_word(kTls + 0x90, 0u);
            c.r[0] = session;
            svc_dispatch(&c, 0x32, pc);
            get_r0 = c.r[0];
            srv_result = read_guest_word(kTls + 0x84);
            test_handle = read_guest_word(kTls + 0x8C);

            // (3) SendSyncRequest to the service handle.
            write_guest_word(kTls + 0x80, make_header(0x0001u, 0u, 0u));
            c.r[0] = test_handle;
            svc_dispatch(&c, 0x32, pc);
            get_r0 = c.r[0];
            echo_result = read_guest_word(kTls + 0x84);
            echo_value = read_guest_word(kTls + 0x88);
        },
        std::chrono::milliseconds(2000));

    CHECK(finished);
    CHECK(connect_r0 == 0u);
    CHECK(session != 0u);
    CHECK(get_r0 == 0u);
    CHECK(srv_result == 0u);
    CHECK(test_handle != 0u);
    CHECK(echo_result == 0u);
    CHECK(echo_value == 0x1234u);
}

TEST_CASE("unknown service name is rejected") {
    hle_setup();
    fab::hle::install();

    uint32_t connect_r0 = 0xFFFFFFFFu;
    uint32_t bad_connect_r0 = 0xFFFFFFFFu;
    uint32_t get_r0 = 0xFFFFFFFFu;
    uint32_t get_result = 0xFFFFFFFFu;
    uint32_t resp_header = 0;
    uint32_t resp_extra = 0;

    const bool finished = run_as_driver([&](fab::kern::KThread* t) {
        CPUContext& c = t->ctx;
        constexpr uint32_t pc = 0x00104B30u;

        // (1) Connect to the service by name.
        write_guest_cstr(kGuestStr, "srv:");
        c.r[1] = kGuestStr;
        svc_dispatch(&c, 0x2D, pc);
        connect_r0 = c.r[0];
        const uint32_t session = c.r[1];

        // (2) Build the request buffer in TLS memory.
        write_guest_word(kTls + 0x80, make_header(0x0005u, 4u, 0u));
        write_guest_word(kTls + 0x84, 0x65706F6Eu);
        write_guest_word(kTls + 0x88, 0x0000003Au);
        write_guest_word(kTls + 0x8C, 5u);
        write_guest_word(kTls + 0x90, 0u);

        // (3) Send the request and read back the response.
        c.r[0] = session;
        svc_dispatch(&c, 0x32, pc);
        get_r0 = c.r[0];
        resp_header = read_guest_word(kTls + 0x80);
        get_result = read_guest_word(kTls + 0x84);
        resp_extra = read_guest_word(kTls + 0x88);

        // (4) Connecting to an unknown service name must fail.
        write_guest_cstr(kGuestStr + 0x40, "nope:");
        c.r[1] = kGuestStr + 0x40;
        svc_dispatch(&c, 0x2D, pc);
        bad_connect_r0 = c.r[0];
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
    CHECK(connect_r0 == 0u);
    CHECK(get_r0 == 0u);
    CHECK(resp_header == make_header(0x0005u, 1u, 0u));
    CHECK(get_result == 0xD8E06406u);
    CHECK(resp_extra == 0x0000003Au);
    CHECK(bad_connect_r0 == 0xD8E06406u);
}

TEST_CASE("unknown IPC command in strict mode stops with exit 4") {
    hle_setup();
    fab::hle::install();
    fab::hle::set_strict(true);
    StopRecord st{};

    const bool finished = run_as_driver([&](fab::kern::KThread* t) {
        CPUContext& c = t->ctx;
        constexpr uint32_t pc = 0x00104B30u;

        write_guest_cstr(kGuestStr, "srv:");
        c.r[1] = kGuestStr;
        svc_dispatch(&c, 0x2D, pc);
        const uint32_t session = c.r[1];

        write_guest_word(kTls + 0x80, make_header(0x0077u, 0u, 0u));
        c.r[0] = session;

        st = run_guarded([&] { svc_dispatch(&c, 0x32, pc); });
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
    CHECK(st.stopped);
    CHECK(st.kind == 1);
    CHECK(st.exit_code == 4);
    CHECK(st.msg == "UNIMPL IPC srv: cmd 0x00770000 at 0x00104B30");
}

TEST_CASE("unknown IPC command in tolerant mode logs and answers 0xD900182F") {
    hle_setup();
    fab::hle::install();
    fab::hle::set_strict(false);

    std::vector<std::string> lines;
    fab::kern::set_log_sink([&lines](const std::string& s) { lines.push_back(s); });

    uint32_t svc_r0 = 0xFFFFFFFFu, resp_header = 0, resp_result = 0;

    const bool finished = run_as_driver(
        [&](fab::kern::KThread* t) {
            CPUContext& c = t->ctx;
            constexpr uint32_t pc = 0x00104B30u;

            write_guest_cstr(kGuestStr, "srv:");
            c.r[1] = kGuestStr;
            svc_dispatch(&c, 0x2D, pc);
            const uint32_t session = c.r[1];

            write_guest_word(kTls + 0x80, make_header(0x0077u, 0u, 0u));
            c.r[0] = session;

            svc_dispatch(&c, 0x32, pc);
            svc_r0      = c.r[0];
            resp_header = read_guest_word(kTls + 0x80);
            resp_result = read_guest_word(kTls + 0x84);
        },
        std::chrono::milliseconds(2000));

    CHECK(finished);
    CHECK(svc_r0 == 0u);
    CHECK(resp_header == make_header(0x0077u, 1u, 0u));
    CHECK(resp_result == 0xD900182Fu);

    CHECK(lines.size() == 1u);
    if (!lines.empty()) {
        CHECK(lines[0] == "UNIMPL IPC srv: cmd 0x00770000 at 0x00104B30");
    }

    fab::kern::set_log_sink(nullptr);
    fab::hle::set_strict(true);
}

namespace {

class BareService : public fab::hle::Service {
public:
    BareService() : Service("bare:") {}

    void handle(const fab::hle::IpcRequest& req, fab::hle::IpcResponse& resp) override {
        (void)req;
        resp.set_result(0u);
    }
};

} // namespace

TEST_CASE("service without has_command treats every command as unknown (strict)") {
    hle_setup();
    fab::hle::install();
    fab::hle::register_service(std::make_shared<BareService>());
    fab::hle::set_strict(true);

    constexpr uint32_t pc = 0x00104B30u;
    StopRecord st{};
    uint32_t session = 0u;

    const bool finished = run_as_driver([&](fab::kern::KThread* t) {
        CPUContext& c = t->ctx;

        write_guest_cstr(kGuestStr, "bare:");
        c.r[1] = kGuestStr;
        svc_dispatch(&c, 0x2D, pc);
        session = c.r[1];

        write_guest_word(kTls + 0x80, make_header(0x0001u, 0u, 0u));
        c.r[0] = session;
        st = run_guarded([&] { svc_dispatch(&c, 0x32, pc); });
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
    CHECK(st.stopped);
    CHECK(st.kind == 1);
    CHECK(st.exit_code == 4);
    CHECK(st.msg == "UNIMPL IPC bare: cmd 0x00010000 at 0x00104B30");
}

TEST_CASE("ipc response carries a static buffer descriptor") {
    using namespace fab::hle;

    IpcResponse r(0x0003u);
    r.set_result(0u);
    r.add_static_buffer(2u, 0x00200000u, 0x40u);

    uint32_t words[8] = {};
    const uint32_t n = write_response(r, words, 8);

    CHECK(n == 4u);
    CHECK(words[0] == make_header(0x0003u, 1u, 2u));
    CHECK(words[1] == 0u);
    CHECK(words[2] == ((0x40u << 14) | (2u << 10) | 0x2u));
    CHECK(words[3] == 0x00200000u);

    uint32_t small[2] = {};
    CHECK(write_response(r, small, 2) == 0u);
}

TEST_CASE("client static buffer descriptor is read from TLS+0x180") {
    hle_setup();

    bool found = false;
    bool bad_id_ok = true;
    uint32_t addr = 0, size = 0;

    const bool finished = run_as_driver(
        [&](fab::kern::KThread*) {
            write_guest_word(kTls + 0x180u + 8u * 3u, (0x40u << 14) | (3u << 10) | 0x2u);
            write_guest_word(kTls + 0x180u + 8u * 3u + 4u, 0x00300000u);

            found = fab::hle::client_static_buffer(3u, &addr, &size);
            bad_id_ok = fab::hle::client_static_buffer(16u, &addr, &size);
        },
        std::chrono::milliseconds(2000));

    CHECK(finished);
    CHECK(found);
    CHECK(addr == 0x00300000u);
    CHECK(size == 0x40u);
    CHECK(!bad_id_ok);
}

TEST_CASE("service without has_command answers 0xD900182F in tolerant mode") {
    hle_setup();
    fab::hle::install();
    fab::hle::register_service(std::make_shared<BareService>());
    fab::hle::set_strict(false);

    std::vector<std::string> lines;
    fab::kern::set_log_sink([&lines](const std::string& s) { lines.push_back(s); });

    constexpr uint32_t pc = 0x00104B30u;
    uint32_t svc_r0 = 0xFFFFFFFFu, resp_header = 0, resp_result = 0;

    const bool finished = run_as_driver([&](fab::kern::KThread* t) {
        CPUContext& c = t->ctx;
        write_guest_cstr(kGuestStr, "bare:");
        c.r[1] = kGuestStr;
        svc_dispatch(&c, 0x2D, pc);

        const uint32_t session = c.r[1];
        write_guest_word(kTls + 0x80, make_header(0x0001u, 0u, 0u));
        c.r[0] = session;
        svc_dispatch(&c, 0x32, pc);

        svc_r0 = c.r[0];
        resp_header = read_guest_word(kTls + 0x80);
        resp_result = read_guest_word(kTls + 0x84);
    }, std::chrono::milliseconds(2000));

    CHECK(finished);
    CHECK(svc_r0 == 0u);
    CHECK(resp_header == make_header(0x0001u, 1u, 0u));
    CHECK(resp_result == 0xD900182Fu);
    CHECK(lines.size() == 1u);
    if (!lines.empty()) {
        CHECK(lines[0] == "UNIMPL IPC bare: cmd 0x00010000 at 0x00104B30");
    }

    fab::kern::set_log_sink(nullptr);
    fab::hle::set_strict(true);
}

TEST_CASE("ipc response groups copy handles into one descriptor") {
    using namespace fab::hle;

    IpcResponse r(0x0001u);
    r.set_result(0u);
    r.add_copy_handle(0x11u);
    r.add_copy_handle(0x12u);

    uint32_t words[16] = {};
    const uint32_t n = write_response(r, words, 16);

    CHECK(n == 5u);
    CHECK(words[0] == make_header(0x0001u, 1u, 3u)); // one normal word (result), translate = 1 descriptor + 2 handles
    CHECK(words[1] == 0u);                           // result
    CHECK(words[2] == 0x04000000u);                  // one copy descriptor covering 2 handles: (2-1) << 26
    CHECK(words[3] == 0x11u);
    CHECK(words[4] == 0x12u);
}
