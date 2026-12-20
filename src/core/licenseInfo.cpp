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

#include "core/licenseInfo.hpp"

#include "core/versionInfo.hpp"

#include <format>

namespace mesharet::core {

std::string formatCliVersionNotice(std::string_view programName) {
    return std::format("{0} {1}\n"
                       "{2}\n"
                       "License GPLv3+: GNU GPL version 3 or later <{3}>.\n"
                       "This is free software: you are free to change and redistribute it.\n"
                       "There is NO WARRANTY, to the extent permitted by law.",
                       programName, versionInfo::version, licenseInfo::copyrightLine,
                       licenseInfo::gplHtmlUrl);
}

std::string formatAboutSummary() {
    return std::format(
        "{0} v{1} (commit {2})\n"
        "{3}\n\n"
        "Mesharet is Free Software by {4}, provided under the GNU General Public License v3.0 or "
        "later ({5}). You are free to use, study, modify, and redistribute it under the terms of "
        "the GNU GPL.\n\n"
        "This program is distributed in the hope that it will be useful, but WITHOUT ANY "
        "WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A "
        "PARTICULAR PURPOSE.\n\n"
        "License: {6}\n"
        "Third-party attributions: {7}",
        licenseInfo::applicationDisplayName, versionInfo::version, versionInfo::gitCommit,
        licenseInfo::copyrightLine, licenseInfo::vendorName, licenseInfo::spdxIdentifier,
        licenseInfo::licenseUrl, licenseInfo::thirdPartyLicensesFile);
}

} // namespace mesharet::core
