"""Scores the C detector on the MIT-BIH Arrhythmia Database.

usage: python tools/evaluate_mitbih.py <path to ecg_stream> [data folder]

Missing records are downloaded from PhysioNet. The first channel is resampled
from 360 Hz to the firmware's 250 Hz. A detection counts as correct within
150 ms of an annotated beat. The first 5 s of each record are not scored
(threshold learning). Nothing is tuned per record.
"""
import os, subprocess, sys, urllib.request
from concurrent.futures import ThreadPoolExecutor
import numpy as np
from scipy.signal import resample_poly

URL = "https://physionet-open.s3.amazonaws.com/mitdb/1.0.0/"
RECORDS = [*range(100, 110), *range(111, 120), *range(121, 125), *range(200, 204),
           205, 207, 208, 209, 210, *range(212, 216), 217, 219, 220, 221, 222, 223,
           228, *range(230, 235)]
FS_IN, FS, TOL, SKIP = 360, 250, 0.150, 5.0
BEATS = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 25, 30, 34, 35, 38, 41}


def fetch(folder, name):
    path = os.path.join(folder, name)
    if not os.path.exists(path) or os.path.getsize(path) == 0:
        urllib.request.urlretrieve(URL + name, path)
    return path


def read_signal(path):
    """Format 212: two 12-bit samples packed in three bytes."""
    b = np.fromfile(path, np.uint8).reshape(-1, 3).astype(np.int32)
    s = b[:, 0] | ((b[:, 1] & 0x0F) << 8)
    s[s > 2047] -= 4096
    return (s - 1024) / 200.0


def read_beats(path):
    w = np.fromfile(path, "<u2")
    t, i, out = 0, 0, []
    while i < len(w):
        code, val = w[i] >> 10, int(w[i] & 0x3FF)
        i += 1
        if code == 0 and val == 0:
            break
        if code == 59:                      # SKIP: 32-bit interval
            t += (int(w[i]) << 16) | int(w[i + 1])
            i += 2
        elif code == 63:                    # AUX text
            i += (val + 1) // 2
        elif code < 50:
            t += val
            if code in BEATS:
                out.append(t / FS_IN)
    return np.array(out)


def score(args):
    exe, folder, rec = args
    x = read_signal(fetch(folder, f"{rec}.dat"))
    ref = read_beats(fetch(folder, f"{rec}.atr"))
    y = resample_poly(x, 25, 36).astype("<f4")
    r = subprocess.run([exe], input=y.tobytes(), capture_output=True, check=True)
    det = np.array(r.stdout.split(), dtype=float) / FS
    ref, det = ref[ref > SKIP], det[det > SKIP]
    i = j = tp = 0
    err = []
    while i < len(ref) and j < len(det):
        d = det[j] - ref[i]
        if abs(d) <= TOL:
            tp += 1; err.append(d); i += 1; j += 1
        elif d < 0: j += 1
        else: i += 1
    return rec, len(ref), tp, len(ref) - tp, len(det) - tp, err


if __name__ == "__main__":
    exe = os.path.abspath(sys.argv[1])
    folder = sys.argv[2] if len(sys.argv) > 2 else "mitdb"
    os.makedirs(folder, exist_ok=True)
    with ThreadPoolExecutor(8) as p:
        rows = list(p.map(score, [(exe, folder, r) for r in RECORDS]))
    print("| Record | Beats | Missed | False | Sensitivity | Precision |")
    print("|---|---|---|---|---|---|")
    for rec, n, tp, fn, fp, _ in rows:
        print(f"| {rec} | {n} | {fn} | {fp} | {100*tp/n:.2f}% | {100*tp/(tp+fp):.2f}% |")
    n, tp, fn, fp = (sum(r[k] for r in rows) for k in (1, 2, 3, 4))
    err = 1000 * np.concatenate([r[5] for r in rows])
    print(f"| **All {len(rows)}** | **{n}** | **{fn}** | **{fp}** | "
          f"**{100*tp/(tp+fn):.2f}%** | **{100*tp/(tp+fp):.2f}%** |")
    print(f"\nTiming error: mean {err.mean():.1f} ms, SD {err.std():.1f} ms")
