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

# One-time root setup granting non-root mesharet access to /dev/uinput and /dev/input/event*
# so mesharet can run as your regular desktop user (preserving PipeWire audio, GNOME Wayland
# clipboard/HUD D-Bus integration, and ~/.config/mesharet/).

if [[ "${EUID}" -ne 0 ]]; then
    echo "Error: Please run this script with sudo:" >&2
    echo "  sudo $0 [username]" >&2
    exit 1
fi

targetUser="${1:-${SUDO_USER:-}}"
if [[ -z "${targetUser}" || "${targetUser}" == "root" ]]; then
    echo "Error: Could not determine target non-root desktop user." >&2
    echo "Pass the username explicitly: sudo $0 <username>" >&2
    exit 1
fi

if ! id "${targetUser}" >/dev/null 2>&1; then
    echo "Error: User '${targetUser}' does not exist." >&2
    exit 1
fi

udevRulePath="/etc/udev/rules.d/99-mesharet-uinput.rules"
modulesLoadPath="/etc/modules-load.d/mesharet-uinput.conf"

echo "1. Installing udev rule: ${udevRulePath}"
cat >"${udevRulePath}" <<'EOF'
# Allow members of the 'input' group to create virtual keyboards via /dev/uinput for mesharet.
KERNEL=="uinput", MODE="0660", GROUP="input", OPTIONS+="static_node=uinput"
EOF
chmod 0644 "${udevRulePath}"

echo "2. Ensuring uinput kernel module loads automatically: ${modulesLoadPath}"
cat >"${modulesLoadPath}" <<'EOF'
uinput
EOF
chmod 0644 "${modulesLoadPath}"
modprobe uinput || true

echo "3. Adding user '${targetUser}' to the 'input' group"
usermod -aG input "${targetUser}"

echo "4. Reloading udev rules"
udevadm control --reload-rules
udevadm trigger /dev/uinput || true

echo ""
echo "Done! Permissions configured for '${targetUser}'."
echo "IMPORTANT: Log out of your GNOME session and log back in once so the 'input'"
echo "group membership takes effect (verify afterwards with: id | grep input && ls -l /dev/uinput)."
