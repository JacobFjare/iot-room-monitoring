#!/usr/bin/env python3
"""Largest warm blob and peak temperature per scene, for the report's detection table.

Each frame is compared with a fixed background, the median of data/empty.csv, after
cancelling whole-room drift (the median difference), as in presence.py. Pixels more
than HOT_C above the background form 8-connected blobs, and blobs smaller than
MIN_BLOB_PX are ignored. Unlike presence.py, the background never adapts and
nothing is absorbed, so a cooling seat is still measured.

Print a per-second timeline of a recording, to find where each scene starts and ends:

  python tools/blob_stats.py --timeline sit

Summarise whole recordings, or time ranges given as name:start-end:label (seconds):

  python tools/blob_stats.py empty walk
  python tools/blob_stats.py "sit:2-137:Person sitting" "sit:137-147:Warm seat after leaving"
"""
import argparse

import numpy as np

from presence import HOT_C, MIN_BLOB_PX, label_blobs
from thermal_log import load


def measure(name, background):
    """Per frame: time, largest blob size (px, 0 if none), peak °C above background."""
    t, frames = load(name)
    sizes, peaks = [], []
    for f in frames:
        diff = f - background
        diff -= np.median(diff)
        labels, n = label_blobs(diff > HOT_C)
        blob_sizes = [int((labels == b).sum()) for b in range(1, n + 1)]
        blob_sizes = [s for s in blob_sizes if s >= MIN_BLOB_PX]
        sizes.append(max(blob_sizes, default=0))
        peaks.append(float(diff.max()))
    return t, np.array(sizes), np.array(peaks)


def parse_scene(spec):
    """'sit:2-137:Person sitting' -> ('sit', 2.0, 137.0, 'Person sitting'); 'walk' -> whole recording."""
    parts = spec.split(":", 2)
    if len(parts) == 1:
        return parts[0], None, None, parts[0]
    name, span = parts[0], parts[1]
    start, end = (float(v) for v in span.split("-"))
    label = parts[2] if len(parts) == 3 else f"{name} {start:g}-{end:g} s"
    return name, start, end, label


def summary(label, t, sizes, peaks):
    with_blob = sizes > 0
    if with_blob.any():
        s = sizes[with_blob]
        p = peaks[with_blob]
        blob = f"{s.min()}-{s.max()} px"
        peak = f"{p.min():.1f}-{p.max():.1f} °C"
    else:
        blob = "none"
        peak = f"up to {peaks.max():.2f} °C"
    share = 100.0 * with_blob.mean()
    print(f"{label:<28} {len(t):>5} frames  blob in {share:5.1f}%  "
          f"largest blob {blob:<12} peak above background {peak}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("scenes", nargs="*", help="recording name, or name:start-end:label")
    ap.add_argument("--background", default="empty")
    ap.add_argument("--timeline", metavar="NAME", help="print one line per second of this recording")
    args = ap.parse_args()

    _, bg_frames = load(args.background)
    background = np.median(bg_frames, axis=0)
    cache = {}

    def get(name):
        if name not in cache:
            cache[name] = measure(name, background)
        return cache[name]

    if args.timeline:
        t, sizes, peaks = get(args.timeline)
        print(f"{args.timeline}: time, largest blob, peak above background")
        for second in range(int(t[-1]) + 1):
            k = (t >= second) & (t < second + 1)
            if k.any():
                print(f"  {second:4d} s  {sizes[k].max():3d} px  {peaks[k].max():5.2f} °C")

    for spec in args.scenes:
        name, start, end, label = parse_scene(spec)
        t, sizes, peaks = get(name)
        k = np.ones(len(t), dtype=bool) if start is None else (t >= start) & (t < end)
        if not k.any():
            print(f"{label}: no frames in that range")
            continue
        summary(label, t[k], sizes[k], peaks[k])

    if not args.scenes and not args.timeline:
        ap.print_help()


if __name__ == "__main__":
    main()
