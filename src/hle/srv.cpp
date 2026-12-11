#include <cstdint>
#include <memory>
#include <string>

#include "hle/ipc.hpp"
#include "hle/service.hpp"
#include "runtime/kernel/handles.hpp"
#include "runtime/kernel/svc.hpp"

namespace fab {
namespace hle {

namespace {

class SrvService : public Service {
public:
    SrvService() : Service("srv:") {}

    bool has_command(uint32_t cmd_id) const override {
        return cmd_id == 0x0001u || cmd_id == 0x0002u || cmd_id == 0x0005u;
    }

    void handle(const IpcRequest& req, IpcResponse& resp) override {
        switch (req.cmd_id) {
            case 0x0001u:
                resp.set_result(0u);
                break;
            case 0x0002u:
                enable_notification(resp);
                break;
            case 0x0005u:
                get_service_handle(req, resp);
                break;
            default:
                resp.set_result(0xD900182Fu);
                break;
        }
    }

private:
    static void enable_notification(IpcResponse& resp);
    static void get_service_handle(const IpcRequest& req, IpcResponse& resp);
};

void SrvService::enable_notification(IpcResponse& resp) {
  auto sem = std::make_shared<fab::kern::KSemaphore>(0, 1);
  const uint32_t h = fab::kern::process_handle_table().add(sem);
  resp.set_result(0u);
  resp.add_copy_handle(h);
}

void SrvService::get_service_handle(const IpcRequest& req, IpcResponse& resp) {
  if (req.normal.size() < 2) {
    resp.set_result(0xD900182Fu);
    return;
  }

  char name[9] = {};
  for (int k = 0; k < 4; ++k) {
    name[k] = static_cast<char>((req.normal[0] >> (8 * k)) & 0xFFu);
  }
  for (int k = 0; k < 4; ++k) {
    name[4 + k] = static_cast<char>((req.normal[1] >> (8 * k)) & 0xFFu);
  }
  name[8] = '\0';

  std::string port(name);
  auto svc = fab::hle::find_service(port);
  if (!svc) {
    resp.set_result(0xD8E06406u);
    return;
  }

  const uint32_t h = fab::kern::process_handle_table().add(svc);
  resp.set_result(0u);
  resp.add_copy_handle(h);
}

} // namespace

std::shared_ptr<Service> make_srv_service() {
    return std::make_shared<SrvService>();
}

void install() {
    register_service(make_srv_service());
    fab::kern::set_ipc_hooks(&ipc_connect, &ipc_request);
}

} // namespace hle
} // namespace fab
