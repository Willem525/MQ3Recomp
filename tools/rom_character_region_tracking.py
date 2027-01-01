"""Propose semantic OBJ regions from a few clicked reference regions.

The tracker only uses geometry, palette neighborhoods and mutual exclusion.
It carries no game art, part names or ROM-specific coordinates. Predictions
are proposals until independently checked across the complete pose catalog.
"""

from __future__ import annotations

from dataclasses import dataclass
import colorsys
import math
from typing import Hashable, Iterable, Mapping

from rom_character_sectors import palette_union_components


Pixel = tuple[int, int]


def suggest_shades_from_palette(palette_ram: bytes, seed_index: int) -> set[int]:
    """Suggest contiguous 4bpp OBJ shades of similar hue and saturation.

    The suggestion is a starting set for region tracking, never a semantic
    label. A review can include or exclude palette entries before applying it.
    Map indices are shifted by one relative to GBA palette indices.
    """
    if len(palette_ram) != 1024 or not 2 <= seed_index <= 16:
        raise ValueError("expected GBA palette RAM and bank-zero OBJ index")

    def hsv(index: int) -> tuple[float, float, float]:
        offset = 512 + (index - 1) * 2
        value = int.from_bytes(palette_ram[offset:offset + 2], "little")
        return colorsys.rgb_to_hsv((value & 31) / 31,
                                   ((value >> 5) & 31) / 31,
                                   ((value >> 10) & 31) / 31)

    def similar(left: int, right: int) -> bool:
        hue_a, saturation_a, _ = hsv(left)
        hue_b, saturation_b, _ = hsv(right)
        if abs(saturation_a - saturation_b) > 0.25:
            return False
        if min(saturation_a, saturation_b) < 0.15:
            return True
        hue_gap = abs(hue_a - hue_b)
        return min(hue_gap, 1 - hue_gap) <= 0.10

    result = {seed_index}
    for direction in (-1, 1):
        current = seed_index
        while 2 <= current + direction <= 16 and similar(current, current + direction):
            current += direction
            result.add(current)
    return result


@dataclass(frozen=True)
class RegionFeatures:
    position: tuple[float, float]
    size: tuple[float, float]
    area: float
    colors: tuple[float, ...]
    border: tuple[float, ...]
    shape: tuple[float, ...]
    aspect: float = 0.0
    directional_border: tuple[float, ...] = ()


@dataclass
class Region:
    pixels: frozenset[Pixel]
    features: RegionFeatures


def extract_regions(palette: list[int], width: int, height: int,
                    shades: Iterable[int],
                    anchor_shades: Iterable[int] | None = None) -> list[Region]:
    """Describe every connected candidate, relative to the visible actor."""
    if width <= 0 or height <= 0 or len(palette) != width * height:
        raise ValueError("invalid palette dimensions")
    selected = tuple(sorted(set(shades)))
    if not selected or any(type(value) is not int or value <= 0 or value > 255
                           for value in selected):
        raise ValueError("invalid candidate shades")
    if any(type(value) is not int or value < 0 or value > 255 for value in palette):
        raise ValueError("invalid palette value")
    anchor = set(anchor_shades) if anchor_shades is not None else set()
    if any(type(value) is not int or value <= 0 or value > 255
           for value in anchor):
        raise ValueError("invalid actor anchor shades")
    visible = [(position % width, position // width)
               for position, color in enumerate(palette) if color]
    if not visible:
        return []
    groups = palette_union_components(palette, width, height, anchor) if anchor else []
    actor = (max(groups, key=lambda group: (len(group),
                                           -min(y for _, y in group),
                                           -min(x for x, _ in group)))
             if groups else visible)
    actor_left = min(x for x, _ in actor)
    actor_top = min(y for _, y in actor)
    actor_width = max(x for x, _ in actor) - actor_left + 1
    actor_height = max(y for _, y in actor) - actor_top + 1
    maximum_color = max(palette)
    regions = []
    groups = palette_union_components(palette, width, height, selected)
    for group in sorted(groups, key=lambda pixels: min((y, x) for x, y in pixels)):
        xs = [x for x, _ in group]
        ys = [y for _, y in group]
        left, top = min(xs), min(ys)
        region_width = max(xs) - left + 1
        region_height = max(ys) - top + 1
        color_counts = [0] * len(selected)
        shade_index = {color: index for index, color in enumerate(selected)}
        border_counts = [0] * (maximum_color + 1)
        directional_counts = [[0] * (maximum_color + 1) for _ in range(4)]
        cells = [0] * 16
        for x, y in group:
            color_counts[shade_index[palette[y * width + x]]] += 1
            cells[min(3, 4 * (y - top) // region_height) * 4 +
                  min(3, 4 * (x - left) // region_width)] += 1
            for direction, (dx, dy) in enumerate(((-1, 0), (1, 0), (0, -1), (0, 1))):
                nx, ny = x + dx, y + dy
                if 0 <= nx < width and 0 <= ny < height and (nx, ny) not in group:
                    neighbor = palette[ny * width + nx]
                    border_counts[neighbor] += 1
                    directional_counts[direction][neighbor] += 1
        border_total = sum(border_counts) or 1
        size = len(group)
        regions.append(Region(frozenset(group), RegionFeatures(
            ((sum(xs) / size - actor_left) / actor_width,
             (sum(ys) / size - actor_top) / actor_height),
            (region_width / actor_width, region_height / actor_height),
            size / len(visible),
            tuple(value / size for value in color_counts),
            tuple(value / border_total for value in border_counts),
            tuple(value / size for value in cells),
            math.log(region_width / region_height),
            tuple(value / (sum(counts) or 1)
                  for counts in directional_counts for value in counts))))
    return regions


def region_distance(left: RegionFeatures, right: RegionFeatures) -> float:
    """Compare relative placement, size, colors, silhouette and neighbors."""
    if (len(left.colors) != len(right.colors) or
            len(left.shape) != len(right.shape) or
            left.area <= 0 or right.area <= 0):
        raise ValueError("incompatible region features")
    border_length = max(len(left.border), len(right.border))
    border_a = left.border + (0.0,) * (border_length - len(left.border))
    border_b = right.border + (0.0,) * (border_length - len(right.border))
    return (3.0 * math.dist(left.position, right.position) +
            1.5 * math.dist(left.size, right.size) +
            0.35 * abs(math.log(left.area / right.area)) +
            0.25 * sum(abs(a - b) for a, b in zip(left.colors, right.colors)) +
            0.5 * sum(abs(a - b) for a, b in zip(border_a, border_b)) +
            0.5 * sum(abs(a - b) for a, b in zip(left.shape, right.shape)) +
            1.5 * abs(left.aspect - right.aspect))


def reference_regions(regions: list[Region],
                      clicks: Mapping[str, Pixel]) -> dict[str, RegionFeatures]:
    """Capture one feature prototype per named sector from a reference pose."""
    if not clicks:
        raise ValueError("at least one reference sector is required")
    references = {}
    occupied = set()
    for name, point in clicks.items():
        if (not isinstance(name, str) or not name or
                not isinstance(point, tuple) or len(point) != 2 or
                any(type(value) is not int for value in point)):
            raise ValueError("invalid or duplicate reference sector")
        matches = [index for index, region in enumerate(regions)
                   if point in region.pixels]
        if len(matches) != 1 or matches[0] in occupied:
            raise ValueError("reference click misses a unique candidate")
        references[name] = regions[matches[0]].features
        occupied.add(matches[0])
    return references


def minimum_assignment(costs: list[list[float]]) -> list[int]:
    """Minimum-cost distinct column for each row; rectangular Hungarian method."""
    rows = len(costs)
    if not rows:
        return []
    columns = len(costs[0])
    if columns < rows or any(len(row) != columns or
                             any(not math.isfinite(value) for value in row)
                             for row in costs):
        raise ValueError("assignment needs finite costs and enough columns")
    u, v = [0.0] * (rows + 1), [0.0] * (columns + 1)
    p, way = [0] * (columns + 1), [0] * (columns + 1)
    for row in range(1, rows + 1):
        p[0] = row
        column = 0
        best = [float('inf')] * (columns + 1)
        used = [False] * (columns + 1)
        while True:
            used[column] = True
            current_row = p[column]
            delta = float('inf')
            next_column = 0
            for candidate in range(1, columns + 1):
                if used[candidate]:
                    continue
                cost = costs[current_row - 1][candidate - 1] - u[current_row] - v[candidate]
                if cost < best[candidate]:
                    best[candidate] = cost
                    way[candidate] = column
                if best[candidate] < delta:
                    delta = best[candidate]
                    next_column = candidate
            for candidate in range(columns + 1):
                if used[candidate]:
                    u[p[candidate]] += delta
                    v[candidate] -= delta
                else:
                    best[candidate] -= delta
            column = next_column
            if p[column] == 0:
                break
        while True:
            previous = way[column]
            p[column] = p[previous]
            column = previous
            if column == 0:
                break
    result = [-1] * rows
    for column in range(1, columns + 1):
        if p[column]:
            result[p[column] - 1] = column - 1
    return result


def match_regions(references: Mapping[str, RegionFeatures],
                  candidates: list[Region],
                  fixed: Mapping[str, int] | None = None) -> dict[str, int | None]:
    """Assign named sectors jointly, so one region cannot serve two names.

    A missing sector is proposed only when candidates are fewer than names.
    Graph review must flag a forced but implausible match in other poses.
    This is an exploratory matcher; consumers must audit its proposals before
    creating a runtime profile.
    """
    if not references:
        raise ValueError("reference sectors are missing")
    fixed = dict(fixed or {})
    if (any(name not in references or type(index) is not int or
            not 0 <= index < len(candidates) for name, index in fixed.items()) or
            len(set(fixed.values())) != len(fixed)):
        raise ValueError("invalid reviewed region anchors")
    names = [name for name in references if name not in fixed]
    available = [index for index in range(len(candidates))
                 if index not in fixed.values()]
    costs = [[region_distance(references[name], candidates[index].features)
              for index in available]
             for name in names]
    if len(available) < len(names):
        maximum = max((value for row in costs for value in row), default=0.0)
        for row in costs:
            row.extend([maximum + 1.0] * (len(names) - len(available)))
    chosen = minimum_assignment(costs)
    return {**fixed, **{name: available[index] if index < len(available) else None
                       for name, index in zip(names, chosen)}}


def connected_matches(matches: Mapping[Hashable, Region],
                      reference: Hashable, maximum_distance: float
                      ) -> set[Hashable]:
    """Find matches linked to a reviewed seed through similar pose regions.

    Matches outside this component require review; they are not assumed absent.
    """
    if (reference not in matches or not math.isfinite(maximum_distance) or
            maximum_distance <= 0):
        raise ValueError("graph needs a seed and positive finite link distance")
    reached = {reference}
    pending = [reference]
    while pending:
        current = pending.pop()
        for key, region in matches.items():
            if key not in reached and region_distance(
                    matches[current].features, region.features) <= maximum_distance:
                reached.add(key)
                pending.append(key)
    return reached
