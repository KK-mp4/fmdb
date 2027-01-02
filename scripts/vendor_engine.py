"""Stage a Dryhb engine upgrade, leaving the current engine untouched until reviewed.

Example: python scripts/vendor_engine.py dryhb-1.12.2 --ref <commit>
Review .cache/engine-updates/<engine>, replace its upstream/ and lockfile together,
then run check_engines.py and cargo test before resyncing the catalog.
"""
import argparse
import concurrent.futures
import hashlib
import json
from pathlib import Path
import urllib.parse
from vendor_simulator import fetch

ROOT = Path(__file__).resolve().parent.parent
REPO = "Dryhb/Lean-MineCraft-Model"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("engine", choices=["dryhb-b1.7.3", "dryhb-1.5", "dryhb-1.8.9", "dryhb-1.12.2", "dryhb-1.15.2", "dryhb-26.3"])
    parser.add_argument("--ref", required=True)
    args = parser.parse_args()
    current = ROOT / "vendor" / "engines" / args.engine
    lock = json.loads((current / "upstream.lock.json").read_text(encoding="utf-8"))
    reference = urllib.parse.quote(args.ref, safe="")
    commit = json.loads(fetch(f"https://api.github.com/repos/{REPO}/commits/{reference}"))["sha"]
    output = ROOT / ".cache" / "engine-updates" / args.engine
    # Refuse to mix two staged versions; no automatic deletion of previous work.
    output.mkdir(parents=True, exist_ok=False)

    def download(name):
        source = name if name in ["LICENSE", "NOTICE.md"] else f"{lock['source_directory']}/{name}"
        source = lock.get("source_paths", {}).get(name, source)
        data = fetch(f"https://raw.githubusercontent.com/{REPO}/{commit}/" + urllib.parse.quote(source))
        path = output / "upstream" / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        return name, hashlib.sha256(data).hexdigest()

    with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
        files = dict(pool.map(download, lock["files"]))
    lock.update(commit=commit, files=dict(sorted(files.items())))
    (output / "upstream.lock.json").write_text(json.dumps(lock, indent=2) + "\n", encoding="utf-8")
    print(f"Staged {args.engine} at {commit} in {output}; review before replacing the vendored sources.")


if __name__ == "__main__":
    main()
