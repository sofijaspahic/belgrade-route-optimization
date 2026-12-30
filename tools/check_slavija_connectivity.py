"""Diagnostic-only probe for pedestrian graph connectivity around Slavija."""
from __future__ import annotations

import csv
import math
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
NETWORK = ROOT / "data" / "belgrade"
OUT = ROOT / "Smart_Belgrade_FINAL_DIAGNOSTICS" / "evidence"
SLAVIJA = (44.8024648, 20.4659312)
SAVA_NODE = 549407


def main() -> None:
    coords = []
    with (NETWORK / "nodes.csv").open(encoding="utf-8", newline="") as source:
        for row in csv.DictReader(source):
            node = int(row["id"])
            while len(coords) <= node:
                coords.append(None)
            coords[node] = (float(row["lat"]), float(row["lon"]))
    foot = bytearray(len(coords))
    with (NETWORK / "roads.csv").open(encoding="utf-8", newline="") as source:
        for row in csv.DictReader(source):
            if int(row["modes"]) & 4:
                foot[int(row["u"])] = 1
                foot[int(row["v"])] = 1
    candidates = []
    for node, point in enumerate(coords):
        if point is None or not foot[node]:
            continue
        dy = (point[0] - SLAVIJA[0]) * 111_320
        dx = (point[1] - SLAVIJA[1]) * 111_320 * math.cos(math.radians(SLAVIJA[0]))
        candidates.append((math.hypot(dx, dy), node, point[0], point[1]))
    candidates.sort()
    evidence = []
    for distance, node, lat, lon in candidates[:20]:
        command = [str(ROOT / "bin" / "route_probe.exe"), str(NETWORK), str(node),
                   str(SAVA_NODE), "pedestrian", "distance"]
        process = subprocess.run(command, cwd=ROOT, text=True, encoding="utf-8", errors="replace",
                                 capture_output=True, timeout=90)
        found = "found=1" in process.stdout
        evidence.append({"rank": len(evidence) + 1, "node_id": node, "distance_m": distance,
                         "lat": lat, "lon": lon, "route_to_saint_sava_found": int(found),
                         "probe_exit": process.returncode,
                         "probe_summary": process.stdout.strip().splitlines()[-1] if process.stdout.strip() else process.stderr.strip()})
        if found and len(evidence) >= 8:
            break
    with (OUT / "slavija_connectivity_candidates.csv").open("w", encoding="utf-8", newline="") as target:
        writer = csv.DictWriter(target, fieldnames=list(evidence[0]))
        writer.writeheader(); writer.writerows(evidence)
    print("checked", len(evidence), "candidates; connected", sum(int(r["route_to_saint_sava_found"]) for r in evidence))


if __name__ == "__main__":
    main()
