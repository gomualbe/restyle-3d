#include "launcher/game_log.hpp"

#include <system_error>

namespace fab {

bool GameLog::open(const std::filesystem::path& file, const std::string& header) {
    close();

    std::error_code ec;
    const std::filesystem::path parent = file.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec && !std::filesystem::is_directory(parent)) return false;
    }

    out_.open(file, std::ios::app | std::ios::binary);
    if (!out_) return false;

    out_ << header << '\n';
    out_.flush();
    return true;
}

void GameLog::append(const std::string& line) {
    if (!is_open()) return;
    out_ << line << '\n';
    out_.flush();
}

void GameLog::close() {
    if (out_.is_open()) out_.close();
}

bool GameLog::is_open() const { return out_.is_open(); }

}  // namespace fab
