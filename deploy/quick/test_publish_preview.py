# SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
# SPDX-License-Identifier: MIT

from copy import deepcopy
from hashlib import sha256
import importlib.util
import os
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch
from urllib.parse import parse_qs, urlsplit
from zipfile import ZipFile

spec = importlib.util.spec_from_file_location("preview", Path(__file__).with_name("publish-preview.py"))
preview = importlib.util.module_from_spec(spec)
spec.loader.exec_module(preview)


class FakeAPI:
    def __init__(self):
        self.head = "a" * 40
        self.tag = self.release = self.fail = None
        self.posts = []

    def __call__(self, method, path, payload=None):
        if method == "GET":
            if path == preview.HEAD:
                return {"object": {"sha": self.head}}
            if path == preview.REF:
                return {"object": {"type": "commit", "sha": self.tag}} if self.tag else None
            if path == "/releases?per_page=100":
                return deepcopy([self.release] if self.release else [])
            if path == "/releases/tags/quick-preview":
                return deepcopy(self.release) if self.release and not self.release["draft"] else None
            if path == "/releases/10":
                return deepcopy(self.release)
        self.posts.append(path)
        if self.fail == path:
            raise RuntimeError("injected failure")
        if method == "POST" and path == "/releases":
            assert not self.release and not self.tag
            assert payload["draft"] and payload["prerelease"] and payload["make_latest"] == "false"
            self.release = dict(payload, id=10, assets=[], author={"login": "github-actions[bot]"})
        elif method == "POST" and path.startswith("/releases/10/assets?"):
            name = parse_qs(urlsplit(path).query)["name"][0]
            assert all(asset["name"] != name for asset in self.release["assets"])
            asset = {"name": name, "size": len(payload), "state": "uploaded",
                     "digest": "sha256:" + sha256(payload).hexdigest()}
            self.release["assets"].append(asset)
            if self.fail == "digest":
                return dict(asset, digest="wrong")
            return asset
        elif method == "PATCH" and path == "/git/refs/tags/quick-preview":
            self.tag = payload["sha"]
            if self.fail == "lost-tag-response":
                self.fail = None
                raise RuntimeError("lost response")
            return {}
        elif method == "PATCH" and path == "/releases/10":
            assert payload["prerelease"] and not payload["draft"] and payload["make_latest"] == "false"
            if not self.tag:
                self.tag = payload["target_commitish"]
            self.release.update(payload)
        else:
            raise AssertionError((method, path))
        return deepcopy(self.release)


class PublishTests(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.api = FakeAPI()
        directory = self.root / "test"
        directory.mkdir()
        self.rpm = directory / "deskflow-quick-1.27.0.0-72.1.fc44.x86_64.rpm"
        self.rpm.write_bytes(b"\xed\xab\xee\xdb" + b"fixture")
        self.zip = self.root / "DeskLink-macOS-arm64.zip"
        with ZipFile(self.zip, "w") as archive:
            for name in ["Deskflow", "deskflow-core"]:
                archive.writestr("DeskLink/DeskLink.app/Contents/MacOS/" + name, b"fixture")

    def publish(self, key="fc44-x86_64", run=100):
        preview.publish(self.api, preview.artifacts(self.root, [key]), self.api.head, run, 1)

    def test_allow_list_and_ambiguity(self):
        for name in ["quick-pairing-check.tar.gz", "deskflow-quick-test.fc44.x86_64.rpm",
                     "deskflow-quick-1.fc44.aarch64.rpm", "debug.zip", "tests.log"]:
            (self.root / name).write_bytes(b"test")
        for arch in ["x86_64", "aarch64"]:
            (self.root / f"deskflow-quick-1.27.0.0-1.fc45.{arch}.rpm").write_bytes(self.rpm.read_bytes())
        self.assertEqual(preview.artifacts(self.root, None).keys(), preview.PLATFORMS.keys())
        (self.root / self.rpm.name).write_bytes(self.rpm.read_bytes())
        with self.assertRaisesRegex(RuntimeError, "Ambiguous"):
            self.publish()
        self.assertFalse(self.api.posts)

    def test_incremental_idempotent_and_preserving_previous(self):
        self.publish()
        self.publish("macos")
        self.publish("macos")
        self.assertEqual(len(self.api.release["assets"]), 4)
        old_mac = preview.existing(self.api)[1]["packages"]["macos"]
        self.api.head = "b" * 40
        self.publish(run=101)
        state = preview.existing(self.api)[1]
        self.assertEqual(state["packages"]["macos"], old_mac)
        self.assertEqual(state["packages"]["fc44-x86_64"]["sha"], self.api.head)
        self.assertEqual(self.api.tag, self.api.head)
        self.assertIn("/actions/runs/100/attempts/1", self.api.release["body"])
        self.assertEqual(len(self.api.release["assets"]), 6)
        with self.assertRaisesRegex(RuntimeError, "Newer"):
            self.publish(run=99)

    def test_local_mac_is_distinct_and_replaced_by_ci(self):
        self.publish()
        state = preview.existing(self.api)[1]
        state["packages"]["macos"] = {"sha": self.api.head, "run": 0, "attempt": 1, "digest": "a" * 64}
        self.api.release["body"] = preview.body(state)
        self.assertIn("-local-", self.api.release["body"])
        self.assertNotIn("/runs/0/", self.api.release["body"])
        self.publish("macos")
        self.assertNotIn("-local-", self.api.release["body"])
        self.assertEqual(preview.existing(self.api)[1]["packages"]["macos"]["run"], 100)

    def test_remote_safety(self):
        self.api.tag = self.api.head
        with self.assertRaisesRegex(RuntimeError, "existing tag"):
            self.publish()
        self.assertFalse(self.api.posts)
        self.api.tag = None
        self.publish()
        self.api.posts.clear()
        for key, value in [("body", "unrelated"), ("prerelease", False), ("author", {"login": "someone"})]:
            with patch.dict(self.api.release, {key: value}), self.assertRaises(RuntimeError):
                self.publish()
        self.api.tag = "c" * 40
        with self.assertRaisesRegex(RuntimeError, "changed externally"):
            self.publish()
        self.assertFalse(self.api.posts)

    def test_failure_recovery(self):
        self.api.fail = "digest"
        with self.assertRaisesRegex(RuntimeError, "verify"):
            self.publish()
        self.assertTrue(self.api.release["draft"])
        self.api.fail = None
        self.publish()
        before = self.api.release["body"]
        self.api.head = "b" * 40
        self.api.fail = "/releases/10"
        with self.assertRaisesRegex(RuntimeError, "injected"):
            self.publish("macos", 101)
        self.assertEqual(self.api.tag, "a" * 40)
        self.assertEqual(self.api.release["body"], before)
        self.api.fail = None
        self.publish("macos", 101)
        self.assertEqual(len(self.api.release["assets"]), 4)

    def test_context_and_local_checksum(self):
        for repo, branch in [("deskflow/deskflow", preview.BRANCH), (preview.REPO, "master")]:
            with patch.dict(os.environ, {"GITHUB_REPOSITORY": repo, "GITHUB_REF": "refs/heads/" + branch}), \
                    patch("sys.argv", ["publish-preview.py"]), patch.object(preview, "GitHub") as client:
                with self.assertRaisesRegex(RuntimeError, "preview branch"):
                    preview.main()
                client.assert_not_called()
        with self.assertRaisesRegex(RuntimeError, "stale"):
            preview.publish(self.api, preview.artifacts(self.root, None), "b" * 40, 99, 1)
        self.rpm.with_suffix(".rpm.sha256").write_text("0" * 64)
        with self.assertRaisesRegex(RuntimeError, "checksum"):
            self.publish()
        self.assertFalse(self.api.posts)

    def test_incomplete_tag_move_is_undone(self):
        self.publish()
        self.api.head = "d" * 40
        self.api.fail = "lost-tag-response"
        with self.assertRaisesRegex(RuntimeError, "lost response"):
            self.publish(run=101)
        self.assertEqual(self.api.tag, "a" * 40)
        self.assertEqual(preview.existing(self.api)[1]["sha"], self.api.tag)

    def test_no_test_binaries_in_zip(self):
        with ZipFile(self.zip, "a") as archive:
            archive.writestr("DeskLink/DeskLink.app/Contents/MacOS/QuickControllerTests", b"test")
        with self.assertRaisesRegex(RuntimeError, "Unexpected"):
            self.publish("macos")
        self.assertFalse(self.api.posts)


if __name__ == "__main__":
    unittest.main()
