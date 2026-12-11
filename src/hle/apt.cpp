#include <cstdint>
#include <memory>

#include "hle/ipc.hpp"
#include "hle/misc_services.hpp"
#include "hle/service.hpp"
#include "runtime/kernel/handles.hpp"
#include "runtime/kernel/objects.hpp"

namespace fab {
namespace hle {

namespace {

void get_lock_handle_cmd(fab::hle::IpcResponse& resp)
{
    auto mutex = std::make_shared<fab::kern::KMutex>();
    const uint32_t h = fab::kern::process_handle_table().add(mutex);
    resp.set_result(0u);
    resp.add_value(0u);      // applet attributes
    resp.add_value(0u);      // APT state flags
    resp.add_copy_handle(h); // lock handle
}

void initialize_cmd(fab::hle::IpcResponse& resp) {
    auto notify = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::OneShot);
    auto resume = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::OneShot);

    const uint32_t hn = fab::kern::process_handle_table().add(notify);
    const uint32_t hr = fab::kern::process_handle_table().add(resume);

    fab::kern::signal_and_yield([resume]() { resume->set(); });

    resp.set_result(0u);
    resp.add_copy_handle(hn);
    resp.add_copy_handle(hr);
}

constexpr uint32_t kAptNoParameter = 0xD8A0A03Fu;

void receive_parameter_cmd(fab::hle::IpcResponse& resp, bool& wakeup_pending, bool consume) {
    if (!wakeup_pending) {
        resp.set_result(kAptNoParameter);
        return;
    }

    resp.set_result(0u);
    resp.add_value(0x101u);   // sender: home menu applet id
    resp.add_value(1u);       // command: Wakeup
    resp.add_value(0u);       // actual parameter size
    resp.add_copy_handle(0u); // parameter handle: none

    uint32_t buf_addr = 0u;
    uint32_t buf_size = 0u;
    (void)fab::hle::client_static_buffer(0u, &buf_addr, &buf_size); // the SDK's static buffer 0 address from TLS

    resp.add_static_buffer(0u, buf_addr, 0u); // static buffer descriptor, size 0, id 0

    if (consume) {
        wakeup_pending = false;
    }
}

constexpr uint32_t kAptNotAvailable = 0xD8A0A0FFu;

class AptService final : public fab::hle::Service {
public:
    AptService() : Service("APT:U") {}

    bool has_command(uint32_t cmd_id) const override {
        switch (cmd_id) {
            case 0x0001u:
            case 0x0002u:
            case 0x0003u:
            case 0x000Bu:
            case 0x000Du:
            case 0x000Eu:
            case 0x0043u:
            case 0x0044u:
            case 0x004Bu:
            case 0x004Fu:
            case 0x0050u:
                return true;
            default:
                return false;
        }
    }

    void handle(const fab::hle::IpcRequest& req, fab::hle::IpcResponse& resp) override {
        switch (req.cmd_id) {
            case 0x0001u:
                get_lock_handle_cmd(resp);
                break;
            case 0x0002u:
                initialize_cmd(resp);
                break;
            case 0x0003u:
                resp.set_result(0u);
                break;
            case 0x000Bu:
                resp.set_result(0u);
                resp.add_value(0u);
                break;
            case 0x000Du:
                receive_parameter_cmd(resp, wakeup_pending_, true);
                break;
            case 0x000Eu:
                receive_parameter_cmd(resp, wakeup_pending_, false);
                break;
            case 0x0043u:
                resp.set_result(0u);
                resp.add_value(0u);
                break;
            case 0x0044u:
                resp.set_result(kAptNotAvailable);
                break;
            case 0x004Bu:
                resp.set_result(0u);
                break;
            case 0x004Fu:
                cpu_limit_ = (req.normal.size() < 2) ? 0u : req.normal[1];
                resp.set_result(0u);
                break;
            case 0x0050u:
                resp.set_result(0u);
                resp.add_value(cpu_limit_);
                break;
            default:
                resp.set_result(0xD900182Fu);
                break;
        }
    }

private:
    bool wakeup_pending_ = true;
    uint32_t cpu_limit_ = 0x1Eu;
};

}  // namespace

std::shared_ptr<fab::hle::Service> make_apt_service() {
    return std::make_shared<AptService>();
}

}  // namespace hle
}  // namespace fab
