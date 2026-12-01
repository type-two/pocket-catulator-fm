#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Measure the WAVs the simulator renders (tests/sounds.txt), since nobody can listen in a build.

  uv run --with numpy --with scipy apps/cats/tools/measure.py apps/cats/build/sounds

Prints, per sound: level, the pitch over time (autocorrelation), where the energy sits (band centroids that follow
the first two resonances), a purr's pulse rate and breath, a hiss's band and how noisy it is, a crash's timing, a
room's tail. README.md compares these with what is published about real cats.
"""
import sys, os
import numpy as np
from scipy.io import wavfile
from scipy.signal import butter, sosfiltfilt

def load(p):
    sr, x = wavfile.read(p)
    x = x.astype(np.float64)
    if x.dtype != np.float64 or np.abs(x).max() > 1.5:
        x /= 32768.0 if np.abs(x).max() < 40000 else 2147483648.0
    return sr, (x.mean(axis=1) if x.ndim > 1 else x)

def db(v): return 20 * np.log10(max(v, 1e-9))

def active(x, sr, thr_db=-36):
    """first and last time the 10 ms RMS is within thr_db of its peak"""
    n = sr // 100
    r = np.sqrt(np.convolve(x * x, np.ones(n) / n, 'same'))
    on = np.nonzero(r > r.max() * 10 ** (thr_db / 20))[0]
    return (on[0] / sr, on[-1] / sr) if len(on) else (0, 0)

def f0_track(x, sr, fmin, fmax, hop=0.01, win=None):
    win = win or max(0.03, 3.0 / fmin)
    n, h = int(win * sr), int(hop * sr)
    out = []
    for i in range(0, len(x) - n, h):
        s = x[i:i + n] * np.hanning(n)
        e = np.sum(s * s)
        if e < 1e-6:
            out.append((i / sr + win / 2, 0.0, 0.0)); continue
        sp = np.fft.rfft(s, 2 * n)
        ac = np.fft.irfft(np.abs(sp) ** 2)[:n]
        ac /= ac[0]
        lo, hi = int(sr / fmax), min(int(sr / fmin), n - 1)
        k = lo + np.argmax(ac[lo:hi])
        if 1 <= k < n - 1:   # parabolic
            a, b, c = ac[k - 1], ac[k], ac[k + 1]
            k = k + 0.5 * (a - c) / (a - 2 * b + c + 1e-12)
        out.append((i / sr + win / 2, sr / k, ac[int(round(k))]))
    return np.array(out)

def bands(x, sr, t, win=0.04):
    """the energy's centre in three bands at time t (they follow the mouth: first and second resonance), and overall"""
    n = int(win * sr); i = max(0, int(t * sr) - n // 2)
    s = x[i:i + n]
    if len(s) < n: s = np.pad(s, (0, n - len(s)))
    sp = np.abs(np.fft.rfft(s * np.hanning(n), 8192)) ** 2
    f = np.fft.rfftfreq(8192, 1 / sr)
    def cen(lo, hi):
        m = (f >= lo) & (f < hi)
        return float(np.sum(f[m] * sp[m]) / (np.sum(sp[m]) + 1e-20)), float(np.sum(sp[m]))
    c1, e1 = cen(300, 2200); c2, e2 = cen(2200, 5500); ca, ea = cen(80, 12000)
    return c1, c2, ca, 10 * np.log10((e2 + 1e-20) / (e1 + 1e-20))

def pct_freqs(x, sr, a, b):
    s = x[int(a * sr):int(b * sr)]
    sp = np.abs(np.fft.rfft(s * np.hanning(len(s)))) ** 2
    f = np.fft.rfftfreq(len(s), 1 / sr)
    c = np.cumsum(sp) / np.sum(sp)
    flat = np.exp(np.mean(np.log(sp[(f > 500) & (f < 12000)] + 1e-20))) / np.mean(sp[(f > 500) & (f < 12000)])
    return [float(f[np.searchsorted(c, q)]) for q in (0.1, 0.5, 0.9)], float(flat)

def env(x, sr, cut):
    return sosfiltfilt(butter(2, cut / (sr / 2), output='sos'), np.abs(x))

def period_of(e, sr, lo_hz, hi_hz):
    e = e - e.mean()
    n = len(e)
    ac = np.fft.irfft(np.abs(np.fft.rfft(e, 2 * n)) ** 2)[:n]
    ac /= ac[0] + 1e-20
    lo, hi = int(sr / hi_hz), min(int(sr / lo_hz), n - 1)
    k = lo + int(np.argmax(ac[lo:hi]))
    return sr / k, ac[k]

def note_hz(n): return 440 * 2 ** ((n - 69) / 12)
def cents(f, ref): return 1200 * np.log2(f / ref) if f > 0 else float('nan')

def voiced(name, x, sr, target, fmin, fmax):
    a, b = active(x, sr)
    tr = f0_track(x, sr, fmin, fmax)
    tr = tr[(tr[:, 0] >= a) & (tr[:, 0] <= b) & (tr[:, 2] > 0.5)]
    print(f"  sounds {a:.2f}-{b:.2f} s ({b - a:.2f} s)")
    if not len(tr):
        print("  no pitch found"); return
    q = lambda p: tr[min(len(tr) - 1, int(p * len(tr)))]
    line = "  pitch Hz at 5/20/40/60/80/95 % of the call: " + " ".join(f"{q(p)[1]:.0f}" for p in (0.05, 0.2, 0.4, 0.6, 0.8, 0.95))
    print(line)
    print(f"  pitch: starts {tr[0][1]:.0f}, highest {tr[:, 1].max():.0f}, mean {tr[:, 1].mean():.0f}, ends {tr[-1][1]:.0f} Hz")
    if target:
        mid = tr[(tr[:, 0] > a + 0.45 * (b - a)) & (tr[:, 0] < a + 0.6 * (b - a))][:, 1]
        if len(mid):
            print(f"  tuning in the middle of the call: {np.median(mid):.1f} Hz against the key's {target:.1f} Hz = {cents(np.median(mid), target):+.0f} cents")
    print("  energy centres (300-2200 Hz, 2200-5500 Hz, whole; upper band against lower, dB):")
    for p in (0.05, 0.25, 0.5, 0.75, 0.95):
        t = a + p * (b - a)
        c1, c2, ca, r = bands(x, sr, t)
        print(f"    {p * 100:3.0f} %: {c1:5.0f}  {c2:5.0f}  {ca:5.0f}  {r:+5.1f}")

def main(d):
    def has(n): return os.path.exists(os.path.join(d, n))
    for name, note, lo, hi in (("miaow.wav", 72, 150, 1200), ("miaow-tap.wav", 72, 150, 1200), ("miaow-soft.wav", 72, 150, 1200),
                               ("miaow-a4.wav", 69, 150, 1200), ("miaow-kitten.wav", 84, 300, 2400), ("miaow-tom.wav", 60, 80, 700),
                               ("miaow-5am.wav", 72, 150, 1200), ("chirp.wav", 72, 150, 1200), ("trill.wav", 72, 150, 1200),
                               ("chatter.wav", 72, 150, 1200), ("yowl.wav", 65, 100, 900), ("growl.wav", 41, 40, 300)):
        if not has(name): continue
        sr, x = load(os.path.join(d, name))
        print(f"{name}: peak {db(np.abs(x).max()):.1f} dBFS")
        voiced(name, x, sr, note_hz(note), lo, hi)
        if name in ("trill.wav", "chatter.wav", "growl.wav"):
            a, b = active(x, sr)
            e = env(x, sr, 60)[int((a + 0.1) * sr):int((b - 0.05) * sr)]
            f, s = period_of(e, sr, 4, 45)
            print(f"  loudness flutters {f:.1f} times a second (strength {s:.2f})")
    for name in ("purr.wav", "asking.wav"):
        if not has(name): continue
        sr, x = load(os.path.join(d, name))
        a, b = active(x, sr)
        print(f"{name}: peak {db(np.abs(x).max()):.1f} dBFS, sounds {a:.2f}-{b:.2f} s")
        e = env(x, sr, 90)
        rates = []
        for t in np.arange(a + 0.2, b - 0.5, 0.25):
            f, s = period_of(e[int(t * sr):int((t + 0.4) * sr)], sr, 12, 45)
            rates.append(f)
        print(f"  pulses a second, in 0.4 s windows: lowest {min(rates):.1f}, median {np.median(rates):.1f}, highest {max(rates):.1f}")
        slow = env(x, sr, 6)
        f, s = period_of(slow[int((a + 0.2) * sr):int((b - 0.2) * sr):20], sr / 20, 0.4, 2.5)
        print(f"  breath: the loudness repeats every {1 / f:.2f} s (one phase), strength {s:.2f}")
        seg = slow[int((a + 0.3) * sr):int((b - 0.3) * sr)]
        thr = 0.5 * np.median(seg)
        dips = np.nonzero((seg[1:] < thr) & (seg[:-1] >= thr))[0] / sr
        if len(dips) > 2:
            d2 = np.diff(dips)
            print(f"  phases between the dips: {' '.join(f'{v:.2f}' for v in d2)} s; alternate phases differ by {abs(db(np.mean([seg[int((dips[i]+0.3*d2[i])*sr)] for i in range(0,len(d2),2)])/np.mean([seg[int((dips[i]+0.3*d2[i])*sr)] for i in range(1,len(d2),2)]))):.1f} dB")
        q, flat = pct_freqs(x, sr, a + 0.3, b - 0.3)
        print(f"  energy: 10 % below {q[0]:.0f} Hz, half below {q[1]:.0f} Hz, 90 % below {q[2]:.0f} Hz")
        if name == "asking.wav":
            hp = sosfiltfilt(butter(4, 180 / (sr / 2), 'hp', output='sos'), x)
            tr = f0_track(hp, sr, 150, 900)
            tr = tr[(tr[:, 0] > a + 0.3) & (tr[:, 0] < b - 0.3) & (tr[:, 2] > 0.55)]
            if len(tr):
                print(f"  the cry inside it: {np.median(tr[:, 1]):.0f} Hz in {len(tr)} of the frames (the key: {note_hz(65):.0f} Hz)")
    for name in ("hiss.wav", "spit.wav"):
        if not has(name): continue
        sr, x = load(os.path.join(d, name))
        a, b = active(x, sr)
        print(f"{name}: peak {db(np.abs(x).max()):.1f} dBFS, sounds {a:.2f}-{b:.2f} s")
        q, flat = pct_freqs(x, sr, a + 0.1, max(a + 0.2, b - 0.2))
        tr = f0_track(x[int((a + 0.1) * sr):int(b * sr)], sr, 80, 2000)
        print(f"  energy: 10 % below {q[0]:.0f} Hz, half below {q[1]:.0f} Hz, 90 % below {q[2]:.0f} Hz; flatness {flat:.2f} (1 = white noise); "
              f"periodicity {np.median(tr[:, 2]):.2f} (a voice is above 0.8)")
        e = env(x, sr, 200)
        i0 = int(a * sr)
        pk = i0 + int(np.argmax(e[i0:i0 + int(0.15 * sr)]))
        print(f"  start: loudest {1000 * (pk / sr - a):.0f} ms in, {db(e[pk] / (np.mean(e[int((a + 0.2) * sr):int((a + 0.4) * sr)]) + 1e-9)):+.1f} dB over the level 0.2-0.4 s in")
        if name == "spit.wav":
            j = int((b - 0.12) * sr)
            pk2 = j + int(np.argmax(e[j:]))
            print(f"  end (the bite): a burst at {pk2 / sr:.2f} s, {db(e[pk2] / (np.mean(e[int((a + 0.2) * sr):int((a + 0.4) * sr)]) + 1e-9)):+.1f} dB over the hiss")
    for name in ("knock-mug.wav", "knock-plant.wav", "knock-keys.wav", "knock-glass.wav", "knock-phone.wav"):
        if not has(name): continue
        sr, x = load(os.path.join(d, name))
        e = env(x, sr, 300)
        a, b = active(x, sr, -40)
        pk = int(np.argmax(e))
        q, flat = pct_freqs(x, sr, pk / sr, min(b, pk / sr + 0.4))
        tail = np.nonzero(e[pk:] < e[pk] * 0.0316)[0]
        print(f"{name}: peak {db(np.abs(x).max()):.1f} dBFS; first sound at {a:.2f} s, the crash {pk / sr - a:.2f} s later; "
              f"30 dB down after {tail[0] / sr if len(tail) else float('nan'):.2f} s; all quiet at {b:.2f} s; half the crash's energy below {q[1]:.0f} Hz")
    for name in ("room-lap.wav", "room-box.wav", "room-bath.wav", "room-hall.wav", "room-duvet.wav", "door-shut.wav"):
        if not has(name): continue
        sr, x = load(os.path.join(d, name))
        e = 20 * np.log10(np.maximum(env(x, sr, 20), 1e-9))
        pk = e.max()
        # the key is let go 0.5 s in and the miaow closes over the next 0.3 s: what is left after 0.95 s is the room
        t0 = int(0.95 * sr)
        left = e[t0] - pk
        tail = e[t0:]
        end = np.nonzero(tail < tail[0] - 30)[0]
        q, flat = pct_freqs(x, sr, 0.05, 0.75)
        if left > -55 and len(end) and end[0] > sr // 20:
            k = end[0]
            slope = np.polyfit(np.arange(k) / sr, tail[:k], 1)[0]
            rt = f"the room is {left:+.0f} dB against the call 0.95 s in and falls {-slope:.0f} dB a second (60 dB in {60 / -slope:.2f} s)"
        else:
            rt = f"nothing of the room left 0.95 s in ({left:+.0f} dB)"
        print(f"{name}: peak {db(np.abs(x).max()):.1f} dBFS; {rt}; half the call's energy below {q[1]:.0f} Hz, 90 % below {q[2]:.0f} Hz")

if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "apps/cats/build/sounds")
