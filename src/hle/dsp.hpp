#ifndef FABSTYLE_HLE_DSP_HPP
#define FABSTYLE_HLE_DSP_HPP

#include <cstdint>
#include <memory>
#include <vector>

#include "hle/service.hpp"

namespace fab::hle {

// Creates the dsp::DSP service (shared_ptr over Service).
std::shared_ptr<Service> make_dsp_service();

// Bytes the DSP queues in pipe 2 after the initialize command: little-endian u16 structure count followed by that many u16 DSP word addresses.
std::vector<uint8_t> dsp_init_reply_bytes();

// Size in 16-bit words of each shared structure, in init reply order.
std::vector<uint32_t> dsp_struct_sizes_words();

// Number of periodic audio-frame signals delivered since the last reset.
uint32_t dsp_audio_tick_count();

// Stops and joins the periodic audio host thread; safe to call when not running.
void dsp_stop_audio_ticker();

// Stops the ticker and clears all DSP state (events, pipes, tick count).
void dsp_reset_for_tests();

}  // namespace fab::hle

#endif  // FABSTYLE_HLE_DSP_HPP
