#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
from __future__ import annotations

import argparse
import math
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

SVG_NS = "{http://www.w3.org/2000/svg}"
VIEWBOX_SIZE = 16.0
COLUMNS = 64
DEFAULT_STROKE_WIDTH = 1.5
MITER_LIMIT = 4.0
SAMPLES_PER_AXIS = 8
SAMPLES_PER_PIXEL = SAMPLES_PER_AXIS * SAMPLES_PER_AXIS
FULL_SAMPLE_MASK = (1 << SAMPLES_PER_PIXEL) - 1
CURVE_TOLERANCE = 0.005
CURVE_MAX_DEPTH = 12
CIRCLE_DASH_SEGMENTS = 256
EPS = 1e-12

ROOT_ATTRS = {
    "viewBox",
    "fill",
    "stroke",
    "stroke-width",
    "stroke-linecap",
    "stroke-linejoin",
}

ELEMENT_REQUIRED_ATTRS = {
    "line": {"x1", "y1", "x2", "y2"},
    "rect": {"x", "y", "width", "height"},
    "circle": {"cx", "cy", "r"},
    "polygon": {"points"},
    "path": {"d"},
}

ELEMENT_OPTIONAL_ATTRS = {"stroke-width", "stroke-dasharray"}

NUMBER_RE = re.compile(r"[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?")
PATH_TOKEN_RE = re.compile(r"[A-Za-z]|[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?")

Point = tuple[float, float]


def strip_svg_namespace(tag: str) -> str:
    if tag.startswith(SVG_NS):
        return tag[len(SVG_NS) :]
    if "{" in tag:
        raise ValueError(f"unknown XML namespace in element {tag!r}")
    return tag


def parse_single_float(text: str, label: str) -> float:
    values = parse_numbers(text, label)
    if len(values) != 1:
        raise ValueError(f"expected one number for {label}, got {text!r}")
    return values[0]


def parse_numbers(text: str, label: str) -> list[float]:
    leftover = NUMBER_RE.sub("", text)
    if re.sub(r"[\s,]+", "", leftover):
        raise ValueError(f"invalid number syntax in {label}: {text!r}")
    values = [float(match.group(0)) for match in NUMBER_RE.finditer(text)]
    for value in values:
        if not math.isfinite(value):
            raise ValueError(f"non-finite number in {label}: {text!r}")
    return values


def parse_dasharray(text: str, label: str) -> list[float] | None:
    stripped = text.strip()
    if stripped == "none":
        return None
    values = parse_numbers(stripped, label)
    if not values:
        raise ValueError(f"empty stroke-dasharray in {label}")
    if any(value < 0.0 for value in values):
        raise ValueError(f"negative entry in stroke-dasharray in {label}: {text!r}")
    if sum(values) <= 0.0:
        raise ValueError(f"zero-sum stroke-dasharray in {label}: {text!r}")
    if len(values) % 2 == 1:
        values = values * 2
    return values


def midpoint(a: Point, b: Point) -> Point:
    return ((a[0] + b[0]) * 0.5, (a[1] + b[1]) * 0.5)


def point_to_segment_distance(p: Point, a: Point, b: Point) -> float:
    abx = b[0] - a[0]
    aby = b[1] - a[1]
    apx = p[0] - a[0]
    apy = p[1] - a[1]
    denom = abx * abx + aby * aby
    if denom <= 1e-18:
        return math.hypot(apx, apy)
    t = max(0.0, min(1.0, (apx * abx + apy * aby) / denom))
    return math.hypot(apx - t * abx, apy - t * aby)


def flatten_cubic(p0: Point, p1: Point, p2: Point, p3: Point, depth: int = 0) -> list[Point]:
    if depth >= CURVE_MAX_DEPTH or (
        point_to_segment_distance(p1, p0, p3) <= CURVE_TOLERANCE
        and point_to_segment_distance(p2, p0, p3) <= CURVE_TOLERANCE
    ):
        return [p3]
    p01 = midpoint(p0, p1)
    p12 = midpoint(p1, p2)
    p23 = midpoint(p2, p3)
    p012 = midpoint(p01, p12)
    p123 = midpoint(p12, p23)
    p0123 = midpoint(p012, p123)
    return flatten_cubic(p0, p01, p012, p0123, depth + 1) + flatten_cubic(
        p0123, p123, p23, p3, depth + 1
    )


def parse_path_data(d: str, label: str) -> list[tuple[list[Point], bool]]:
    leftover = PATH_TOKEN_RE.sub("", d)
    if re.sub(r"[\s,]+", "", leftover):
        raise ValueError(f"invalid character in path data of {label}: {d!r}")
    tokens = PATH_TOKEN_RE.findall(d)
    subpaths: list[tuple[list[Point], bool]] = []
    current_points: list[Point] | None = None
    current: Point | None = None
    subpath_start: Point | None = None
    index = 0
    command: str | None = None

    def is_number(pos: int) -> bool:
        return pos < len(tokens) and not (len(tokens[pos]) == 1 and tokens[pos].isalpha())

    def read_float() -> float:
        nonlocal index
        if not is_number(index):
            raise ValueError(f"expected coordinate in path {label}: {d!r}")
        value = float(tokens[index])
        if not math.isfinite(value):
            raise ValueError(f"non-finite coordinate in path {label}: {d!r}")
        index += 1
        return value

    while index < len(tokens):
        if len(tokens[index]) == 1 and tokens[index].isalpha():
            command = tokens[index]
            index += 1
        elif command is None:
            raise ValueError(f"path data must start with M in {label}: {d!r}")
        elif command == "Z":
            raise ValueError(f"unexpected coordinates after Z in {label}: {d!r}")

        if command == "M":
            if current_points is not None:
                subpaths.append((current_points, False))
            x = read_float()
            y = read_float()
            current = (x, y)
            subpath_start = current
            current_points = [current]
            command = "L"
        elif command == "L":
            if current is None:
                raise ValueError(f"L command before M in {label}: {d!r}")
            if current_points is None:
                current_points = [current]
            x = read_float()
            y = read_float()
            current = (x, y)
            current_points.append(current)
        elif command == "C":
            if current is None:
                raise ValueError(f"C command before M in {label}: {d!r}")
            if current_points is None:
                current_points = [current]
            x1 = read_float()
            y1 = read_float()
            x2 = read_float()
            y2 = read_float()
            x = read_float()
            y = read_float()
            target = (x, y)
            current_points.extend(flatten_cubic(current, (x1, y1), (x2, y2), target))
            current = target
        elif command == "Z":
            if current_points is None or subpath_start is None:
                raise ValueError(f"Z command with no open subpath in {label}: {d!r}")
            subpaths.append((current_points, True))
            current = subpath_start
            current_points = None
        else:
            raise ValueError(f"unsupported path command {command!r} in {label}: {d!r}")

    if current_points is not None:
        subpaths.append((current_points, False))
    return subpaths


def points_close(a: Point, b: Point, tol: float = 1e-9) -> bool:
    return math.hypot(a[0] - b[0], a[1] - b[1]) <= tol


def clean_polyline(points: list[Point], closed: bool) -> list[Point]:
    out: list[Point] = []
    for point in points:
        if not out or not points_close(out[-1], point):
            out.append(point)
    if closed and len(out) > 1 and points_close(out[-1], out[0]):
        out.pop()
    return out


def dash_polyline(
    points: list[Point], closed: bool, pattern: list[float]
) -> list[tuple[list[Point], bool]]:
    cleaned = clean_polyline(points, closed)
    if not cleaned:
        return []
    if len(cleaned) == 1:
        return [(cleaned, False)]
    walk = list(cleaned)
    if closed:
        walk.append(cleaned[0])

    dashes: list[tuple[list[Point], bool]] = []
    pat_index = 0
    drawing = True
    remaining = pattern[0]
    current_dash: list[Point] = []

    for seg_index in range(len(walk) - 1):
        a = walk[seg_index]
        b = walk[seg_index + 1]
        seg_len = math.hypot(b[0] - a[0], b[1] - a[1])
        if seg_len <= 1e-12:
            continue
        pos = 0.0
        while pos < seg_len - 1e-12:
            if remaining <= 1e-12:
                if drawing and pattern[pat_index] == 0.0:
                    t = pos / seg_len
                    pt = (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t)
                    dashes.append(([pt], False))
                elif drawing and current_dash:
                    dashes.append((current_dash, False))
                    current_dash = []
                drawing = not drawing
                pat_index = (pat_index + 1) % len(pattern)
                remaining = pattern[pat_index]
                continue
            step = min(remaining, seg_len - pos)
            if drawing:
                t0 = pos / seg_len
                t1 = (pos + step) / seg_len
                p_start = (a[0] + (b[0] - a[0]) * t0, a[1] + (b[1] - a[1]) * t0)
                p_end = (a[0] + (b[0] - a[0]) * t1, a[1] + (b[1] - a[1]) * t1)
                if not current_dash or not points_close(current_dash[-1], p_start):
                    current_dash.append(p_start)
                if not points_close(current_dash[-1], p_end):
                    current_dash.append(p_end)
            pos += step
            remaining -= step
            if remaining <= 1e-12:
                if drawing and current_dash:
                    dashes.append((current_dash, False))
                    current_dash = []
                drawing = not drawing
                pat_index = (pat_index + 1) % len(pattern)
                remaining = pattern[pat_index]

    if drawing and current_dash:
        dashes.append((current_dash, False))
    return dashes


def make_square_cap_point(point: Point, half_w: float) -> dict:
    return {
        "kind": "rect",
        "ox": point[0],
        "oy": point[1],
        "tx": 1.0,
        "ty": 0.0,
        "nx": 0.0,
        "ny": 1.0,
        "t_min": -half_w,
        "t_max": half_w,
        "half_w": half_w,
        "bbox": (point[0] - half_w, point[1] - half_w, point[0] + half_w, point[1] + half_w),
    }


def make_segment_rect(
    p0: Point, p1: Point, half_w: float, cap_start: bool, cap_end: bool
) -> dict | None:
    dx = p1[0] - p0[0]
    dy = p1[1] - p0[1]
    length = math.hypot(dx, dy)
    if length <= 1e-12:
        return None
    tx = dx / length
    ty = dy / length
    nx = -ty
    ny = tx
    t_min = -half_w if cap_start else 0.0
    t_max = length + half_w if cap_end else length
    corners = [
        (p0[0] + t * tx + s * half_w * nx, p0[1] + t * ty + s * half_w * ny)
        for t in (t_min, t_max)
        for s in (-1.0, 1.0)
    ]
    xs = [c[0] for c in corners]
    ys = [c[1] for c in corners]
    return {
        "kind": "rect",
        "ox": p0[0],
        "oy": p0[1],
        "tx": tx,
        "ty": ty,
        "nx": nx,
        "ny": ny,
        "t_min": t_min,
        "t_max": t_max,
        "half_w": half_w,
        "bbox": (min(xs), min(ys), max(xs), max(ys)),
    }


def make_triangle(a: Point, b: Point, c: Point) -> dict | None:
    area2 = abs((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]))
    if area2 <= 1e-12:
        return None
    xs = (a[0], b[0], c[0])
    ys = (a[1], b[1], c[1])
    return {
        "kind": "tri",
        "a": a,
        "b": b,
        "c": c,
        "bbox": (min(xs), min(ys), max(xs), max(ys)),
    }


def make_join_primitives(prev_pt: Point, vertex: Point, next_pt: Point, half_w: float) -> list[dict]:
    in_dx = vertex[0] - prev_pt[0]
    in_dy = vertex[1] - prev_pt[1]
    in_len = math.hypot(in_dx, in_dy)
    out_dx = next_pt[0] - vertex[0]
    out_dy = next_pt[1] - vertex[1]
    out_len = math.hypot(out_dx, out_dy)
    if in_len <= 1e-12 or out_len <= 1e-12:
        return []
    d_in = (in_dx / in_len, in_dy / in_len)
    d_out = (out_dx / out_len, out_dy / out_len)
    cross = d_in[0] * d_out[1] - d_in[1] * d_out[0]
    if abs(cross) <= 1e-9:
        return []
    side = -1.0 if cross > 0.0 else 1.0
    o_in = (vertex[0] + side * half_w * (-d_in[1]), vertex[1] + side * half_w * d_in[0])
    o_out = (vertex[0] + side * half_w * (-d_out[1]), vertex[1] + side * half_w * d_out[0])
    delta = (o_out[0] - o_in[0], o_out[1] - o_in[1])
    s = (delta[0] * d_out[1] - delta[1] * d_out[0]) / cross
    miter = (o_in[0] + s * d_in[0], o_in[1] + s * d_in[1])
    miter_len = math.hypot(miter[0] - vertex[0], miter[1] - vertex[1])
    if miter_len <= MITER_LIMIT * half_w + 1e-9:
        candidates = [make_triangle(vertex, o_in, miter), make_triangle(vertex, miter, o_out)]
    else:
        candidates = [make_triangle(vertex, o_in, o_out)]
    return [prim for prim in candidates if prim is not None]


def stroke_polyline(points: list[Point], closed: bool, half_w: float) -> list[dict]:
    cleaned = clean_polyline(points, closed)
    if not cleaned:
        return []
    if len(cleaned) == 1:
        return [make_square_cap_point(cleaned[0], half_w)]
    primitives: list[dict] = []
    count = len(cleaned)
    seg_count = count if closed else count - 1
    for i in range(seg_count):
        p0 = cleaned[i]
        p1 = cleaned[(i + 1) % count]
        cap_start = (not closed) and (i == 0)
        cap_end = (not closed) and (i == seg_count - 1)
        rect = make_segment_rect(p0, p1, half_w, cap_start, cap_end)
        if rect is not None:
            primitives.append(rect)
    if closed:
        for i in range(count):
            primitives.extend(
                make_join_primitives(
                    cleaned[(i - 1) % count], cleaned[i], cleaned[(i + 1) % count], half_w
                )
            )
    else:
        for i in range(1, count - 1):
            primitives.extend(
                make_join_primitives(cleaned[i - 1], cleaned[i], cleaned[i + 1], half_w)
            )
    return primitives


def make_circle_stroke(cx: float, cy: float, r: float, half_w: float) -> dict:
    r_inner = max(0.0, r - half_w)
    r_outer = r + half_w
    return {
        "kind": "ring",
        "cx": cx,
        "cy": cy,
        "r_in_sq": r_inner * r_inner,
        "r_out_sq": r_outer * r_outer,
        "bbox": (cx - r_outer, cy - r_outer, cx + r_outer, cy + r_outer),
    }


def add_polylines(
    primitives: list[dict],
    subpaths: list[tuple[list[Point], bool]],
    half_w: float,
    dasharray: list[float] | None,
) -> None:
    for points, closed in subpaths:
        if dasharray is None:
            primitives.extend(stroke_polyline(points, closed, half_w))
        else:
            for dash_points, dash_closed in dash_polyline(points, closed, dasharray):
                primitives.extend(stroke_polyline(dash_points, dash_closed, half_w))


def parse_svg_primitives(svg_path: Path) -> list[dict]:
    tree = ET.parse(svg_path)
    root = tree.getroot()
    if strip_svg_namespace(root.tag) != "svg":
        raise ValueError(f"{svg_path.name}: root element must be svg")
    if root.text and root.text.strip():
        raise ValueError(f"{svg_path.name}: unexpected text in root svg element")
    for attr in root.attrib:
        if attr not in ROOT_ATTRS:
            raise ValueError(f"{svg_path.name}: unknown root attribute {attr!r}")

    if "viewBox" in root.attrib:
        vb = parse_numbers(root.attrib["viewBox"], f"{svg_path.name} viewBox")
        if len(vb) != 4 or vb[0] != 0.0 or vb[1] != 0.0 or vb[2] != VIEWBOX_SIZE or vb[3] != VIEWBOX_SIZE:
            raise ValueError(f"{svg_path.name}: viewBox must be '0 0 16 16', got {root.attrib['viewBox']!r}")
    if root.attrib.get("fill", "none") != "none":
        raise ValueError(f"{svg_path.name}: fill must be 'none'")
    if root.attrib.get("stroke", "currentColor") != "currentColor":
        raise ValueError(f"{svg_path.name}: unsupported stroke value {root.attrib['stroke']!r}")
    if root.attrib.get("stroke-linecap", "square") != "square":
        raise ValueError(f"{svg_path.name}: stroke-linecap must be 'square'")
    if root.attrib.get("stroke-linejoin", "miter") != "miter":
        raise ValueError(f"{svg_path.name}: stroke-linejoin must be 'miter'")

    default_stroke_width = DEFAULT_STROKE_WIDTH
    if "stroke-width" in root.attrib:
        default_stroke_width = parse_single_float(
            root.attrib["stroke-width"], f"{svg_path.name} root stroke-width"
        )
        if default_stroke_width <= 0.0:
            raise ValueError(f"{svg_path.name}: root stroke-width must be positive")

    primitives: list[dict] = []
    for elem in root:
        tag = strip_svg_namespace(elem.tag)
        if tag not in ELEMENT_REQUIRED_ATTRS:
            raise ValueError(f"{svg_path.name}: unknown element {tag!r}")
        if len(elem) > 0:
            raise ValueError(f"{svg_path.name}: nested elements inside {tag!r} are not supported")
        if (elem.text and elem.text.strip()) or (elem.tail and elem.tail.strip()):
            raise ValueError(f"{svg_path.name}: unexpected text inside {tag!r}")

        required = ELEMENT_REQUIRED_ATTRS[tag]
        allowed = required | ELEMENT_OPTIONAL_ATTRS
        for attr in elem.attrib:
            if attr not in allowed:
                raise ValueError(f"{svg_path.name}: unknown attribute {attr!r} on {tag!r}")
        missing = required - set(elem.attrib)
        if missing:
            raise ValueError(f"{svg_path.name}: missing attributes {sorted(missing)} on {tag!r}")

        stroke_width = default_stroke_width
        if "stroke-width" in elem.attrib:
            stroke_width = parse_single_float(
                elem.attrib["stroke-width"], f"{svg_path.name} {tag} stroke-width"
            )
            if stroke_width <= 0.0:
                raise ValueError(f"{svg_path.name}: stroke-width must be positive on {tag!r}")
        half_w = stroke_width * 0.5

        dasharray = None
        if "stroke-dasharray" in elem.attrib:
            dasharray = parse_dasharray(
                elem.attrib["stroke-dasharray"], f"{svg_path.name} {tag}"
            )

        if tag == "line":
            x1 = parse_single_float(elem.attrib["x1"], f"{svg_path.name} line.x1")
            y1 = parse_single_float(elem.attrib["y1"], f"{svg_path.name} line.y1")
            x2 = parse_single_float(elem.attrib["x2"], f"{svg_path.name} line.x2")
            y2 = parse_single_float(elem.attrib["y2"], f"{svg_path.name} line.y2")
            add_polylines(primitives, [([(x1, y1), (x2, y2)], False)], half_w, dasharray)
        elif tag == "rect":
            x = parse_single_float(elem.attrib["x"], f"{svg_path.name} rect.x")
            y = parse_single_float(elem.attrib["y"], f"{svg_path.name} rect.y")
            w = parse_single_float(elem.attrib["width"], f"{svg_path.name} rect.width")
            h = parse_single_float(elem.attrib["height"], f"{svg_path.name} rect.height")
            if w < 0.0 or h < 0.0:
                raise ValueError(f"{svg_path.name}: rect dimensions must be non-negative")
            if w > 0.0 and h > 0.0:
                pts = [(x, y), (x + w, y), (x + w, y + h), (x, y + h)]
                add_polylines(primitives, [(pts, True)], half_w, dasharray)
            elif w > 0.0 or h > 0.0:
                add_polylines(primitives, [([(x, y), (x + w, y + h)], False)], half_w, dasharray)
        elif tag == "circle":
            cx = parse_single_float(elem.attrib["cx"], f"{svg_path.name} circle.cx")
            cy = parse_single_float(elem.attrib["cy"], f"{svg_path.name} circle.cy")
            r = parse_single_float(elem.attrib["r"], f"{svg_path.name} circle.r")
            if r < 0.0:
                raise ValueError(f"{svg_path.name}: circle radius must be non-negative")
            if r > 0.0:
                if dasharray is None:
                    primitives.append(make_circle_stroke(cx, cy, r, half_w))
                else:
                    pts = [
                        (
                            cx + r * math.cos(2.0 * math.pi * i / CIRCLE_DASH_SEGMENTS),
                            cy + r * math.sin(2.0 * math.pi * i / CIRCLE_DASH_SEGMENTS),
                        )
                        for i in range(CIRCLE_DASH_SEGMENTS)
                    ]
                    add_polylines(primitives, [(pts, True)], half_w, dasharray)
        elif tag == "polygon":
            nums = parse_numbers(elem.attrib["points"], f"{svg_path.name} polygon.points")
            if len(nums) < 4 or len(nums) % 2 != 0:
                raise ValueError(f"{svg_path.name}: polygon points must hold at least two coordinate pairs")
            pts = [(nums[i], nums[i + 1]) for i in range(0, len(nums), 2)]
            add_polylines(primitives, [(pts, True)], half_w, dasharray)
        elif tag == "path":
            subpaths = parse_path_data(elem.attrib["d"], svg_path.name)
            add_polylines(primitives, subpaths, half_w, dasharray)

    return primitives


def primitive_contains(prim: dict, px: float, py: float) -> bool:
    kind = prim["kind"]
    if kind == "rect":
        rx = px - prim["ox"]
        ry = py - prim["oy"]
        t = rx * prim["tx"] + ry * prim["ty"]
        if prim["t_min"] - EPS <= t <= prim["t_max"] + EPS:
            n = rx * prim["nx"] + ry * prim["ny"]
            return abs(n) <= prim["half_w"] + EPS
        return False
    if kind == "tri":
        ax, ay = prim["a"]
        bx, by = prim["b"]
        cx, cy = prim["c"]
        d1 = (px - bx) * (ay - by) - (ax - bx) * (py - by)
        d2 = (px - cx) * (by - cy) - (bx - cx) * (py - cy)
        d3 = (px - ax) * (cy - ay) - (cx - ax) * (py - ay)
        has_neg = (d1 < -EPS) or (d2 < -EPS) or (d3 < -EPS)
        has_pos = (d1 > EPS) or (d2 > EPS) or (d3 > EPS)
        return not (has_neg and has_pos)
    dx = px - prim["cx"]
    dy = py - prim["cy"]
    d_sq = dx * dx + dy * dy
    return prim["r_in_sq"] - EPS <= d_sq <= prim["r_out_sq"] + EPS


def rasterize_icon(primitives: list[dict], cell_size: int) -> bytes:
    masks = [0] * (cell_size * cell_size)
    scale = cell_size / VIEWBOX_SIZE
    inv_scale = VIEWBOX_SIZE / cell_size
    offsets = [((i + 0.5) / SAMPLES_PER_AXIS) * inv_scale for i in range(SAMPLES_PER_AXIS)]

    for prim in primitives:
        bx0, by0, bx1, by1 = prim["bbox"]
        px0 = max(0, int(math.floor(bx0 * scale)))
        py0 = max(0, int(math.floor(by0 * scale)))
        px1 = min(cell_size, int(math.ceil(bx1 * scale)))
        py1 = min(cell_size, int(math.ceil(by1 * scale)))
        for iy in range(py0, py1):
            base_y = iy * inv_scale
            row_offset = iy * cell_size
            for ix in range(px0, px1):
                idx = row_offset + ix
                bits = masks[idx]
                if bits == FULL_SAMPLE_MASK:
                    continue
                base_x = ix * inv_scale
                for sy_index, oy in enumerate(offsets):
                    py = base_y + oy
                    shift_base = sy_index * SAMPLES_PER_AXIS
                    for sx_index, ox in enumerate(offsets):
                        bit = 1 << (shift_base + sx_index)
                        if bits & bit:
                            continue
                        if primitive_contains(prim, base_x + ox, py):
                            bits |= bit
                masks[idx] = bits

    pixels = bytearray(cell_size * cell_size)
    for idx, bits in enumerate(masks):
        if bits:
            covered = bin(bits).count("1")
            pixels[idx] = int(round(covered * 255.0 / SAMPLES_PER_PIXEL))
    return bytes(pixels)


def build_atlas_row(cells: list[bytes], cell_size: int) -> bytes:
    row_width = COLUMNS * cell_size
    row = bytearray(row_width * cell_size)
    for cell_index, cell_pixels in enumerate(cells):
        x_base = cell_index * cell_size
        for y in range(cell_size):
            src = y * cell_size
            dst = y * row_width + x_base
            row[dst : dst + cell_size] = cell_pixels[src : src + cell_size]
    return bytes(row)


def format_byte_array(data: bytes) -> list[str]:
    lines: list[str] = []
    for offset in range(0, len(data), 32):
        chunk = data[offset : offset + 32]
        lines.append("    " + ",".join(str(b) for b in chunk) + ",")
    return lines


def render_header(names: list[str], row1x: bytes, row2x: bytes) -> bytes:
    lines = [
        "// SPDX-License-Identifier: GPL-3.0-or-later",
        "#pragma once",
        "",
        "namespace pmo::ui {",
        "",
        f"inline constexpr int kModuleIconCount = {len(names)};",
        "",
        "inline constexpr const char* kModuleIconNames[kModuleIconCount] = {",
    ]
    for name in names:
        lines.append(f'    "{name}",')
    lines.extend(
        [
            "};",
            "",
            f"inline constexpr unsigned char kModuleIcons1x[{len(row1x)}] = {{",
        ]
    )
    lines.extend(format_byte_array(row1x))
    lines.extend(
        [
            "};",
            "",
            f"inline constexpr unsigned char kModuleIcons2x[{len(row2x)}] = {{",
        ]
    )
    lines.extend(format_byte_array(row2x))
    lines.extend(
        [
            "};",
            "",
            "}",
            "",
        ]
    )
    return "\n".join(lines).encode("utf-8")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()

    repo_root = Path(__file__).resolve().parent.parent
    svg_dir = repo_root / "design" / "icons" / "modules"
    out_path = repo_root / "shell" / "ui" / "tad" / "module_icon_pixels.h"

    if not svg_dir.is_dir():
        print(f"missing SVG directory: {svg_dir}", file=sys.stderr)
        return 1

    svg_paths = sorted(svg_dir.glob("*.svg"), key=lambda path: path.stem)
    if not svg_paths:
        print(f"no SVG files found in: {svg_dir}", file=sys.stderr)
        return 1
    if len(svg_paths) > COLUMNS:
        print(f"too many module icons ({len(svg_paths)} > {COLUMNS})", file=sys.stderr)
        return 1

    names: list[str] = []
    cells1x: list[bytes] = []
    cells2x: list[bytes] = []
    try:
        for svg_path in svg_paths:
            primitives = parse_svg_primitives(svg_path)
            names.append(svg_path.stem)
            cells1x.append(rasterize_icon(primitives, 16))
            cells2x.append(rasterize_icon(primitives, 32))
    except (ET.ParseError, ValueError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1

    row1x = build_atlas_row(cells1x, 16)
    row2x = build_atlas_row(cells2x, 32)
    content = render_header(names, row1x, row2x)

    if args.check:
        if not out_path.is_file():
            print(f"module icon header is missing: {out_path}", file=sys.stderr)
            return 1
        existing = out_path.read_bytes()
        if existing != content:
            print(f"module icon header is out of date: {out_path}", file=sys.stderr)
            return 1
        return 0

    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(content)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
