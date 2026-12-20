// SPDX-FileCopyrightText: 2026 Jörg Kunze
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of Mesharet.
//
// Mesharet is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// Mesharet is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with Mesharet.  If not, see <https://www.gnu.org/licenses/>.

#include "platform/autostart.hpp"

#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits.h>
#include <optional>
#include <string>
#include <string_view>

namespace mesharet::platform {

namespace {

constexpr std::string_view desktopFileName = "de.kategory.Mesharet.desktop";
constexpr std::string_view systemAutostartFile = "/etc/xdg/autostart/de.kategory.Mesharet.desktop";

[[nodiscard]] std::string trimAscii(std::string_view input) {
    std::size_t first = 0;
    while (first < input.size() && std::isspace(static_cast<unsigned char>(input[first])) != 0) {
        ++first;
    }
    std::size_t last = input.size();
    while (last > first && std::isspace(static_cast<unsigned char>(input[last - 1])) != 0) {
        --last;
    }
    return std::string{input.substr(first, last - first)};
}

[[nodiscard]] std::string toLowerAscii(std::string_view input) {
    std::string out{input};
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return out;
}

[[nodiscard]] std::expected<std::filesystem::path, std::string> userAutostartFilePath() {
    if (const char* xdgConfig = std::getenv("XDG_CONFIG_HOME");
        xdgConfig != nullptr && xdgConfig[0] != '\0') {
        return std::filesystem::path{xdgConfig} / "autostart" / desktopFileName;
    }
    if (const char* home = std::getenv("HOME"); home != nullptr && home[0] != '\0') {
        return std::filesystem::path{home} / ".config" / "autostart" / desktopFileName;
    }
    return std::unexpected(
        std::string{"Could not determine user autostart directory (HOME / XDG_CONFIG_HOME unset)."});
}

// Parses a .desktop file according to the XDG Autostart specification and returns whether it
// enables autostart (false if Hidden=true or X-GNOME-Autostart-enabled=false).
[[nodiscard]] bool desktopFileEnablesAutostart(const std::filesystem::path& filePath) {
    std::ifstream in{filePath};
    if (!in.is_open()) {
        return false;
    }

    bool inDesktopEntry = false;
    std::string line;
    while (std::getline(in, line)) {
        const std::string trimmed = trimAscii(line);
        if (trimmed.empty() || trimmed.front() == '#') {
            continue;
        }
        if (trimmed.front() == '[' && trimmed.back() == ']') {
            inDesktopEntry = (trimmed == "[Desktop Entry]");
            continue;
        }
        if (!inDesktopEntry) {
            continue;
        }

        const std::size_t eqPos = trimmed.find('=');
        if (eqPos == std::string::npos) {
            continue;
        }
        const std::string key = trimAscii(std::string_view{trimmed}.substr(0, eqPos));
        const std::string value =
            toLowerAscii(trimAscii(std::string_view{trimmed}.substr(eqPos + 1)));

        if (key == "Hidden" && value == "true") {
            return false;
        }
        if (key == "X-GNOME-Autostart-enabled" && value == "false") {
            return false;
        }
    }

    return true;
}

[[nodiscard]] std::string currentExecutableCommand() {
    char buffer[PATH_MAX]{};
    const ssize_t length = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
    if (length > 0) {
        const std::string path{buffer, static_cast<std::size_t>(length)};
        if (path == "/usr/bin/mesharet") {
            return "mesharet";
        }
        if (path.find(' ') != std::string::npos) {
            return "\"" + path + "\"";
        }
        return path;
    }
    return "mesharet";
}

[[nodiscard]] std::expected<void, std::string> writeFileContent(
    const std::filesystem::path& filePath, std::string_view content) {
    std::error_code ec;
    std::filesystem::create_directories(filePath.parent_path(), ec);
    if (ec) {
        return std::unexpected("Failed to create autostart directory: " + ec.message());
    }

    std::ofstream out{filePath, std::ios::binary | std::ios::trunc};
    if (!out.is_open()) {
        return std::unexpected("Failed to open autostart file for writing: " + filePath.string());
    }
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    if (!out.good()) {
        return std::unexpected("Failed to write autostart file: " + filePath.string());
    }
    return {};
}

} // namespace

bool isAutostartEnabled() {
    std::error_code ec;
    if (const auto userFile = userAutostartFilePath(); userFile) {
        if (std::filesystem::exists(*userFile, ec) && !ec) {
            return desktopFileEnablesAutostart(*userFile);
        }
    }

    const std::filesystem::path systemPath{systemAutostartFile};
    if (std::filesystem::exists(systemPath, ec) && !ec) {
        return desktopFileEnablesAutostart(systemPath);
    }

    return false;
}

std::expected<void, std::string> setAutostartEnabled(bool enabled) {
    const auto userFile = userAutostartFilePath();
    if (!userFile) {
        return std::unexpected(userFile.error());
    }

    std::error_code ec;
    const std::filesystem::path systemPath{systemAutostartFile};
    const bool systemEntryExists = std::filesystem::exists(systemPath, ec) && !ec;

    if (!enabled) {
        if (systemEntryExists) {
            // Override the system-wide /etc/xdg/autostart entry for the current user per XDG spec.
            constexpr std::string_view hiddenDesktop =
                "[Desktop Entry]\n"
                "Type=Application\n"
                "Name=Mesharet\n"
                "Hidden=true\n";
            return writeFileContent(*userFile, hiddenDesktop);
        }

        std::filesystem::remove(*userFile, ec);
        if (ec) {
            return std::unexpected("Failed to remove user autostart file: " + ec.message());
        }
        return {};
    }

    if (systemEntryExists && currentExecutableCommand() == "mesharet") {
        // Removing any user Hidden=true override lets the packaged /etc/xdg/autostart entry apply.
        std::filesystem::remove(*userFile, ec);
        if (ec) {
            return std::unexpected("Failed to remove autostart override: " + ec.message());
        }
        return {};
    }

    const std::string execCmd = currentExecutableCommand();
    const std::string desktopContent =
        "[Desktop Entry]\n"
        "Type=Application\n"
        "Name=Mesharet\n"
        "GenericName=Voice Dictation\n"
        "Comment=Lean cross-platform voice dictation and text-processing tool\n"
        "Exec=" +
        execCmd +
        "\n"
        "Icon=mesharet\n"
        "Terminal=false\n"
        "Categories=Utility;Audio;Accessibility;\n"
        "StartupNotify=false\n"
        "X-GNOME-Autostart-enabled=true\n";

    return writeFileContent(*userFile, desktopContent);
}

} // namespace mesharet::platform
