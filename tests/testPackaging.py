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

"""Unit tests for buildSystem/signWindows.py and buildSystem/packageDist.py."""

from __future__ import annotations

import json
import os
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


if __name__ == "__main__":
    unittest.main()
