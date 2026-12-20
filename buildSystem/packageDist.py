#!/usr/bin/env python3
# Copyright (C) 2026 Jörg Kunze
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
Cross-platform release packaging orchestrator invoked by the CMake 'packageDist' target
(and ready to be invoked directly from GitHub Actions).

On Windows:
  1. Signs mesharet.exe and mesharet-cli.exe (if Azure Trusted Signing is configured).
  2. Runs CPack for ZIP (portable archive) and WIX (.msi installer).
  3. Signs the generated .msi installer.
  4. Copies clean final deliverables into dist/.

On Linux:
  1. Runs CPack for TGZ (.tar.gz portable archive) and DEB (.deb package).
  2. Copies clean final deliverables into dist/.
"""

from __future__ import annotations

import argparse
import os
import platform
import re
import shutil
import subprocess
import sys
from pathlib import Path

scriptDir = Path(__file__).resolve().parent
if str(scriptDir) not in sys.path:
    sys.path.insert(0, str(scriptDir))

import signWindows  # noqa: E402


def resolveDistDirectory(sourceDir: Path, explicitDistDir: Path | None) -> Path:
    """Resolves dist/ respecting KATEGORY_TEMPORARY or falling back to <sourceDir>/dist."""
    if explicitDistDir is not None:
        return explicitDistDir
    kategoryTemp = os.environ.get("KATEGORY_TEMPORARY", "").strip()
    if kategoryTemp:
        return Path(kategoryTemp) / "mesharet" / "dist"
    return sourceDir / "dist"


def buildCpackEnvironment() -> dict[str, str]:
    """Ensures dotnet global tools (such as wix.exe) are discoverable on PATH."""
    env = os.environ.copy()
    if platform.system() == "Windows":
        dotnetTools = Path.home() / ".dotnet" / "tools"
        if dotnetTools.is_dir():
            currentPath = env.get("PATH", "")
            if str(dotnetTools).lower() not in currentPath.lower():
                env["PATH"] = f"{dotnetTools}{os.pathsep}{currentPath}"
    return env


def runCpackGenerator(
    cpackExecutable: str,
    buildDir: Path,
    stagingOutDir: Path,
    generator: str,
    configName: str | None,
    env: dict[str, str],
) -> None:
    cmd = [
        cpackExecutable,
        "--config",
        str(buildDir / "CPackConfig.cmake"),
        "-G",
        generator,
        "-B",
        str(stagingOutDir),
    ]
    if configName:
        cmd.extend(["-C", configName])

    print(f"[PACK] Running CPack generator '{generator}'...")
    result = subprocess.run(cmd, cwd=str(buildDir), env=env, check=False)
    if result.returncode != 0:
        raise RuntimeError(f"CPack generator '{generator}' failed with exit code {result.returncode}.")


def collectDeliverables(stagingOutDir: Path, suffixes: tuple[str, ...]) -> list[Path]:
    """Returns generated package files in stagingOutDir matching the expected suffixes."""
    found: list[Path] = []
    if not stagingOutDir.is_dir():
        return found
    for entry in sorted(stagingOutDir.iterdir()):
        if entry.is_file() and any(entry.name.endswith(sfx) for sfx in suffixes):
            found.append(entry)
    return found


def detectGitQualifier(sourceDir: Path) -> str:
    """Return a filename qualifier reflecting Git state relative to SemVer release tags.

    Returns:
      - "" if Git is unavailable, sourceDir is not a Git repository, or HEAD is
        cleanly on an exact vX.Y.Z release tag.
      - "<shortHash>" if HEAD has commits after the last release tag (clean tree).
      - "changed" if HEAD is on an exact release tag with uncommitted changes.
      - "<shortHash>-changed" if HEAD is after a release tag with uncommitted changes.
    """
    try:
        inside = subprocess.run(
            ["git", "rev-parse", "--is-inside-work-tree"],
            cwd=str(sourceDir),
            text=True,
            capture_output=True,
            check=False,
        )
    except OSError:
        return ""

    if inside.returncode != 0 or inside.stdout.strip().lower() != "true":
        return ""

    parts: list[str] = []

    exactTag = subprocess.run(
        ["git", "describe", "--tags", "--exact-match", "--match", "v[0-9]*", "HEAD"],
        cwd=str(sourceDir),
        text=True,
        capture_output=True,
        check=False,
    )
    if exactTag.returncode != 0:
        shortHash = subprocess.run(
            ["git", "rev-parse", "--short", "HEAD"],
            cwd=str(sourceDir),
            text=True,
            capture_output=True,
            check=False,
        )
        if shortHash.returncode == 0 and shortHash.stdout.strip():
            parts.append(shortHash.stdout.strip())

    status = subprocess.run(
        ["git", "status", "--porcelain"],
        cwd=str(sourceDir),
        text=True,
        capture_output=True,
        check=False,
    )
    if status.returncode == 0 and status.stdout.strip():
        parts.append("changed")

    return "-".join(parts)


def decorateDeliverableName(fileName: str, qualifier: str) -> str:
    """Insert a Git qualifier right after the semantic version in a package filename."""
    if not qualifier:
        return fileName

    decorated, count = re.subn(
        r"([_-]\d+\.\d+\.\d+)(?=[_-])",
        rf"\1-{qualifier}",
        fileName,
        count=1,
    )
    if count > 0:
        return decorated

    for compoundSuffix in (".tar.gz", ".tar.xz", ".tar.bz2"):
        if fileName.endswith(compoundSuffix):
            stem = fileName[: -len(compoundSuffix)]
            return f"{stem}-{qualifier}{compoundSuffix}"

    path = Path(fileName)
    return f"{path.stem}-{qualifier}{path.suffix}"


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build and collect Mesharet distribution packages.")
    parser.add_argument("--source-dir", required=True, type=Path, help="Repository root directory.")
    parser.add_argument("--build-dir", required=True, type=Path, help="CMake binary directory.")
    parser.add_argument("--cpack", required=True, help="Path to cpack executable.")
    parser.add_argument("--config", default="", help="Optional CPack -C configuration name.")
    parser.add_argument(
        "--dist-dir",
        type=Path,
        default=None,
        help="Optional explicit output directory (defaults to KATEGORY_TEMPORARY/mesharet/dist or ./dist).",
    )
    parser.add_argument(
        "--no-sign",
        action="store_true",
        help="Skip Windows Authenticode signing even if configured.",
    )
    parser.add_argument(
        "--require-signing",
        action="store_true",
        help="Fail on Windows if Azure Trusted Signing is not configured or fails.",
    )
    args = parser.parse_args(argv)

    sourceDir = args.source_dir.resolve()
    buildDir = args.build_dir.resolve()
    distDir = resolveDistDirectory(sourceDir, args.dist_dir)
    stagingOutDir = buildDir / "cpackDist"
    if stagingOutDir.exists():
        shutil.rmtree(stagingOutDir)
    stagingOutDir.mkdir(parents=True, exist_ok=True)
    distDir.mkdir(parents=True, exist_ok=True)

    isWindows = platform.system() == "Windows"
    env = buildCpackEnvironment()

    if isWindows:
        if not args.no_sign:
            exeFiles = [buildDir / "mesharet.exe", buildDir / "mesharet-cli.exe"]
            for exePath in exeFiles:
                if not signWindows.signFile(exePath, requireSigning=args.require_signing):
                    return 1

        generators = ("ZIP", "WIX")
        expectedSuffixes = (".zip", ".msi")
    else:
        generators = ("TGZ", "DEB")
        expectedSuffixes = (".tar.gz", ".deb")

    for generator in generators:
        try:
            runCpackGenerator(
                cpackExecutable=args.cpack,
                buildDir=buildDir,
                stagingOutDir=stagingOutDir,
                generator=generator,
                configName=args.config or None,
                env=env,
            )
        except RuntimeError as exc:
            print(f"[PACK] Error: {exc}", file=sys.stderr)
            return 1

    deliverables = collectDeliverables(stagingOutDir, expectedSuffixes)
    if not deliverables:
        print(f"[PACK] Error: No deliverables found in {stagingOutDir}.", file=sys.stderr)
        return 1

    if isWindows and not args.no_sign:
        for artifact in deliverables:
            if artifact.suffix.lower() == ".msi":
                if not signWindows.signFile(artifact, requireSigning=args.require_signing):
                    return 1

    gitQualifier = detectGitQualifier(sourceDir)
    if gitQualifier:
        print(f"\n[PACK] Non-release Git state detected: appending '-{gitQualifier}' to deliverable names")

    print(f"\n[PACK] Copying deliverables to: {distDir}")
    for artifact in deliverables:
        destName = decorateDeliverableName(artifact.name, gitQualifier)
        destPath = distDir / destName
        shutil.copy2(artifact, destPath)
        sizeKb = destPath.stat().st_size / 1024.0
        print(f"  + {destPath} ({sizeKb:.1f} KiB)")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
