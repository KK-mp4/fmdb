"""Check all vendored engines against their immutable source manifests (offline)."""
import hashlib
import json
from pathlib import Path

engines = Path(__file__).resolve().parent.parent / "vendor" / "engines"
for directory in sorted(engines.iterdir()):
    if not directory.is_dir():
        continue
    upstream = (directory / "upstream").resolve()
    lock = json.loads((directory / "upstream.lock.json").read_text(encoding="utf-8"))
    expected = lock["files"]
    actual = {p.relative_to(upstream).as_posix() for p in upstream.rglob("*") if p.is_file()}
    if actual != set(expected):
        raise SystemExit(f"{directory.name}: missing={set(expected)-actual}, extra={actual-set(expected)}")
    for name, digest in expected.items():
        path = upstream / name
        if path.is_symlink() or not path.resolve().is_relative_to(upstream):
            raise SystemExit(f"Unsafe engine path: {name}")
        if hashlib.sha256(path.read_bytes()).hexdigest() != digest:
            raise SystemExit(f"{directory.name}: checksum mismatch: {name}")
    print(f"{directory.name}: verified {len(expected)} upstream files at {lock['commit']}")
