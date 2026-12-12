#ifndef FABSTYLE_HLE_MISC_SERVICES_HPP
#define FABSTYLE_HLE_MISC_SERVICES_HPP

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "hle/service.hpp"

namespace fab {
namespace hle {

// Creates the APT:U (applet manager) service instance.
std::shared_ptr<Service> make_apt_service();

// Creates the cfg (console configuration) service instance.
std::shared_ptr<Service> make_cfg_service();

// Creates the dsp (audio DSP) service instance.
std::shared_ptr<Service> make_dsp_service();

// Creates the ndm (network download manager) service instance.
std::shared_ptr<Service> make_ndm_service();

// Creates the y2r:u (colour conversion, YUV to RGB) service instance.
std::shared_ptr<Service> make_y2r_service();

// Creates the gsp::Lcd (LCD panel and backlight control) service instance.
std::shared_ptr<Service> make_gsp_lcd_service();

// Creates the err (error/fatal UI) service instance.
std::shared_ptr<Service> make_err_service();

// Formats the FatalErrInfo words of an err:f ThrowFatalError request for the stop message.
std::string describe_fatal_error(const std::vector<uint32_t>& words);

// Registers all seven misc services with register_service.
void install_misc_services();

// Sets the system language code used by cfg GetConfigInfoBlk2; 0 = Japanese.
void set_system_language(uint8_t code);

// Sets the UTF-8 username returned by the cfg username block.
void set_cfg_username(const std::string& utf8);

// Reads "username" from section [system] of an INI file; returns "FabStyle" if absent.
std::string read_ini_username(const std::filesystem::path& ini);

}  // namespace hle
}  // namespace fab

#endif  // FABSTYLE_HLE_MISC_SERVICES_HPP
