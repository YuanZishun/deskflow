# SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
# SPDX-License-Identifier: MIT
"""Exercise the Fedora release gate offline, without a container engine or DNF."""

import hashlib
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest

PAYLOAD = b"fixture: one Fedora 44 build"
DIGEST = hashlib.sha256(PAYLOAD).hexdigest()


def engine(action, *args):
    """Emulate only the container CLI boundary and check all three invocations."""
    state = Path(os.environ["FIXTURE"])
    arch = os.environ["TEST_ARCH"]
    failure = os.environ["TEST_FAILURE"]
    if action == "create":
        assert args[:2] == ("--platform", "linux/" + {"x86_64": "amd64", "aarch64": "arm64"}[arch])
        arguments = iter(args[2:])
        env = {}
        image = next(arguments)
        while image == "-e":
            key, value = next(arguments).split("=", 1)
            env[key] = value
            image = next(arguments)
        assert env["DESKLINK_RELEASE_VERSION"] == "1.27.1"
        assert env["DESKFLOW_RPM_RELEASE"] == "15.2"
        command = list(arguments)
        if command[:2] == ["bash", "-euc"]:
            name = "build"
            assert "build-quick-rpm.sh all" in command[2]
            assert env["DESKLINK_EXPECT_TARGET"] == f"fedora-44-{arch}"
        else:
            assert command[:3] == ["bash", "/tmp/build-quick-rpm.sh", "smoke"]
            name = env["DESKLINK_EXPECT_TARGET"]
            assert env["DESKLINK_SMOKE_DIGEST"] == DIGEST
        directory = state / name
        directory.mkdir()
        (directory / "image").write_text(image)
        print(name)
    elif action == "cp":
        source, destination = args
        if source == f"build:/work/dist/fedora-44-{arch}/.":
            rpm = Path(destination) / f"deskflow-quick-1.27.1.0-15.2.fc44.{arch}.rpm"
            rpm.write_bytes(PAYLOAD)
            digest = "0" * 64 if failure == "checksum" else DIGEST
            Path(str(rpm) + ".sha256").write_text(f"{digest}  {rpm.name}\n")
        else:
            name, path = destination.split(":")
            shutil.copyfile(source, state / name / Path(path).name)
    elif action == "start":
        name = args[-1]
        if name == "build":
            assert (state / name / "source.tar").is_file()
        else:
            rpm, = (state / name).glob("*.rpm")
            assert rpm.read_bytes() == PAYLOAD
            assert (state / name / "build-quick-rpm.sh").is_file()
            if failure != "missing-marker":
                print(f"DeskLink smoke PASS {name} sha256={DIGEST}")
    elif action == "inspect":
        print(int(failure == args[-1]))
    elif action == "rm":
        (state / args[-1] / "removed").touch()
    else:
        raise AssertionError(action)


class FedoraGate(unittest.TestCase):
    def run_gate(self, arch="x86_64", failure="", **images):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        script = root / "deploy/linux/build-quick-rpm.sh"
        script.parent.mkdir(parents=True)
        shutil.copyfile(Path(__file__).with_name(script.name), script)
        launch = shlex.join([sys.executable, "-B", str(Path(__file__).resolve()), "--engine"])
        for name, command in (("engine", f'exec {launch} "$@"'), ("git", r"printf 'deploy/linux/build-quick-rpm.sh\000'")):
            tool = root / name
            tool.write_text("#!/bin/sh\n" + command + "\n")
            tool.chmod(0o755)
        env = dict(PATH=f"{root}:{os.environ['PATH']}", FIXTURE=str(root), CONTAINER_ENGINE=str(root / "engine"),
                   DESKLINK_RELEASE_VERSION="1.27.1", DESKFLOW_RPM_RELEASE="15.2", TEST_ARCH=arch,
                   TEST_FAILURE=failure, **images)
        result = subprocess.run(["bash", str(script), "container", "44", arch], env=env, text=True,
                                capture_output=True, timeout=30)
        self.assertEqual(result.returncode == 0, not failure, result.stderr)
        for image in root.glob("*/image"):
            self.assertTrue((image.parent / "removed").exists(), image)
        if failure:
            self.assertFalse((root / "dist").exists())
        else:
            rpm, = (root / f"dist/fedora-44-{arch}").glob("*.rpm")
            self.assertEqual(rpm.read_bytes(), PAYLOAD)
            self.assertEqual(result.stdout.count(f"sha256={DIGEST}"), 2)
        return {p.parent.name: p.read_text() for p in root.glob("*/image")}

    def test_identical_payload_in_two_distinct_images(self):
        for arch in ("x86_64", "aarch64"):
            with self.subTest(arch=arch):
                images = self.run_gate(arch, FEDORA_IMAGE="mirror:44")
                self.assertEqual(images, {"build": "mirror:44", f"fedora-44-{arch}": "mirror:44",
                                          f"fedora-45-{arch}": "registry.fedoraproject.org/fedora:45"})

    def test_no_publication_on_failures(self):
        for reason in ("build", "checksum", "fedora-44-x86_64", "fedora-45-x86_64", "missing-marker"):
            with self.subTest(reason=reason):
                self.run_gate(failure=reason)
        self.assertEqual(self.run_gate(failure="same", FEDORA_IMAGE_44="same", FEDORA_IMAGE_45="same"), {})


if __name__ == "__main__":
    if sys.argv[1:2] == ["--engine"]:
        engine(*sys.argv[2:])
    else:
        unittest.main()
