#!/usr/bin/env bash

# SPDX-FileCopyrightText: 2026 Jörg Kunze
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of Mesharet.
#
# Mesharet is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# Mesharet is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with Mesharet.  If not, see <https://www.gnu.org/licenses/>.

set -euo pipefail

# Installs the thin GNOME Shell extension (mesharet@kategory.de) into the current user's
# GNOME Shell extensions directory (~/.local/share/gnome-shell/extensions/). Run as normal user.

if [[ "${EUID}" -eq 0 ]]; then
    echo "Error: Run this script as your normal desktop user (without sudo)." >&2
    exit 1
fi

scriptDir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
srcDir="$(cd "${scriptDir}/../../.." && pwd)"
repoRoot="$(cd "${srcDir}/.." && pwd)"
extensionUuid="mesharet@kategory.de"
sourceDir="${srcDir}/platform/linux/gnomeExtension/${extensionUuid}"
targetDir="${XDG_DATA_HOME:-${HOME}/.local/share}/gnome-shell/extensions/${extensionUuid}"

if [[ ! -d "${sourceDir}" ]]; then
    echo "Error: Extension source directory not found: ${sourceDir}" >&2
    exit 1
fi

echo "1. Installing GNOME Shell extension to: ${targetDir}"
rm -rf "${targetDir}"
mkdir -p "${targetDir}/icons" "${targetDir}/schemas"
cp "${sourceDir}/metadata.json" "${targetDir}/"
cp "${sourceDir}/extension.js" "${targetDir}/"
cp "${sourceDir}/stylesheet.css" "${targetDir}/"
cp "${sourceDir}/schemas/org.gnome.shell.extensions.mesharet.gschema.xml" "${targetDir}/schemas/"

if [[ -f "${srcDir}/assets/kategory.svg" ]]; then
    cp "${srcDir}/assets/kategory.svg" "${targetDir}/icons/kategory.svg"
fi
if [[ -f "${repoRoot}/COPYING" ]]; then
    cp "${repoRoot}/COPYING" "${targetDir}/COPYING"
fi

echo "2. Compiling GSettings schema"
if ! command -v glib-compile-schemas >/dev/null 2>&1; then
    echo "Error: glib-compile-schemas not found. Install libglib2.0-bin." >&2
    exit 1
fi
glib-compile-schemas "${targetDir}/schemas"

echo ""
echo "Extension installed successfully!"
echo "Next steps:"
echo "  1. If this is the first installation on Wayland, log out and log back in once so GNOME"
echo "     Shell discovers '${extensionUuid}'."
echo "  2. Enable the extension:"
echo "       gnome-extensions enable ${extensionUuid}"
echo "  3. Start the mesharet daemon (with MISTRAL_API_KEY exported):"
echo "       \"\$KATEGORY_TEMPORARY/mesharet/build/linux/mesharet\""
