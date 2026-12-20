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

"""Unit tests for buildSystem/signWindows.py and buildSystem/packageDist.py."""

from __future__ import annotations

import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

repoRoot = Path(__file__).resolve().parent.parent
buildSystemDir = repoRoot / "buildSystem"
if str(buildSystemDir) not in sys.path:
    sys.path.insert(0, str(buildSystemDir))

import packageDist  # noqa: E402
import signWindows  # noqa: E402


class TestSignWindows(unittest.TestCase):
    def testLoadConfigFromEnvironmentTakesPrecedence(self) -> None:
        env = {
            "AZURE_SIGNING_ENDPOINT": "https://eus.codesigning.azure.net/",
            "AZURE_SIGNING_ACCOUNT": "acc-test",
            "AZURE_SIGNING_PROFILE": "prof-test",
            "AZURE_SIGNING_EXCLUDE_CREDENTIALS": "ManagedIdentityCredential, AzureCliCredential",
        }
        with mock.patch.dict(os.environ, env, clear=True):
            cfg = signWindows.loadAzureSigningConfig()
        self.assertIsNotNone(cfg)
        assert cfg is not None
        self.assertEqual(cfg["endpoint"], "https://eus.codesigning.azure.net/")
        self.assertEqual(cfg["codeSigningAccountName"], "acc-test")
        self.assertEqual(cfg["certificateProfileName"], "prof-test")
        self.assertEqual(
            cfg["excludeCredentials"],
            ["ManagedIdentityCredential", "AzureCliCredential"],
        )

    def testLoadConfigFromMesharetConfigAndFallback(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmpPath = Path(tmp)
            appData = tmpPath / "appdata"
            homeDir = tmpPath / "home"
            mesharetCfg = appData / "mesharet" / "config.json"
            sunshineCfg = homeDir / ".nala" / "sunshine.json"
            mesharetCfg.parent.mkdir(parents=True)
            sunshineCfg.parent.mkdir(parents=True)

            sunshineCfg.write_text(
                json.dumps(
                    {
                        "azureSigning": {
                            "endpoint": "https://sunshine.example/",
                            "codeSigningAccountName": "acc-sunshine",
                            "certificateProfileName": "prof-sunshine",
                        }
                    }
                ),
                encoding="utf-8",
            )

            with (
                mock.patch.dict(os.environ, {"APPDATA": str(appData)}, clear=True),
                mock.patch.object(Path, "home", return_value=homeDir),
            ):
                cfg = signWindows.loadAzureSigningConfig()
                self.assertIsNotNone(cfg)
                assert cfg is not None
                self.assertEqual(cfg["codeSigningAccountName"], "acc-sunshine")

                mesharetCfg.write_text(
                    json.dumps(
                        {
                            "azureSigning": {
                                "endpoint": "https://mesharet.example/",
                                "codeSigningAccountName": "acc-mesharet",
                                "certificateProfileName": "prof-mesharet",
                            }
                        }
                    ),
                    encoding="utf-8",
                )
                cfg2 = signWindows.loadAzureSigningConfig()
                self.assertIsNotNone(cfg2)
                assert cfg2 is not None
                self.assertEqual(cfg2["codeSigningAccountName"], "acc-mesharet")

    def testSignFileSkipsWhenUnconfiguredUnlessRequired(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            dummyExe = Path(tmp) / "mesharet.exe"
            dummyExe.write_bytes(b"MZ")
            with mock.patch.object(signWindows, "loadAzureSigningConfig", return_value=None):
                self.assertTrue(signWindows.signFile(dummyExe, requireSigning=False))
                self.assertFalse(signWindows.signFile(dummyExe, requireSigning=True))

    def testSignFileInvokesSignToolWithMetadata(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmpPath = Path(tmp)
            dummyExe = tmpPath / "mesharet.exe"
            dummyExe.write_bytes(b"MZ")
            fakeSignTool = tmpPath / "signtool.exe"
            fakeSignTool.write_text("tool", encoding="utf-8")
            fakeDlib = tmpPath / "Azure.CodeSigning.Dlib.dll"
            fakeDlib.write_text("dlib", encoding="utf-8")
            tempRoot = tmpPath / "katTemp"

            signingCfg = {
                "endpoint": "https://eus.codesigning.azure.net/",
                "codeSigningAccountName": "acc-kategory-signing",
                "certificateProfileName": "cert-kategory-signing",
            }
            captured: dict[str, object] = {}

            def fakeRun(cmd: list[str], env: dict[str, str], check: bool) -> mock.Mock:
                captured["cmd"] = cmd
                captured["check"] = check
                dmdfIdx = cmd.index("/dmdf") + 1
                metaText = Path(cmd[dmdfIdx]).read_text(encoding="utf-8")
                captured["meta"] = json.loads(metaText)
                return mock.Mock(returncode=0)

            with (
                mock.patch.dict(os.environ, {"KATEGORY_TEMPORARY": str(tempRoot)}, clear=True),
                mock.patch.object(signWindows, "loadAzureSigningConfig", return_value=signingCfg),
                mock.patch.object(signWindows, "findSignToolExe", return_value=fakeSignTool),
                mock.patch.object(signWindows, "findAzureCodeSigningDlib", return_value=fakeDlib),
                mock.patch.object(signWindows.subprocess, "run", side_effect=fakeRun),
            ):
                ok = signWindows.signFile(dummyExe, requireSigning=True)

            self.assertTrue(ok)
            cmd = captured["cmd"]
            assert isinstance(cmd, list)
            self.assertEqual(cmd[0], str(fakeSignTool))
            self.assertIn("/dlib", cmd)
            self.assertIn(str(fakeDlib), cmd)
            self.assertEqual(cmd[-1], str(dummyExe))
            meta = captured["meta"]
            assert isinstance(meta, dict)
            self.assertEqual(meta["CodeSigningAccountName"], "acc-kategory-signing")
            self.assertEqual(meta["CertificateProfileName"], "cert-kategory-signing")


class TestPackageDist(unittest.TestCase):
    def testResolveDistDirectoryUsesKategoryTemporary(self) -> None:
        sourceDir = Path("/repo/mesharet")
        with mock.patch.dict(os.environ, {"KATEGORY_TEMPORARY": "/tmp/kat"}, clear=True):
            self.assertEqual(
                packageDist.resolveDistDirectory(sourceDir, None),
                Path("/tmp/kat/mesharet/dist"),
            )
        with mock.patch.dict(os.environ, {}, clear=True):
            self.assertEqual(
                packageDist.resolveDistDirectory(sourceDir, None),
                sourceDir / "dist",
            )

    def testCollectDeliverablesFiltersBySuffix(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            outDir = Path(tmp)
            (outDir / "_CPack_Packages").mkdir()
            (outDir / "mesharet-0.2.0-windows-x64.zip").write_bytes(b"zip")
            (outDir / "mesharet-0.2.0-windows-x64.msi").write_bytes(b"msi")
            (outDir / "notes.txt").write_text("ignore", encoding="utf-8")

            found = packageDist.collectDeliverables(outDir, (".zip", ".msi"))
            self.assertEqual(
                [p.name for p in found],
                ["mesharet-0.2.0-windows-x64.msi", "mesharet-0.2.0-windows-x64.zip"],
            )

    def testDecorateDeliverableName(self) -> None:
        self.assertEqual(
            packageDist.decorateDeliverableName("mesharet-0.3.1-windows-x64.msi", ""),
            "mesharet-0.3.1-windows-x64.msi",
        )
        self.assertEqual(
            packageDist.decorateDeliverableName("mesharet-0.3.1-windows-x64.msi", "1845816"),
            "mesharet-0.3.1-1845816-windows-x64.msi",
        )
        self.assertEqual(
            packageDist.decorateDeliverableName("mesharet-0.3.1-linux-x64.tar.gz", "1845816-changed"),
            "mesharet-0.3.1-1845816-changed-linux-x64.tar.gz",
        )
        self.assertEqual(
            packageDist.decorateDeliverableName("mesharet_0.3.1_amd64.deb", "changed"),
            "mesharet_0.3.1-changed_amd64.deb",
        )
        self.assertEqual(
            packageDist.decorateDeliverableName("mesharet_0.3.1_amd64.deb", "1845816-changed"),
            "mesharet_0.3.1-1845816-changed_amd64.deb",
        )

    def testDetectGitQualifierAcrossStates(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            repoDir = Path(tmp)
            # Non-Git directory (e.g., extracted source tarball) -> empty qualifier
            self.assertEqual(packageDist.detectGitQualifier(repoDir), "")

            def git(*args: str) -> str:
                res = subprocess.run(
                    ["git", *args],
                    cwd=str(repoDir),
                    text=True,
                    capture_output=True,
                    check=True,
                )
                return res.stdout.strip()

            git("init", "-b", "main")
            git("config", "user.name", "Test User")
            git("config", "user.email", "test@example.com")
            (repoDir / "file.txt").write_text("v1\n", encoding="utf-8")
            git("add", "file.txt")
            git("commit", "-m", "Initial")
            git("tag", "-a", "v0.3.1", "-m", "Release v0.3.1")

            # Exact tag, clean tree -> ""
            self.assertEqual(packageDist.detectGitQualifier(repoDir), "")

            # Exact tag, uncommitted change -> "changed"
            (repoDir / "file.txt").write_text("v1-edit\n", encoding="utf-8")
            self.assertEqual(packageDist.detectGitQualifier(repoDir), "changed")

            # Commit after tag, clean tree -> "<shortHash>"
            git("add", "file.txt")
            git("commit", "-m", "Post-release work")
            shortHash = git("rev-parse", "--short", "HEAD")
            self.assertEqual(packageDist.detectGitQualifier(repoDir), shortHash)

            # Commit after tag, uncommitted change -> "<shortHash>-changed"
            (repoDir / "file.txt").write_text("v2-edit\n", encoding="utf-8")
            self.assertEqual(packageDist.detectGitQualifier(repoDir), f"{shortHash}-changed")


if __name__ == "__main__":
    unittest.main()
