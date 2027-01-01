#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Mori OS
# SPDX-License-Identifier: BSD-3-Clause
"""Mori's shell rounds its corners from the shared scale, checked on every build.

The toolkit's `ui::Theme` owns the corner-radius scale and its own repository checks
that scale. This is the other half: the compositor is where the scale is *used* most -
the Control Center, the bar, the OSD, the capture toolbar, the notifications, the
workspaces - and every one of those surfaces once had a number of its own, which is how
a desktop ends up with eleven corner radii between 8 and 36.

It checks three things:

  1. no corner radius in src/ is written as a number, whether defined (`kRadius = 18`)
     or handed straight to a paint call (`paintFloatingGlassChrome(p, rect, 20, ...)`);
  2. the surfaces listed in SCALE_MAP really do read the token they are meant to - a
     surface quietly switched to another step of the scale changes the desktop's shape
     without a word in review;
  3. when the toolkit's sources are next door, as they are in Mori's component build,
     the scale this file names is the scale the toolkit actually defines.

Exceptions are recorded with the reason and checked to still be needed: an entry that
matches nothing fails the run, so the list shrinks as the code is cleaned up instead of
claiming drift that is no longer there.

Runs with no display, no Qt and no build tree.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "src"
# Mori's component build checks the toolkit out beside this repository
# (src/mori-toolkit, src/mori-compositor); a plain clone does not have it.
TOOLKIT_THEME = ROOT.parent / "mori-toolkit" / "src" / "ui" / "theme.h"

# The scale, as the toolkit defines it. Check 3 proves this table against the header
# whenever the header is there to read; without it these are the values the shell was
# designed against.
SCALE = {
    "smallRadius": 8,
    "mediumRadius": 10,
    "bigRadius": 12,
    "hugeRadius": 14,
    "windowRadius": 14,
    "panelRadius": 16,
}

# Every shell surface that has a corner, and the token it takes. `pattern` is what the
# file must say; `why` is what a reviewer would otherwise have to guess.
#
# The bar's own radius is deliberately absent: Settings ▸ Menu lets a person choose it,
# and a look pack may override any component's. Those are choices, not drift.
SCALE_MAP = [
    ("src/shell/controlcenter/panel_style.cpp", r"ui::Theme::current\(\)\.panelRadius",
     "the Control Center's glass, its pages and their clip all go through panelRadius()"),
    ("src/shell/controlcenter/status_panel.cpp", r"panel::panelRadius\(\)",
     "a status panel is one of the Control Center's surfaces, so it asks the same function"),
    ("src/shell/controlcenter/control_center.cpp", r"ui::Theme::current\(\)\.panelRadius",
     "the panel and the menus hung from the bar round alike"),
    ("src/shell/osd/osd.cpp", r"ui::Theme::current\(\)\.panelRadius",
     "the OSD is a floating panel, and hung from the bar it takes the module's corner"),
    ("src/shell/screenshot/capture_toolbar.cpp", r"ui::Theme::current\(\)\.panelRadius",
     "the capture toolbar floats over the desktop like the Control Center does"),
    ("src/shell/clipboard/clipboard_picker_view.cpp", r"ui::Theme::current\(\)\.panelRadius",
     "the clipboard picker is a panel; its rows go one padding inside it"),
    ("src/shell/notification/notification_card.cpp", r"ui::Theme::current\(\)\.smallRadius",
     "the artwork inside a notification is the artwork inside any other card"),
    ("src/shell/notification/notification_centre.cpp", r"ui::Theme::current\(\)\.bigRadius",
     "a notification is a card, as a card in Mori Settings and a Control Center tile are"),
    ("src/shell/notification/notification_popups.cpp", r"ui::Theme::current\(\)\.bigRadius",
     "a banner and a card in the centre are the same surface and take the same corner"),
    ("src/scene/snap_preview_node.cpp", r"ui::Theme::current\(\)\.windowRadius",
     "the ghost is the window the drag will make, so it is rounded like that window"),
    ("src/scene/overview_node.cpp", r"ui::Theme::current\(\)\.smallRadius",
     "a desk preview and the new-desk tile are chips, the smallest surfaces on screen"),
    ("src/decoration/window_visual_style.cpp", r"ui::Theme::current\(\)\.windowRadius",
     "a window's corners, wherever the window is drawn or snapshotted"),
    ("src/shell/screenshot/screen_capture.cpp", r"ui::Theme::current\(\)\.windowRadius",
     "the picked window is shown with the corners it really has"),
    ("src/shell/dock/dock_tooltip.cpp", r"componentRadius\(ShellComponent::DockTooltip",
     "a tooltip asks the look first, as every shell surface does"),
    ("src/shell/menubar/bar_item.cpp", r"ui::Theme::current\(\)\.smallRadius",
     "a bar item's plate is a chip in the bar"),
]

# Radii that are not corners: a blur's spread, a shadow's reach, the anatomy of an arrow.
# `kMaxCornerRadius` in the bar's metrics is the top of the slider a person drags, not a
# painted corner, so it is named here too.
NON_CORNER = re.compile(r"(?i)(shadow|blur|occlusion|arrow|tip|base|magnet|magnification|spread|max|min|sigma|raster|handle|key|slot)")

# A corner the shell still owns as a number: (path, name, value) -> why. Checked to still
# exist, so this list only ever gets shorter.
ALLOWED: dict[tuple[str, str, float], str] = {
    # The switcher is an island, not a panel: it is deliberately rounder than the
    # surfaces around it, and its radius is also the radius of the shadow it casts, which
    # has to stay under decoration::ShadowGeometry::kMaxRadius.
    ("src/switcher/switcher_view.h", "kRadius", 36):
        "the Alt-Tab island's own geometry, shared with its shadow",
    ("src/switcher/switcher_view.h", "kSelectionRadius", 22):
        "a cell's selection plate, scaled with the cell",
    # The Control Center's connected body is glass, and its corner is panelRadius, which
    # every file of the panel already takes. A group inside that body is a joined pill:
    # how round it is follows from how tall it is, and the tallest pill the body carries
    # is kRowHeight (63) - a corner at half of that makes the row a pure capsule and
    # leaves the hairline between two pills, and the neck below them, no flat edge to
    # meet. Nothing else on the desktop is a joined pill.
    ("src/shell/controlcenter/control_center_groups.h", "kRadius", 28):
        "the joined body's pill geometry, which follows from the group's own height",
}

# Which argument of a paint call is the radius.
RADIUS_ARG = {
    "drawRoundedRect": 1,
    "fillRoundedRect": 1,
    "drawShadow": 1,
    "drawOuterShadow": 1,
    "paintPlate": 2,
    "setCornerRadius": 0,
    "setBottomCornerRadius": 0,
    "setChildClipRadius": 0,
    "setBackgroundBlur": 1,
    "setBackgroundBlurItems": 0,
    "pushRoundedClip": 0,
    "paintFloatingGlassChrome": 2,
    "addRoundedRect": 1,
    "fillRounded": 2,
    "presentSurface": 1,
    "setShadow": 3,
    "drawBackgroundBlur": 1,
    "drawSmoothRectangle": 1,
}

# A radius of 0 is square, and a negative one - decoration's and the renderer's -1 - is
# "nothing cached yet". Neither is a corner somebody chose.
ASSIGN = re.compile(r"\b([A-Za-z_][A-Za-z_0-9]*[Rr]adius)\s*=\s*(?!0\b|0\.0)(-?[0-9]+(?:\.[0-9]+)?)")
NUMERIC = re.compile(r"^-?[0-9]+(?:\.[0-9]+)?$")


def read(path: Path) -> list[str]:
    return path.read_text(encoding="utf-8", errors="replace").splitlines()


def check_map(errors: list[str]) -> None:
    for rel, pattern, why in SCALE_MAP:
        path = ROOT / rel
        if not path.exists():
            errors.append(f"{rel}: the file the scale map names is not there ({why})")
            continue
        if not re.search(pattern, path.read_text(encoding="utf-8", errors="replace")):
            errors.append(f"{rel}: no longer reads the token the scale map promises "
                          f"(/«{pattern}»/) - {why}")


def check_toolkit(errors: list[str]) -> None:
    """The scale is defined once, in the toolkit. Where its sources are next door - which
    is how Mori's component build checks every repository out - the numbers are compared
    with it rather than repeated from memory."""
    if not TOOLKIT_THEME.exists():
        print(f"note: {TOOLKIT_THEME} is not next to this repository; the scale is checked "
              f"against the table in this script only")
        return
    found: dict[str, float] = {}
    for line in read(TOOLKIT_THEME):
        match = re.match(r"\s*double\s+([A-Za-z_][A-Za-z_0-9]*)\s*=\s*([0-9]+(?:\.[0-9]+)?)\s*;", line)
        if match and match.group(1) in SCALE:
            found[match.group(1)] = float(match.group(2))
    for name, want in SCALE.items():
        got = found.get(name)
        if got is None:
            errors.append(f"{TOOLKIT_THEME.name}: token {name} is gone; the shell still expects it")
        elif got != want:
            errors.append(f"{TOOLKIT_THEME.name}: {name} is {got:g}, which is not what this "
                          f"repository was measured against ({want:g})")
    reads = set()
    for path in SRC.rglob("*"):
        if path.suffix not in {".cpp", ".h"}:
            continue
        for name in SCALE:
            if re.search(rf"Theme::current\(\)\.{name}\b", path.read_text(encoding="utf-8", errors="replace")):
                reads.add(name)
    for name in sorted(reads - set(SCALE)):
        errors.append(f"src/ reads Theme::{name}, which this script's table does not know")


def arguments(text: str, start: int) -> list[str] | None:
    """The top-level arguments of the call whose '(' is at `start`."""
    depth = 0
    current: list[str] = []
    args: list[str] = []
    for index in range(start, len(text)):
        char = text[index]
        if char in "([{":
            depth += 1
            if depth > 1:
                current.append(char)
        elif char in ")]}":
            depth -= 1
            if depth == 0:
                args.append("".join(current).strip())
                return args
            current.append(char)
        elif char == "," and depth == 1:
            args.append("".join(current).strip())
            current = []
        else:
            current.append(char)
    return None


def radius_term(argument: str) -> str:
    """The part of a radius argument that says the radius. A RoundedShape is
    {radius, inset, corners}, so it is the first element of the braces."""
    body = argument.strip()
    if body.startswith("{") and body.endswith("}"):
        body = body[1:-1]
        depth = 0
        for index, char in enumerate(body):
            if char in "([{":
                depth += 1
            elif char in ")]}":
                depth -= 1
            elif char == "," and depth == 0:
                return body[:index].strip()
    return body


def fold_calls(path: Path) -> list[tuple[int, str]]:
    """Source lines with a call's continuation lines joined, so a paint call written over
    three lines reads as one. Each entry keeps the first line's number."""
    lines = read(path)
    folded: list[tuple[int, str]] = []
    number = 1
    while number <= len(lines):
        text = lines[number - 1]
        open_count = text.count("(") - text.count(")")
        span = [text]
        while open_count > 0 and number + len(span) <= len(lines):
            extra = lines[number - 1 + len(span)]
            span.append(extra)
            open_count += extra.count("(") - extra.count(")")
        folded.append((number, " ".join(part.strip() for part in span)))
        number += len(span)
    return folded


def check_literals(errors: list[str]) -> None:
    matched: set[tuple[str, str, float]] = set()
    for path in sorted(SRC.rglob("*")):
        if path.suffix not in {".cpp", ".h"}:
            continue
        rel = str(path.relative_to(ROOT))
        for number, line in enumerate(read(path), 1):
            if line.strip().startswith(("//", "*", "/*")):
                continue
            for match in ASSIGN.finditer(line):
                name, value = match.group(1), float(match.group(2))
                if value < 0 or NON_CORNER.search(name):
                    continue
                key = (rel, name, value)
                if key in ALLOWED:
                    matched.add(key)
                    continue
                errors.append(f"{rel}:{number}: {name} = {value:g} is a corner radius written as a "
                              f"number; take it from ui::Theme, or record the exception and say why")
        for number, folded in fold_calls(path):
            if folded.strip().startswith(("//", "*", "/*")):
                continue
            for call, index in RADIUS_ARG.items():
                for match in re.finditer(rf"\b{call}\(", folded):
                    args = arguments(folded, match.end() - 1)
                    if args is None or len(args) <= index:
                        continue  # not this call's signature, or a helper of the same name
                    term = radius_term(args[index])
                    if NUMERIC.match(term) and term not in {"0", "0.0", "-0"}:
                        errors.append(f"{rel}:{number}: {call}() is handed {term} for its radius; a "
                                      f"surface takes a step of the shared scale")
    for key in sorted(set(ALLOWED) - matched):
        errors.append(f"{key[0]}: the recorded exception {key[1]} = {key[2]:g} matches nothing any "
                      f"more ({ALLOWED[key]})")


def main() -> int:
    errors: list[str] = []
    check_map(errors)
    check_toolkit(errors)
    check_literals(errors)

    print("the shell's corners, and the token each takes:")
    for rel, pattern, _ in SCALE_MAP:
        token = re.search(r"([a-z]+Radius)\b", pattern)
        print(f"  {rel:<52} {token.group(1) if token else 'the look, then the scale'}")
    if errors:
        print()
        for error in errors:
            print(f"FAIL {error}")
        return 1
    print("ok: every shell corner comes from the shared scale")
    return 0


if __name__ == "__main__":
    sys.exit(main())
