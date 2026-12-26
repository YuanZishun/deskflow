#!/usr/bin/env python3
# SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
# SPDX-License-Identifier: MIT
"""Publish tested artifacts from serialized jobs of the DeskLink preview workflow."""

import argparse
import hashlib
from io import BytesIO
import json
import os
from pathlib import Path
import re
import sys
from urllib.error import HTTPError
from urllib.parse import urlencode
from urllib.request import HTTPRedirectHandler, Request, build_opener
from zipfile import BadZipFile, ZipFile

REPO = "YuanZishun/deskflow"
BRANCH = "feat/qt-quick-ui"
TAG = "quick-preview"
WEB = f"https://github.com/{REPO}"
MARKER = "<!-- desklink-quick-preview-v1 "
PLATFORMS = {
    "macos": "macOS 15+ · Apple Silicon",
    "fc44-x86_64": "Fedora 44 · x86_64",
    "fc45-x86_64": "Fedora 45 · x86_64",
    "fc45-aarch64": "Fedora 45 · aarch64",
}
RPM = re.compile(r"deskflow-quick-[0-9]+(?:[.-][0-9]+)*\.(fc44|fc45)\.(x86_64|aarch64)\.rpm")
REF = f"/git/ref/tags/{TAG}"
HEAD = f"/git/ref/heads/{BRANCH}"
TITLE = "DeskLink 滚动预览版（非官方 Deskflow 换壳版）"


def require(ok, reason):
    if not ok:
        raise RuntimeError(reason)


class NoRedirect(HTTPRedirectHandler):
    def redirect_request(self, *args):
        return None  # Never forward the workflow token to another repository or host.


class GitHub:
    def __init__(self, token):
        self.opener = build_opener(NoRedirect)
        self.headers = {"Authorization": "Bearer " + token, "Accept": "application/vnd.github+json",
                        "X-GitHub-Api-Version": "2022-11-28"}

    def __call__(self, method, path, payload=None):
        upload = isinstance(payload, bytes)
        domain = "uploads.github.com" if upload else "api.github.com"
        headers = dict(self.headers, **{"Content-Type": "application/octet-stream" if upload else "application/json"})
        if not upload and payload is not None:
            payload = json.dumps(payload).encode()
        request = Request(f"https://{domain}/repos/{REPO}{path}", payload, headers, method=method)
        try:
            with self.opener.open(request, timeout=180) as response:
                return json.load(response)
        except HTTPError as error:
            if method == "GET" and error.code == 404 and path in (REF, f"/releases/tags/{TAG}"):
                return None
            raise RuntimeError(f"GitHub {method} {path} returned HTTP {error.code}") from None


def artifacts(folder, selected):
    require(folder.is_dir() and not folder.is_symlink(), "Missing or invalid artifacts directory")
    packages = {}
    for path in sorted(folder.rglob("*")):
        if path.is_symlink() or not path.is_file():
            continue
        match = RPM.fullmatch(path.name)
        if path.name == "DeskLink-macOS-arm64.zip":
            key = "macos"
        elif match:
            key = "-".join(match.groups())
        else:
            continue
        if key not in PLATFORMS or (selected and key not in selected):
            continue
        require(key not in packages, f"Ambiguous artifacts for {key}")
        data = path.read_bytes()
        if key == "macos":
            with ZipFile(BytesIO(data)) as archive:
                directory = "DeskLink/DeskLink.app/Contents/MacOS/"
                programs = {n[len(directory):] for n in archive.namelist() if n.startswith(directory) and not n.endswith("/")}
                require(programs == {"Deskflow", "deskflow-core"}, "Unexpected application bundle in ZIP")
        else:
            require(data.startswith(b"\xed\xab\xee\xdb"), f"Not an RPM: {path.name}")
        digest = hashlib.sha256(data).hexdigest()
        checksum = path.with_name(path.name + ".sha256")
        if checksum.exists():
            require(not checksum.is_symlink() and checksum.read_text().lower().split()[:1] == [digest],
                    f"Invalid checksum for {path.name}")
        packages[key] = path, digest
    require(packages, "No supported installers found")
    require(not selected or set(selected) == packages.keys(), "Missing a requested platform")
    return packages


def asset_name(key, row):
    origin = f"{row['run']}.{row['attempt']}" if row["run"] else "local"
    suffix = f"{row['sha'][:12]}-{origin}-{row['digest'][:12]}"
    if key == "macos":
        return f"DeskLink-macOS-arm64-{suffix}.zip"
    return f"deskflow-quick-{suffix}.{key.replace('-', '.')}.rpm"


def body(state):
    lines = [
        MARKER + json.dumps(state, separators=(",", ":"), sort_keys=True) + " -->",
        "DeskLink 是基于 Deskflow 的非官方换壳预览版，使用 Qt Quick 界面。仅供测试，请先退出同机的其他 Deskflow 实例。",
        "",
        "每个平台单独更新。尚未完成验证的平台会保留上一次成功的安装包，请按表中提交和构建记录核对版本。",
        "",
        "| 系统 | 安装包 | SHA-256 | 提交 | 构建 |",
        "| --- | --- | --- | --- | --- |",
    ]
    for key, label in PLATFORMS.items():
        item = state["packages"].get(key)
        if not item:
            lines.append(f"| {label} | 等待验证 | — | — | — |")
            continue
        sha, run, attempt = item["sha"], item["run"], item["attempt"]
        url = f"{WEB}/releases/download/{TAG}/{asset_name(key, item)}"
        source = f"[#{run}.{attempt}]({WEB}/actions/runs/{run}/attempts/{attempt})" if run else "本机构建并验证"
        lines.append(f"| {label} | [下载]({url}) | [校验文件]({url}.sha256) | "
                     f"[`{sha[:12]}`]({WEB}/commit/{sha}) | {source} |")
    lines.extend([
        "",
        "- Fedora 用户请用 `rpm -E %fedora` 和 `uname -m` 查看系统版本与架构，下载两者都匹配的 RPM。",
        "- macOS 安装包仅有本地测试签名，未经 Apple 公证。请在内置磁盘解压后运行。",
        "- 请下载同一行的校验文件，在下载目录运行 `sha256sum -c 文件名.sha256`，macOS 使用 `shasum -a 256 -c 文件名.sha256`。",
    ])
    return "\n".join(lines)


def existing(api):
    release = api("GET", f"/releases/tags/{TAG}")
    if not release:
        # A cancelled first upload can leave an unpublished draft.
        candidates = [r for r in api("GET", "/releases?per_page=100") if r["tag_name"] == TAG]
        require(len(candidates) <= 1, "Multiple releases use this tag")
        release = candidates[0] if candidates else None
    ref = api("GET", REF)
    if not release:
        require(ref is None, "Refusing to take over an existing tag")
        return None, None
    text = (release["body"] or "").replace("\r\n", "\n")
    require(release["tag_name"] == TAG and release["prerelease"] and not release.get("immutable")
            and release["author"]["login"] == "github-actions[bot]" and text.startswith(MARKER),
            "Refusing to modify an unrelated or locked release")
    state = json.loads(text.split(" -->", 1)[0][len(MARKER):])
    require(body(state) == text and set(state["packages"]) <= PLATFORMS.keys(), "Preview was edited externally")
    if ref:
        require(ref["object"]["type"] == "commit" and ref["object"]["sha"] == state["sha"],
                "Preview tag was changed externally")
    else:
        require(release["draft"], "Published preview has no tag")
    return release, state


def publish(api, packages, sha, run, attempt):
    def check_head():
        require(api("GET", HEAD)["object"]["sha"] == sha, "Source branch advanced, skipping stale run")

    check_head()
    release, previous = existing(api)
    if not release:
        previous = {"sha": sha, "packages": {}}
        release = api("POST", "/releases", {"tag_name": TAG, "target_commitish": sha,
                      "name": TITLE, "body": body(previous), "draft": True,
                      "prerelease": True, "make_latest": "false"})
    path = f"/releases/{release['id']}"
    assets = {a["name"]: a for a in release["assets"]}
    state = {"sha": sha, "packages": previous["packages"].copy()}

    def upload(name, data):
        asset = assets.get(name)
        if not asset:
            asset = api("POST", path + "/assets?" + urlencode({"name": name}), data)
        require(asset["name"] == name and asset["state"] == "uploaded" and asset["size"] == len(data)
                and asset.get("digest") == "sha256:" + hashlib.sha256(data).hexdigest(),
                f"Could not verify uploaded asset {name}")

    for key, (artifact, digest) in packages.items():
        old = state["packages"].get(key)
        if old:
            require((old["run"], old["attempt"]) <= (run, attempt), f"Newer {key} build already published")
        row = {"sha": sha, "run": run, "attempt": attempt, "digest": digest}
        name = asset_name(key, row)
        data = artifact.read_bytes()
        require(hashlib.sha256(data).hexdigest() == digest, "Artifact changed after validation")
        upload(name, data)
        upload(name + ".sha256", f"{digest}  {name}\n".encode())
        state["packages"][key] = row

    # Do not delete old downloads. Only switch links after every new asset verifies.
    check_head()
    current = api("GET", path)
    require(current["body"] == release["body"] and current["draft"] == release["draft"]
            and current["tag_name"] == TAG and current["prerelease"], "Concurrent release change")
    ref = api("GET", REF)
    if ref:
        require(ref["object"]["type"] == "commit" and ref["object"]["sha"] == previous["sha"],
                "Concurrent tag change")
    else:
        require(release["draft"], "Preview tag disappeared")
    move = ref and previous["sha"] != sha
    if not release["draft"] and state == previous:
        return
    try:
        if move:
            api("PATCH", f"/git/refs/tags/{TAG}", {"sha": sha, "force": True})
        api("PATCH", path, {"name": TITLE, "body": body(state), "target_commitish": sha,
                            "draft": False, "prerelease": True, "make_latest": "false"})
    except Exception:
        # A failed HTTP response can also mean the update succeeded. Confirm
        # the old body and tag ownership before undoing a partial update.
        if move and api("GET", path)["body"] == release["body"] and api("GET", REF)["object"]["sha"] == sha:
            api("PATCH", f"/git/refs/tags/{TAG}", {"sha": previous["sha"], "force": True})
        raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path, nargs="?", default=Path("artifacts"))
    parser.add_argument("--platform", choices=PLATFORMS, action="append")
    parser.add_argument("--check", action="store_true", help="Validate installers offline without publishing")
    args = parser.parse_args()
    if args.check:
        for key, (path, digest) in artifacts(args.directory, args.platform).items():
            print(f"{key}  {digest}  {path.name}")
        return
    env = os.environ
    require(env.get("GITHUB_REPOSITORY") == REPO and env.get("GITHUB_REF") == "refs/heads/" + BRANCH,
            "Not the DeskLink preview branch")
    sha = env["GITHUB_SHA"]
    run, attempt = int(env["GITHUB_RUN_ID"]), int(env["GITHUB_RUN_ATTEMPT"])
    require(re.fullmatch("[a-f0-9]{40}", sha) and run > 0 and attempt > 0, "Invalid workflow metadata")
    packages = artifacts(args.directory, args.platform)
    publish(GitHub(env["GITHUB_TOKEN"]), packages, sha, run, attempt)
    print(f"{WEB}/releases/tag/{TAG}")


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, OSError, ValueError, KeyError, BadZipFile) as exc:
        sys.exit(str(exc))
