"""Create and verify the requested final diagnostic ZIP."""
from __future__ import annotations

import json
import shutil
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "Smart_Belgrade_FINAL_DIAGNOSTICS"
TARGET = ROOT.parent / "Smart_Belgrade_FINAL_DIAGNOSTICS.zip"
REQUIRED = [f"{index:02d}_{name}" for index, name in (
    (1, "EXECUTIVE_SUMMARY.md"), (2, "ALL_ISSUES.md"),
    (3, "TRAFFIC_LIGHTS_AND_REALISM.md"), (4, "CONGESTION_VALIDATION.md"),
    (5, "TOURIST_ROUTING_VALIDATION.md"), (6, "HPC_READINESS.md"),
    (7, "TEST_MANIFEST.csv"), (8, "TEST_RESULTS.csv"),
    (9, "REPRODUCTION_GUIDE.md"), (10, "MINIMUM_FIX_PLAN.md"))]


def main() -> None:
    source_resolved = SOURCE.resolve()
    if source_resolved.parent != ROOT.resolve() or source_resolved.name != "Smart_Belgrade_FINAL_DIAGNOSTICS":
        raise RuntimeError("unexpected diagnostic source path")
    shutil.copy2(__file__, SOURCE / "evidence" / Path(__file__).name)
    if TARGET.exists():
        TARGET.unlink()
    with zipfile.ZipFile(TARGET, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for path in sorted(SOURCE.rglob("*")):
            if path.is_file():
                archive.write(path, Path(SOURCE.name) / path.relative_to(SOURCE))
    with zipfile.ZipFile(TARGET, "r") as archive:
        bad = archive.testzip()
        names = set(archive.namelist())
        missing = [name for name in REQUIRED if f"{SOURCE.name}/{name}" not in names]
        has_evidence = any(name.startswith(f"{SOURCE.name}/evidence/") for name in names)
        result = {"zip": str(TARGET), "bytes": TARGET.stat().st_size, "entries": len(names),
                  "bad_entry": bad, "missing_required": missing, "has_evidence": has_evidence}
        print(json.dumps(result, indent=2))
        if bad or missing or not has_evidence:
            raise RuntimeError("ZIP verification failed")


if __name__ == "__main__":
    main()
