# SPDX-License-Identifier: MIT
"""Deletes the test loop's and the run tools' old data under %LOCALAPPDATA%\\MEVR.

    python tools/prune-run-data.py [--apply] [--sessions-days 3] [--keep 20] [--media-days 7]  (media = snapshots)

Nothing else deleted them: in the week to 2026-11-23 the unattended runs left 584 session folders (156 GB) and C: went from
198 GB free to 15. The run tools (fake-headset-session.ps1, le2-halcyon-run/prep.ps1) call this with --apply before they
make a new session, so the data stays a few days deep.

What goes (without --apply it only lists):
  sessions\\<run>       a run's folder whose newest file is older than --sessions-days, except the newest --keep runs and
                        any run an open stretch names (sessions\\*-current.json: its backup is what restore.ps1 puts back)
  sessions\\<run>\\backup the copy of the game's folders in any other run once its newest file is --backup-hours old
                        (default 2): 1.2-1.6 GB a run, never read again once the stretch is restored
  snapshots             files (and folders) older than --media-days (never recordings: named ones are replay inputs;
                        never perf captures: small, and cited as measurements)

A folder's age is its newest file anywhere below it, so one a run still writes into is never old. Junctions and symlinks
are removed as links, never followed. Never touches saves, settings, calibration, the build cache, the scene tools' data
(scene-data: tools/scene_data.py) or anything else.
"""
import argparse
import json
import os
import shutil
import sys
import time
from concurrent.futures import ThreadPoolExecutor


def newest_and_size(path):
    newest, size = 0.0, 0
    stack = [path]
    while stack:
        p = stack.pop()
        try:
            with os.scandir(p) as it:
                for e in it:
                    try:
                        if e.is_junction() or e.is_symlink():
                            continue
                        if e.is_dir(follow_symlinks=False):
                            stack.append(e.path)
                        else:
                            st = e.stat(follow_symlinks=False)
                            size += st.st_size
                            newest = max(newest, st.st_mtime)
                    except OSError:
                        pass
        except OSError:
            pass
    return newest, size


def entry_info(e):
    try:
        if e.is_dir(follow_symlinks=False) and not e.is_junction():
            newest, size = newest_and_size(e.path)
            if newest == 0.0:  # an empty folder: its own time
                newest = e.stat(follow_symlinks=False).st_mtime
            return e.path, True, newest, size
        st = e.stat(follow_symlinks=False)
        return e.path, False, st.st_mtime, st.st_size
    except OSError:
        return e.path, False, time.time(), 0  # unreadable: treated as new, kept


def children(root):
    try:
        with os.scandir(root) as it:
            entries = list(it)
    except OSError:
        return []
    with ThreadPoolExecutor(32) as ex:
        return list(ex.map(entry_info, entries))


def remove(path):
    try:
        if os.path.isdir(path) and not os.path.islink(path) and not os.path.isjunction(path):
            shutil.rmtree(path)
        else:
            os.remove(path)
        return True
    except OSError:
        return False


def open_runs(sessions):
    """The session folders the open stretches (sessions\\*-current.json) name."""
    kept = set()
    for name in os.listdir(sessions) if os.path.isdir(sessions) else []:
        if not name.endswith("-current.json"):
            continue
        try:
            with open(os.path.join(sessions, name), encoding="utf-8-sig") as f:
                path = json.load(f).get("session")
            if path:
                kept.add(os.path.normcase(os.path.abspath(path)))
        except (OSError, ValueError, AttributeError):
            kept.add("*")  # an open stretch we cannot read: keep every run
    return kept


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--apply", action="store_true", help="delete (else only list)")
    ap.add_argument("--sessions-days", type=float, default=3)
    ap.add_argument("--keep", type=int, default=20, help="the newest runs always kept")
    ap.add_argument("--media-days", type=float, default=7)
    ap.add_argument("--backup-hours", type=float, default=2, help="a closed run's backup folder goes after this")
    ap.add_argument("--root", default=os.path.join(os.environ.get("LOCALAPPDATA", ""), "MEVR"))
    a = ap.parse_args()
    if not os.environ.get("LOCALAPPDATA") and a.root == "MEVR":
        sys.exit("no LOCALAPPDATA")

    now = time.time()
    doomed = []

    sessions = os.path.join(a.root, "sessions")
    protect = open_runs(sessions)
    if "*" not in protect:
        runs = sorted((r for r in children(sessions) if r[1]), key=lambda r: r[2], reverse=True)
        for i, (path, _, newest, size) in enumerate(runs):
            if i < a.keep or newest > now - a.sessions_days * 86400:
                continue
            if os.path.normcase(os.path.abspath(path)) in protect:
                continue
            doomed.append((path, size))
        # A closed run's backup (a copy of the game's Win64 and ASI folders, 1.2-1.6 GB) is dead weight: restore.ps1
        # only ever puts back the open stretch's. 108 runs in 3 days kept 129 GB of them (2026-12-03), so they go after
        # --backup-hours whatever the run's age; the run's logs and evidence stay for --sessions-days.
        doomed_runs = {p for p, _ in doomed}
        for path, _, newest, _ in runs:
            backup = os.path.join(path, "backup")
            if path in doomed_runs or not os.path.isdir(backup):
                continue
            if os.path.normcase(os.path.abspath(path)) in protect or newest > now - a.backup_hours * 3600:
                continue
            doomed.append((backup, newest_and_size(backup)[1]))
    else:
        print("prune: an open stretch could not be read: no run folder deleted")

    # Not recordings (small; named ones are the replays scripts reuse, ads-rifle-30s-h0.mevrrec) nor perf captures
    # (small; research notes cite them as measurements).
    for name in ("snapshots",):
        for path, _, newest, size in children(os.path.join(a.root, name)):
            if newest < now - a.media_days * 86400:
                doomed.append((path, size))

    total = sum(s for _, s in doomed)
    print(f"prune: {len(doomed)} old entries, {total / 2**30:.1f} GB under {a.root}"
          + ("" if a.apply else " (listing only: --apply deletes)"))
    if not a.apply:
        for path, size in doomed[:50]:
            print(f"  {size / 2**30:6.2f} GB  {path}")
        return
    with ThreadPoolExecutor(16) as ex:
        failed = [p for p, ok in zip([p for p, _ in doomed], ex.map(remove, [p for p, _ in doomed])) if not ok]
    print(f"prune: deleted {len(doomed) - len(failed)}" + (f", {len(failed)} could not be" if failed else ""))


if __name__ == "__main__":
    main()
