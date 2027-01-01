"""Conservative source-pixel grouping for private character-sector analysis.

The graph contains only generic source keys and connected-component relations.
It never writes game images or source tile bytes. A group touching two seed
sectors is ambiguous and must not be used for automatic recoloring.
"""

from __future__ import annotations

from collections import defaultdict, deque
from collections.abc import Hashable, Iterable, Mapping
from dataclasses import dataclass
import math

from character_frames import flood_palette_region


Pixel = tuple[int, int]
Cue = tuple[int, int, int]  # contrast, seed row support, neighboring palette index


@dataclass
class AtomicComponent:
    palette_index: int
    object_slot: int
    pixels: set[Pixel]


def atomic_components(palette: list[int], objects: list[int | None],
                      width: int, height: int) -> list[AtomicComponent]:
    """Split visible pixels by palette, OAM object and 4-neighbor connection."""
    if (width <= 0 or height <= 0 or len(palette) != width * height or
            len(objects) != width * height):
        raise ValueError("invalid OBJ component map dimensions")
    visited = bytearray(width * height)
    result = []
    for start, index in enumerate(palette):
        slot = objects[start]
        if not index or slot is None or visited[start]:
            continue
        pending = deque((start,))
        visited[start] = 1
        pixels = set()
        while pending:
            position = pending.popleft()
            x, y = position % width, position // width
            pixels.add((x, y))
            for neighbor in (position - 1 if x else -1,
                             position + 1 if x + 1 < width else -1,
                             position - width if y else -1,
                             position + width if y + 1 < height else -1):
                if (neighbor >= 0 and not visited[neighbor] and
                        palette[neighbor] == index and objects[neighbor] == slot):
                    visited[neighbor] = 1
                    pending.append(neighbor)
        result.append(AtomicComponent(index, slot, pixels))
    return result


@dataclass
class SectorCoverage:
    cues: list[Cue]
    selected_keys: set[Hashable]
    selected_by_pose: list[set[Hashable]]
    conflicting_keys: set[Hashable]
    classified_poses: int
    absent_poses: int
    unresolved_poses: list[int]
    missing_poses: int
    unreviewed_poses: int = 0
    fully_reviewed: bool = False

    @property
    def complete(self) -> bool:
        return ((bool(self.cues) or self.fully_reviewed) and
                bool(self.selected_keys) and
                not self.conflicting_keys and not self.unresolved_poses and
                not self.missing_poses and not self.unreviewed_poses)


def palette_components(palette: list[int], width: int, height: int,
                       index: int) -> list[set[Pixel]]:
    """Find same-palette regions, keeping disconnected uses of one color apart."""
    if width <= 0 or height <= 0 or len(palette) != width * height:
        raise ValueError("invalid palette map dimensions")
    pending = {(x, y) for y in range(height) for x in range(width)
               if palette[y * width + x] == index}
    result = []
    while pending:
        component = flood_palette_region(palette, width, height, *min(pending))
        pending.difference_update(component)
        result.append(component)
    return result


def palette_union_components(palette: list[int], width: int, height: int,
                             indices: Iterable[int]) -> list[set[Pixel]]:
    """Find 8-connected regions spanning several shades of one candidate part.

    This only proposes geometric regions. Sharing a color or touching across a
    diagonal does not establish that two pixels belong to the same named part.
    """
    if width <= 0 or height <= 0 or len(palette) != width * height:
        raise ValueError("invalid palette map dimensions")
    selected = set(indices)
    if not selected or any(type(value) is not int or value <= 0 for value in selected):
        raise ValueError("palette indices must be positive integers")
    pending = {position for position, value in enumerate(palette) if value in selected}
    result = []
    while pending:
        start = pending.pop()
        component = {(start % width, start // width)}
        queue = deque((start,))
        while queue:
            position = queue.popleft()
            x, y = position % width, position // width
            for ny in range(max(0, y - 1), min(height - 1, y + 1) + 1):
                for nx in range(max(0, x - 1), min(width - 1, x + 1) + 1):
                    neighbor = ny * width + nx
                    if neighbor in pending:
                        pending.remove(neighbor)
                        component.add((nx, ny))
                        queue.append(neighbor)
        result.append(component)
    return result


def neighbor_row_support(palette: list[int], width: int, height: int,
                         component: set[Pixel], neighbor: int,
                         radius: int = 5) -> int:
    """Count component rows with a neighboring palette entry horizontally."""
    if width <= 0 or height <= 0 or len(palette) != width * height or radius < 0:
        raise ValueError("invalid palette map dimensions or radius")
    rows = set()
    for x, y in component:
        if not 0 <= x < width or not 0 <= y < height:
            raise ValueError("component pixel is outside palette map")
        if any(palette[y * width + candidate] == neighbor
               for candidate in range(max(0, x - radius), min(width - 1, x + radius) + 1)):
            rows.add(y)
    return len(rows)


def learn_neighbor_cues(palette: list[int], width: int, height: int,
                        seed: set[Pixel], competitors: Iterable[set[Pixel]],
                        selected_index: int | Iterable[int],
                        max_cues: int = 3) -> list[Cue]:
    """Learn color-adjacency cues distinctive to the clicked idle region."""
    if not seed or max_cues <= 0:
        raise ValueError("a nonempty seed and positive cue limit are required")
    others = list(competitors)
    cues = []
    selected = ({selected_index} if isinstance(selected_index, int)
                else set(selected_index))
    for neighbor in sorted(set(palette) - {0} - selected):
        support = neighbor_row_support(palette, width, height, seed, neighbor)
        if not support:
            continue
        contrast = support - max((neighbor_row_support(palette, width, height,
                                                       other, neighbor)
                                  for other in others), default=0)
        if contrast > 0:
            cues.append((contrast, support, neighbor))
    cues.sort(reverse=True)
    return cues[:max_cues]


def match_component_by_cues(palette: list[int], width: int, height: int,
                            components: Iterable[set[Pixel]], cues: Iterable[Cue],
                            min_score: float = 10.0,
                            min_margin: float = 5.0) -> set[Pixel] | None:
    """Choose a unique match or leave an ambiguous pose unclassified."""
    if (not math.isfinite(min_score) or not math.isfinite(min_margin) or
            min_score <= 0 or min_margin <= 0):
        raise ValueError("positive finite confidence thresholds are required")
    parts = list(components)
    evidence = list(cues)
    if not parts or not evidence:
        return None
    ranked = sorted(((sum(max(0, contrast) * min(
        1.0, neighbor_row_support(palette, width, height, component, neighbor) / support)
        for contrast, support, neighbor in evidence if support > 0), component)
                     for component in parts), key=lambda item: item[0], reverse=True)
    best = ranked[0][0]
    runner_up = ranked[1][0] if len(ranked) > 1 else 0.0
    return ranked[0][1] if best >= min_score and best - runner_up >= min_margin else None


def survey_sector(observations: Iterable[tuple[list[int], list[Hashable | None]]],
                  width: int, height: int, seed_palette: list[int],
                  seed_x: int, seed_y: int, expected_poses: int,
                  min_score: float = 10.0,
                  min_margin: float = 5.0,
                  manual: Mapping[int, Pixel | tuple[Pixel, ...] | None] | None = None,
                  palette_indices: Iterable[int] | None = None,
                  reviewed_only: bool = False) -> SectorCoverage:
    """Survey source keys in every supplied pose; never infer omitted states."""
    if (not 0 <= seed_x < width or not 0 <= seed_y < height or
            len(seed_palette) != width * height):
        raise ValueError("invalid idle seed")
    manual = manual or {}
    if any(type(position) is not int or not 0 <= position < expected_poses
           for position in manual):
        raise ValueError("manual pose is outside expected survey")
    selected_index = seed_palette[seed_y * width + seed_x]
    if not selected_index:
        raise ValueError("idle seed is transparent")
    indices = ({selected_index} if palette_indices is None else set(palette_indices))
    if (selected_index not in indices or not indices or
            any(type(value) is not int or value <= 0 for value in indices)):
        raise ValueError("palette indices must contain the idle seed")
    def regions(palette: list[int]) -> list[set[Pixel]]:
        return (palette_components(palette, width, height, selected_index)
                if palette_indices is None else
                palette_union_components(palette, width, height, indices))
    idle_parts = regions(seed_palette)
    seed = next(part for part in idle_parts if (seed_x, seed_y) in part)
    cues = learn_neighbor_cues(seed_palette, width, height, seed,
                               (part for part in idle_parts if part is not seed),
                                   indices)
    selected_keys: set[Hashable] = set()
    selected_by_pose: list[set[Hashable]] = []
    other_keys: set[Hashable] = set()
    unresolved = []
    classified = absent = examined = 0
    for position, (palette, sources) in enumerate(observations):
        if len(palette) != width * height or len(sources) != width * height:
            raise ValueError("invalid pose observation dimensions")
        examined += 1
        parts = regions(palette)
        if position in manual and manual[position] is None:
            absent += 1
            selected_by_pose.append(set())
            for part in parts:
                for x, y in part:
                    key = sources[y * width + x]
                    if key is not None:
                        other_keys.add(key)
            continue
        if not parts:
            if position in manual:
                raise ValueError("manual selection has no matching color")
            absent += 1
            selected_by_pose.append(set())
            continue
        if position in manual:
            selection = manual[position]
            if (isinstance(selection, tuple) and len(selection) == 2 and
                    all(type(value) is int for value in selection)):
                coordinates = (selection,)
            elif (isinstance(selection, tuple) and len(selection) >= 2 and
                  all(isinstance(point, tuple) and len(point) == 2 and
                      all(type(value) is int for value in point)
                      for point in selection)):
                coordinates = selection
            else:
                raise ValueError("invalid manual selection coordinate")
            chosen_indices = []
            for coordinate in coordinates:
                chosen_index = next((index for index, part in enumerate(parts)
                                     if coordinate in part), None)
                if chosen_index is None:
                    raise ValueError("manual selection misses the target color")
                chosen_indices.append(chosen_index)
            if len(set(chosen_indices)) != len(chosen_indices):
                raise ValueError("manual selections name the same component")
            chosen = {id(parts[index]) for index in chosen_indices}
        elif palette == seed_palette:
            chosen = {id(part) for part in parts if (seed_x, seed_y) in part}
        else:
            match = match_component_by_cues(palette, width, height, parts, cues,
                                            min_score, min_margin)
            chosen = {id(match)} if match is not None else set()
        if not chosen:
            unresolved.append(position)
            selected_by_pose.append(set())
            continue
        classified += 1
        pose_keys: set[Hashable] = set()
        for part in parts:
            selected_part = id(part) in chosen
            target = selected_keys if selected_part else other_keys
            for x, y in part:
                key = sources[y * width + x]
                if key is None:
                    if selected_part:
                        raise ValueError("visible sector pixel has no supported source key")
                    continue
                target.add(key)
                if selected_part:
                    pose_keys.add(key)
        selected_by_pose.append(pose_keys)
    if expected_poses < examined:
        raise ValueError("observations exceed expected pose count")
    unreviewed = len(set(range(examined)) - manual.keys()) if reviewed_only else 0
    return SectorCoverage(cues, selected_keys, selected_by_pose,
                          selected_keys & other_keys,
                          classified, absent, unresolved, expected_poses - examined,
                          unreviewed, reviewed_only and unreviewed == 0)


def propagate_sector_keys(
    components: Iterable[Iterable[Hashable]],
    seeds: Mapping[str, Iterable[Hashable]],
) -> tuple[dict[str, set[Hashable]], set[Hashable], set[Hashable]]:
    """Group keys connected by same-color regions, flagging conflicting seeds."""
    parent: dict[Hashable, Hashable] = {}

    def root(key: Hashable) -> Hashable:
        if key not in parent:
            parent[key] = key
        while parent[key] != key:
            parent[key] = parent[parent[key]]
            key = parent[key]
        return key

    missing = object()
    for component in components:
        values = iter(component)
        first = next(values, missing)
        if first is missing:
            continue
        anchor = root(first)
        for key in values:
            other = root(key)
            if anchor != other:
                parent[other] = anchor

    labels: dict[Hashable, set[str]] = defaultdict(set)
    for sector, keys in seeds.items():
        for key in keys:
            labels[root(key)].add(sector)
    groups: dict[Hashable, set[Hashable]] = defaultdict(set)
    for key in parent:
        groups[root(key)].add(key)
    assigned = {sector: set() for sector in seeds}
    ambiguous: set[Hashable] = set()
    unmapped: set[Hashable] = set()
    for representative, keys in groups.items():
        sectors = labels[representative]
        if len(sectors) == 1:
            assigned[next(iter(sectors))].update(keys)
        elif sectors:
            ambiguous.update(keys)
        else:
            unmapped.update(keys)
    return assigned, ambiguous, unmapped
