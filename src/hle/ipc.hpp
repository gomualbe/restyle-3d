#ifndef FABSTYLE_HLE_IPC_HPP
#define FABSTYLE_HLE_IPC_HPP

#include <cstdint>
#include <vector>

namespace fab::hle {

struct IpcRequest {
    uint32_t header = 0;
    uint32_t cmd_id = 0;
    std::vector<uint32_t> normal;
    std::vector<uint32_t> handles;

    struct Buf {
        uint32_t addr = 0;
        uint32_t size = 0;
        int kind = 0;
    };
    std::vector<Buf> buffers;

    uint32_t caller_pc = 0;
};

class IpcResponse {
public:
    struct StaticBuf {
        uint32_t id = 0;
        uint32_t addr = 0;
        uint32_t size = 0;
    };

    explicit IpcResponse(uint32_t cmd_id);

    void set_result(uint32_t r);
    void add_value(uint32_t v);
    void add_copy_handle(uint32_t h);
    void add_move_handle(uint32_t h);
    void add_static_buffer(uint32_t id, uint32_t addr, uint32_t size);

    uint32_t cmd_id() const;
    uint32_t result() const;
    const std::vector<uint32_t>& values() const;
    const std::vector<uint32_t>& copy_handles() const;
    const std::vector<uint32_t>& move_handles() const;
    const std::vector<StaticBuf>& static_buffers() const;

private:
    uint32_t result_ = 0;
    std::vector<uint32_t> values_;
    std::vector<uint32_t> copy_handles_;
    std::vector<uint32_t> move_handles_;
    std::vector<StaticBuf> static_buffers_;
    uint32_t cmd_id_;
};

uint32_t make_header(uint32_t cmd_id, uint32_t normal_words, uint32_t translate_words);
void split_header(uint32_t header, uint32_t* cmd_id, uint32_t* normal_words, uint32_t* translate_words);
bool parse_request(const uint32_t* words, uint32_t count, uint32_t caller_pc, IpcRequest* req);
uint32_t write_response(const IpcResponse& resp, uint32_t* words, uint32_t count);

bool client_static_buffer(uint32_t id, uint32_t* addr, uint32_t* size);

} // namespace fab::hle

#endif // FABSTYLE_HLE_IPC_HPP
