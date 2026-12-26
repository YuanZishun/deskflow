#!/usr/bin/env python3
# SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
# SPDX-License-Identifier: MIT
"""Stage tested installers on an existing DeskLink version tag. Publish once all three are ready."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import sys
from urllib.error import HTTPError
from urllib.parse import urlencode
from urllib.request import HTTPRedirectHandler, Request, build_opener

REPO = "YuanZishun/deskflow"
WEB = f"https://github.com/{REPO}"
VERSION = r"(?:0|[1-9][0-9]*)(?:\.(?:0|[1-9][0-9]*)){2}"
TAG = re.compile(rf"desklink-v({VERSION})")
SHA = re.compile("[a-f0-9]{40}")
DIGEST = re.compile("sha256:[a-f0-9]{64}")
RPM = re.compile(rf"deskflow-quick-({VERSION})\.0-[1-9][0-9]*\.[1-9][0-9]*\.fc44\.(x86_64|aarch64)\.rpm")
PLATFORMS = {
    "macOS-arm64": "macOS 15 及以上 · Apple Silicon",
    "Linux-x86_64": "Linux · Intel / AMD（x86_64）",
    "Linux-aarch64": "Linux · ARM64（aarch64）",
}


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def filename(version, platform):
    ext = "dmg" if platform == "macOS-arm64" else "rpm"
    return f"DeskLink-{version}-{platform}.{ext}"


def body(version, sha):
    lines = [
        f"DeskLink 是 Deskflow 的非官方换壳版，使用 Qt Quick 界面。[查看本版源码]({WEB}/commit/{sha})",
        "",
        "## 下载安装包",
        "",
    ]
    for key, label in PLATFORMS.items():
        name = filename(version, key)
        lines.append(f"- {label} · [{name}]({WEB}/releases/download/desklink-v{version}/{name})")
    lines += [
        "",
        "## 连接与诊断",
        "",
        "- 两端升级并开启「允许被发现」后，局域网直连受限时可尝试自动回连。设备码和证书验证仍然生效。"
        "网络完全隔离时需要切换到允许设备互访的局域网。",
        "- 在「连接诊断」查看防火墙与键盘状态，应用只检查规则，不会修改防火墙。"
        "用 ⌘⇧L（Mac）或 Ctrl+Shift+L（Linux）打开脱敏的调试日志。",
        "- 改进 Wayland 键盘晚就绪和暂停后的恢复，以及 Mac 输入法缺少键盘布局时的处理。",
        "",
        "## 安装与权限",
        "",
        "请先退出同机运行的 Deskflow 或 DeskLink。可将本地 SHA-256 与 GitHub 附件显示的摘要比对。",
        "",
        "- **macOS** · 打开 DMG，将 DeskLink.app 拖入“应用程序”文件夹后再启动。应用使用临时签名（ad hoc），未经 Apple 公证。"
        "请按需在“隐私与安全性”中允许本地网络、辅助功能和输入监控。",
        "- **Linux** · 两个架构的 RPM 均已分别在 Fedora 44 和 45 的独立干净容器中通过安装验证。其他 Linux 发行版不保证兼容。"
        "用 `uname -m` 确认架构。RPM 未使用发行密钥签名。"
        "核对来源和摘要后运行 `sudo dnf install ./下载的文件名.rpm`，从应用菜单打开 DeskLink。"
        "使用 Wayland 时，请按系统提示授权输入捕获与远程桌面。",
    ]
    return "\n".join(lines)


def check_dmg(data):
    # hdiutil verifies the mounted app, signature and version on the macOS runner.
    # The Linux publication job only checks the UDIF footer and its file ranges.
    end = len(data) - 512
    require(end > 0 and not data.startswith(b"PK"), "Expected a DMG, not a ZIP or truncated file")
    require(struct.unpack_from(">4sII", data, end) == (b"koly", 4, 512), "Invalid UDIF trailer")
    for field in (24, 216):  # data fork and XML property list
        offset, length = struct.unpack_from(">QQ", data, end + field)
        require(length > 0 and offset + length <= end, "Invalid UDIF file range")


def artifacts(folder, platform, version=None):
    require(folder.is_dir() and not folder.is_symlink(), "Missing artifacts directory")
    mac = platform == "macos"
    expected = {"macOS-arm64"} if mac else set(PLATFORMS) - {"macOS-arm64"}
    packages = {}
    for path in sorted(folder.rglob("*")):
        if path.is_symlink() or not path.is_file():
            continue
        if mac:
            if path.name != "DeskLink-macOS-arm64.dmg":
                continue
            key = "macOS-arm64"
        else:
            if path.suffix != ".rpm":
                continue
            match = RPM.fullmatch(path.name)
            require(match, f"Unexpected Fedora installer: {path.name}")
            key = f"Linux-{match[2]}"
            version = version or match[1]
            require(match[1] == version, f"Wrong RPM version: {path.name}")
        require(key not in packages, f"Duplicate installer for {key}")
        data = path.read_bytes()
        if mac:
            check_dmg(data)
        else:
            require(len(data) > 96 and data.startswith(b"\xed\xab\xee\xdb"), f"Invalid RPM: {path.name}")
        digest = hashlib.sha256(data).hexdigest()
        checksum = path.with_suffix(path.suffix + ".sha256")
        if checksum.exists():
            require(not checksum.is_symlink() and checksum.read_text().lower().split()[:1] == [digest],
                    f"Checksum mismatch: {path.name}")
        packages[key] = (path, digest)
    require(packages.keys() == expected, f"Missing installers: {sorted(expected - packages.keys())}")
    return packages


class NoRedirect(HTTPRedirectHandler):
    def redirect_request(self, *args):
        return None


class GitHub:
    def __init__(self, token):
        self.opener = build_opener(NoRedirect)
        self.headers = {"Authorization": "Bearer " + token, "Accept": "application/vnd.github+json",
                        "X-GitHub-Api-Version": "2022-11-28"}

    def __call__(self, method, path, payload=None):
        upload = isinstance(payload, bytes)
        domain = "uploads.github.com" if upload else "api.github.com"
        headers = {**self.headers, "Content-Type": "application/octet-stream" if upload else "application/json"}
        if not upload and payload is not None:
            payload = json.dumps(payload).encode()
        request = Request(f"https://{domain}/repos/{REPO}{path}", payload, headers, method=method)
        try:
            with self.opener.open(request, timeout=180) as response:
                return json.load(response)
        except HTTPError as error:
            raise RuntimeError(f"GitHub {method} {path} returned HTTP {error.code}") from None


def verify_tag(api, tag, sha):
    require(TAG.fullmatch(tag) and SHA.fullmatch(sha), "Invalid tag or commit")
    obj = api("GET", f"/git/ref/tags/{tag}")["object"]
    for _ in range(8):
        if obj["type"] != "tag":
            break
        require(SHA.fullmatch(obj["sha"]), "Invalid annotated tag")
        obj = api("GET", "/git/tags/" + obj["sha"])["object"]
    require(obj["type"] == "commit" and obj["sha"] == sha, "Tag no longer points to the build commit")


def releases(api):
    # The by-tag endpoint alone cannot reliably find unpublished drafts.
    page = 1
    while True:
        batch = api("GET", f"/releases?per_page=100&page={page}")
        yield from batch
        if len(batch) < 100:
            return
        page += 1


def valid_asset(asset):
    return asset["state"] == "uploaded" and asset["size"] > 0 and DIGEST.fullmatch(asset.get("digest") or "")


def publish(api, tag, sha, packages):
    verify_tag(api, tag, sha)
    version = TAG.fullmatch(tag)[1]
    names = {filename(version, key) for key in PLATFORMS}
    title = f"DeskLink {version}"
    description = body(version, sha)
    matches = [item for item in releases(api) if item["tag_name"] == tag]
    require(len(matches) <= 1, "Multiple releases use this tag")
    if matches:
        release = matches[0]
        if not release["draft"]:
            return "Already published"
    else:
        verify_tag(api, tag, sha)
        release = api("POST", "/releases", {"tag_name": tag, "target_commitish": sha,
                      "name": title, "body": description, "draft": True, "prerelease": False})

    def checked_assets(item):
        require(item["tag_name"] == tag and item["draft"] and not item["prerelease"]
                and not item.get("immutable") and item["author"]["login"] == "github-actions[bot]"
                and item["name"] == title and (item["body"] or "").replace("\r\n", "\n") == description,
                "Refusing to modify a foreign, edited or locked draft")
        assets = {a["name"]: a for a in item["assets"]}
        require(len(assets) == len(item["assets"]) and assets.keys() <= names
                and all(valid_asset(a) for a in assets.values()), "Unexpected or incomplete release assets")
        return assets

    path = f"/releases/{release['id']}"
    assets = checked_assets(release)
    for key, (_, digest) in packages.items():
        name = filename(version, key)
        require(name in names and (name not in assets or assets[name]["digest"] == "sha256:" + digest),
                f"Refusing to replace {name}")
    for key, (file, digest) in packages.items():
        name = filename(version, key)
        if name in assets:
            continue
        data = file.read_bytes()
        require(hashlib.sha256(data).hexdigest() == digest, f"Installer changed: {name}")
        asset = api("POST", path + "/assets?" + urlencode({"name": name}), data)
        require(valid_asset(asset) and asset["name"] == name and asset["size"] == len(data)
                and asset["digest"] == "sha256:" + digest, f"Upload verification failed: {name}")
        assets[name] = asset

    current = checked_assets(api("GET", path))
    require(all(current.get(k, {}).get("digest") == a["digest"] for k, a in assets.items()),
            "Draft changed during upload")
    if current.keys() != names:
        return "Draft awaiting " + ", ".join(sorted(names - current.keys()))

    number = tuple(map(int, version.split(".")))
    newer = any(tuple(map(int, match[1].split("."))) > number for item in releases(api)
                if not item["draft"] and not item["prerelease"] and (match := TAG.fullmatch(item["tag_name"])))
    verify_tag(api, tag, sha)
    api("PATCH", path, {"draft": False, "prerelease": False, "make_latest": "false" if newer else "true"})
    return "Published"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path, nargs="?", default=Path("artifacts"))
    parser.add_argument("--platform", choices=("macos", "fedora"), required=True)
    parser.add_argument("--check", action="store_true", help="Validate local installers only")
    parser.add_argument("--version", help="Optional X.Y.Z for offline version verification")
    args = parser.parse_args()
    if args.check:
        require(not args.version or re.fullmatch(VERSION, args.version), "Expected X.Y.Z")
        for key, (file, digest) in artifacts(args.directory, args.platform, args.version).items():
            print(f"{key}  {digest}  {file.name}")
        return
    env = os.environ
    ref = env.get("GITHUB_REF", "")
    require(env.get("GITHUB_REPOSITORY") == REPO and ref.startswith("refs/tags/"), "Unexpected repository or ref")
    tag = ref[len("refs/tags/"):]
    match = TAG.fullmatch(tag)
    require(match and not args.version, "Expected desklink-vX.Y.Z")
    packages = artifacts(args.directory, args.platform, match[1])
    result = publish(GitHub(env["GITHUB_TOKEN"]), tag, env["GITHUB_SHA"], packages)
    print(f"{result} · {WEB}/releases/tag/{tag}")


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, OSError, ValueError, KeyError) as exc:
        sys.exit(str(exc))
