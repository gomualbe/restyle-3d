#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "fabstyle/guest_control.h"
#include "hle/hid.hpp"
#include "hle/ipc.hpp"
#include "hle/misc_services.hpp"
#include "hle/service.hpp"
#include "runtime/kernel/handles.hpp"
#include "runtime/kernel/objects.hpp"

namespace fab {
namespace hle {

std::string describe_fatal_error(const std::vector<uint32_t>& words) {
    if (words.size() < 4u) {
        return "GUEST FATAL ERROR (truncated)";
    }

    const uint32_t type   = static_cast<uint32_t>(words[0] & 0xFFu);
    const uint32_t rev    = static_cast<uint32_t>((words[0] >> 8) & 0xFFu);
    const uint32_t result = words[1];
    const uint32_t pc     = words[2];
    const uint32_t pid    = words[3];

    char buf[128];
    std::snprintf(buf, sizeof(buf), "GUEST FATAL ERROR type=%u rev=%u result=0x%08X pc=0x%08X pid=0x%X",
                  type, rev, result, pc, pid);

    return std::string(buf);
}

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
            case 0x0007u: // SetSemaphore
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

            case 0x0007u: // SetSemaphore: no DSP firmware running, nothing to signal
                resp.set_result(0u);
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
            case 0x0014u: // OverrideDefaultDaemons(mask)
            case 0x0015u: // ResetDefaultDaemons
                // No network daemons are emulated.
                res.set_result(0u);
                return;
            default:
                res.set_result(0xD900182Fu);
                return;
        }
    }
};

class ErrService final : public fab::hle::Service {
public:
    ErrService() : Service("err:f") {}

    bool has_command(uint32_t cmd_id) const override {
        return cmd_id == 0x0001u;
    }

    void handle(const fab::hle::IpcRequest& req, fab::hle::IpcResponse& resp) override {
        if (req.cmd_id == 0x0001u) {
            std::string msg = describe_fatal_error(req.normal);
            fab_guest_stop(FAB_STOP_FAULTED, 4, msg.c_str());

            resp.set_result(0u);
            return;
        }

        resp.set_result(0xD900182Fu);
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
std::shared_ptr<fab::hle::Service> make_err_service()     { return std::make_shared<ErrService>(); }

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
