#!/usr/bin/env python3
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

"""
Digitally signs Windows PE executables (.exe) and Windows Installer packages (.msi)
using Microsoft signtool.exe and Azure Trusted Signing (Azure.CodeSigning.Dlib.dll).

Configuration lookup precedence (first complete source wins):
  1. Environment variables:
       AZURE_SIGNING_ENDPOINT
       AZURE_SIGNING_ACCOUNT
       AZURE_SIGNING_PROFILE
     (Optional: AZURE_TENANT_ID, AZURE_CLIENT_ID, AZURE_CLIENT_SECRET,
      AZURE_SIGNING_EXCLUDE_CREDENTIALS)
  2. %APPDATA%/mesharet/config.json -> "azureSigning" object
  3. ~/.nala/sunshine.json -> "azureSigning" object (shared Kategory developer fallback)
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

DEFAULT_TIMESTAMP_URL = "http://timestamp.acs.microsoft.com"
DEFAULT_EXCLUDE_CREDENTIALS = [
    "ManagedIdentityCredential",
    "WorkloadIdentityCredential",
]


def getTempDirectory() -> Path:
    """Returns the Mesharet temporary directory respecting KATEGORY_TEMPORARY."""
    kategoryTemp = os.environ.get("KATEGORY_TEMPORARY", "").strip()
    if kategoryTemp:
        return Path(kategoryTemp) / "mesharet" / "temp"
    return Path(tempfile.gettempdir()) / "mesharet"


def findSignToolExe() -> Path | None:
    """Locates x64 signtool.exe on PATH or in the Windows 10/11 SDK."""
    whichSignTool = shutil.which("signtool") or shutil.which("signtool.exe")
    if whichSignTool:
        return Path(whichSignTool)

    kitsDirs: list[Path] = []
    for envVar in ("ProgramFiles(x86)", "ProgramFiles"):
        baseVal = os.environ.get(envVar)
        if baseVal:
            kitsBin = Path(baseVal) / "Windows Kits" / "10" / "bin"
            if kitsBin.exists():
                kitsDirs.append(kitsBin)

    for kitsBin in kitsDirs:
        candidates = sorted(
            kitsBin.glob("10.*/x64/signtool.exe"),
            key=lambda p: p.parent.parent.name,
            reverse=True,
        )
        if candidates:
            return candidates[0]
        directX64 = kitsBin / "x64" / "signtool.exe"
        if directX64.exists():
            return directX64

    return None


def findAzureCodeSigningDlib() -> Path | None:
    """Locates x64 Azure.CodeSigning.Dlib.dll via env var or %LOCALAPPDATA%\\Programs."""
    envDlib = os.environ.get("AZURE_SIGNING_DLIB", "").strip()
    if envDlib:
        candidate = Path(envDlib)
        if candidate.is_file():
            return candidate

    baseDirs: list[Path] = []
    localAppData = os.environ.get("LOCALAPPDATA")
    if localAppData:
        baseDirs.append(Path(localAppData) / "Programs" / "AzureCodeSigningDlib")
    baseDirs.append(Path.home() / "AppData" / "Local" / "Programs" / "AzureCodeSigningDlib")

    for baseDir in baseDirs:
        x64Candidate = baseDir / "bin" / "x64" / "Azure.CodeSigning.Dlib.dll"
        if x64Candidate.is_file():
            return x64Candidate
        if baseDir.exists():
            for match in baseDir.rglob("Azure.CodeSigning.Dlib.dll"):
                if "x64" in str(match).lower():
                    return match

    return None


def _normalizeSigningDict(rawCfg: object) -> dict[str, object] | None:
    if not isinstance(rawCfg, dict):
        return None
    endpoint = str(rawCfg.get("endpoint") or rawCfg.get("Endpoint") or "").strip()
    accountName = str(
        rawCfg.get("codeSigningAccountName") or rawCfg.get("CodeSigningAccountName") or ""
    ).strip()
    profileName = str(
        rawCfg.get("certificateProfileName") or rawCfg.get("CertificateProfileName") or ""
    ).strip()
    if not (endpoint and accountName and profileName):
        return None

    result: dict[str, object] = {
        "endpoint": endpoint,
        "codeSigningAccountName": accountName,
        "certificateProfileName": profileName,
    }
    for optionalKey in ("tenantId", "clientId", "clientSecret", "excludeCredentials"):
        value = rawCfg.get(optionalKey)
        if value:
            result[optionalKey] = value
    return result


def _loadSigningConfigFromJson(jsonPath: Path) -> dict[str, object] | None:
    if not jsonPath.is_file():
        return None
    try:
        data = json.loads(jsonPath.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None
    if not isinstance(data, dict):
        return None
    return _normalizeSigningDict(data.get("azureSigning"))


def loadAzureSigningConfig() -> dict[str, object] | None:
    """Loads Azure Trusted Signing configuration from env vars, Mesharet config, or Sunshine."""
    endpoint = os.environ.get("AZURE_SIGNING_ENDPOINT", "").strip()
    accountName = os.environ.get("AZURE_SIGNING_ACCOUNT", "").strip()
    profileName = os.environ.get("AZURE_SIGNING_PROFILE", "").strip()
    if endpoint and accountName and profileName:
        envCfg: dict[str, object] = {
            "endpoint": endpoint,
            "codeSigningAccountName": accountName,
            "certificateProfileName": profileName,
        }
        excludeEnv = os.environ.get("AZURE_SIGNING_EXCLUDE_CREDENTIALS", "").strip()
        if excludeEnv:
            envCfg["excludeCredentials"] = [
                item.strip() for item in excludeEnv.split(",") if item.strip()
            ]
        return envCfg

    candidatePaths: list[Path] = []
    appData = os.environ.get("APPDATA", "").strip()
    if appData:
        candidatePaths.append(Path(appData) / "mesharet" / "config.json")
    candidatePaths.append(Path.home() / ".nala" / "sunshine.json")

    for cfgPath in candidatePaths:
        cfg = _loadSigningConfigFromJson(cfgPath)
        if cfg is not None:
            return cfg

    return None


def isFileSigned(filePath: Path) -> bool:
    """Returns True if filePath already has a valid Authenticode signature."""
    if not filePath.is_file():
        return False
    signTool = findSignToolExe()
    if signTool is None:
        return False
    try:
        res = subprocess.run(
            [str(signTool), "verify", "/pa", "/q", str(filePath)],
            capture_output=True,
            text=True,
            errors="replace",
            check=False,
        )
        return res.returncode == 0
    except OSError:
        return False


def buildSigningEnvironment(signingCfg: dict[str, object]) -> dict[str, str]:
    """Builds the subprocess environment with Azure credentials and CLI directories."""
    env = os.environ.copy()
    if signingCfg.get("tenantId") and not env.get("AZURE_TENANT_ID"):
        env["AZURE_TENANT_ID"] = str(signingCfg["tenantId"])
    if signingCfg.get("clientId") and not env.get("AZURE_CLIENT_ID"):
        env["AZURE_CLIENT_ID"] = str(signingCfg["clientId"])
    if signingCfg.get("clientSecret") and not env.get("AZURE_CLIENT_SECRET"):
        env["AZURE_CLIENT_SECRET"] = str(signingCfg["clientSecret"])

    extraPaths: list[str] = []
    localAppData = os.environ.get("LOCALAPPDATA")
    if localAppData:
        azdDir = Path(localAppData) / "Programs" / "Azure Dev CLI"
        if azdDir.exists():
            extraPaths.append(str(azdDir))
    for progVar in ("ProgramFiles", "ProgramFiles(x86)"):
        progVal = os.environ.get(progVar)
        if progVal:
            azCliDir = Path(progVal) / "Microsoft SDKs" / "Azure" / "CLI2" / "wbin"
            if azCliDir.exists():
                extraPaths.append(str(azCliDir))
    if extraPaths:
        env["PATH"] = os.pathsep.join(extraPaths + [env.get("PATH", "")])

    return env


def signFile(filePath: Path, requireSigning: bool = False) -> bool:
    """
    Signs a Windows .exe or .msi using Azure Trusted Signing.

    Returns True if signing succeeded or was skipped (when unconfigured and not required).
    Returns False if signing failed or was required but unavailable.
    """
    if not filePath.is_file():
        print(f"[SIGN] Error: File not found: {filePath}", file=sys.stderr)
        return False

    signingCfg = loadAzureSigningConfig()
    if signingCfg is None:
        if requireSigning:
            print(
                "[SIGN] Error: Azure Trusted Signing is required (--require-signing) "
                "but no configuration was found.",
                file=sys.stderr,
            )
            return False
        print(f"[SIGN] No Azure signing config found; skipping '{filePath.name}'.")
        return True

    signTool = findSignToolExe()
    if signTool is None:
        print(
            "[SIGN] Error: signtool.exe not found (install the Windows 10/11 SDK).",
            file=sys.stderr,
        )
        return False

    dlibPath = findAzureCodeSigningDlib()
    if dlibPath is None:
        print(
            "[SIGN] Error: Azure.CodeSigning.Dlib.dll not found under "
            "%LOCALAPPDATA%\\Programs\\AzureCodeSigningDlib.",
            file=sys.stderr,
        )
        return False

    metadata = {
        "Endpoint": signingCfg["endpoint"],
        "CodeSigningAccountName": signingCfg["codeSigningAccountName"],
        "CertificateProfileName": signingCfg["certificateProfileName"],
        "ExcludeCredentials": signingCfg.get("excludeCredentials", DEFAULT_EXCLUDE_CREDENTIALS),
    }

    tempDir = getTempDirectory()
    tempDir.mkdir(parents=True, exist_ok=True)
    metadataPath = tempDir / "azureSigningMetadata.json"
    # Azure.CodeSigning.Dlib requires UTF-8 without BOM.
    metadataPath.write_text(json.dumps(metadata, indent=2), encoding="utf-8")

    env = buildSigningEnvironment(signingCfg)

    print(f"[SIGN] Signing '{filePath.name}' with Azure Trusted Signing...")
    print(f"  Account:  {signingCfg['codeSigningAccountName']}")
    print(f"  Profile:  {signingCfg['certificateProfileName']}")
    print(f"  Endpoint: {signingCfg['endpoint']}")

    cmd = [
        str(signTool),
        "sign",
        "/v",
        "/fd",
        "SHA256",
        "/tr",
        DEFAULT_TIMESTAMP_URL,
        "/td",
        "SHA256",
        "/dlib",
        str(dlibPath),
        "/dmdf",
        str(metadataPath),
        str(filePath),
    ]

    result = subprocess.run(cmd, env=env, check=False)
    if result.returncode == 0:
        print(f"[SIGN] Successfully signed '{filePath.name}'.")
        return True

    print(
        f"[SIGN] Failed to sign '{filePath.name}' (exit code {result.returncode}).\n"
        "  Ensure you are logged into Azure ('azd auth login' or 'az login') and hold the\n"
        "  'Trusted Signing Certificate Profile Signer' role.",
        file=sys.stderr,
    )
    return False


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Sign Windows executables and MSI installers via Azure Trusted Signing."
    )
    parser.add_argument(
        "--require-signing",
        action="store_true",
        help="Fail if Azure Trusted Signing configuration or tools are missing.",
    )
    parser.add_argument(
        "files",
        nargs="+",
        type=Path,
        help="Paths to .exe or .msi files to sign.",
    )
    args = parser.parse_args(argv)

    for targetFile in args.files:
        if not signFile(targetFile, requireSigning=args.require_signing):
            return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
