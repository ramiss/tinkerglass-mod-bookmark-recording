#!/usr/bin/env python3
"""Match Bookmark Recording's bookmarks to the O4 air unit's video files.

    python match_airunit.py <bookmarks.csv> <air unit card or folder> [-o out.csv] [--clock-offset S]

The O4 air unit names a recording after the time it began, by its own clock:
DJI_<YYYYMMDDhhmmss>_<nnnn>_D.MP4 (folder, number and suffix vary with its settings). For each
bookmark this picks the newest air-unit file that began at or before the bookmark and adds its
name and the bookmark's place in it, so no sequence number has to be guessed. With ffprobe on
the PATH, a place past the end of that file is reported as "not in a file" (the air unit was
not recording then).

The air unit's clock is not the goggles': on an O4 Pro with Goggles 3 it ran 0 to 7 s behind,
the same for a whole power-on, and the two recordings start and stop together (their lengths
agree within 0.3 s). So the place in the file is the mod's own bookmarked_at (the time into the
recording, measured on the goggles) and not the bookmark's time less the file's name, which
would be off by the clock difference; airunit_clock_behind shows that difference.

--clock-offset adds S seconds to the bookmarks' times first, should the air unit's clock differ.
Writes <bookmarks>_airunit.csv unless -o is given. Names that carry no time are listed, so new
naming schemes can be added. Python 3.8+, standard library only.
SPDX-License-Identifier: AGPL-3.0-or-later
"""
import argparse
import csv
import re
import shutil
import subprocess
import sys
from datetime import datetime, timedelta
from pathlib import Path

VIDEO = {".mp4", ".mov"}
STAMP = re.compile(r"DJI_(\d{14})", re.IGNORECASE)


def air_files(root: Path):
    found, unnamed = [], []
    for p in sorted(root.rglob("*")):
        if not p.is_file() or p.suffix.lower() not in VIDEO:
            continue
        m = STAMP.search(p.name)
        if not m:
            unnamed.append(p)
            continue
        try:
            found.append((datetime.strptime(m.group(1), "%Y%m%d%H%M%S"), p))
        except ValueError:
            unnamed.append(p)
    found.sort(key=lambda f: (f[0], str(f[1])))
    return found, unnamed


def duration(path: Path):
    """Seconds, or None without ffprobe or when it cannot tell."""
    if not shutil.which("ffprobe"):
        return None
    try:
        out = subprocess.run(["ffprobe", "-v", "error", "-show_entries", "format=duration", "-of", "csv=p=0", str(path)],
                             capture_output=True, text=True, timeout=30, check=False).stdout.strip()
        return float(out) if out else None
    except (OSError, ValueError, subprocess.SubprocessError):
        return None


def seconds(text: str):
    """"00:01:28" -> 88.0; None when it is no time"""
    parts = text.strip().split(":")
    try:
        return float(sum(int(p) * 60 ** i for i, p in enumerate(reversed(parts)))) if len(parts) in (2, 3) else None
    except ValueError:
        return None


def hms(seconds: float) -> str:
    s = int(seconds)
    return f"{s // 3600:02d}:{s // 60 % 60:02d}:{s % 60:02d}"


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("bookmarks", type=Path, help="bookmarks.csv from the goggles' SD card")
    ap.add_argument("air", type=Path, help="the air unit's card, or a folder with its files")
    ap.add_argument("-o", "--out", type=Path, help="output CSV (default: <bookmarks>_airunit.csv)")
    ap.add_argument("--clock-offset", type=float, default=0.0, metavar="S", help="seconds added to the bookmarks' times")
    args = ap.parse_args()

    files, unnamed = air_files(args.air)
    if not files:
        print(f"no DJI_<time> video files under {args.air}", file=sys.stderr)
        return 1
    durations = {}
    with args.bookmarks.open(newline="", encoding="utf-8") as f:
        rows = list(csv.DictReader(f))
    out = args.out or args.bookmarks.with_name(args.bookmarks.stem + "_airunit.csv")
    fields = list(rows[0].keys()) if rows else []
    fields += [k for k in ("airunit_file", "airunit_offset", "airunit_clock_behind") if k not in fields]
    matched = 0
    for row in rows:
        row["airunit_file"], row["airunit_offset"], row["airunit_clock_behind"] = "", "", ""
        try:
            at = datetime.strptime(f"{row['date']} {row['time']}", "%Y-%m-%d %H:%M:%S") + timedelta(seconds=args.clock_offset)
        except (KeyError, ValueError):
            continue
        if (row.get("airunit_recording") or "").strip().lower() == "no":
            row["airunit_file"] = "not recording"
            continue
        began = [f for f in files if f[0] <= at]
        if not began:
            row["airunit_file"] = "not in a file"
            continue
        start, path = began[-1]
        by_name = (at - start).total_seconds()
        into = seconds(row.get("bookmarked_at") or row.get("recording_elapsed") or "")
        offset = into if into is not None and into <= by_name + 1 else by_name
        if path not in durations:
            durations[path] = duration(path)
        length = durations[path]
        if length is not None and offset > length + 1:
            row["airunit_file"] = "not in a file"
            continue
        row["airunit_file"] = path.relative_to(args.air).as_posix()
        row["airunit_offset"] = hms(offset)
        if offset != by_name:
            row["airunit_clock_behind"] = f"{by_name - offset:.0f}"
        matched += 1
    with out.open("w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=fields, lineterminator="\r\n")
        w.writeheader()
        w.writerows(rows)
    print(f"{matched} of {len(rows)} bookmarks matched to {len(files)} air-unit files: {out}")
    if not shutil.which("ffprobe"):
        print("ffprobe not found: a bookmark after the end of a recording is not detected", file=sys.stderr)
    for p in unnamed:
        print(f"no start time in the name, skipped: {p}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
