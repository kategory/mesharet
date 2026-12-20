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

"""GNU ChangeLog generator and incremental prepender for Mesharet.

Generates Emacs change-log-mode compliant entries from Git history using
classic GNU tab indentation, 3-tier file-list compression, release markers,
and a bottom-placed copyright/GPLv3 footer.
"""

from __future__ import annotations

import argparse
from collections import defaultdict
from dataclasses import dataclass
from pathlib import Path
import re
import subprocess
import sys
import textwrap

footerDivider = "=============================================================================="

changeLogFooter = f"""{footerDivider}
Copyright (C) 2026 Jörg Kunze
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
"""

releaseSubjectPattern = re.compile(r"^Release\s+(v\d+\.\d+\.\d+)\s*$")


@dataclass(frozen=True)
class CommitRecord:
    """Single Git commit summarized for a GNU ChangeLog entry."""

    date: str
    authorName: str
    authorEmail: str
    subject: str
    files: tuple[str, ...]


def compressFileList(
    changedFiles: list[str] | tuple[str, ...],
    totalTrackedFiles: int = 0,
    trackedByDir: dict[str, int] | None = None,
) -> list[str]:
    """Apply 3-tier compression to a commit's changed file list.

    Tier 1: >= 50% of tracked files OR (>= 30 files across >= 3 top-level dirs)
            -> ["all files"]
    Tier 2: Group by parent dir; > 4 files OR (>= 70% of dir files, min 3)
            -> "<dir>/*"
    Tier 3: If > 10 entries remain, collapse subdirectories into top-level
            wildcards ("<topDir>/*").
    """
    uniqueFiles = sorted({path.replace("\\", "/").strip() for path in changedFiles if path.strip()})
    if not uniqueFiles:
        return []

    topLevels = {path.split("/", 1)[0] if "/" in path else "." for path in uniqueFiles}
    if (totalTrackedFiles > 0 and len(uniqueFiles) * 2 >= totalTrackedFiles) or (
        len(uniqueFiles) >= 30 and len(topLevels) >= 3
    ):
        return ["all files"]

    byDir: dict[str, list[str]] = defaultdict(list)
    for path in uniqueFiles:
        if "/" in path:
            parentDir = path.rsplit("/", 1)[0]
        else:
            parentDir = ""
        byDir[parentDir].append(path)

    tier2Entries: list[str] = []
    for parentDir in sorted(byDir.keys()):
        dirFiles = byDir[parentDir]
        totalInDir = (trackedByDir or {}).get(parentDir, 0)
        shouldCollapseDir = parentDir != "" and (
            len(dirFiles) > 4
            or (totalInDir > 0 and len(dirFiles) >= 3 and len(dirFiles) * 10 >= totalInDir * 7)
        )
        if shouldCollapseDir:
            tier2Entries.append(f"{parentDir}/*")
        else:
            tier2Entries.extend(dirFiles)

    if len(tier2Entries) <= 10:
        return sorted(tier2Entries)

    # Tier 3: roll up remaining subdirectories into top-level wildcards
    byTopLevel: dict[str, list[str]] = defaultdict(list)
    for entry in tier2Entries:
        if "/" in entry:
            topDir = entry.split("/", 1)[0]
            byTopLevel[topDir].append(entry)
        else:
            byTopLevel[""].append(entry)

    tier3Entries: list[str] = []
    for topDir in sorted(byTopLevel.keys()):
        entries = byTopLevel[topDir]
        if topDir != "" and len(entries) >= 2:
            tier3Entries.append(f"{topDir}/*")
        else:
            tier3Entries.extend(entries)

    if len(tier3Entries) > 10 and len(uniqueFiles) >= 15:
        return ["all files"]

    return sorted(tier3Entries)


def wrapChangeLogItem(prefix: str, body: str, width: int = 78) -> str:
    """Format a single tab-indented GNU ChangeLog item wrapped to width columns."""
    # GNU ChangeLog uses a leading Tab (displayed as 8 columns in terminals/Emacs).
    effectiveWidth = max(40, width - 8)
    fullText = f"{prefix}{body}"
    wrappedLines = textwrap.wrap(
        fullText,
        width=effectiveWidth,
        break_long_words=False,
        break_on_hyphens=False,
    )
    if not wrappedLines:
        return f"\t{fullText}"
    return "\n".join(f"\t{line}" for line in wrappedLines)


def formatCommitEntries(
    commits: list[CommitRecord],
    totalTrackedFiles: int = 0,
    trackedByDir: dict[str, int] | None = None,
) -> str:
    """Format a sequence of CommitRecords (newest first) as GNU ChangeLog blocks."""
    blocks: list[str] = []
    currentHeader: str | None = None
    currentItems: list[str] = []

    def flushBlock() -> None:
        nonlocal currentHeader, currentItems
        if currentHeader is not None and currentItems:
            blocks.append(f"{currentHeader}\n\n" + "\n".join(currentItems))
        currentHeader = None
        currentItems = []

    for commit in commits:
        subject = commit.subject.strip()
        if not subject:
            continue

        header = f"{commit.date}  {commit.authorName}  <{commit.authorEmail}>"
        releaseMatch = releaseSubjectPattern.match(subject)
        if releaseMatch:
            flushBlock()
            versionTag = releaseMatch.group(1)
            blocks.append(f"{header}\n\n\tRelease {versionTag}.")
            continue

        if header != currentHeader:
            flushBlock()
            currentHeader = header

        compressed = compressFileList(commit.files, totalTrackedFiles, trackedByDir)
        if compressed:
            itemText = wrapChangeLogItem(f"* {', '.join(compressed)}: ", subject)
        else:
            itemText = wrapChangeLogItem("* ", subject)
        currentItems.append(itemText)

    flushBlock()
    return "\n\n".join(blocks)


def prependChangeLogEntries(existingContent: str, newEntriesBlock: str) -> str:
    """Prepend new GNU ChangeLog entries to the top of an existing ChangeLog file.

    Preserves all existing entries and any manual edits below, as well as the
    bottom-placed copyright/GPLv3 footer.
    """
    cleanedNew = newEntriesBlock.strip()
    existingTrimmed = existingContent.strip()

    if not cleanedNew:
        if existingTrimmed:
            return existingTrimmed + "\n"
        return changeLogFooter

    if not existingTrimmed:
        return f"{cleanedNew}\n\n{changeLogFooter}"

    return f"{cleanedNew}\n\n{existingTrimmed}\n"


def getTrackedFileStats(repoRoot: Path, ref: str = "HEAD") -> tuple[int, dict[str, int]]:
    """Return (totalTrackedFiles, trackedByDir) at the given Git ref."""
    result = subprocess.run(
        ["git", "ls-tree", "-r", "--name-only", ref],
        cwd=repoRoot,
        text=True,
        encoding="utf-8",
        capture_output=True,
        check=False,
    )
    if result.returncode != 0:
        return 0, {}

    trackedByDir: dict[str, int] = defaultdict(int)
    files = [line.strip() for line in result.stdout.splitlines() if line.strip()]
    for path in files:
        parentDir = path.rsplit("/", 1)[0] if "/" in path else ""
        trackedByDir[parentDir] += 1
    return len(files), dict(trackedByDir)


def collectGitCommits(repoRoot: Path, revRange: str) -> list[CommitRecord]:
    """Collect CommitRecords in revRange (newest first) from Git history."""
    recordSep = "\x1e"
    fieldSep = "\x1f"
    result = subprocess.run(
        [
            "git",
            "log",
            revRange,
            "--no-merges",
            "--name-only",
            f"--pretty=format:{recordSep}%ad{fieldSep}%an{fieldSep}%ae{fieldSep}%s",
            "--date=short",
        ],
        cwd=repoRoot,
        text=True,
        encoding="utf-8",
        capture_output=True,
        check=False,
    )
    if result.returncode != 0:
        raise RuntimeError(f"git log failed for '{revRange}': {result.stderr.strip()}")

    commits: list[CommitRecord] = []
    for rawRecord in result.stdout.split(recordSep):
        chunk = rawRecord.strip()
        if not chunk:
            continue
        lines = chunk.splitlines()
        metaParts = lines[0].split(fieldSep)
        if len(metaParts) != 4:
            continue
        dateStr, authorName, authorEmail, subject = metaParts
        changedFiles = tuple(line.strip() for line in lines[1:] if line.strip())
        commits.append(
            CommitRecord(
                date=dateStr.strip(),
                authorName=authorName.strip(),
                authorEmail=authorEmail.strip(),
                subject=subject.strip(),
                files=changedFiles,
            )
        )
    return commits


def getGitAuthorIdentity(repoRoot: Path) -> tuple[str, str]:
    """Return (user.name, user.email) from Git config with sensible fallbacks."""
    nameRes = subprocess.run(
        ["git", "config", "user.name"],
        cwd=repoRoot,
        text=True,
        encoding="utf-8",
        capture_output=True,
        check=False,
    )
    emailRes = subprocess.run(
        ["git", "config", "user.email"],
        cwd=repoRoot,
        text=True,
        encoding="utf-8",
        capture_output=True,
        check=False,
    )
    name = nameRes.stdout.strip() or "Jörg Kunze"
    email = emailRes.stdout.strip() or "joerg.kunze@kategory.de"
    return name, email


def generateReleaseChangeLogBlock(
    repoRoot: Path,
    previousTag: str | None,
    newVersionTag: str,
    releaseDate: str,
    headRef: str = "HEAD",
) -> str:
    """Build the GNU ChangeLog block for a new release (Release marker + commits since previousTag)."""
    revRange = f"{previousTag}..{headRef}" if previousTag else headRef
    commits = collectGitCommits(repoRoot, revRange)
    totalTracked, trackedByDir = getTrackedFileStats(repoRoot, headRef)

    authorName, authorEmail = getGitAuthorIdentity(repoRoot)
    releaseCommit = CommitRecord(
        date=releaseDate,
        authorName=authorName,
        authorEmail=authorEmail,
        subject=f"Release {newVersionTag}",
        files=(),
    )
    return formatCommitEntries([releaseCommit, *commits], totalTracked, trackedByDir)


def bootstrapChangeLog(repoRoot: Path, upToRef: str = "HEAD") -> str:
    """Generate an initial GNU ChangeLog from Git history up to upToRef."""
    commits = collectGitCommits(repoRoot, upToRef)
    totalTracked, trackedByDir = getTrackedFileStats(repoRoot, upToRef)
    body = formatCommitEntries(commits, totalTracked, trackedByDir)
    return prependChangeLogEntries("", body)


def main(argv: list[str] | None = None) -> int:
    """CLI entry point for bootstrapping or previewing GNU ChangeLog generation."""
    parser = argparse.ArgumentParser(description="Bootstrap GNU ChangeLog from Git history.")
    parser.add_argument(
        "--up-to",
        default="HEAD",
        help="Git ref to generate history up to (default: HEAD).",
    )
    parser.add_argument(
        "--write",
        action="store_true",
        help="Write the generated ChangeLog to the repository root.",
    )
    args = parser.parse_args(argv)
    repoRoot = Path(__file__).resolve().parent.parent
    content = bootstrapChangeLog(repoRoot, upToRef=args.up_to)
    if args.write:
        (repoRoot / "ChangeLog").write_text(content, encoding="utf-8", newline="\n")
        print(f"Wrote GNU ChangeLog up to {args.up_to}.")
    else:
        sys.stdout.write(content)
    return 0


if __name__ == "__main__":
    sys.exit(main())
