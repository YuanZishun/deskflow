# SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
# SPDX-License-Identifier: MIT
"""Offline release tests. No repository, GitHub account or credentials required."""

from copy import deepcopy
from hashlib import sha256
from pathlib import Path
import os
import struct
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
from urllib.parse import parse_qs, urlsplit
from zipfile import ZipFile

import release

TAG = "desklink-v1.27.1"
SHA = "a" * 40
NAMES = {
    "DeskLink-1.27.1-macOS-arm64.dmg",
    "DeskLink-1.27.1-Linux-x86_64.rpm",
    "DeskLink-1.27.1-Linux-aarch64.rpm",
}


class API:
    def __init__(self):
        self.draft = None
        self.others = []
        self.writes = []
        self.ref = {"type": "commit", "sha": SHA}
        self.fail = None

    def __call__(self, method, path, payload=None):
        if method == "GET":
            if path == "/git/ref/tags/" + TAG:
                if not self.ref:
                    raise RuntimeError("Tag missing")
                return {"object": self.ref}
            if path == "/git/tags/" + "b" * 40:
                return {"object": {"type": "commit", "sha": SHA}}
            if path.startswith("/releases?"):
                page = int(parse_qs(urlsplit(path).query)["page"][0])
                data = self.others + ([self.draft] if self.draft else [])
                return deepcopy(data[(page - 1) * 100:page * 100])
            if path == "/releases/1":
                return deepcopy(self.draft)
        self.writes.append(path)
        if method == "POST" and path == "/releases":
            assert self.draft is None and payload["draft"] and not payload["prerelease"]
            assert payload["tag_name"] == TAG and payload["target_commitish"] == SHA
            self.draft = dict(payload, id=1, author={"login": "github-actions[bot]"}, assets=[])
        elif method == "POST" and path.startswith("/releases/1/assets?"):
            name = parse_qs(urlsplit(path).query)["name"][0]
            assert name in NAMES and self.draft["draft"]
            assert not any(a["name"] == name for a in self.draft["assets"])
            asset = {"state": "uploaded", "name": name, "size": len(payload),
                     "digest": "sha256:" + sha256(payload).hexdigest()}
            self.draft["assets"].append(asset)
            if self.fail == "digest":
                return dict(asset, digest="sha256:" + "0" * 64)
            if self.fail == "move":
                self.ref["sha"] = "c" * 40
            return asset
        elif method == "PATCH" and path == "/releases/1":
            assert self.draft["draft"] and not payload["draft"] and not payload["prerelease"]
            assert {a["name"] for a in self.draft["assets"]} == NAMES
            self.draft.update(payload)
        else:
            raise AssertionError(f"Unexpected API request: {method} {path}")
        return deepcopy(self.draft)


class ReleaseTests(unittest.TestCase):
    def setUp(self):
        folder = TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.api = API()
        self.dmg = self.root / "DeskLink-macOS-arm64.dmg"
        trailer = bytearray(512)
        struct.pack_into(">4sII", trailer, 0, b"koly", 4, 512)
        struct.pack_into(">QQ", trailer, 24, 0, 1024)
        struct.pack_into(">QQ", trailer, 216, 1024, 8)
        self.dmg.write_bytes(b"x" * 1024 + b"<plist/>" + trailer)
        target = self.root / "fedora"
        target.mkdir()
        for suffix in ["fc44.x86_64", "fc44.aarch64"]:
            self.rpm = target / f"deskflow-quick-1.27.1.0-17.2.{suffix}.rpm"
            self.rpm.write_bytes(b"\xed\xab\xee\xdb" + b"x" * 96 + suffix.encode())
        (target / "quick-pairing-check.tar.gz").write_bytes(b"test")

    def publish(self, platform):
        packages = release.artifacts(self.root, platform, "1.27.1")
        return release.publish(self.api, TAG, SHA, packages)

    def test_two_jobs_one_release(self):
        self.assertIn("awaiting", self.publish("fedora"))
        self.assertTrue(self.api.draft["draft"])
        self.assertEqual(len(self.api.draft["assets"]), 2)
        description = self.api.draft["body"]
        self.assertIn("Deskflow 的非官方换壳版", description)
        self.assertIn("Fedora 44 和 45", description)
        self.assertIn("其他 Linux 发行版不保证兼容", description)
        self.assertIn("未经 Apple 公证", description)
        self.assertNotIn(".zip", description)
        self.assertNotIn(".sha256", description)
        for name in NAMES:
            self.assertIn("/releases/download/" + TAG + "/" + name, description)
        self.api.writes.clear()
        self.publish("fedora")
        self.assertFalse(self.api.writes)
        self.assertEqual(self.publish("macos"), "Published")
        self.assertEqual(self.api.draft["make_latest"], "true")
        self.assertEqual(self.api.draft["body"], description)
        self.api.writes.clear()
        self.assertEqual(self.publish("macos"), "Already published")
        self.assertFalse(self.api.writes)

    def test_annotated_tag_and_late_older_version(self):
        self.api.ref = {"type": "tag", "sha": "b" * 40}
        self.api.others = [{"tag_name": f"other-{i}"} for i in range(100)]
        for item in self.api.others:
            item.update(draft=False, prerelease=False)
        self.publish("macos")
        self.api.others.append(dict(tag_name="desklink-v1.100.0", draft=False, prerelease=False))
        self.publish("fedora")
        self.assertEqual(self.api.draft["make_latest"], "false")
        self.assertEqual(self.api.writes.count("/releases"), 1)

    def test_no_tag_creation_or_move(self):
        for bad in [None, {"type": "commit", "sha": "d" * 40}, {"type": "tree", "sha": SHA}]:
            self.api.ref = bad
            with self.assertRaises(RuntimeError):
                self.publish("macos")
        self.assertFalse(self.api.writes)
        self.api.ref = {"type": "commit", "sha": SHA}
        self.publish("fedora")
        self.api.fail = "move"
        with self.assertRaisesRegex(RuntimeError, "commit"):
            self.publish("macos")
        self.assertTrue(self.api.draft["draft"])

    def test_foreign_or_inconsistent_draft(self):
        self.publish("macos")
        self.api.writes.clear()
        for bad in [{"author": {"login": "someone"}}, {"body": "manual"}, {"immutable": True},
                    {"prerelease": True}, {"assets": [{"name": "tests.zip"}]}]:
            with patch.dict(self.api.draft, bad), self.assertRaises(RuntimeError):
                self.publish("fedora")
        self.api.draft["assets"][0]["digest"] = "sha256:" + "1" * 64
        with self.assertRaisesRegex(RuntimeError, "replace"):
            self.publish("macos")
        self.assertFalse(self.api.writes)

    def test_partial_upload_is_resumable(self):
        self.api.fail = "digest"
        with self.assertRaisesRegex(RuntimeError, "verification"):
            self.publish("fedora")
        self.assertTrue(self.api.draft["draft"])
        self.api.fail = None
        self.publish("fedora")
        self.assertEqual(len(self.api.draft["assets"]), 2)

    def test_installer_validation(self):
        with self.assertRaisesRegex(RuntimeError, "version"):
            release.artifacts(self.root, "fedora", "1.27.0")
        self.rpm.with_suffix(".rpm.sha256").write_text("0" * 64)
        with self.assertRaisesRegex(RuntimeError, "Checksum"):
            self.publish("fedora")
        self.rpm.unlink()
        with self.assertRaisesRegex(RuntimeError, "Missing installers"):
            self.publish("fedora")
        self.assertFalse(self.api.writes)

    def test_extra_fedora_targets_and_duplicates(self):
        for name, error in [
            ("deskflow-quick-1.27.1.0-17.2.fc45.x86_64.rpm", "Unexpected Fedora"),
            ("deskflow-quick-1.27.1.0-17.2.fc44.i686.rpm", "Unexpected Fedora"),
            ("deskflow-quick-1.27.1.0-17.2.fc44.aarch64.rpm", "Duplicate"),
            ("deskflow-quick-1.27.0.0-17.2.fc44.x86_64.rpm", "version"),
        ]:
            path = self.root / name
            path.write_bytes(self.rpm.read_bytes())
            with self.subTest(name=name), self.assertRaisesRegex(RuntimeError, error):
                self.publish("fedora")
            path.unlink()
        self.assertFalse(self.api.writes)

    def test_dmg_trailer(self):
        original = self.dmg.read_bytes()
        for offset, replacement in [
            (0, b"PK"), (-512, b"fake"), (-504, bytes(4)), (-488, b"\xff" * 8), (-288, b"\xff" * 8)
        ]:
            data = bytearray(original)
            data[offset:offset + len(replacement)] = replacement
            self.dmg.write_bytes(data)
            with self.subTest(offset=offset), self.assertRaises(RuntimeError):
                self.publish("macos")
        with ZipFile(self.dmg, "w") as archive:
            archive.writestr("DeskLink.app/Contents/MacOS/Deskflow", b"x" * 1024)
        with self.assertRaisesRegex(RuntimeError, "ZIP"):
            self.publish("macos")
        self.dmg.rename(self.dmg.with_suffix(".zip"))
        with self.assertRaisesRegex(RuntimeError, "Missing installers"):
            self.publish("macos")
        self.assertFalse(self.api.writes)

    def test_old_release_stays_untouched(self):
        old = dict(tag_name="desklink-v1.27.0", draft=False, prerelease=False, immutable=True)
        self.api.others.append(old.copy())
        self.publish("macos")
        self.assertTrue(self.api.draft["draft"])
        self.publish("fedora")
        self.assertEqual(self.api.others, [old])
        self.assertEqual(self.api.draft["make_latest"], "true")

    def test_offline_check_and_forbidden_refs(self):
        args = ["release.py", str(self.root), "--platform", "macos"]
        with patch.object(release, "GitHub") as client, patch.dict(os.environ, {}, clear=True):
            with patch("sys.argv", args + ["--check"]), patch("builtins.print"):
                release.main()
            for repo, ref in [("deskflow/deskflow", "refs/tags/" + TAG), (release.REPO, "refs/heads/master"),
                              (release.REPO, "refs/tags/desklink-v01.27.0"), (release.REPO, "refs/tags/v1.27.0"),
                              (release.REPO, "refs/tags/desklink-v1.2.3-rc1"), (release.REPO, "refs/tags/quick-preview")]:
                with patch.dict(os.environ, GITHUB_REPOSITORY=repo, GITHUB_REF=ref), patch("sys.argv", args), \
                        self.assertRaises(RuntimeError):
                    release.main()
            client.assert_not_called()


if __name__ == "__main__":
    unittest.main()
