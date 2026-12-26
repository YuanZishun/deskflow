# SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
# SPDX-License-Identifier: MIT
"""Finder layout for the DeskLink installer. Loaded by dmgbuild without Finder."""

from pathlib import Path

app = Path(defines["app"])
files = [(str(app), "DeskLink.app")]
symlinks = {"Applications": "/Applications"}
icon = str(app / "Contents/Resources/DeskLink.icns")
background = defines["background"]
format = "UDZO"
filesystem = "HFS+"
window_rect = ((160, 160), (660, 396))
icon_locations = {"DeskLink.app": (166, 184), "Applications": (494, 184)}
icon_size = 118
text_size = 14
