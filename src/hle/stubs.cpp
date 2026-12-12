#include <cstdint>
#include <memory>
#include <string>
#include <utility>

#include "hle/hid.hpp"
#include "hle/ipc.hpp"
#include "hle/misc_services.hpp"
#include "hle/service.hpp"
#include "runtime/kernel/handles.hpp"
#include "runtime/kernel/objects.hpp"

namespace fab {
namespace hle {

namespace {

void get_semaphore_event_handle_cmd(fab::hle::IpcResponse& resp) {
    auto ev = std::make_shared<fab::kern::KEvent>(fab::kern::ResetType::OneShot);
    const uint32_t h = fab::kern::process_handle_table().add(ev);
    resp.set_result(0u);
    resp.add_copy_handle(h);
}

class DspService final : public fab::hle::Service {
public:
    DspService() : Service("dsp::DSP") {}

    bool has_command(uint32_t cmd_id) const override {
        switch (cmd_id) {
            case 0x0001u:
            case 0x0002u:
            case 0x000Cu:
            case 0x000Du:
            case 0x0010u:
            case 0x0011u:
            case 0x0012u:
            case 0x0013u:
            case 0x0014u:
            case 0x0015u:
            case 0x0016u:
            case 0x0017u:
            case 0x001Fu:
                return true;
            default:
                return false;
        }
    }

    void handle(const fab::hle::IpcRequest& req, fab::hle::IpcResponse& resp) override {
        switch (req.cmd_id) {
            case 0x0001u:
                resp.set_result(0u);
                resp.add_value(1u); // data started, matches LoadComponent loaded
                break;

            case 0x0002u: // RecvDataIsReady: ready
                resp.set_result(0u);
                resp.add_value(1u);
                break;

            case 0x000Cu: // ConvertProcessAddressFromDspDram
                resp.set_result(0u);
                resp.add_value(0x1FF00000u + 2u * (req.normal.empty() ? 0u : req.normal[0]));
                break;

            case 0x000Du: // WriteProcessPipe
                resp.set_result(0u);
                break;

            case 0x0010u: // ReadPipeIfPossible: 0 bytes
                resp.set_result(0u);
                resp.add_value(0u);
                break;

            case 0x0011u: // LoadComponent: loaded, firmware not run
                resp.set_result(0u);
                resp.add_value(1u);
                break;

            case 0x0012u: // UnloadComponent
                resp.set_result(0u);
                break;

            case 0x0013u: // FlushDataCache
                resp.set_result(0u);
                break;

            case 0x0014u: // InvalidateDataCache
                resp.set_result(0u);
                break;

            case 0x0015u: // RegisterInterruptEvents
                resp.set_result(0u);
                break;

            case 0x0016u: // GetSemaphoreEventHandle
                get_semaphore_event_handle_cmd(resp);
                break;

            case 0x0017u: // SetSemaphoreMask
                resp.set_result(0u);
                break;

            case 0x001Fu: // GetHeadphoneStatus: not plugged
                resp.set_result(0u);
                resp.add_value(0u);
                break;

            default:
                resp.set_result(0xD900182Fu);
                break;
        }
    }
};

class NdmService final : public fab::hle::Service {
public:
    NdmService() : Service("ndm:u") {}

    bool has_command(uint32_t cmd_id) const override {
        return cmd_id == 0x0006u || cmd_id == 0x0007u || cmd_id == 0x0014u ||
               cmd_id == 0x0015u;
    }

    void handle(const fab::hle::IpcRequest& req, fab::hle::IpcResponse& res) override {
        switch (req.cmd_id) {
            case 0x0006u: // SuspendDaemons(mask)
            case 0x0007u: // ResumeDaemons(mask)
            case 0x0014u:
            case 0x0015u:
                // No network daemons are emulated.
                res.set_result(0u);
                return;
            default:
                res.set_result(0xD900182Fu);
                return;
        }
    }
};

class StubService final : public fab::hle::Service {
public:
    explicit StubService(std::string name) : Service(std::move(name)) {}

    bool has_command(uint32_t cmd_id) const override { (void)cmd_id; return false; }

    void handle(const fab::hle::IpcRequest& req, fab::hle::IpcResponse& resp) override {
        (void)req;
        resp.set_result(0xD900182Fu);
    }
};

}  // namespace

std::shared_ptr<fab::hle::Service> make_dsp_service()     { return std::make_shared<DspService>(); }
std::shared_ptr<fab::hle::Service> make_ndm_service()     { return std::make_shared<NdmService>(); }
std::shared_ptr<fab::hle::Service> make_y2r_service()     { return std::make_shared<StubService>("y2r:u"); }
std::shared_ptr<fab::hle::Service> make_gsp_lcd_service() { return std::make_shared<StubService>("gsp::Lcd"); }
std::shared_ptr<fab::hle::Service> make_err_service()     { return std::make_shared<StubService>("err:f"); }

void install_misc_services() {
    fab::hle::register_service(make_apt_service());
    fab::hle::register_service(make_cfg_service());
    fab::hle::register_service(make_dsp_service());
    fab::hle::register_service(make_ndm_service());
    fab::hle::register_service(make_y2r_service());
    fab::hle::register_service(make_gsp_lcd_service());
    fab::hle::register_service(make_err_service());
    fab::hle::install_hid_service();
}

}  // namespace hle
}  // namespace fab
