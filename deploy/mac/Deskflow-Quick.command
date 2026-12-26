#!/bin/zsh
# SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
# SPDX-License-Identifier: MIT

set -eu
umask 077
root="${0:A:h}"
if [[ "$root" == /Volumes/* ]]; then
  echo "请先将整个应用文件夹移到内置盘，再运行此脚本。"
  exit 1
fi
if /usr/bin/pgrep -x 'Deskflow|deskflow-core' >/dev/null; then
  echo "检测到 Deskflow 正在运行。请先正常退出原有实例，再启动隔离测试版。"
  exit 1
fi

export XDG_CONFIG_HOME="$root/TestProfile/config"
export XDG_STATE_HOME="$root/TestProfile/state"
export XDG_CACHE_HOME="$root/TestProfile/cache"
mkdir -p "$XDG_CONFIG_HOME" "$XDG_STATE_HOME" "$XDG_CACHE_HOME"
app="$root/DeskLink.app"
[[ -d "$app" ]] || app="$root/Deskflow.app"
exec "$app/Contents/MacOS/Deskflow" --quick
