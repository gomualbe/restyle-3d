// Appends the game's console output to <data>/logs/game.log (UTF-8), one header line per launch.
#pragma once

#include <filesystem>
#include <fstream>
#include <string>

namespace fab {

class GameLog {
public:
    // Opens `file` in append mode (creating its parent directories if needed) and writes `header`
    // followed by a newline. Returns false when the file cannot be opened.
    bool open(const std::filesystem::path& file, const std::string& header);

    // Writes `line` followed by a newline and flushes. No-op when not open.
    void append(const std::string& line);

    // Closes the file. Safe to call when not open.
    void close();

    bool is_open() const;

private:
    std::ofstream out_;
};

}  // namespace fab
