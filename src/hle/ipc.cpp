#include "hle/ipc.hpp"
#include <cstdint>
#include "fabstyle/cpu_context.h"
#include "fabstyle/mem.h"
#include "runtime/kernel/scheduler.hpp"

namespace fab::hle {

uint32_t make_header(uint32_t cmd_id, uint32_t normal_words, uint32_t translate_words) {
    return (cmd_id << 16) | ((normal_words & 0x3Fu) << 6) | (translate_words & 0x3Fu);
}

void split_header(uint32_t header, uint32_t* cmd_id, uint32_t* normal_words,
                  uint32_t* translate_words) {
    if (cmd_id != nullptr) {
        *cmd_id = header >> 16;
    }
    if (normal_words != nullptr) {
        *normal_words = (header >> 6) & 0x3Fu;
    }
    if (translate_words != nullptr) {
        *translate_words = header & 0x3Fu;
    }
}

uint32_t write_response(const IpcResponse& resp, uint32_t* words, uint32_t count) {
    const auto& values = resp.values();
    const auto& copy_handles = resp.copy_handles();
    const auto& move_handles = resp.move_handles();
    const auto& static_buffers = resp.static_buffers();

    const uint32_t normal = 1u + static_cast<uint32_t>(values.size());

    uint32_t translate = 0u;
    if (!copy_handles.empty()) {
        translate += 1u + static_cast<uint32_t>(copy_handles.size());
    }
    if (!move_handles.empty()) {
        translate += 1u + static_cast<uint32_t>(move_handles.size());
    }
    translate += 2u * static_cast<uint32_t>(static_buffers.size());

    const uint32_t total = 1u + normal + translate;
    if (count < total) {
        return 0u;
    }

    words[0] = make_header(resp.cmd_id(), normal, translate);

    uint32_t i = 1u;
    words[i++] = resp.result();
    for (const uint32_t v : values) {
        words[i++] = v;
    }
    if (!copy_handles.empty()) {
        words[i++] = (static_cast<uint32_t>(copy_handles.size()) - 1u) << 26;
        for (const uint32_t h : copy_handles) {
            words[i++] = h;
        }
    }
    if (!move_handles.empty()) {
        words[i++] = 0x00000010u | ((static_cast<uint32_t>(move_handles.size()) - 1u) << 26);
        for (const uint32_t h : move_handles) {
            words[i++] = h;
        }
    }
    for (const auto& b : static_buffers) {
        words[i++] = (b.size << 14) | (b.id << 10) | 0x2u;
        words[i++] = b.addr;
    }

    return total;
}

bool parse_request(const uint32_t* words, uint32_t count, uint32_t caller_pc, IpcRequest* req) {
    if (req == nullptr || words == nullptr || count == 0u) {
        return false;
    }

    uint32_t cmd = 0u;
    uint32_t n = 0u;
    uint32_t t = 0u;
    split_header(words[0], &cmd, &n, &t);

    if (static_cast<uint64_t>(1) + static_cast<uint64_t>(n) + static_cast<uint64_t>(t) >
        static_cast<uint64_t>(count)) {
        return false;
    }

    req->header = words[0];
    req->cmd_id = cmd;
    req->caller_pc = caller_pc;
    req->normal.assign(words + 1, words + 1 + n);
    req->handles.clear();
    req->buffers.clear();

    uint32_t i = 1u + n;
    const uint32_t end = 1u + n + t;

    while (i < end) {
        const uint32_t d = words[i];

        if ((d & 0x8u) != 0u) {
            // Mapped buffer.
            if (static_cast<uint64_t>(i) + 1ull >= static_cast<uint64_t>(end)) {
                return false;
            }
            const uint32_t size = d >> 4;
            const uint32_t perm = (d >> 1) & 0x3u;
            const uint32_t addr = words[i + 1];
            req->buffers.push_back(IpcRequest::Buf{addr, size, static_cast<int>(0x100u + perm)});
            i += 2u;
        } else if ((d & 0x2u) != 0u) {
            // Static buffer.
            if (static_cast<uint64_t>(i) + 1ull >= static_cast<uint64_t>(end)) {
                return false;
            }
            const uint32_t size = d >> 14;
            const uint32_t id = (d >> 10) & 0xFu;
            const uint32_t addr = words[i + 1];
            req->buffers.push_back(IpcRequest::Buf{addr, size, static_cast<int>(id)});
            i += 2u;
        } else if ((d & 0x20u) != 0u) {
            // Calling process ID descriptor plus one placeholder word.
            if (static_cast<uint64_t>(i) + 1ull >= static_cast<uint64_t>(end)) {
                return false;
            }
            i += 2u;
        } else {
            // Handle descriptor: bit 4 clear = copy, set = move.
            const uint32_t h = (d >> 26) + 1u;
            if (static_cast<uint64_t>(i) + static_cast<uint64_t>(h) >=
                static_cast<uint64_t>(end)) {
                return false;
            }
            for (uint32_t k = 0u; k < h; ++k) {
                req->handles.push_back(words[i + 1u + k]);
            }
            i += 1u + h;
        }
    }

    return i == end;
}

IpcResponse::IpcResponse(uint32_t cmd_id) : cmd_id_(cmd_id) {}

void IpcResponse::set_result(uint32_t r) { result_ = r; }

void IpcResponse::add_value(uint32_t v) { values_.push_back(v); }

void IpcResponse::add_copy_handle(uint32_t h) { copy_handles_.push_back(h); }

void IpcResponse::add_move_handle(uint32_t h) { move_handles_.push_back(h); }

uint32_t IpcResponse::cmd_id() const { return cmd_id_; }

uint32_t IpcResponse::result() const { return result_; }

const std::vector<uint32_t>& IpcResponse::values() const { return values_; }

const std::vector<uint32_t>& IpcResponse::copy_handles() const {
  return copy_handles_;
}

const std::vector<uint32_t>& IpcResponse::move_handles() const {
  return move_handles_;
}

void IpcResponse::add_static_buffer(uint32_t id, uint32_t addr, uint32_t size)
{
    static_buffers_.push_back(StaticBuf{id, addr, size});
}

const std::vector<IpcResponse::StaticBuf>& IpcResponse::static_buffers() const
{
    return static_buffers_;
}

bool client_static_buffer(uint32_t id, uint32_t* addr, uint32_t* size) {
    if (addr == nullptr || size == nullptr) return false;
    if (id >= 16u) return false;

    CPUContext* ctx = fab_current_ctx();
    if (ctx == nullptr) return false;

    const uint32_t base = ctx->tls + 0x180u + 8u * id;
    const uint32_t descriptor = MEM_READ32(base);

    *size = descriptor >> 14;
    *addr = MEM_READ32(base + 4u);
    return true;
}

}  // namespace fab::hle
