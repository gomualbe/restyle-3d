#include "hle/service.hpp"

#include <cstdio>

#include "fabstyle/cpu_context.h"
#include "fabstyle/guest_control.h"
#include "fabstyle/mem.h"
#include "runtime/kernel/handles.hpp"
#include "runtime/kernel/scheduler.hpp"
#include "runtime/kernel/svc.hpp"

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <functional>

namespace fab::hle {

Service::Service(std::string name) : fab::kern::KObject(), name_(std::move(name)) {}

const std::string& Service::name() const { return name_; }

bool Service::should_wait(fab::kern::KThread* t) const { (void)t; return false; }

void Service::acquire(fab::kern::KThread* t) { (void)t; }

namespace {
std::map<std::string, std::shared_ptr<Service>, std::less<>> g_services;
}  // namespace

void register_service(std::shared_ptr<Service> svc) {
    g_services[svc->name()] = std::move(svc);
}

std::shared_ptr<Service> find_service(std::string_view name) {
    auto it = g_services.find(name);
    if (it == g_services.end()) return nullptr;
    return it->second;
}

namespace {
bool g_strict = true;
} // namespace

void set_strict(bool strict_mode) { g_strict = strict_mode; }

bool strict() { return g_strict; }

void reset_for_tests() {
    g_services.clear();
    g_strict = true;
    fab::kern::set_ipc_hooks(nullptr, nullptr);
}

uint32_t ipc_connect(const std::string& port, uint32_t* out_handle) {
  auto service = fab::hle::find_service(port);
  if (!service) {
    return 0xD8E06406u;
  }

  const uint32_t h = fab::kern::process_handle_table().add(service);
  if (out_handle != nullptr) {
    *out_handle = h;
  }
  return 0u;
}

namespace {

void report_unknown_command(const std::string& service_name, uint32_t header, uint32_t pc)
{
    char buf[192];
    snprintf(buf, sizeof buf, "UNIMPL IPC %s cmd 0x%08X at 0x%08X",
             service_name.c_str(), header, pc);

    if (strict()) {
        fab_guest_stop(FAB_STOP_FAULTED, 4, buf);
    } else {
        fab::kern::log_svc_line(buf);
    }
}

void write_response_to_guest(const IpcResponse& resp, uint32_t base) {
    uint32_t words[64] = {};
    const uint32_t n = write_response(resp, words, 64u);
    for (uint32_t i = 0u; i < n; ++i) {
        MEM_WRITE32(base + 4u * i, words[i]);
    }
}

}  // namespace

uint32_t ipc_request(uint32_t session_handle) {
    auto svc = std::dynamic_pointer_cast<Service>(fab::kern::process_handle_table().get(session_handle));
    if (!svc) return 0xD8E007F7u;

    CPUContext* ctx = fab_current_ctx();
    if (ctx == nullptr) return 0xD8E007F7u;

    const uint32_t base = ctx->tls + 0x80u;
    uint32_t cmd = 0, n = 0, t = 0;
    split_header(MEM_READ32(base), &cmd, &n, &t);
    const uint32_t total = 1u + n + t;
    if (total > 64u) return 0xD900182Fu;

    uint32_t words[64] = {};
    for (uint32_t i = 0; i < total; ++i) {
        words[i] = MEM_READ32(base + 4u * i);
    }

    const uint32_t pc = fab::kern::current_svc_pc();
    IpcRequest req;
    if (!parse_request(words, total, pc, &req)) return 0xD900182Fu;

    IpcResponse resp(req.cmd_id);

    if (!svc->has_command(req.cmd_id)) {
        report_unknown_command(svc->name(), req.header, pc);
        resp.set_result(0xD900182Fu);
    } else {
        svc->handle(req, resp);
    }

    write_response_to_guest(resp, base);

    if (fab::kern::g_trace_svc) {
        char buf[160];
        snprintf(buf, sizeof buf, "IPC %s 0x%08X -> 0x%08X", svc->name().c_str(), req.header, resp.result());
        fab::kern::log_svc_line(buf);
    }

    return 0u;
}

}  // namespace fab::hle
