"""Audit private semantic part labels against every visible pose component.

The labels and inventory contain ROM-derived references and must stay under an
ignored build-* directory or outside the repository. A complete result also
requires resolving poses that retain earlier OBJ graphics; an unlabeled or
conflicting component cannot be silently converted to a runtime color rule.
"""

from __future__ import annotations

import argparse
from collections import Counter
from copy import deepcopy
import json
from pathlib import Path

from character_frames import ensure_private_output


def assignment_template(inventory: dict) -> dict:
    if inventory.get("format") != 1 or not isinstance(inventory.get("poses"), list):
        raise ValueError("invalid private part inventory")
    return {"format": 1, "rom_sha256": inventory["rom_sha256"],
            "type": inventory["type"], "form": inventory["form"],
            "parts": [],
            "poses": [{"animation": pose["animation"], "frame": pose["frame"],
                       "graphic_pair": pose["graphic_pair"],
                       "descriptor_offset": pose["descriptor_offset"],
                       "labels": {}}
                      for pose in inventory["poses"]]}


def audit_assignments(inventory: dict, assignments: dict) -> dict[str, int | bool]:
    if (inventory.get("format") != 1 or assignments.get("format") != 1 or
            any(inventory.get(key) != assignments.get(key)
                for key in ("rom_sha256", "type", "form"))):
        raise ValueError("part assignments do not match the private inventory")
    parts = assignments.get("parts")
    if (not isinstance(parts, list) or any(not isinstance(name, str) or not name
                                          for name in parts) or len(parts) != len(set(parts))):
        raise ValueError("invalid semantic part names")
    source_owners: dict[tuple[str, int, bool], str] = {}
    conflicts = set()
    poses = inventory.get("poses")
    labeled_poses = assignments.get("poses")
    if (not isinstance(poses, list) or not isinstance(labeled_poses, list) or
            len(poses) != len(labeled_poses)):
        raise ValueError("part assignments omit animation poses")
    report: dict[str, int | bool] = {
        "poses": len(poses), "needs_prior_animation": 0,
        "components": 0, "labeled_components": 0,
        "visible_pixels": 0, "labeled_pixels": 0,
        "unsupported_pixels": 0,
        "conflicting_source_keys": 0, "complete": False}
    for pose, labeled in zip(poses, labeled_poses):
        if any(pose.get(key) != labeled.get(key)
               for key in ("animation", "frame", "graphic_pair", "descriptor_offset")):
            raise ValueError("part assignment pose differs from inventory")
        labels = labeled.get("labels")
        if not isinstance(labels, dict):
            raise ValueError("part labels must be an object")
        if pose.get("status") == "needs_prior_animation":
            if labels:
                raise ValueError("cannot label a pose with unknown prior graphics")
            report["needs_prior_animation"] += 1
            continue
        if pose.get("status") != "rendered":
            raise ValueError("unknown inventory pose status")
        components = pose.get("components")
        if not isinstance(components, list):
            raise ValueError("rendered pose lacks components")
        known_ids = {str(component["id"]) for component in components}
        if any(key not in known_ids or value not in parts for key, value in labels.items()):
            raise ValueError("part label names an unknown component or part")
        for component in components:
            area = component["area"]
            report["components"] += 1
            report["visible_pixels"] += area
            report["unsupported_pixels"] += component.get("unsupported_pixels", 0)
            owner = labels.get(str(component["id"]))
            if owner is None:
                continue
            report["labeled_components"] += 1
            report["labeled_pixels"] += area
            for key in component["source_keys"]:
                source = tuple(key)
                previous = source_owners.setdefault(source, owner)
                if previous != owner:
                    conflicts.add(source)
    report["conflicting_source_keys"] = len(conflicts)
    report["complete"] = bool(parts) and not conflicts and not report["needs_prior_animation"] and not report["unsupported_pixels"] and (
        report["labeled_components"] == report["components"])
    return report


def observed_part_coverage(inventory: dict, assignments: dict,
                           graph: dict, part_name: str) -> dict[str, int]:
    """Measure one verified part on animations seen in a private replay.

    An observed animation index does not prove that every frame in its script
    played. Reuse is checked across every reconstructible pose, including those
    outside the replay. Inherited states remain explicitly unverified.
    """
    audit_assignments(inventory, assignments)
    if (part_name not in assignments["parts"] or
            graph.get("rom_sha256") != inventory["rom_sha256"] or
            graph.get("form_type") != inventory["type"]):
        raise ValueError("part or replay does not match inventory")
    animations = graph.get("observed_animations")
    known = {pose["animation"] for pose in inventory["poses"]}
    if (not isinstance(animations, list) or not animations or
            any(type(index) is not int or index not in known for index in animations) or
            len(set(animations)) != len(animations)):
        raise ValueError("invalid observed animation indices")
    observed = set(animations)
    selected_keys = set()
    references = labeled_references = dependent = labeled_components = labeled_pixels = 0
    for pose, labeled in zip(inventory["poses"], assignments["poses"]):
        if pose["animation"] not in observed:
            continue
        references += 1
        if pose["status"] == "needs_prior_animation":
            dependent += 1
            continue
        has_part = False
        for component in pose["components"]:
            if labeled["labels"].get(str(component["id"])) != part_name:
                continue
            has_part = True
            labeled_components += 1
            labeled_pixels += component["area"]
            selected_keys.update(tuple(key) for key in component["source_keys"])
        labeled_references += has_part
    colliding_uses = 0
    for pose, labeled in zip(inventory["poses"], assignments["poses"]):
        if pose["status"] != "rendered":
            continue
        for component in pose["components"]:
            if (labeled["labels"].get(str(component["id"])) != part_name and
                    any(tuple(key) in selected_keys for key in component["source_keys"])):
                colliding_uses += 1
    return {"observed_animations": len(observed),
            "pose_references_in_observed_animations": references,
            "references_with_part_label": labeled_references,
            "rendered_references_without_part_label": references - dependent - labeled_references,
            "inherited_references_without_pixels": dependent,
            "labeled_components": labeled_components,
            "labeled_pixels": labeled_pixels,
            "distinct_source_keys": len(selected_keys),
            "colliding_uses_in_rendered_catalog": colliding_uses}


def seed_part_from_section(inventory: dict, assignments: dict,
                           section: dict, part_name: str) -> tuple[dict, dict[str, int]]:
    """Assign whole atomic components supported by a private section survey."""
    if (not part_name or any(inventory.get(key) != section.get(key)
                             for key in ("rom_sha256", "type", "form")) or
            len(inventory.get("poses", [])) != len(section.get("poses", []))):
        raise ValueError("section survey does not match part inventory")
    audit_assignments(inventory, assignments)
    result = deepcopy(assignments)
    if part_name not in result["parts"]:
        result["parts"].append(part_name)
    stats = {"labeled_components": 0, "partial_components": 0,
             "conflicting_labels": 0, "selected_keys_unmatched": 0}
    for pose, selected_pose, labeled_pose in zip(
            inventory["poses"], section["poses"], result["poses"]):
        if any(pose.get(key) != selected_pose.get(key)
               for key in ("animation", "frame", "graphic_pair", "descriptor_offset")):
            raise ValueError("section pose does not match part inventory")
        if pose["status"] != "rendered":
            continue
        desired = {tuple(key) for key in selected_pose.get("source_keys", [])}
        matched = set()
        for component in pose["components"]:
            keys = {tuple(key) for key in component["source_keys"]}
            overlap = keys & desired
            if not overlap:
                continue
            if overlap != keys:
                stats["partial_components"] += 1
                continue
            label = labeled_pose["labels"].get(str(component["id"]))
            if label is not None and label != part_name:
                stats["conflicting_labels"] += 1
                continue
            labeled_pose["labels"][str(component["id"])] = part_name
            matched.update(keys)
            stats["labeled_components"] += 1
        stats["selected_keys_unmatched"] += len(desired - matched)
    return result, stats


def propose_exact_source_labels(inventory: dict, assignments: dict) -> tuple[dict, dict]:
    """Suggest labels for whole atoms with identical, unambiguous tile pixels.

    Proposals stay separate from verified labels. Reuse of one source pixel by
    multiple visible components in any pose makes that pixel unsafe as evidence.
    """
    report = audit_assignments(inventory, assignments)
    if report["conflicting_source_keys"]:
        raise ValueError("verified part labels conflict on source pixels")
    owners = {}
    shared_keys = set()
    for pose, labeled in zip(inventory["poses"], assignments["poses"]):
        if pose["status"] != "rendered":
            continue
        counts = Counter(tuple(key) for component in pose["components"]
                         for key in {tuple(value) for value in component["source_keys"]})
        shared_keys.update(key for key, count in counts.items() if count > 1)
        for component in pose["components"]:
            part = labeled["labels"].get(str(component["id"]))
            if part is not None:
                for key in component["source_keys"]:
                    owners[tuple(key)] = part
    stats = {"proposed_components": 0, "proposed_pixels": 0,
             "ambiguous_components": 0, "unresolved_components": 0,
             "shared_source_keys": len(shared_keys)}
    entries = []
    for pose, labeled in zip(inventory["poses"], assignments["poses"]):
        entry = {key: pose[key] for key in
                 ("animation", "frame", "graphic_pair", "descriptor_offset")}
        entry["labels"] = {}
        if pose["status"] == "rendered":
            for component in pose["components"]:
                if str(component["id"]) in labeled["labels"]:
                    continue
                keys = {tuple(key) for key in component["source_keys"]}
                if keys & shared_keys:
                    stats["ambiguous_components"] += 1
                    continue
                if not keys or any(key not in owners for key in keys):
                    stats["unresolved_components"] += 1
                    continue
                labels = {owners[key] for key in keys}
                if len(labels) != 1:
                    stats["ambiguous_components"] += 1
                    continue
                entry["labels"][str(component["id"])] = labels.pop()
                stats["proposed_components"] += 1
                stats["proposed_pixels"] += component["area"]
        entries.append(entry)
    return {"format": 1, "rom_sha256": inventory["rom_sha256"],
            "type": inventory["type"], "form": inventory["form"],
            "status": "unverified_proposals", "poses": entries}, stats


def _propose_matching_pose_labels(inventory: dict, assignments: dict,
                                  signature_field: str) -> tuple[dict, dict]:
    """Suggest labels from a full-pose signature and an exact atom mask."""
    audit_assignments(inventory, assignments)
    owners: dict[tuple[str, str], set[str]] = {}
    for pose, labeled in zip(inventory["poses"], assignments["poses"]):
        if pose["status"] != "rendered":
            continue
        signature = pose.get(signature_field)
        if not isinstance(signature, str) or len(signature) != 64:
            raise ValueError("inventory lacks full pose fingerprints")
        for component in pose["components"]:
            mask = component.get("mask_sha256")
            if not isinstance(mask, str) or len(mask) != 64:
                raise ValueError("inventory lacks exact component masks")
            part = labeled["labels"].get(str(component["id"]))
            if part is not None:
                owners.setdefault((signature, mask), set()).add(part)
    stats = {"proposed_components": 0, "proposed_pixels": 0,
             "ambiguous_components": 0, "unresolved_components": 0}
    entries = []
    for pose, labeled in zip(inventory["poses"], assignments["poses"]):
        entry = {key: pose[key] for key in
                 ("animation", "frame", "graphic_pair", "descriptor_offset")}
        entry["labels"] = {}
        if pose["status"] == "rendered":
            for component in pose["components"]:
                if str(component["id"]) in labeled["labels"]:
                    continue
                candidate = owners.get((pose[signature_field],
                                        component["mask_sha256"]), set())
                if len(candidate) == 1:
                    entry["labels"][str(component["id"])] = next(iter(candidate))
                    stats["proposed_components"] += 1
                    stats["proposed_pixels"] += component["area"]
                elif candidate:
                    stats["ambiguous_components"] += 1
                else:
                    stats["unresolved_components"] += 1
        entries.append(entry)
    return {"format": 1, "rom_sha256": inventory["rom_sha256"],
            "type": inventory["type"], "form": inventory["form"],
            "status": "unverified_proposals", "evidence": signature_field,
            "poses": entries}, stats


def propose_identical_pose_labels(inventory: dict, assignments: dict) -> tuple[dict, dict]:
    """Suggest labels only when whole RGBA poses and atom masks match."""
    return _propose_matching_pose_labels(inventory, assignments, "visual_sha256")


def propose_same_silhouette_labels(inventory: dict, assignments: dict) -> tuple[dict, dict]:
    """Suggest labels across shade changes with identical alpha and atom masks."""
    return _propose_matching_pose_labels(inventory, assignments, "silhouette_sha256")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--inventory", required=True, type=Path)
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument("--template-out", type=Path)
    action.add_argument("--assignments", type=Path)
    parser.add_argument("--proposals-out", type=Path,
                        help="write unverified exact-source suggestions privately")
    parser.add_argument("--pose-proposals-out", type=Path,
                        help="write unverified identical-pose suggestions privately")
    parser.add_argument("--silhouette-proposals-out", type=Path,
                        help="write unverified same-silhouette suggestions privately")
    parser.add_argument("--observed-graph", type=Path,
                        help="measure a named part on animations from a private trace")
    parser.add_argument("--part", help="part name for --observed-graph")
    args = parser.parse_args()
    if bool(args.observed_graph) != bool(args.part):
        parser.error("--observed-graph and --part must be supplied together")
    if (args.proposals_out or args.pose_proposals_out or
            args.silhouette_proposals_out or args.observed_graph) and not args.assignments:
        parser.error("part analysis requires --assignments")
    inventory = json.loads(args.inventory.read_text(encoding="utf-8"))
    if args.template_out:
        ensure_private_output(args.template_out)
        if args.template_out.exists():
            parser.error("assignment template output already exists")
        result = assignment_template(inventory)
        args.template_out.parent.mkdir(parents=True, exist_ok=True)
        args.template_out.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
        print(f"private assignment template: {args.template_out}")
    else:
        assignments = json.loads(args.assignments.read_text(encoding="utf-8"))
        print(audit_assignments(inventory, assignments))
        if args.observed_graph:
            graph = json.loads(args.observed_graph.read_text(encoding="utf-8"))
            print(observed_part_coverage(inventory, assignments, graph, args.part))
        if args.proposals_out:
            ensure_private_output(args.proposals_out)
            if args.proposals_out.exists():
                parser.error("proposal output already exists")
            proposals, stats = propose_exact_source_labels(inventory, assignments)
            args.proposals_out.parent.mkdir(parents=True, exist_ok=True)
            args.proposals_out.write_text(json.dumps(proposals, indent=2) + "\n",
                                          encoding="utf-8")
            print(f"private unverified proposals: {args.proposals_out}")
            print(stats)
        if args.pose_proposals_out:
            ensure_private_output(args.pose_proposals_out)
            if args.pose_proposals_out.exists():
                parser.error("pose proposal output already exists")
            proposals, stats = propose_identical_pose_labels(inventory, assignments)
            args.pose_proposals_out.parent.mkdir(parents=True, exist_ok=True)
            args.pose_proposals_out.write_text(json.dumps(proposals, indent=2) + "\n",
                                               encoding="utf-8")
            print(f"private unverified pose proposals: {args.pose_proposals_out}")
            print(stats)
        if args.silhouette_proposals_out:
            ensure_private_output(args.silhouette_proposals_out)
            if args.silhouette_proposals_out.exists():
                parser.error("silhouette proposal output already exists")
            proposals, stats = propose_same_silhouette_labels(inventory, assignments)
            args.silhouette_proposals_out.parent.mkdir(parents=True, exist_ok=True)
            args.silhouette_proposals_out.write_text(
                json.dumps(proposals, indent=2) + "\n", encoding="utf-8")
            print(f"private unverified silhouette proposals: {args.silhouette_proposals_out}")
            print(stats)


if __name__ == "__main__":
    main()
