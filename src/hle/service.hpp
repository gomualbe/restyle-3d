#ifndef FABSTYLE_HLE_SERVICE_HPP
#define FABSTYLE_HLE_SERVICE_HPP

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "hle/ipc.hpp"
#include "runtime/kernel/objects.hpp"
#include "runtime/kernel/kthread.hpp"

namespace fab::hle {

// A named, reference-counted IPC endpoint. Services are owned by the service
// manager registry and dispatched to through handle_request().
class Service : public fab::kern::KObject {
public:
    explicit Service(std::string name);
    ~Service() override = default;

    // True while this service has no pending request, so the calling thread may
    // block on it instead of spinning.
    bool should_wait(fab::kern::KThread* t) const override;

    // Called when a client takes a reference to this service (session opened).
    void acquire(fab::kern::KThread* t) override;

    // Dispatch one request. Implementations fill resp and set its result code.
    virtual void handle(const IpcRequest& req, IpcResponse& resp) = 0;

    // Commands are unknown unless a service lists them here; unknown commands follow the unknown-command policy.
    virtual bool has_command(uint32_t cmd_id) const { (void)cmd_id; return false; }

    const std::string& name() const;

private:
    std::string name_;
};

// Registry ---------------------------------------------------------------

// Takes ownership of svc under its own name. Replaces any previous service
// registered with the same name.
void register_service(std::shared_ptr<Service> svc);

// Returns nullptr when no service is registered under that name.
std::shared_ptr<Service> find_service(std::string_view name);

// When strict is true, requests to unknown ports / unimplemented commands are
// reported as errors instead of being silently accepted. Defaults to true.
void set_strict(bool strict);
bool strict();

// Drops every registered service, restores the default strict mode and clears
// any installed IPC hooks. Intended for test isolation.
void reset_for_tests();

// srv: ---------------------------------------------------------------

// Registers the built-in "srv:" service (GetServiceHandle / RegisterClient /
// UnregisterClient / control) and installs the process-wide IPC hooks that
// route requests into it.
void install();

std::shared_ptr<Service> make_srv_service();

// Low-level entry points ----------------------------------------------

// Resolves port to a session handle written to *out_handle; returns an IPC
// result code (0 on success).
uint32_t ipc_connect(const std::string& port, uint32_t* out_handle);

// Sends the request queued on session_handle and returns an IPC result code.
uint32_t ipc_request(uint32_t session_handle);

}  // namespace fab::hle

#endif  // FABSTYLE_HLE_SERVICE_HPP
