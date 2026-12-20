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

"""Unit and integration tests for buildSystem/bumpVersion.py."""

from __future__ import annotations

import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

repoRoot = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(repoRoot / "buildSystem"))

import bumpVersion  # noqa: E402
import changeLog  # noqa: E402


def createTempDir() -> tempfile.TemporaryDirectory[str]:
    """Create a temporary directory under KATEGORY_TEMPORARY/mesharet/temp when set."""
    kategoryTemp = os.environ.get("KATEGORY_TEMPORARY")
    if kategoryTemp:
        baseDir = Path(kategoryTemp) / "mesharet" / "temp"
        baseDir.mkdir(parents=True, exist_ok=True)
        return tempfile.TemporaryDirectory(dir=baseDir, prefix="testBumpVersion_")
    return tempfile.TemporaryDirectory(prefix="mesharet_testBumpVersion_")


def runGitCommand(cwd: Path, args: list[str]) -> str:
    """Run git in cwd and return stripped stdout."""
    completed = subprocess.run(
        ["git", *args],
        cwd=cwd,
        text=True,
        capture_output=True,
        check=True,
    )
    return completed.stdout.strip()


class TestBumpVersion(unittest.TestCase):
    """Tests for SemVer bumping, Markdown rotation, and Git release workflow."""

    def testParseAndComputeNextVersion(self) -> None:
        sampleCmake = (
            "cmake_minimum_required(VERSION 3.25)\n\n"
            "project(\n"
            "    mesharet\n"
            "    VERSION 0.1.5\n"
            "    LANGUAGES CXX\n"
            ")\n"
        )
        current = bumpVersion.parseVersion(sampleCmake)
        self.assertEqual(current, (0, 1, 5))
        self.assertEqual(bumpVersion.computeNextVersion(current, "patch"), (0, 1, 6))
        self.assertEqual(bumpVersion.computeNextVersion(current, "minor"), (0, 2, 0))
        self.assertEqual(bumpVersion.computeNextVersion(current, "major"), (1, 0, 0))

        updated = bumpVersion.updateCmakeVersion(sampleCmake, "0.2.0")
        self.assertIn("VERSION 0.2.0", updated)
        self.assertNotIn("VERSION 0.1.5", updated)

    def testRotateTasksOmitsEmptySubsectionsAndPreservesOrder(self) -> None:
        sampleTasks = (
            "# Tasks\n\n"
            "## In Progress\n"
            "- [ ] Ongoing task\n\n"
            "## Done\n"
            "- [x] First completed item\n"
            "- [x] Second completed item\n\n"
            "### Issues\n\n"
            "### Features\n\n"
            "## Plan\n"
            "Future plan text\n"
        )
        firstRelease = bumpVersion.rotateTasksMarkdown(sampleTasks, "v0.1.1", "2026-12-16")
        expectedFirst = (
            "# Tasks\n\n"
            "## In Progress\n"
            "- [ ] Ongoing task\n\n"
            "## Done\n\n"
            "### Issues\n\n"
            "### Features\n\n"
            "## [v0.1.1] - 2026-12-16\n"
            "- [x] First completed item\n"
            "- [x] Second completed item\n\n"
            "## Plan\n"
            "Future plan text\n"
        )
        self.assertEqual(firstRelease, expectedFirst)

        # Simulate adding an item under ### Issues only, then releasing v0.1.2
        withSecondDone = firstRelease.replace(
            "### Issues\n\n### Features\n",
            "### Issues\n- [x] Fixed a bug\n\n### Features\n",
        )
        secondRelease = bumpVersion.rotateTasksMarkdown(withSecondDone, "v0.1.2", "2026-12-17")
        expectedSecond = (
            "# Tasks\n\n"
            "## In Progress\n"
            "- [ ] Ongoing task\n\n"
            "## Done\n\n"
            "### Issues\n\n"
            "### Features\n\n"
            "## [v0.1.2] - 2026-12-17\n"
            "### Issues\n"
            "- [x] Fixed a bug\n\n"
            "## [v0.1.1] - 2026-12-16\n"
            "- [x] First completed item\n"
            "- [x] Second completed item\n\n"
            "## Plan\n"
            "Future plan text\n"
        )
        self.assertEqual(secondRelease, expectedSecond)

    def testRotateChangelogPrunesEmptySubsections(self) -> None:
        sampleChangelog = (
            "# Changelog\n\n"
            "## [Unreleased]\n\n"
            "### Added\n"
            "- New feature A\n\n"
            "### Changed\n\n"
            "### Fixed\n"
            "- Bug fix B\n\n"
            "## [v0.1.0] - 2026-12-01\n\n"
            "### Added\n"
            "- Initial release\n"
        )
        rotated = bumpVersion.rotateChangelogMarkdown(sampleChangelog, "v0.1.1", "2026-12-16")
        expected = (
            "# Changelog\n\n"
            "## [Unreleased]\n\n"
            "## [v0.1.1] - 2026-12-16\n\n"
            "### Added\n"
            "- New feature A\n\n"
            "### Fixed\n"
            "- Bug fix B\n\n"
            "## [v0.1.0] - 2026-12-01\n\n"
            "### Added\n"
            "- Initial release\n"
        )
        self.assertEqual(rotated, expected)

    def testEndToEndGitReleaseWorkflow(self) -> None:
        with createTempDir() as tempDirName:
            tempDir = Path(tempDirName)
            remoteDir = tempDir / "origin.git"
            workDir = tempDir / "work"
            remoteDir.mkdir()
            workDir.mkdir()

            runGitCommand(remoteDir, ["init", "--bare"])
            runGitCommand(workDir, ["init", "-b", "main"])
            runGitCommand(workDir, ["config", "user.name", "Test User"])
            runGitCommand(workDir, ["config", "user.email", "test@example.com"])
            runGitCommand(workDir, ["remote", "add", "origin", str(remoteDir)])

            (workDir / "CMakeLists.txt").write_text(
                "project(\n    mesharet\n    VERSION 0.1.0\n    LANGUAGES CXX\n)\n",
                encoding="utf-8",
                newline="\n",
            )
            (workDir / "docs").mkdir(parents=True, exist_ok=True)
            (workDir / "docs" / "TODO.md").write_text(
                "# Tasks\n\n## Done\n- [x] Ship v0.1.1\n\n### Issues\n\n### Features\n\n## Plan\n",
                encoding="utf-8",
                newline="\n",
            )
            (workDir / "docs" / "CHANGELOG.md").write_text(
                "# Changelog\n\n## [Unreleased]\n\n### Added\n- Release automation\n",
                encoding="utf-8",
                newline="\n",
            )
            (workDir / "NEWS").write_text(
                "Mesharet NEWS\n\nUnreleased\n----------\n\n- User-friendly release notes.\n\n"
                "Mesharet v0.1.0 (2026-12-01)\n----------------------------\n\n- Initial release.\n",
                encoding="utf-8",
                newline="\n",
            )
            (workDir / "ChangeLog").write_text(
                "2026-12-01  Test User  <test@example.com>\n\n\t* Manually edited historical entry.\n\n"
                + changeLog.changeLogFooter,
                encoding="utf-8",
                newline="\n",
            )

            runGitCommand(workDir, ["add", "."])
            runGitCommand(workDir, ["commit", "-m", "Initial commit"])
            runGitCommand(workDir, ["push", "-u", "origin", "main"])

            # Dirty working tree must be rejected
            (workDir / "untracked.txt").write_text("dirty\n", encoding="utf-8")
            with self.assertRaises(bumpVersion.ReleaseError):
                bumpVersion.performRelease(workDir, "patch", releaseDate="2026-12-16")
            (workDir / "untracked.txt").unlink()

            # Clean release must bump, rotate, commit, tag, and push
            tag = bumpVersion.performRelease(workDir, "patch", releaseDate="2026-12-16")
            self.assertEqual(tag, "v0.1.1")

            self.assertIn("VERSION 0.1.1", (workDir / "CMakeLists.txt").read_text(encoding="utf-8"))
            self.assertIn("## [v0.1.1] - 2026-12-16", (workDir / "docs" / "TODO.md").read_text(encoding="utf-8"))
            self.assertIn("## [v0.1.1] - 2026-12-16", (workDir / "docs" / "CHANGELOG.md").read_text(encoding="utf-8"))
            newsText = (workDir / "NEWS").read_text(encoding="utf-8")
            self.assertIn("Unreleased\n----------\n\nMesharet v0.1.1 (2026-12-16)\n----------------------------\n\n- User-friendly release notes.", newsText)
            self.assertIn("Mesharet v0.1.0 (2026-12-01)", newsText)

            gnuChangeLogText = (workDir / "ChangeLog").read_text(encoding="utf-8")
            self.assertIn("2026-12-16  Test User  <test@example.com>\n\n\tRelease v0.1.1.", gnuChangeLogText)
            self.assertIn("Manually edited historical entry.", gnuChangeLogText)
            self.assertTrue(gnuChangeLogText.rstrip().endswith("along with Mesharet.  If not, see <https://www.gnu.org/licenses/>."))

            commitSubject = runGitCommand(workDir, ["log", "-1", "--pretty=%s"])
            self.assertEqual(commitSubject, "Release v0.1.1")

            tagMessage = runGitCommand(workDir, ["tag", "-l", "--format=%(contents:subject)", "v0.1.1"])
            self.assertEqual(tagMessage, "Release v0.1.1")

            remoteTags = runGitCommand(remoteDir, ["tag", "-l"])
            self.assertEqual(remoteTags, "v0.1.1")

            remoteHead = runGitCommand(remoteDir, ["log", "-1", "--pretty=%s", "main"])
            self.assertEqual(remoteHead, "Release v0.1.1")


class TestGnuChangeLog(unittest.TestCase):
    """Unit tests for buildSystem/changeLog.py compression and incremental prepend."""

    def testCompressFileListThreeTiers(self) -> None:
        # Tier 1: >= 50% of tracked files -> all files
        self.assertEqual(
            changeLog.compressFileList(["a.cpp", "b.cpp", "c.cpp"], totalTrackedFiles=5),
            ["all files"],
        )
        # Tier 2: > 4 files in a directory -> dir/*
        self.assertEqual(
            changeLog.compressFileList(
                ["src/core/a.cpp", "src/core/b.cpp", "src/core/c.cpp", "src/core/d.cpp", "src/core/e.cpp", "README.md"],
                totalTrackedFiles=100,
            ),
            ["README.md", "src/core/*"],
        )
        # Small commit stays exact
        self.assertEqual(
            changeLog.compressFileList(["src/core/a.cpp", "README.md"], totalTrackedFiles=100),
            ["README.md", "src/core/a.cpp"],
        )

    def testPrependPreservesManualEditsAndFooter(self) -> None:
        existing = "2026-12-01  Author  <a@example.com>\n\n\t* Hand-edited note.\n\n" + changeLog.changeLogFooter
        newBlock = "2026-12-20  Author  <a@example.com>\n\n\tRelease v0.4.0."
        result = changeLog.prependChangeLogEntries(existing, newBlock)
        self.assertTrue(result.startswith("2026-12-20  Author  <a@example.com>\n\n\tRelease v0.4.0.\n\n2026-12-01"))
        self.assertIn("\t* Hand-edited note.", result)
        self.assertIn("Copyright (C) 2026 Jörg Kunze", result)


if __name__ == "__main__":
    unittest.main()
