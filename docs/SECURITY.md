<!--
    SPDX-FileCopyrightText: 2026 Jörg Kunze
    SPDX-License-Identifier: GPL-3.0-or-later

    This file is part of Mesharet.

    Mesharet is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    Mesharet is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Mesharet.  If not, see <https://www.gnu.org/licenses/>.
-->
# Security Policy

## Supported Versions

Security fixes are provided for the latest release of Mesharet.

| Version | Supported |
| :--- | :--- |
| Latest release | Yes |
| Older releases | No |

## Reporting a Vulnerability

Please do not report security vulnerabilities through public GitHub issues.

Instead, use one of the following options:

- **GitHub Private Vulnerability Reporting (preferred):** Open the **Security** tab of this repository and select **Report a vulnerability**.
- **Email:** Send a report to `joerg.kunze@kategory.de`.

To help reproduce and assess the issue, please include:

- The affected Mesharet version and operating system (Windows or Linux)
- Steps to reproduce the issue
- A brief description of the potential impact

## What to Expect

Mesharet is maintained as a small project. I will acknowledge your report within a few days, investigate the issue, and coordinate a fix and disclosure with you if the vulnerability is confirmed.

## Scope

Reports concerning local API key storage, microphone/audio handling, installer permissions, or unintended data transmission are particularly relevant. Vulnerabilities in third-party services (such as the Mistral API) should be reported directly to the respective provider.
