"""Fetch only the upstream simulator sources, resolving a ref once to an immutable commit."""
import argparse
import concurrent.futures
import hashlib
import json
from pathlib import Path
import urllib.request

ROOT = Path(__file__).resolve().parent.parent
REPO = "X-com/slimestone-AI"

def fetch(url):
    req = urllib.request.Request(url, headers={"User-Agent": "fmdb-vendor/0.1"})
    with urllib.request.urlopen(req, timeout=60) as response:
        return response.read()

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--ref", default="main")
    parser.add_argument("--output", type=Path, default=ROOT / "vendor" / "engines" / "xcom-1.12.2" / "upstream")
    args = parser.parse_args()
    commit = json.loads(fetch(f"https://api.github.com/repos/{REPO}/commits/{args.ref}"))["sha"]
    tree = json.loads(fetch(f"https://api.github.com/repos/{REPO}/git/trees/{commit}?recursive=1"))
    paths = [entry["path"] for entry in tree["tree"] if entry["type"] == "blob" and (
        entry["path"].startswith("cpp simulator/src/") and entry["path"].endswith((".cpp", ".h"))
        or entry["path"] in ["cpp simulator/README.md", "cpp simulator/VERIFICATION.md", "cpp simulator/CMakeLists.txt", "LICENSE"])]
    def download(path):
        url = f"https://raw.githubusercontent.com/{REPO}/{commit}/" + urllib.parse.quote(path)
        return path, fetch(url)
    records = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
        for path, data in pool.map(download, paths):
            relative = path.removeprefix("cpp simulator/")
            destination = args.output / relative
            destination.parent.mkdir(parents=True, exist_ok=True)
            destination.write_bytes(data)
            records[relative] = hashlib.sha256(data).hexdigest()
    manifest = {"repository": f"https://github.com/{REPO}", "commit": commit, "files": dict(sorted(records.items()))}
    args.output.parent.mkdir(parents=True, exist_ok=True)
    (args.output.parent / "upstream.lock.json").write_bytes((json.dumps(manifest, indent=2) + "\n").encode("utf-8"))
    print(f"Vendored {len(records)} simulator files at {commit}")

if __name__ == "__main__":
    main()
