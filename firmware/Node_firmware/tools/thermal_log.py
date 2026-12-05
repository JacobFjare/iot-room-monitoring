#!/usr/bin/env python3
"""Record MLX90640 frames from the Nucleo and compare each recording to an empty room.

Flash the logging firmware first (pio run -e log -t upload) and close any serial
monitor, since only one program can hold the port.

  python tools/thermal_log.py record empty --seconds 60    # nobody in view
  python tools/thermal_log.py record walk  --seconds 30    # walk under the sensor
  python tools/thermal_log.py record sit   --seconds 180   # sit still in view
  python tools/thermal_log.py plot walk sit                # diff vs data/empty.csv

Recordings are saved as data/<name>.csv: one frame per row, millis then 768 temps.
"""
import argparse
import pathlib
import time

import numpy as np

W, H = 32, 24
DATA = pathlib.Path(__file__).resolve().parent.parent / "data"


def record(name, port, baud, seconds):
    import serial

    DATA.mkdir(exist_ok=True)
    path = DATA / f"{name}.csv"
    n = bad = 0
    with serial.Serial(port, baud, timeout=2) as ser, open(path, "w") as f:
        ser.reset_input_buffer()
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            line = ser.readline().decode("ascii", "ignore").strip()
            parts = line.split(",")
            if parts[0] != "F":
                continue  # banner text
            if len(parts) != 2 + W * H:
                bad += 1  # the partial line caught when the port opens, or lost bytes
                continue
            f.write(",".join(parts[1:]) + "\n")
            n += 1
            print(f"\r{name}: {n} frames, {end - time.monotonic():4.0f} s left", end="", flush=True)
    print(f"\nsaved {path} ({bad} incomplete lines dropped)")
    if n == 0:
        print("no frames: is the log firmware flashed (pio run -e log -t upload) and the monitor closed?")


def load(name):
    arr = np.loadtxt(DATA / f"{name}.csv", delimiter=",", ndmin=2)
    t = (arr[:, 0] - arr[0, 0]) / 1000.0
    return t, arr[:, 1:].reshape(-1, H, W)


def plot(names, background, threshold):
    import matplotlib.pyplot as plt
    from matplotlib.widgets import Slider

    _, bg_frames = load(background)
    bg = np.median(bg_frames, axis=0)
    noise = bg_frames.std(axis=0)
    print(f"background '{background}': {len(bg_frames)} frames, "
          f"pixel noise (std) median {np.median(noise):.2f} °C, worst {noise.max():.2f} °C")

    sliders = []  # matplotlib drops widgets that nothing references
    for name in names:
        t, frames = load(name)
        diff = frames - bg
        diff -= np.median(diff, axis=(1, 2), keepdims=True)  # cancel whole-room drift

        presence = diff.max(axis=(1, 2))                     # warmest pixel above background
        hot = (diff > threshold).sum(axis=(1, 2))            # pixels above threshold
        motion = np.zeros(len(frames))                       # your change-rate idea:
        motion[1:] = np.abs(np.diff(frames, axis=0)).max(axis=(1, 2))  # largest frame-to-frame change

        fig, (ax_img, ax_ts) = plt.subplots(2, 1, figsize=(8, 9), height_ratios=[3, 2])
        fig.canvas.manager.set_window_title(name)
        fig.subplots_adjust(bottom=0.12, hspace=0.3)

        k0 = int(hot.argmax())
        lim = max(3.0, float(np.percentile(np.abs(diff), 99.9)))
        img = ax_img.imshow(diff[k0], cmap="coolwarm", vmin=-lim, vmax=lim)
        fig.colorbar(img, ax=ax_img, label="°C above background")
        title = ax_img.set_title("")

        ax_ts.plot(t, presence, label="max diff vs background (presence)")
        ax_ts.plot(t, motion, label="max change vs previous frame (motion)")
        ax_ts.axhline(threshold, color="gray", ls="--", lw=1, label=f"threshold {threshold} °C")
        ax_ts.set_xlabel("time (s)")
        ax_ts.set_ylabel("°C")
        ax_ts.legend(loc="upper left", fontsize=8)
        ax_hot = ax_ts.twinx()
        ax_hot.plot(t, hot, color="tab:green", alpha=0.4)
        ax_hot.set_ylabel(f"pixels > {threshold} °C", color="tab:green")
        cursor = ax_ts.axvline(t[k0], color="k", lw=1)

        slider = Slider(fig.add_axes([0.15, 0.03, 0.7, 0.03]), "frame", 0, len(frames) - 1,
                        valinit=k0, valstep=1)

        def show(k, diff=diff, t=t, hot=hot, img=img, title=title, cursor=cursor, name=name):
            k = int(k)
            img.set_data(diff[k])
            title.set_text(f"{name}  frame {k}  t={t[k]:.1f}s  hot pixels={hot[k]}")
            cursor.set_xdata([t[k], t[k]])

        slider.on_changed(show)
        show(k0)
        sliders.append(slider)

    plt.show()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)

    rec = sub.add_parser("record", help="save frames from the serial port to data/<name>.csv")
    rec.add_argument("name")
    rec.add_argument("--seconds", type=float, default=60)
    rec.add_argument("--port", default="/dev/ttyACM0")
    rec.add_argument("--baud", type=int, default=115200)

    plo = sub.add_parser("plot", help="plot recordings as diff against the background recording")
    plo.add_argument("names", nargs="+")
    plo.add_argument("--background", default="empty")
    plo.add_argument("--threshold", type=float, default=1.0)

    args = ap.parse_args()
    if args.cmd == "record":
        record(args.name, args.port, args.baud, args.seconds)
    else:
        plot(args.names, args.background, args.threshold)


if __name__ == "__main__":
    main()
