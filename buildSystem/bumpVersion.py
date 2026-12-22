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

"""Automate SemVer releases for Mesharet.

Bumps the version in CMakeLists.txt, rotates docs/TODO.md (## Done),
docs/CHANGELOG.md (## [Unreleased]), and NEWS (Unreleased), prepends new Git
commits to GNU ChangeLog, commits the release files, creates an annotated
Git tag vX.Y.Z, and pushes both the branch and the tag to origin.
"""

from __future__ import annotations

import argparse
import datetime
from pathlib import Path
import re
import subprocess
import sys

import changeLog

projectVersionPattern = re.compile(
    r"(project\s*\(\s*mesharet\s+VERSION\s+)(\d+)\.(\d+)\.(\d+)(?=\s)",
    re.MULTILINE,
)


class ReleaseError(RuntimeError):
    """Raised when a release precondition or step fails."""


def parseVersion(cmakeContent: str) -> tuple[int, int, int]:
    """Extract the current (major, minor, patch) tuple from CMakeLists.txt."""
    match = projectVersionPattern.search(cmakeContent)
    if not match:
        raise ReleaseError("Could not find 'project(mesharet VERSION X.Y.Z ...)' in CMakeLists.txt.")
    return int(match.group(2)), int(match.group(3)), int(match.group(4))


def computeNextVersion(current: tuple[int, int, int], bumpKind: str) -> tuple[int, int, int]:
    """Compute the next SemVer version tuple for patch, minor, or major."""
    major, minor, patch = current
    if bumpKind == "patch":
        return major, minor, patch + 1
    if bumpKind == "minor":
        return major, minor + 1, 0
    if bumpKind == "major":
        return major + 1, 0, 0
    raise ReleaseError(f"Unsupported bump kind: {bumpKind}")


def updateCmakeVersion(cmakeContent: str, newVersion: str) -> str:
    """Replace the project VERSION in CMakeLists.txt with newVersion."""
    updated, count = projectVersionPattern.subn(rf"\g<1>{newVersion}", cmakeContent, count=1)
    if count != 1:
        raise ReleaseError("Failed to update project VERSION in CMakeLists.txt.")
    return updated


def trimBlankLines(lines: list[str]) -> list[str]:
    """Remove leading and trailing whitespace-only lines."""
    start = 0
    while start < len(lines) and not lines[start].strip():
        start += 1
    end = len(lines)
    while end > start and not lines[end - 1].strip():
        end -= 1
    return lines[start:end]


def pruneEmptySubsections(sectionLines: list[str]) -> list[str]:
    """Keep direct content and non-empty ### subsections, dropping empty ### subsections."""
    preamble: list[str] = []
    subsections: list[tuple[str, list[str]]] = []
    currentHeading: str | None = None
    currentBody: list[str] = []

    for line in sectionLines:
        if line.startswith("### "):
            if currentHeading is not None:
                subsections.append((currentHeading, currentBody))
            currentHeading = line
            currentBody = []
        elif currentHeading is None:
            preamble.append(line)
        else:
            currentBody.append(line)

    if currentHeading is not None:
        subsections.append((currentHeading, currentBody))

    result: list[str] = []
    trimmedPreamble = trimBlankLines(preamble)
    if trimmedPreamble:
        result.extend(trimmedPreamble)

    for heading, body in subsections:
        trimmedBody = trimBlankLines(body)
        if not trimmedBody:
            continue
        if result:
            result.append("")
        result.append(heading)
        result.extend(trimmedBody)

    return result


def findLevel2SectionRange(lines: list[str], headingText: str) -> tuple[int, int]:
    """Return (startIndex, endIndex) of a level-2 Markdown section.

    startIndex is the index of the heading line itself; endIndex is the index
    of the next '## ' heading line or len(lines).
    """
    startIndex = -1
    for index, line in enumerate(lines):
        if line.strip() == headingText:
            startIndex = index
            break
    if startIndex == -1:
        raise ReleaseError(f"Could not find required section '{headingText}'.")

    endIndex = len(lines)
    for index in range(startIndex + 1, len(lines)):
        if lines[index].startswith("## "):
            endIndex = index
            break
    return startIndex, endIndex


def rotateTasksMarkdown(content: str, versionTag: str, releaseDate: str) -> str:
    """Rotate '## Done' in docs/TODO.md into '## [vX.Y.Z] - YYYY-MM-DD'."""
    lines = content.splitlines()
    startIndex, endIndex = findLevel2SectionRange(lines, "## Done")
    doneBody = lines[startIndex + 1 : endIndex]
    prunedBody = pruneEmptySubsections(doneBody)

    replacement: list[str] = [
        "## Done",
        "",
        "### Issues",
        "",
        "### Features",
        "",
        f"## [{versionTag}] - {releaseDate}",
    ]
    if prunedBody:
        replacement.extend(prunedBody)

    if endIndex < len(lines):
        replacement.append("")

    updatedLines = lines[:startIndex] + replacement + lines[endIndex:]
    return "\n".join(updatedLines) + "\n"


def rotateChangelogMarkdown(content: str, versionTag: str, releaseDate: str) -> str:
    """Rotate '## [Unreleased]' in docs/CHANGELOG.md into '## [vX.Y.Z] - YYYY-MM-DD'."""
    lines = content.splitlines()
    startIndex, endIndex = findLevel2SectionRange(lines, "## [Unreleased]")
    unreleasedBody = lines[startIndex + 1 : endIndex]
    prunedBody = pruneEmptySubsections(unreleasedBody)

    replacement: list[str] = [
        "## [Unreleased]",
        "",
        f"## [{versionTag}] - {releaseDate}",
    ]
    if prunedBody:
        replacement.append("")
        replacement.extend(prunedBody)

    if endIndex < len(lines):
        replacement.append("")

    updatedLines = lines[:startIndex] + replacement + lines[endIndex:]
    return "\n".join(updatedLines) + "\n"


def rotateNewsText(content: str, versionTag: str, releaseDate: str) -> str:
    """Rotate 'Unreleased' in NEWS into 'Mesharet vX.Y.Z (YYYY-MM-DD)'."""
    lines = content.splitlines()
    startIndex = -1
    for index in range(len(lines) - 1):
        if (
            lines[index].strip() == "Unreleased"
            and set(lines[index + 1].strip()) == {"-"}
            and len(lines[index + 1].strip()) >= 3
        ):
            startIndex = index
            break
    if startIndex == -1:
        raise ReleaseError("Required section 'Unreleased' with '---' underline not found in NEWS.")

    bodyStart = startIndex + 2
    endIndex = len(lines)
    for index in range(bodyStart, len(lines) - 1):
        if (
            lines[index].startswith("Mesharet v")
            and set(lines[index + 1].strip()) == {"-"}
            and len(lines[index + 1].strip()) >= 3
        ):
            endIndex = index
            break

    unreleasedBody = trimBlankLines(lines[bodyStart:endIndex])
    releaseHeader = f"Mesharet {versionTag} ({releaseDate})"
    releaseUnderline = "-" * len(releaseHeader)

    replacement: list[str] = [
        "Unreleased",
        "----------",
        "",
        releaseHeader,
        releaseUnderline,
    ]
    if unreleasedBody:
        replacement.append("")
        replacement.extend(unreleasedBody)

    if endIndex < len(lines):
        replacement.append("")

    updatedLines = lines[:startIndex] + replacement + lines[endIndex:]
    return "\n".join(updatedLines) + "\n"


def runGit(repoRoot: Path, args: list[str], captureOutput: bool = True) -> subprocess.CompletedProcess[str]:
    """Run a git command in repoRoot and raise ReleaseError on non-zero exit."""
    command = ["git", *args]
    result = subprocess.run(
        command,
        cwd=repoRoot,
        text=True,
        capture_output=captureOutput,
        check=False,
    )
    if result.returncode != 0:
        details = (result.stderr or result.stdout or "").strip()
        message = f"Git command failed ({' '.join(command)})"
        if details:
            message = f"{message}:\n{details}"
        raise ReleaseError(message)
    return result


def verifyGitCleanAndSync(repoRoot: Path) -> None:
    """Verify clean working tree, non-detached HEAD, and fast-forward sync with origin."""
    runGit(repoRoot, ["rev-parse", "--is-inside-work-tree"])

    headCheck = subprocess.run(
        ["git", "symbolic-ref", "--quiet", "HEAD"],
        cwd=repoRoot,
        text=True,
        capture_output=True,
        check=False,
    )
    if headCheck.returncode != 0:
        raise ReleaseError("Cannot release from a detached HEAD. Check out a branch first.")

    statusOutput = runGit(repoRoot, ["status", "--porcelain"]).stdout.strip()
    if statusOutput:
        raise ReleaseError(
            "Working tree is not clean. Commit or stash your changes before bumping the version:\n"
            f"{statusOutput}"
        )

    print("Synchronizing with origin (git pull --ff-only)...")
    runGit(repoRoot, ["pull", "--ff-only"], captureOutput=False)


def verifyGitTagUnused(repoRoot: Path, versionTag: str) -> None:
    """Ensure the target Git tag does not already exist locally."""
    tagCheck = subprocess.run(
        ["git", "rev-parse", "-q", "--verify", f"refs/tags/{versionTag}"],
        cwd=repoRoot,
        text=True,
        capture_output=True,
        check=False,
    )
    if tagCheck.returncode == 0:
        raise ReleaseError(f"Git tag '{versionTag}' already exists.")


def generateModelsDocIfAvailable(mesharetCli: Path | None, repoRoot: Path) -> str | None:
    """Run mesharet-cli --export-models-md when available and return normalized LF Markdown."""
    if mesharetCli is None or not mesharetCli.is_file():
        return None
    result = subprocess.run(
        [str(mesharetCli), "--export-models-md"],
        cwd=repoRoot,
        text=True,
        encoding="utf-8",
        capture_output=True,
        check=False,
    )
    if result.returncode != 0:
        details = (result.stderr or result.stdout or "").strip()
        raise ReleaseError(f"Failed to export docs/models.md via {mesharetCli}:\n{details}")
    return result.stdout.replace("\r\n", "\n")


def performRelease(
    repoRoot: Path,
    bumpKind: str,
    dryRun: bool = False,
    noGit: bool = False,
    releaseDate: str | None = None,
    mesharetCli: Path | None = None,
) -> str:
    """Execute the full release bump workflow and return the new version tag."""
    cmakePath = repoRoot / "CMakeLists.txt"
    tasksPath = repoRoot / "docs" / "TODO.md"
    changelogPath = repoRoot / "docs" / "CHANGELOG.md"
    newsPath = repoRoot / "NEWS"
    gnuChangeLogPath = repoRoot / "ChangeLog"
    modelsDocPath = repoRoot / "docs" / "models.md"

    for requiredPath in (cmakePath, tasksPath, changelogPath, newsPath, gnuChangeLogPath):
        if not requiredPath.is_file():
            raise ReleaseError(f"Required file not found: {requiredPath}")

    if not dryRun and not noGit:
        verifyGitCleanAndSync(repoRoot)

    cmakeContent = cmakePath.read_text(encoding="utf-8")
    currentTuple = parseVersion(cmakeContent)
    nextTuple = computeNextVersion(currentTuple, bumpKind)
    currentVersion = f"{currentTuple[0]}.{currentTuple[1]}.{currentTuple[2]}"
    nextVersion = f"{nextTuple[0]}.{nextTuple[1]}.{nextTuple[2]}"
    versionTag = f"v{nextVersion}"
    today = releaseDate or datetime.date.today().isoformat()

    if not dryRun and not noGit:
        verifyGitTagUnused(repoRoot, versionTag)

    tasksContent = tasksPath.read_text(encoding="utf-8")
    changelogContent = changelogPath.read_text(encoding="utf-8")
    newsContent = newsPath.read_text(encoding="utf-8")
    gnuChangeLogContent = gnuChangeLogPath.read_text(encoding="utf-8")

    updatedCmake = updateCmakeVersion(cmakeContent, nextVersion)
    updatedTasks = rotateTasksMarkdown(tasksContent, versionTag, today)
    updatedChangelog = rotateChangelogMarkdown(changelogContent, versionTag, today)
    updatedNews = rotateNewsText(newsContent, versionTag, today)

    previousTagCandidate = f"v{currentVersion}"
    prevTagCheck = subprocess.run(
        ["git", "rev-parse", "-q", "--verify", f"refs/tags/{previousTagCandidate}"],
        cwd=repoRoot,
        text=True,
        capture_output=True,
        check=False,
    )
    previousTag = previousTagCandidate if prevTagCheck.returncode == 0 else None
    newChangeLogBlock = changeLog.generateReleaseChangeLogBlock(
        repoRoot, previousTag, versionTag, today
    )
    updatedGnuChangeLog = changeLog.prependChangeLogEntries(gnuChangeLogContent, newChangeLogBlock)

    generatedModelsDoc = generateModelsDocIfAvailable(mesharetCli, repoRoot)
    modelsDocChanged = False
    if generatedModelsDoc is not None:
        existingModelsDoc = (
            modelsDocPath.read_text(encoding="utf-8").replace("\r\n", "\n")
            if modelsDocPath.is_file()
            else None
        )
        modelsDocChanged = existingModelsDoc != generatedModelsDoc

    print(f"Mesharet release ({bumpKind}): v{currentVersion} -> {versionTag} ({today})")

    if dryRun:
        print("Dry run enabled: no files modified and no Git commands executed.")
        return versionTag

    cmakePath.write_text(updatedCmake, encoding="utf-8", newline="\n")
    tasksPath.write_text(updatedTasks, encoding="utf-8", newline="\n")
    changelogPath.write_text(updatedChangelog, encoding="utf-8", newline="\n")
    newsPath.write_text(updatedNews, encoding="utf-8", newline="\n")
    gnuChangeLogPath.write_text(updatedGnuChangeLog, encoding="utf-8", newline="\n")

    stagedFiles = ["CMakeLists.txt", "docs/TODO.md", "docs/CHANGELOG.md", "NEWS", "ChangeLog"]
    if modelsDocChanged and generatedModelsDoc is not None:
        modelsDocPath.write_text(generatedModelsDoc, encoding="utf-8", newline="\n")
        stagedFiles.append("docs/models.md")

    if noGit:
        print(f"Updated {', '.join(stagedFiles)} (Git operations skipped).")
        return versionTag

    releaseMessage = f"Release {versionTag}"
    runGit(repoRoot, ["add", *stagedFiles])
    runGit(repoRoot, ["commit", "-m", releaseMessage], captureOutput=False)
    runGit(repoRoot, ["tag", "-a", versionTag, "-m", releaseMessage], captureOutput=False)

    print(f"Pushing branch and tag '{versionTag}' to origin...")
    runGit(repoRoot, ["push", "origin", "HEAD"], captureOutput=False)
    runGit(repoRoot, ["push", "origin", versionTag], captureOutput=False)

    print(f"Release {versionTag} completed and pushed to origin.")
    return versionTag


def main(argv: list[str] | None = None) -> int:
    """CLI entry point."""
    parser = argparse.ArgumentParser(
        description="Bump Mesharet version, rotate docs/TODO.md, docs/CHANGELOG.md & NEWS, update ChangeLog, tag, and push."
    )
    parser.add_argument(
        "bumpKind",
        choices=("patch", "minor", "major"),
        help="SemVer component to increment.",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="Compute the next version without modifying files or running Git commands.",
    )
    parser.add_argument(
        "--no-git",
        action="store_true",
        help="Update files locally without running Git checks, commit, tag, or push.",
    )
    parser.add_argument(
        "--repo-root",
        type=Path,
        default=Path(__file__).resolve().parent.parent,
        help="Path to the Mesharet repository root.",
    )
    parser.add_argument(
        "--mesharet-cli",
        type=Path,
        default=None,
        help="Optional path to built mesharet-cli binary used to refresh docs/models.md if out of date.",
    )
    parsed = parser.parse_args(argv)

    try:
        performRelease(
            repoRoot=parsed.repo_root,
            bumpKind=parsed.bumpKind,
            dryRun=parsed.dry_run,
            noGit=parsed.no_git,
            mesharetCli=parsed.mesharet_cli,
        )
    except ReleaseError as error:
        print(f"Error: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
