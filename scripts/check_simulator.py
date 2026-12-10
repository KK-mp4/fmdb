"""Verify that the vendored simulator exactly matches its committed lockfile."""
import hashlib
import json
from pathlib import Path

root = Path(__file__).resolve().parent.parent / "vendor" / "engines" / "xcom-1.12.2"
upstream = (root / "upstream").resolve()
lock = json.loads((root / "upstream.lock.json").read_text(encoding="utf-8"))
expected = lock["files"]
actual = {path.relative_to(upstream).as_posix() for path in upstream.rglob("*") if path.is_file()}
if actual != set(expected):
    raise SystemExit(f"Simulator file list differs: missing={set(expected)-actual}, extra={actual-set(expected)}")
for name, digest in expected.items():
    file = upstream / name
    if file.is_symlink() or not file.resolve().is_relative_to(upstream):
        raise SystemExit(f"Unsafe simulator path: {name}")
    if hashlib.sha256(file.read_bytes()).hexdigest() != digest:
        raise SystemExit(f"Simulator checksum mismatch: {name}")
print(f"Verified {len(expected)} upstream files at {lock['commit']}")
