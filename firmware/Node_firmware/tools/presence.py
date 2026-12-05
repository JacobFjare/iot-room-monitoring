#!/usr/bin/env python3
"""Presence detector prototype, replayed on recordings from thermal_log.py.

Written frame-by-frame with plain per-pixel state so it ports directly to the
firmware. Run it on the recordings to tune the parameters below:

  python tools/presence.py walk sit        # background from data/empty.csv
  python tools/presence.py --no-plot empty walk sit

How it decides, every frame:
  1. diff = frame - background, minus the median diff (cancels whole-room drift).
  2. Pixels with diff > HOT_C form blobs (8-connected); blobs < MIN_BLOB_PX are noise.
  3. A blob whose temperature keeps falling (short average below long average for
     COOLING_SECS) is a seat or surface cooling after someone left: it is absorbed
     into the background instead of counting as a person.
  4. Present while any blob remains, held for HOLD_SECS to bridge gaps.
  5. Pixels near background (diff < FREEZE_C) slowly update the background, so it
     follows the room but never learns a person.
"""
import argparse
from collections import deque

import numpy as np

from thermal_log import H, W, load

HOT_C = 1.2           # °C above background for a pixel to count as warm
MIN_BLOB_PX = 4       # smallest blob that counts as a person
FREEZE_C = 0.6        # pixels warmer than this don't update the background
BG_TAU_S = 120.0      # background follows the room with this time constant
FAST_TAU_S = 5.0      # short and long per-pixel averages used to spot cooling
SLOW_TAU_S = 30.0
COOLING_C = -0.25     # blob mean (fast - slow) below this means "cooling"
COOLING_SECS = 10.0   # cooling this long -> absorb the blob into the background
HOLD_SECS = 3.0       # stay present this long after the last blob


def alpha(tau, dt):
    return 1.0 - np.exp(-dt / tau)


def label_blobs(mask):
    """8-connected component labels: 0 = background, 1..n = blobs."""
    labels = np.zeros(mask.shape, dtype=int)
    n = 0
    for y0, x0 in zip(*np.nonzero(mask)):
        if labels[y0, x0]:
            continue
        n += 1
        labels[y0, x0] = n
        stack = [(y0, x0)]
        while stack:
            y, x = stack.pop()
            for ny in range(max(y - 1, 0), min(y + 2, H)):
                for nx in range(max(x - 1, 0), min(x + 2, W)):
                    if mask[ny, nx] and not labels[ny, nx]:
                        labels[ny, nx] = n
                        stack.append((ny, nx))
    return labels, n


class Detector:
    def __init__(self, background):
        self.bg = background.astype(float).copy()
        self.fast = None  # per-pixel short/long averages of the raw frame
        self.slow = None
        self.cool_s = np.zeros((H, W))  # how long each pixel's blob has been cooling
        self.since_blob_s = np.inf

    def update(self, frame, dt):
        if self.fast is None:
            self.fast, self.slow = frame.copy(), frame.copy()
        self.fast += alpha(FAST_TAU_S, dt) * (frame - self.fast)
        self.slow += alpha(SLOW_TAU_S, dt) * (frame - self.slow)
        trend = self.fast - self.slow  # < 0 while a pixel is cooling

        drift = np.median(frame - self.bg)
        diff = frame - self.bg - drift
        labels, n = label_blobs(diff > HOT_C)

        people, absorbed = [], []
        cooling = np.zeros((H, W), dtype=bool)
        for b in range(1, n + 1):
            px = labels == b
            size = int(px.sum())
            if size < MIN_BLOB_PX:
                continue
            if trend[px].mean() < COOLING_C:
                cooling |= px
            if self.cool_s[px].max() + dt >= COOLING_SECS:
                self.bg[px] = frame[px] - drift  # diff becomes 0 there
                absorbed.append(size)
            else:
                people.append((size, float(diff[px].max())))
        self.cool_s = np.where(cooling, self.cool_s + dt, 0.0)

        quiet = diff < FREEZE_C
        self.bg[quiet] += alpha(BG_TAU_S, dt) * diff[quiet]

        self.since_blob_s = 0.0 if people else self.since_blob_s + dt
        return {
            "present": self.since_blob_s <= HOLD_SECS,
            "people": people,        # (pixels, peak °C) per blob counted as a person
            "absorbed": absorbed,    # sizes of blobs absorbed as cooling surfaces
            "peak": float(diff.max()),
        }


def replay(name, background):
    t, frames = load(name)
    det = Detector(background)
    out = []
    for k, f in enumerate(frames):
        dt = t[k] - t[k - 1] if k else 1.0
        out.append(det.update(f, dt))
    return t, out


def segments(t, present):
    """[(state, start_s, end_s)] runs of equal state."""
    runs, start = [], 0
    for k in range(1, len(t) + 1):
        if k == len(t) or present[k] != present[start]:
            runs.append((present[start], t[start], t[k - 1]))
            start = k
    return runs


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("names", nargs="+")
    ap.add_argument("--background", default="empty")
    ap.add_argument("--no-plot", action="store_true")
    args = ap.parse_args()

    _, bg_frames = load(args.background)
    background = np.median(bg_frames, axis=0)

    results = {}
    for name in args.names:
        t, out = replay(name, background)
        present = [o["present"] for o in out]
        results[name] = (t, out)
        print(f"{name}:")
        for state, a, b in segments(t, present):
            print(f"  {'PRESENT' if state else 'empty  '} {a:6.1f} - {b:6.1f} s")
        for k, o in enumerate(out):
            for size in o["absorbed"]:
                print(f"  absorbed a cooling {size} px blob at {t[k]:.1f} s")

    if args.no_plot:
        return
    import matplotlib.pyplot as plt

    fig, axes = plt.subplots(len(results), 1, figsize=(10, 2.6 * len(results)), squeeze=False)
    for ax, (name, (t, out)) in zip(axes[:, 0], results.items()):
        present = np.array([o["present"] for o in out])
        ax.fill_between(t, 0, 1, where=present, transform=ax.get_xaxis_transform(),
                        color="tab:green", alpha=0.2, step="mid", label="present")
        ax.plot(t, [o["peak"] for o in out], label="max diff vs background")
        ax.axhline(HOT_C, color="gray", ls="--", lw=1, label=f"HOT_C {HOT_C} °C")
        for k, o in enumerate(out):
            if o["absorbed"]:
                ax.axvline(t[k], color="tab:red", lw=1)
        ax.set_title(f"{name}  (red line = cooling blob absorbed)", fontsize=10)
        ax.set_ylabel("°C")
        ax.legend(loc="upper right", fontsize=8)
    axes[-1, 0].set_xlabel("time (s)")
    fig.tight_layout()
    plt.show()


if __name__ == "__main__":
    main()
