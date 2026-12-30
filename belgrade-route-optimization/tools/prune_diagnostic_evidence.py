"""Replace very large reproducible CSVs with samples and a hash manifest."""
from __future__ import annotations

import csv
import hashlib
import shutil
from collections import deque
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
EV = ROOT / "Smart_Belgrade_FINAL_DIAGNOSTICS" / "evidence"
NAMES = ("tourist_shortest_4000", "tourist_aware_4000",
         "tourist_shortest_6000", "tourist_aware_6000")


def main() -> None:
    manifest = []
    for name in NAMES:
        source = EV / "runs" / name / "congestion_snapshots.csv"
        digest = hashlib.sha256(source.read_bytes()).hexdigest()
        first, last = [], deque(maxlen=250)
        total = 0
        with source.open(encoding="utf-8", newline="") as handle:
            reader = csv.reader(handle)
            header = next(reader)
            for row in reader:
                total += 1
                if len(first) < 250:
                    first.append(row)
                last.append(row)
        sample = EV / "runs" / name / "congestion_snapshots_SAMPLE.csv"
        with sample.open("w", encoding="utf-8", newline="") as handle:
            writer = csv.writer(handle); writer.writerow(header)
            writer.writerows(first)
            if total > 500:
                writer.writerow(["# omitted middle rows; see omitted_large_run_artifacts.csv"])
            writer.writerows(last)
        manifest.append({"scenario": name, "original_project_relative_path": source.relative_to(ROOT),
                         "bytes": source.stat().st_size, "data_rows": total, "sha256": digest,
                         "included_sample": sample.relative_to(ROOT),
                         "reproduction_config": (EV / "configs" / f"{name}.yaml").relative_to(ROOT)})
        source.unlink()
    with (EV / "omitted_large_run_artifacts.csv").open("w", encoding="utf-8", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=list(manifest[0])); writer.writeheader(); writer.writerows(manifest)
    shutil.copy2(ROOT / "tools" / "prune_diagnostic_evidence.py", EV / "prune_diagnostic_evidence.py")


if __name__ == "__main__":
    main()
