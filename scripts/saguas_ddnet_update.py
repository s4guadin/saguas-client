#!/usr/bin/env python3
"""Brings a new DDNet version into the SAGUAS Client and commits the result.

	python scripts/saguas_ddnet_update.py 20.4

Both DDNet tags, the current one and the new one, have to be fetched. Nothing is
changed if somebody has to look at the merge. The reasons are printed and the
exit code is 3.
"""

import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
VERSION_FILE = ROOT / "src/game/version.h"
NEEDS_HELP = 3


def git(*args, **kwargs):
	return subprocess.run(["git", *args], cwd=ROOT, check=True, capture_output=True, text=True, encoding="utf-8", **kwargs).stdout.strip()


def current_ddnet():
	return re.search(r"#define GAME_RELEASE_VERSION_INTERNAL (\S+)", VERSION_FILE.read_text(encoding="utf-8")).group(1)


def without_github(tag):
	"""A commit with the files of the tag, except for .github, which is not ours to follow."""
	with tempfile.TemporaryDirectory() as folder:
		env = {**os.environ, "GIT_INDEX_FILE": str(Path(folder) / "index")}
		git("read-tree", f"refs/tags/{tag}", env=env)
		git("rm", "-r", "-q", "--cached", "--ignore-unmatch", ".github", env=env)
		tree = git("write-tree", env=env)
	return git("commit-tree", tree, "-m", f"DDNet {tag}")


def replace(path, pattern, new):
	with open(path, encoding="utf-8", newline="") as file:
		text = file.read()
	text, count = re.subn(pattern, new, text, count=1)
	if count != 1:
		sys.exit(f"{path}: nothing to replace")
	with open(path, "w", encoding="utf-8", newline="") as file:
		file.write(text)


def main():
	new, old = sys.argv[1], current_ddnet()
	if new == old:
		sys.exit(f"already on DDNet {new}")
	if git("status", "--porcelain", "--untracked-files=no"):
		sys.exit("there are uncommitted changes")

	merge = subprocess.run(["git", "merge-tree", "--write-tree", "--name-only", "--no-messages", f"--merge-base={without_github(old)}", "HEAD", without_github(new)], cwd=ROOT, capture_output=True, text=True, encoding="utf-8")
	if merge.returncode not in (0, 1):
		sys.exit(merge.stderr)
	tree, *conflicts = merge.stdout.split()
	problems = [f"changed by both: {path}" for path in conflicts]
	# The clients only get the DLLs that are part of the release.
	if git("rev-parse", f"refs/tags/{old}:ddnet-libs") != git("rev-parse", f"refs/tags/{new}:ddnet-libs"):
		problems.append("DDNet has new libraries (ddnet-libs), the DLLs may have to be part of the release")
	if problems:
		print("\n".join(problems))
		sys.exit(NEEDS_HELP)

	git("read-tree", "-m", "-u", "HEAD", tree)
	major, minor = re.search(r'#define SAGUAS_VERSION "(\d+)\.(\d+)\.\d+"', VERSION_FILE.read_text(encoding="utf-8")).groups()
	version = f"{major}.{int(minor) + 1}.0"
	replace(VERSION_FILE, r'#define SAGUAS_VERSION "[^"]+"', f'#define SAGUAS_VERSION "{version}"')
	replace(ROOT / "SAGUAS.md", r"sobre o DDNet \d+(\.\d+)+", f"sobre o DDNet {new}")
	replace(ROOT / "README.md", r"Base: DDNet \d+(\.\d+)+( \(`\w+`\))?", f"Base: DDNet {new}")
	git("commit", "-q", "-a", "-m", f"Update to DDNet {new} and raise the version to {version}")
	print(version)


if __name__ == "__main__":
	main()
