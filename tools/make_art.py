#!/usr/bin/env python3
"""Write <effect>/art.h: an OP-XY effect's panel artwork as outlines the OP-1 Field pack draws.

    python3 tools/make_art.py lint        (or chroma; --check to compare)

The source is the effect's own panel.svg.fragment, as released (<effect>/src/). The OP-XY's renderer binds each
<prefix>_node_<i> to frame.nodes[i] and each <prefix>_text_<i> to frame.texts[i], and paints with the swatches
<prefix>_palette_<i>; everything else is still artwork. art.h keeps, in drawing order (back to front):

  items    each outline: its authored fill and stroke greys (255: none), opacity, stroke width (eighths of a px), the
           node it is (-1: still), and its points in xy[]. A node's points are about its origin (the frame places it);
           still artwork's are on the screen. Circles become 24-point outlines.
  palette  each swatch's fill and stroke grey and stroke width: what paint stroke and fill_and_stroke use
  texts    each text slot's authored place (its baseline's start), size in px, grey and anchor

Pure Python, standard library only.
"""
import math
import os
import re
import sys
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CIRCLE = 24
Q = 16


def grey(colour):
    if colour is None or colour == "none":
        return 255 if colour == "none" else None
    c = colour.lstrip("#")
    r, g, b = int(c[0:2], 16), int(c[2:4], 16), int(c[4:6], 16)
    return min(254, round(0.299 * r + 0.587 * g + 0.114 * b))


def translation(t):
    if not t:
        return 0.0, 0.0
    m = re.match(r"matrix\(([^)]*)\)", t)
    if m:
        v = [float(x) for x in re.split(r"[ ,]+", m.group(1).strip())]
        if abs(v[0] - 1) > 1e-6 or abs(v[3] - 1) > 1e-6 or abs(v[1]) > 1e-6 or abs(v[2]) > 1e-6:
            sys.exit("only translations are handled: " + t)
        return v[4], v[5]
    m = re.match(r"translate\(([^)]*)\)", t)
    if m:
        v = [float(x) for x in re.split(r"[ ,]+", m.group(1).strip())]
        return v[0], (v[1] if len(v) > 1 else 0.0)
    sys.exit("unhandled transform: " + t)


def path_points(d):
    tokens = re.findall(r"[MLHVZmlhvz]|-?\d*\.?\d+(?:e-?\d+)?", d)
    pts, i, cmd, x, y = [], 0, None, 0.0, 0.0
    while i < len(tokens):
        t = tokens[i]
        if re.match(r"[A-Za-z]", t):
            cmd = t
            i += 1
            if cmd in "Zz":
                continue
            continue
        if cmd in "ML":
            x, y = float(tokens[i]), float(tokens[i + 1]); i += 2
        elif cmd in "ml":
            x, y = x + float(tokens[i]), y + float(tokens[i + 1]); i += 2
        elif cmd == "H":
            x = float(tokens[i]); i += 1
        elif cmd == "V":
            y = float(tokens[i]); i += 1
        elif cmd == "h":
            x += float(tokens[i]); i += 1
        elif cmd == "v":
            y += float(tokens[i]); i += 1
        else:
            sys.exit("unhandled path command " + str(cmd))
        pts.append((x, y))
    if len(pts) > 1 and pts[0] == pts[-1]:
        pts.pop()
    return pts


def read(effect):
    src = open(os.path.join(HERE, effect, "src", "panel.svg.fragment"), encoding="utf-8").read()
    root = ET.fromstring("<svg>" + src + "</svg>")
    prefix = effect + "_"
    items, palette, texts = [], {}, {}
    for el in root.iter():
        tag = el.tag
        if tag not in ("path", "circle", "text"):
            continue
        eid = el.get("id", "")
        tx, ty = translation(el.get("transform"))
        if eid.startswith(prefix + "palette_"):
            palette[int(eid.rsplit("_", 1)[1])] = (grey(el.get("fill", "#000000")), grey(el.get("stroke", "#000000")),
                                                    round(float(el.get("stroke-width", "1")) * 8))
            continue
        if tag == "text":
            if eid.startswith(prefix + "text_"):
                size = float(el.get("font-size", "10px").rstrip("px"))
                anchor = {"start": 0, "middle": 1, "end": 2}[el.get("text-anchor", "start")]
                texts[int(eid.rsplit("_", 1)[1])] = (tx, ty, size, grey(el.get("fill", "#ffffff")), anchor)
            continue
        node = int(eid.rsplit("_", 1)[1]) if eid.startswith(prefix + "node_") else -1
        if tag == "path":
            pts = path_points(el.get("d"))
        else:
            cx, cy, r = float(el.get("cx", "0")), float(el.get("cy", "0")), float(el.get("r", "0"))
            pts = [(cx + r * math.cos(2 * math.pi * j / CIRCLE), cy + r * math.sin(2 * math.pi * j / CIRCLE)) for j in range(CIRCLE)]
        if node < 0:                       # still artwork: on the screen
            pts = [(x + tx, y + ty) for x, y in pts]
        fill = el.get("fill")
        stroke = el.get("stroke")
        opacity = float(el.get("fill-opacity", el.get("opacity", "1")))
        items.append(dict(node=node, pts=pts,
                          fill=255 if fill in (None, "none") and node >= 0 and fill == "none" else (255 if fill == "none" else grey(fill or "#000000")),
                          stroke=255 if stroke in (None, "none") else grey(stroke),
                          width=round(float(el.get("stroke-width", "1")) * 8), alpha=round(opacity * 255)))
    return items, palette, texts


def text(effect):
    items, palette, texts = read(effect)
    xy = []
    rows = []
    for it in items:
        first = len(xy) // 2
        for x, y in it["pts"]:
            xy += [round(x * Q), round(y * Q)]
        rows.append("    {%d, %d, %d, %d, %d, %d, %d}," % (it["fill"], it["stroke"], it["alpha"], min(255, it["width"]),
                                                          it["node"], first, len(it["pts"])))
    nodes = 1 + max(it["node"] for it in items)
    out = ["// Generated by tools/make_art.py from %s/src/panel.svg.fragment: do not edit." % effect,
           "#pragma once", "", "namespace %s { namespace art {" % effect,
           "const int q = %d;                       // xy[] is in sixteenths of a px" % Q,
           "const unsigned char none = 255;         // a fill or stroke not authored",
           "// An outline: its authored fill and stroke greys, opacity (0..255), stroke width in eighths of a px, the node it",
           "// is (-1: still artwork), and its points in xy[]: a node's about its origin, still artwork's on the screen.",
           "struct Item { unsigned char fill, stroke, alpha, width; short node; unsigned short first, count; };",
           "const unsigned item_count = %d, node_count = %d;" % (len(items), nodes),
           "const Item items[item_count] = {"] + rows + ["};",
           "const unsigned point_count = %d;" % (len(xy) // 2),
           "const short xy[2 * point_count] = {"]
    for k in range(0, len(xy), 16):
        out.append("    " + ", ".join(map(str, xy[k:k + 16])) + ",")
    out += ["};",
            "// The palette's swatches: fill and stroke greys, stroke width in eighths of a px.",
            "struct Shade { unsigned char fill, stroke, width; };",
            "const unsigned palette_count = %d;" % len(palette),
            "const Shade palette[palette_count] = {" + ", ".join("{%d, %d, %d}" % palette[i] for i in sorted(palette)) + "};",
            "// The text slots: the authored start of the baseline (sixteenths of a px), size (px), grey and anchor (0 start,",
            "// 1 middle, 2 end).",
            "struct Slot { short x, y; unsigned char size, grey, anchor; };",
            "const unsigned text_count = %d;" % len(texts),
            "const Slot texts[text_count > 0 ? text_count : 1] = {" +
            ", ".join("{%d, %d, %d, %d, %d}" % (round(t[0] * Q), round(t[1] * Q), round(t[2]), t[3], t[4])
                      for t in (texts[i] for i in sorted(texts))) + "};",
            "}}", ""]
    return "\n".join(out)


def main():
    effect = sys.argv[1]
    want = text(effect)
    path = os.path.join(HERE, effect, "art.h")
    if "--check" in sys.argv:
        if open(path, encoding="utf-8").read() != want:
            sys.exit("%s is not what tools/make_art.py writes" % path)
        return
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(want)
    items, palette, texts = read(effect)
    print("%s: %d outlines (%d of nodes), %d swatches, %d text slots" % (path, len(items), sum(1 for i in items if i["node"] >= 0),
                                                                          len(palette), len(texts)))


if __name__ == "__main__":
    main()
