#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Mori OS
# SPDX-License-Identifier: BSD-3-Clause
"""Mori's shell draws its own glyphs: one grid, one weight, one ink.

`data/shell/menubar/` and `data/shell/controlcenter/` hold the pictures the top bar's
indicators and the Control Center's modules are drawn from. They arrived from upstream
Cutefish and from three different icon sets, and after four releases of editing they had
drifted into 105 files that were not one set:

  - the same glyph was a different drawing in each tone. 46 of the menu bar's 61 names and
    5 of the Control Center's 26 had geometry that differed between `dark/` and `light/`,
    so switching the desktop's mode did not just recolour the bar, it redrew it;
  - the weight followed the tone too: the volume group was `stroke-width="1.5"` in dark and
    `1.25` in light;
  - 34 files carried a `stroke-width` with no stroke anywhere near it, left behind by the
    editor;
  - the battery was not monochrome: green `#39BB5E` while charging, yellow `#FFD60A` /
    `#E8A500` in Power Saver, red `#d33636` under 10 %, in both tones;
  - four of the Control Center's glyphs and twelve of the menu bar's declared no canvas at
    all, so what they were drawn at depended on what asked for them;
  - half of them were Inkscape files: 200 lines of `sodipodi:` and `rdf:` around six lines
    of drawing.

This script makes them one set, from the drawing that is already there:

  one canvas   every glyph declares `width`, `height` and a matching `viewBox`, on a grid
               16 units tall, so a glyph is the same size and proportion wherever it is
               asked for and nothing is drawn at the mercy of its caller;
  one weight   a real stroke is 1.5 units on that grid - in either tone, in either family;
  one ink      the only colour in a file is the tone's ink. Dark is `#FFFFFF`, light is
               `#383838`, and the two files of a name are the same drawing;
  no leftovers no editor metadata, no stroke-width without a stroke, no style block a
               glyph then relies on for its colour.

The battery is the exception that is worth generating rather than inheriting: 44 files -
eleven levels, each plain, charging, saver and charging-saver - are a table, and a table
cannot drift. Its states are told apart by shape now that they may not be told apart by
colour: a bolt over the cell for charging, a leaf for Power Saver, and the charge itself
for everything else.

Most of the set is a pair: the same drawing in `dark/` and `light/`. The OSD's volume and
brightness art and the Control Center's media transport and power profiles are one file each,
and they are in the set too - same grid, same weight, the light ink - so the volume the OSD
draws is drawn with the same stroke as the volume in the menu bar. `FLAT` names them; the
shell's pictures and cursors are named in `NOT_GLYPHS` with the reason, and a glyph found in
those directories under no name at all is a problem the check reports.

`--write` rewrites the tree; `--check` is what CI runs and fails on any of the rules above.
`--sheet` renders the set to a PNG so a person can look at it.

Runs with no build tree and no display.
"""

from __future__ import annotations

import argparse
import subprocess
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SHELL_DATA = ROOT / "data" / "shell"
FAMILIES = ("menubar", "controlcenter")
TONES = ("dark", "light")

# The shell's other indicators are one file rather than a tone pair: the OSD's volume and
# brightness art in the root, the Control Center's media transport and power profiles in
# `controlcenter/`. They are on the same grid and the same weight. Their ink is the light
# one, because a flat glyph is drawn either on a light card or in the caller's ink, which
# replaces whatever the file says; a flat glyph that names any other colour has one of its
# own.
FLAT = {
    "": ("audio-volume-high-symbolic", "audio-volume-low-symbolic", "audio-volume-medium-symbolic",
         "audio-volume-muted-symbolic", "brightness", "keyboard-brightness", "microphone",
         "microphone-muted"),
    "controlcenter": ("media-playback-start-symbolic", "media-playback-pause-symbolic",
                      "media-skip-backward-symbolic", "media-skip-forward-symbolic",
                      "power-profile-balanced", "power-profile-performance",
                      "power-profile-power-saver", "refresh"),
}
FLAT_INK = "#383838"

# The rest of the shell's artwork is not an indicator and keeps its own file: the dock's
# launcher tile and the missing-application picture are pictures with shading of their own,
# the capture overlay's buttons and the camera cursor are drawn in `currentColor` at the
# screenshot UI's own size. Anything else found in these directories is an indicator the set
# knows nothing about, and the check says so.
NOT_GLYPHS = {"launchpad", "application-missing", "camera-cursor", "capture-close", "capture-screen",
              "capture-selection", "capture-window", "record-screen", "record-selection",
              "record-window"}

# The only colours the set is drawn in. A glyph that says anything else is not part of it.
INK = {"dark": "#FFFFFF", "light": "#383838"}

# One weight, measured on the 16-unit grid every glyph is drawn onto.
GRID = 16.0
WEIGHT = 1.5

# Elements that carry no drawing: the editor's notes and the renderer's own hints.
DROP_ELEMENTS = {"title", "desc", "metadata", "namedview", "license", "comment"}

# Attributes that say nothing about what is drawn.
DROP_ATTRIBUTES = {
    "id", "class", "style", "version", "enable-background", "docname", "version",
    "space", "baseProfile", "overflow", "xml:space", "inkscape:label",
    # What an editor or a download left behind: `color` is the colour a symbol was copied
    # at, `p-id` is a Chinese icon site's own bookkeeping. Neither draws anything.
    "color", "p-id",
}

# The battery's cell, on its own 22 x 16 canvas: a ring, a nub, and the charge inside.
BATTERY_BODY = ("m2 3c-1.108 0-2 0.892-2 2v6c0 1.108 0.892 2 2 2h13c1.108 0 2-0.892 2-2v-6"
                "c0-1.108-0.892-2-2-2zm0 1h13c0.554 0 1 0.446 1 1v6c0 0.554-0.446 1-1 1h-13"
                "c-0.554 0-1-0.446-1-1v-6c0-0.554 0.446-1 1-1z")
BATTERY_NUB = "m18 6v4a2 2 0 0 0 2-2 2 2 0 0 0-2-2z"
# A bolt, for a cell that is being filled.
BATTERY_BOLT = "m9.2 4.4-3.1 4.7h2.4l-0.7 3.5 3.1-4.7h-2.4z"
# A leaf, for a cell the session is spending on purpose. Power Saver used to be yellow.
BATTERY_LEAF = ("m11.6 5.2c-1.7 0.1-3.1 0.8-3.9 1.9-0.7 1-0.8 2.2-0.3 3.3l0.5-1.5c0.6-1.3 "
                "1.8-2.2 3.2-2.5l0.5-1.2z m0.4 0.1 1.2-0.5c0.1 1.5-0.3 2.9-1.2 3.9-0.8 0.9 "
                "-1.9 1.4-3.1 1.5l0.6-1.4c1-0.4 1.9-1.2 2.3-2.2z")
BATTERY_LEVELS = [0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100]
BATTERY_VARIANTS = [("", ""), ("-charging", "charging"), ("-saver", "saver"),
                    ("-charging-saver", "charging saver")]
# The charge bar's own box, inside the ring.
BATTERY_BAR = (2.0, 5.0, 13.0, 6.0)


def name_of(path: Path) -> str:
    return path.name[: -len(".svg")]


def is_battery(name: str) -> bool:
    return name.startswith("battery-level-")


def local(tag: str) -> str:
    return tag.split("}")[-1]


def number(value: str | None) -> float:
    """A length in a file: `16`, `16px`, `16.933` - the unit is the grid's, not ours."""
    if not value:
        return 0.0
    text = value.strip()
    end = 0
    while end < len(text) and (text[end].isdigit() or text[end] in ".-+eE"):
        end += 1
    return float(text[:end]) if end else 0.0


def attribute(element: ET.Element, key: str) -> str | None:
    for k, v in element.attrib.items():
        if k.split("}")[-1] == key:
            return v
    return None


def set_attribute(element: ET.Element, key: str, value: str) -> None:
    for k in list(element.attrib):
        if k.split("}")[-1] == key:
            del element.attrib[k]
    element.set(key, value)


def drop_attribute(element: ET.Element, key: str) -> None:
    for k in list(element.attrib):
        if k.split("}")[-1] == key:
            del element.attrib[k]


def own_wrapper(root: ET.Element) -> float | None:
    """The scale group this script wrote itself, when a file is already its own output.

    Without this, regenerating a tree it had written would read the drawing back at the
    canvas it declares - 16 units of a 24-unit drawing scaled into them - and wrap the
    glyph in nothing at all, drawing it a third bigger. A file is its own output when one
    bare group carries a single scale and the canvas is square on the grid.
    """
    children = [child for child in root if local(child.tag) not in DROP_ELEMENTS and local(child.tag) != "defs"]
    if len(children) != 1 or local(children[0].tag) != "g":
        return None
    if any(attribute(children[0], key) for key in ("fill", "stroke", "opacity", "mask", "clip-path")):
        return None
    transform = (attribute(children[0], "transform") or "").strip()
    if not transform.startswith("scale("):
        return None
    numbers = [float(v) for v in transform[len("scale("):].rstrip(")").replace(",", " ").split()]
    if len(numbers) != 1 or numbers[0] <= 0 or abs(numbers[0] - 1.0) < 1e-9:
        return None
    height = number(attribute(root, "height"))
    width = number(attribute(root, "width"))
    if height != GRID or width <= 0:
        return None
    return numbers[0]


def source_canvas(root: ET.Element) -> tuple[float, float, float]:
    """The canvas a file is drawn on, and the scale that puts its drawing on the 16-unit grid.

    A file this script wrote keeps the canvas it declares and the scale it carries; any
    other file is measured by its viewBox, or by its width and height when the editor left
    it out, and put on the grid.
    """
    wrapped = own_wrapper(root)
    if wrapped:
        return number(attribute(root, "width")), number(attribute(root, "height")), wrapped
    view = attribute(root, "viewBox")
    if view:
        parts = [float(p) for p in view.replace(",", " ").split()]
        draw_width, draw_height = parts[2], parts[3]
    else:
        draw_width = number(attribute(root, "width")) or GRID
        draw_height = number(attribute(root, "height")) or GRID
    # The scale is rounded before anything is derived from it: it goes into the file as a
    # `scale()` string, and a stroke-width worked out from a double the file cannot spell
    # would come back a digit different next time the script ran.
    scale = round(GRID / draw_height, 6)
    return draw_width * scale, draw_height * scale, scale


def battery_geometry(level: int, charging: bool, saver: bool, ink: str) -> str:
    """One battery: the cell, the charge, and the marks for the states it is in.

    Colour used to carry charging and Power Saver. With one ink left, the charge says how
    much there is, a bolt says it is being filled, and a charge drawn in steps rather than
    one block says the session is spending it on purpose. The bolt is cut out of the charge
    it sits on - two shapes in one colour, one on top of the other, are a blob.
    """
    x, y, inner, height = BATTERY_BAR
    bar = ""
    if level > 0:
        filled = round(inner * level / 100 * 2) / 2
        if saver and filled >= 3:
            # Three steps, with the gaps the restriction is read from.
            gap = 0.9
            step = (filled - 2 * gap) / 3
            bar = "".join(f'<rect x="{x + i * (step + gap):g}" y="{y:g}" width="{round(step, 2):g}" '
                          f'height="{height:g}" rx="0.75" ry="0.75"/>' for i in range(3))
        else:
            bar = f'<rect x="{x:g}" y="{y:g}" width="{filled:g}" height="{height:g}" rx="0.75" ry="0.75"/>'
    marks = f'<path d="{BATTERY_BOLT}"/>' if charging else ""
    knockout = ""
    if charging and level > 0:
        knockout = (f'<mask id="charge" maskUnits="userSpaceOnUse" x="0" y="0" width="22" height="16">'
                    f'<rect width="22" height="16" fill="#FFFFFF"/>'
                    f'<path d="{BATTERY_BOLT}" fill="#000000" stroke="#000000" stroke-width="1.6" '
                    f'stroke-linejoin="round"/></mask>')
        bar = bar.replace("<rect", '<rect mask="url(#charge)"', 1) if "rect" in bar else bar
    body = f'<path fill-rule="evenodd" d="{BATTERY_BODY}"/><path d="{BATTERY_NUB}"/>'
    defs = f"<defs>{knockout}</defs>" if knockout else ""
    return (f'<svg width="22" height="16" viewBox="0 0 22 16" xmlns="{SVG_NS}">{defs}'
            f'<g fill="{ink}">{bar}{body}{marks}</g></svg>\n')


SVG_NS = "http://www.w3.org/2000/svg"


def normalize(text: str, ink: str) -> str:
    """The file's own drawing, on the grid, in one ink."""
    root = ET.fromstring(text)
    out_width, out_height, scale = source_canvas(root)
    wrapped = own_wrapper(root)

    # Anything the drawing reaches back for has to survive; the rest of the defs is
    # the editor's, and a mask's colours are luminance rather than ink.
    kept: list[ET.Element] = []
    referenced = set()

    def collect(element: ET.Element) -> None:
        for key, value in element.attrib.items():
            if "url(#" in value:
                referenced.add(value.split("url(#")[1].split(")")[0])
        for child in list(element):
            if local(child.tag) in DROP_ELEMENTS:
                element.remove(child)
                continue
            collect(child)

    collect(root)
    for child in list(root):
        if local(child.tag) == "defs":
            keep = [c for c in child if local(c.tag) != "style" and attribute(c, "id") in referenced]
            for c in keep:
                kept.append(c)
            root.remove(child)

    def paint(element: ET.Element, stroke: str | None, stroke_width: str | None, inside_mask: bool) -> None:
        tag = local(element.tag)
        for key in DROP_ATTRIBUTES:
            drop_attribute(element, key)
        for key in list(element.attrib):
            if ":" in key.split("}")[-1] or key.startswith("{http://www."):
                del element.attrib[key]
        masked = inside_mask or tag in ("mask", "clipPath")
        own_stroke = attribute(element, "stroke")
        inherited_stroke = own_stroke if own_stroke else stroke
        inherited_width = attribute(element, "stroke-width") or stroke_width
        if not masked:
            for key in ("fill", "stroke", "stop-color", "flood-color", "lighting-color"):
                value = attribute(element, key)
                if value is None:
                    continue
                if value.strip().lower() == "none":
                    continue
                if key == "stroke":
                    set_attribute(element, key, ink if inherited_stroke != "none" else "none")
                else:
                    set_attribute(element, key, ink)
            # A glyph that got its colour from a style block it no longer carries would
            # be drawn in the renderer's default, which is black on a dark bar. Only a shape
            # that nothing strokes - here or above it - is filled by default: an outline that
            # inherits its stroke from a group is a drawing, and filling it turns it into a
            # blob.
            stroked = bool(inherited_stroke) and inherited_stroke.strip().lower() != "none"
            if tag in ("path", "rect", "circle", "ellipse", "polygon", "polyline", "line"):
                if not stroked and attribute(element, "fill") is None and attribute(element, "stroke") is None:
                    set_attribute(element, "fill", ink)
        # The weight is the grid's, not the file's: what inherits it gets it written on
        # it, and a stroke-width with no stroke anywhere goes with the editor that left it.
        if inherited_width is not None:
            drop_attribute(element, "stroke-width")
            if inherited_stroke and inherited_stroke.strip().lower() != "none":
                element.set("stroke-width", f"{float(WEIGHT / scale):g}")
        for key in ("stroke-linecap", "stroke-linejoin"):
            if inherited_stroke and inherited_stroke.strip().lower() != "none" and attribute(element, key) is None:
                element.set(key, "round")
        for child in list(element):
            paint(child, inherited_stroke, inherited_width, masked)

    for key in DROP_ATTRIBUTES:
        drop_attribute(root, key)
    for key in list(root.attrib):
        if key != "xmlns" and key.split("}")[-1] not in ("width", "height", "viewBox"):
            del root.attrib[key]
    for child in list(root):
        if local(child.tag) in DROP_ELEMENTS:
            root.remove(child)
    for child in list(root):
        if local(child.tag) == "defs":
            root.remove(child)

    body = list(root)
    if wrapped and len(body) == 1 and local(body[0].tag) == "g":
        # The file is this script's own output: the drawing is inside its scale group,
        # and it goes back out through the same door.
        body = list(body[0])
    for child in list(root):
        root.remove(child)
    for child in body:
        paint(child, None, None, False)

    out = ET.Element("svg")
    out.set("width", f"{out_width:g}")
    out.set("height", f"{out_height:g}")
    out.set("viewBox", f"0 0 {out_width:g} {out_height:g}")
    out.set("xmlns", SVG_NS)
    for child in kept:
        defs = ET.SubElement(out, "defs")
        defs.append(child)
    # The drawing only needs a group of its own when it is drawn at a scale: a glyph that
    # already fits the grid is written as itself, with nothing wrapped around it.
    holder = out
    if abs(scale - 1.0) >= 1e-9:
        holder = ET.SubElement(out, "g")
        holder.set("transform", f"scale({scale:.6f})")
    for child in body:
        holder.append(child)
    return serialize(out)


# The order attributes are written in: where a shape is and how big, then where it is put,
# then what it is drawn with. Anything else follows in its own name's order.
GEOMETRY_ATTRIBUTES = ("id", "x", "y", "width", "height", "rx", "ry", "cx", "cy", "r", "x1", "y1", "x2",
                       "y2", "fx", "fy", "offset", "d", "points", "viewBox", "transform", "mask",
                       "clip-path", "maskUnits", "clipPathUnits", "fill-rule", "clip-rule")
PAINT_ATTRIBUTES = ("fill", "stroke", "stroke-width", "stroke-linecap", "stroke-linejoin", "stop-color",
                    "stop-opacity", "fill-opacity", "stroke-opacity", "opacity")


def attribute_order(key: str) -> tuple[int, str]:
    if key in GEOMETRY_ATTRIBUTES:
        return (0, GEOMETRY_ATTRIBUTES.index(key))
    if key in PAINT_ATTRIBUTES:
        return (1, PAINT_ATTRIBUTES.index(key))
    return (2, key)


def serialize(element: ET.Element, depth: int = 0) -> str:
    """Deterministic two-space XML: a regenerated file must differ only where it changed.

    The attributes are written in one order whatever order they were set in, so a file
    that is already in the set is written back byte for byte and a diff of a real change
    stays a diff of the drawing.
    """
    tag = local(element.tag)
    attrs = "".join(f' {key}="{value}"' for key, value in
                    sorted(((k, v) for k, v in element.attrib.items()),
                           key=lambda item: attribute_order(local(item[0]))))
    children = list(element)
    if not children:
        return f'{"  " * depth}<{tag}{attrs}/>\n'
    inner = "".join(serialize(child, depth + 1) for child in children)
    return f'{"  " * depth}<{tag}{attrs}>\n{inner}{"  " * depth}</{tag}>\n'


def emit(name: str, source: Path, text: str, ink: str) -> str:
    if is_battery(name):
        rest = name[len("battery-level-"):]
        level = int(rest.split("-")[0])
        charging = "charging" in name
        saver = "saver" in name
        return battery_geometry(level, charging, saver, ink)
    return normalize(text, ink)


def target(name: str, family: str, tone: str) -> Path:
    return SHELL_DATA / family / tone / f"{name}.svg"


def regenerate(write: bool) -> list[str]:
    """Rewrite both tones of every name from one drawing. Returns what moved.

    Every source is read before anything is written: the drawing is taken from the tone
    that is on disk, and rewriting that file mid-run would feed the script its own output
    and wrap the glyph in a second scale group.
    """
    wanted_files: list[tuple[Path, str]] = []
    for family in FAMILIES:
        names = {name_of(p) for p in (SHELL_DATA / family / "dark").glob("*.svg")}
        names |= {name_of(p) for p in (SHELL_DATA / family / "light").glob("*.svg")}
        for name in sorted(names):
            source = SHELL_DATA / family / "dark" / f"{name}.svg"
            if not source.exists():
                source = SHELL_DATA / family / "light" / f"{name}.svg"
            text = source.read_text()
            for tone in TONES:
                wanted = emit(name, source, text, INK[tone])
                path = target(name, family, tone)
                current = path.read_text() if path.exists() else None
                if current != wanted:
                    wanted_files.append((path, wanted))
    for directory, names in FLAT.items():
        for name in names:
            path = SHELL_DATA / directory / f"{name}.svg"
            if not path.exists():
                continue
            text = path.read_text()
            wanted = emit(name, path, text, FLAT_INK)
            if text != wanted:
                wanted_files.append((path, wanted))
    if write:
        for path, wanted in wanted_files:
            path.write_text(wanted)
    return [str(path.relative_to(SHELL_DATA)) for path, _ in wanted_files]


# ---------------------------------------------------------------- the check

def canvas(text: str) -> tuple[float, float, float, float]:
    root = ET.fromstring(text)
    width = number(attribute(root, "width"))
    height = number(attribute(root, "height"))
    view = attribute(root, "viewBox")
    if not view:
        return width, height, 0, 0
    parts = [float(p) for p in view.replace(",", " ").split()]
    return width, height, parts[2], parts[3]


def drawables(text: str) -> list[tuple[str, tuple[tuple[str, str], ...]]]:
    """What is drawn, ignoring the colours and the editor's notes."""
    root = ET.fromstring(text)
    out: list[tuple[str, tuple[tuple[str, str], ...]]] = []

    def walk(node: ET.Element) -> None:
        for child in node:
            tag = local(child.tag)
            if tag in DROP_ELEMENTS or tag in ("defs", "metadata"):
                continue
            attrs = tuple(sorted((k.split("}")[-1], v) for k, v in child.attrib.items()
                                 if k.split("}")[-1] not in
                                 {"fill", "stroke", "stop-color", "id", "xmlns"}))
            out.append((tag, attrs))
            walk(child)

    walk(root)
    return out


def colours(text: str, outside_masks: bool = True) -> set[str]:
    root = ET.fromstring(text)
    found: set[str] = set()

    def walk(node: ET.Element, masked: bool) -> None:
        for child in node:
            tag = local(child.tag)
            masked = masked or tag in ("mask", "clipPath")
            if not masked:
                for key in ("fill", "stroke", "stop-color"):
                    value = attribute(child, key)
                    if value and value.strip().lower() not in ("none", "currentColor"):
                        found.add(value.strip().upper())
            walk(child, masked)

    walk(root, False)
    return found


def transform_scale(element: ET.Element) -> float:
    """What a `transform` multiplies the drawing by. Only `scale` changes a stroke."""
    factor = 1.0
    for part in (attribute(element, "transform") or "").split(")"):
        name, _, args = part.partition("(")
        if name.strip() == "scale":
            numbers = [float(v) for v in args.replace(",", " ").split()]
            if numbers:
                factor *= numbers[0]
    return factor


def strokes(text: str) -> list[float]:
    """Every stroke weight that is really painted, in grid units.

    A file draws in its own units inside a `scale()` group, so the weight on the path is
    not the weight on the screen: what is asked for is what arrives on the 16-unit grid.
    A weight of -1 means a `stroke-width` with no stroke to draw with.
    """
    root = ET.fromstring(text)
    _, _, _, view_height = canvas(text)
    to_grid = view_height / GRID if view_height else 1.0
    out: list[float] = []

    def walk(node: ET.Element, stroke: str | None, weight: float | None, factor: float) -> None:
        for child in node:
            tag = local(child.tag)
            if tag in ("defs", "mask", "clipPath"):
                continue  # a mask's weight is luminance, the same exemption as its colour
            own = attribute(child, "stroke")
            if own is not None and own.strip().lower() == "none":
                stroke, weight = None, None
            elif own:
                stroke = own
            given = attribute(child, "stroke-width")
            if given is not None:
                weight = float(given)
                if not stroke:
                    out.append(-1.0)  # a weight with nothing to draw with
            factor *= transform_scale(child)
            if stroke and weight:
                out.append(weight * factor * to_grid)
            walk(child, stroke, weight, factor)

    walk(root, None, None, 1.0)
    return out


def glyph_problems(text: str, ink: str, where: str) -> list[str]:
    """What is wrong with one glyph file, against the rules of the set."""
    problems = []
    used = colours(text)
    extra = {c for c in used if c != ink.upper()}
    if extra:
        problems.append(f"{where}: not monochrome, it paints {sorted(extra)}")
    weight = strokes(text)
    dead = [w for w in weight if w < 0]
    if dead:
        problems.append(f"{where}: {len(dead)} stroke-width with no stroke")
    off = sorted({round(w, 3) for w in weight if w >= 0 and abs(w - WEIGHT) > 0.01})
    if off:
        problems.append(f"{where}: strokes of {off} on a grid drawn at {WEIGHT:g} - a heavier or "
                        f"lighter glyph is a different set")
    width, height, view_width, view_height = canvas(text)
    if not width or not height:
        problems.append(f"{where}: declares no canvas")
    elif (view_width, view_height) != (width, height):
        problems.append(f"{where}: viewBox says {view_width}x{view_height}, the canvas says "
                        f"{width}x{height}")
    elif height != GRID:
        problems.append(f"{where}: {height:g} tall on a grid that is {GRID:g} tall - the same name "
                        f"would be drawn at two sizes")
    return problems


def check() -> list[str]:
    problems = []
    for family in FAMILIES:
        names = sorted(name_of(p) for p in (SHELL_DATA / family / "dark").glob("*.svg"))
        for name in names:
            dark_path, light_path = target(name, family, "dark"), target(name, family, "light")
            if not light_path.exists():
                problems.append(f"{family}: {name} has no light tone")
                continue
            dark = dark_path.read_text()
            light = light_path.read_text()
            if drawables(dark) != drawables(light):
                problems.append(f"{family}/{name}: the two tones are different drawings")
            for tone, text in (("dark", dark), ("light", light)):
                problems += glyph_problems(text, INK[tone], f"{family}/{tone}/{name}")
        for name in sorted(name_of(p) for p in (SHELL_DATA / family / "light").glob("*.svg")):
            if not target(name, family, "dark").exists():
                problems.append(f"{family}: {name} has no dark tone")

    for directory, names in FLAT.items():
        here = SHELL_DATA / directory
        for name in names:
            path = here / f"{name}.svg"
            if not path.exists():
                problems.append(f"{directory or '.'}: {name} is in the set but the file is gone")
                continue
            problems += glyph_problems(path.read_text(), FLAT_INK, f"{directory or '.'}/{name}")
        # A glyph the set does not name is a glyph nobody is checking: either it belongs here
        # or it belongs to NOT_GLYPHS with a reason.
        for path in sorted(here.glob("*.svg")):
            name = name_of(path)
            if name not in names and name not in NOT_GLYPHS:
                problems.append(f"{directory or '.'}/{name}: an indicator the set knows nothing about")
    return problems


def sheet(path: Path) -> None:
    """Render every name, both tones, so the set can be looked at as one thing."""
    import tempfile

    rows = []
    with tempfile.TemporaryDirectory() as tmp:
        tile = Path(tmp) / "tile.svg"
        for family in FAMILIES:
            names = sorted(name_of(p) for p in (SHELL_DATA / family / "dark").glob("*.svg"))
            for name in names:
                for tone in TONES:
                    text = target(name, family, tone).read_text()
                    tile.write_text(text)
                    png = Path(tmp) / f"{family}-{tone}-{name}.png"
                    subprocess.run(["rsvg-convert", "-w", "48", "-h", "48", "-b",
                                    "#20242A" if tone == "dark" else "#EDEDF0",
                                    str(tile), "-o", str(png)], check=True)
                    rows.append((f"{family}/{name}", tone, png))
        for directory, names in FLAT.items():
            for name in names:
                source = SHELL_DATA / directory / f"{name}.svg"
                if not source.exists():
                    continue
                tile.write_text(source.read_text())
                png = Path(tmp) / f"flat-{directory}-{name}.png"
                subprocess.run(["rsvg-convert", "-w", "48", "-h", "48", "-b", "#EDEDF0", str(tile),
                                "-o", str(png)], check=True)
                rows.append((f"{directory or '.'}/{name}", "flat", png))
        from PIL import Image

        columns = 8
        cell = 64
        label_h = 14
        rows_count = (len(rows) + columns - 1) // columns
        sheet_image = Image.new("RGB", (columns * cell, rows_count * (cell + label_h)), (30, 30, 34))
        from PIL import ImageDraw

        draw = ImageDraw.Draw(sheet_image)
        for index, (name, tone, png) in enumerate(rows):
            image = Image.open(png).convert("RGBA")
            x = (index % columns) * cell
            y = (index // columns) * (cell + label_h)
            sheet_image.paste(image, (x + (cell - image.width) // 2, y + (cell - image.height) // 2), image)
            draw.text((x + 2, y + cell - 2), f"{name[:20]} {tone}", fill=(200, 200, 200))
        sheet_image.save(path)
        print(f"{len(rows)} glyphs -> {path}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--write", action="store_true", help="rewrite the tree")
    parser.add_argument("--check", action="store_true", help="fail if the tree has drifted")
    parser.add_argument("--sheet", type=Path, help="render the set to a PNG")
    args = parser.parse_args()

    if args.sheet:
        sheet(args.sheet)
        return 0
    if args.check:
        problems = check()
        for problem in problems:
            print(f"not one set: {problem}")
        if problems:
            print(f"\n{len(problems)} problems; run scripts/shell-icons.py --write")
            return 1
        print("the shell's glyphs are one set: one canvas, one weight, one ink, two matching tones")
        return 0

    changed = regenerate(args.write)
    if not args.write:
        print(f"{len(changed)} files would change; pass --write")
        for name in changed[:20]:
            print(f"  {name}")
        return 0
    for name in changed:
        print(f"wrote {name}")
    print(f"{len(changed)} files rewritten")
    return 0


if __name__ == "__main__":
    sys.exit(main())
