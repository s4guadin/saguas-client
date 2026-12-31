#!/usr/bin/env python3
"""Collects the files of a SAGUAS Client release and writes the update.json that
the clients read to update themselves.

	python scripts/saguas_release.py build/DDNet.exe out_folder

Everything in the folder has to be uploaded to the GitHub release "v<version>".
"""

import hashlib
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
# The oldest DDNet version that installed clients can have the data of. Do not raise
# it with DDNet updates, the clients would miss the data files that DDNet changed.
DDNET_TAG = "20.2.1"


def main():
	exe, out = Path(sys.argv[1]), Path(sys.argv[2])
	version = re.search(r'#define SAGUAS_VERSION "(\d+\.\d+\.\d+)"', (ROOT / "src/game/version.h").read_text(encoding="utf-8")).group(1)
	if version.encode() + b"\0" not in exe.read_bytes():
		sys.exit(f"{exe} was not built as version {version}")
	if out.exists() and any(out.iterdir()):
		sys.exit(f"{out} is not empty")
	out.mkdir(parents=True, exist_ok=True)

	# Data files that are different from the DDNet version this client is based on.
	changed = subprocess.run(["git", "diff", "--name-only", "--diff-filter=AM", DDNET_TAG, "--", "data"], cwd=ROOT, check=True, capture_output=True, text=True).stdout.split("\n")
	files = [("DDNet.exe", exe)] + [(path, ROOT / path) for path in changed if path]
	entries = []
	for path, source in files:
		name = Path(path).name
		if any(entry["name"] == name for entry in entries):
			sys.exit(f"two files are called {name}")
		shutil.copyfile(source, out / name)
		content = (out / name).read_bytes()
		entries.append({"path": path, "name": name, "sha256": hashlib.sha256(content).hexdigest(), "size": len(content)})
	(out / "update.json").write_text(json.dumps({"version": version, "files": entries}, indent="\t") + "\n", encoding="utf-8")
	print(f"{version}: {len(entries)} files in {out}")


if __name__ == "__main__":
	main()
