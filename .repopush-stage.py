#!/usr/bin/env python3
"""Stage CS_MODS as ordinary source while preserving its independent repository."""
import os
from pathlib import Path
import subprocess


def run(*args, data=None, allowed=(0,)):
    result = subprocess.run(["git", "-C", str(root), *args], input=data,
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode not in allowed:
        raise SystemExit(result.stderr.decode(errors="replace"))
    return result.stdout


root = Path(subprocess.check_output(["git", "rev-parse", "--show-toplevel"],
                                   text=True).strip())
project = root / "CS_MODS"
if not (project / ".git").exists():
    run("add", ".")
else:
    # Remove only a staged repository pointer, never the nested working tree.
    for entry in run("ls-files", "--stage", "-z", "--", "CS_MODS").split(b"\0"):
        if entry and entry.startswith(b"160000 ") and entry.split(b"\t", 1)[1] == b"CS_MODS":
            run("update-index", "--force-remove", "--", "CS_MODS")

    run("add", "--all", "--", ".", ":(top,exclude)CS_MODS")
    tracked = set(run("ls-files", "--cached", "-z", "--", "CS_MODS").split(b"\0")) - {b""}
    candidates = set()
    for directory, dirs, files in os.walk(project, followlinks=False):
        dirs[:] = [name for name in dirs if name != ".git"]
        for name in list(dirs):
            path = Path(directory) / name
            if path.is_symlink():
                candidates.add(os.fsencode(path.relative_to(root)))
                dirs.remove(name)
        for name in files:
            if name != ".git":
                candidates.add(os.fsencode((Path(directory) / name).relative_to(root)))

    ignored = set()
    if candidates:
        ignored = set(run("check-ignore", "--no-index", "--stdin", "-z",
                          data=b"\0".join(sorted(candidates)) + b"\0",
                          allowed=(0, 1)).split(b"\0")) - {b""}
    # Include tracked deletions and edits even if a newer ignore rule matches them.
    paths = sorted(tracked | (candidates - ignored))
    if paths:
        # git add still treats the containing directory as an embedded repository,
        # even with individual pathspecs. Stage the filtered literal files directly.
        run("update-index", "--add", "--remove", "-z", "--stdin",
            data=b"\0".join(paths) + b"\0")
    entries = run("ls-files", "--stage", "-z", "--", "CS_MODS")
    if any(entry.startswith(b"160000 ") for entry in entries.split(b"\0")):
        raise SystemExit("Refusing to commit CS_MODS as a repository pointer.")
