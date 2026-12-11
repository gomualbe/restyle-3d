#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "fabstyle/mem.h"
#include "hle/fs_archive.hpp"
#include "hle/ipc.hpp"
#include "hle/misc_services.hpp"
#include "hle/service.hpp"

namespace fab {
namespace hle {

namespace {

std::string g_cfg_username = "FabStyle";
uint8_t g_system_language = 0;

std::vector<uint8_t> cfg_block_bytes(uint32_t block_id, uint32_t size) {
    std::vector<uint8_t> out(static_cast<std::size_t>(size), 0);

    switch (block_id) {
        case 0x000A0002u: // language
            if (!out.empty()) {
                out[0] = g_system_language;
            }
            break;

        case 0x000A0000u: { // username (UTF-16LE, no terminator written)
            const std::u16string u16 = fab::hle::utf8_to_utf16(g_cfg_username);
            for (std::size_t i = 0; i < u16.size(); ++i) {
                if (2 * i + 1 >= out.size()) break;
                const char16_t c = u16[i];
                out[2 * i]     = static_cast<uint8_t>(c & 0xFFu);
                out[2 * i + 1] = static_cast<uint8_t>((static_cast<uint32_t>(c) >> 8) & 0xFFu);
            }
            break;
        }

        default:
            break; // leave all zero
    }

    return out;
}

}  // namespace

void set_system_language(uint8_t code) {
    g_system_language = code;
}

void set_cfg_username(const std::string& utf8) {
    g_cfg_username = utf8;
}

std::string read_ini_username(const std::filesystem::path& ini) {
    const auto is_space = [](char c) { return c == ' ' || c == '\t' || c == '\r'; };

    std::ifstream in(ini);
    if (!in.is_open()) return "FabStyle";

    std::string section;
    std::string line;
    while (std::getline(in, line)) {
        size_t b = 0, e = line.size();
        while (b < e && is_space(line[b])) ++b;
        while (e > b && is_space(line[e - 1])) --e;
        std::string s = line.substr(b, e - b);

        if (s.empty() || s[0] == ';' || s[0] == '#') continue;

        if (s.front() == '[' && s.back() == ']' && s.size() >= 2) {
            size_t nb = 1, ne = s.size() - 1;
            while (nb < ne && is_space(s[nb])) ++nb;
            while (ne > nb && is_space(s[ne - 1])) --ne;
            section = s.substr(nb, ne - nb);
            continue;
        }

        if (section != "system") continue;

        size_t eq = s.find('=');
        if (eq == std::string::npos) continue;

        auto trim = [&](size_t from, size_t to) {
            while (from < to && is_space(s[from])) ++from;
            while (to > from && is_space(s[to - 1])) --to;
            return s.substr(from, to - from);
        };

        std::string key = trim(0, eq);
        std::string val = trim(eq + 1, s.size());
        if (key == "username" && !val.empty()) return val;
    }

    return "FabStyle";
}

namespace {

void get_config_info_blk2_cmd(const fab::hle::IpcRequest& req, fab::hle::IpcResponse& resp) {
    if (req.normal.size() < 2) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const uint32_t size = req.normal[0];
    const uint32_t block = req.normal[1];

    const fab::hle::IpcRequest::Buf* mapped = nullptr;
    for (const auto& buf : req.buffers) {
        if (buf.kind >= 0x100) {
            mapped = &buf;
            break;
        }
    }
    if (mapped == nullptr) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const uint32_t addr = mapped->addr;
    if (mapped->size < size) {
        resp.set_result(0xD900182Fu);
        return;
    }

    const std::vector<uint8_t> bytes = cfg_block_bytes(block, size);

    for (uint32_t i = 0; i < size; ++i) {
        MEM_WRITE8(addr + i, bytes[i]);
    }

    resp.set_result(0u);
}

class CfgService final : public fab::hle::Service {
public:
    CfgService() : Service("cfg:u") {}

    bool has_command(uint32_t cmd_id) const override {
        switch (cmd_id) {
            case 0x0001u:
            case 0x0002u:
            case 0x0004u:
            case 0x0005u:
                return true;
            default:
                return false;
        }
    }

    void handle(const fab::hle::IpcRequest& req, fab::hle::IpcResponse& resp) override {
        switch (req.cmd_id) {
            case 0x0001u:
                get_config_info_blk2_cmd(req, resp);
                break;
            case 0x0002u:
                resp.set_result(0u);
                resp.add_value(0u);
                break;
            case 0x0004u:
                resp.set_result(0u);
                resp.add_value(0u);
                break;
            case 0x0005u:
                resp.set_result(0u);
                resp.add_value(0u);
                break;
            default:
                resp.set_result(0xD900182Fu);
                break;
        }
    }
};

}  // namespace

std::shared_ptr<fab::hle::Service> make_cfg_service() {
    return std::make_shared<CfgService>();
}

}  // namespace hle
}  // namespace fab
