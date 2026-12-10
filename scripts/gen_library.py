#!/usr/bin/env python3
"""Generates FrameByFrame's built-in, royalty-free sound effects and music loops (all synthesized here)."""
import numpy as np, os, subprocess, sys, wave
SR = 44100
OUT = sys.argv[1] if len(sys.argv) > 1 else "assets/sounds"
rng = np.random.default_rng(7)

def t(d): return np.arange(int(d * SR)) / SR
def env(n, a=0.005, r=0.2, d=None):
    e = np.ones(n); na = max(1, int(a * SR)); e[:na] = np.linspace(0, 1, na)
    nr = min(n, int(r * SR)); e[-nr:] *= np.linspace(1, 0, nr) ** 2; return e
def expdec(n, k): return np.exp(-np.arange(n) / SR * k)
def lp(x, a):  # one-pole low-pass, a in (0,1)
    y = np.empty_like(x); s = 0.0
    for i, v in enumerate(x): s += a * (v - s); y[i] = s
    return y
def lp_fast(x, cutoff):
    a = 1 - np.exp(-2 * np.pi * cutoff / SR)
    from scipy.signal import lfilter
    return lfilter([a], [1, -(1 - a)], x)
def hp_fast(x, cutoff): return x - lp_fast(x, cutoff)
def bp(x, lo, hi): return hp_fast(lp_fast(x, hi), lo)
def noise(n): return rng.uniform(-1, 1, n)
def norm(x, peak=0.89):
    m = np.max(np.abs(x)) + 1e-9; return x / m * peak
def stereo(x, width=0.0):
    if x.ndim == 2: return x
    if width <= 0: return np.stack([x, x], 1)
    d = int(0.012 * SR * width); r = np.concatenate([np.zeros(d), x[:-d]]) if d else x
    return np.stack([x, 0.6 * x + 0.4 * r], 1)
def save(name, x, music=False):
    x = norm(x, 0.85 if music else 0.89)
    x = stereo(x)
    os.makedirs(os.path.dirname(name), exist_ok=True)
    tmp = name + ".wav"
    with wave.open(tmp, "wb") as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(SR)
        w.writeframes((np.clip(x, -1, 1) * 32767).astype("<i2").tobytes())
    subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-i", tmp, "-c:a", "aac", "-b:a", "160k" if music else "128k", name], check=True)
    os.remove(tmp)

# ------------------------------------------------------------------ sound effects
def sfx():
    S = {}
    n = int(0.7 * SR); x = noise(n); sweep = np.linspace(300, 4000, n) ** 1.0
    y = np.zeros(n)
    for k in range(0, n, 2048):  # band sweep in blocks
        c = sweep[k]; y[k:k + 2048] = bp(x[k:k + 2048], c * 0.5, c * 1.5)
    S["Whoosh"] = y * np.sin(np.linspace(0, np.pi, n)) ** 2
    tt = t(0.14); f = 600 * np.exp(-tt * 18) + 150; S["Pop"] = np.sin(2 * np.pi * np.cumsum(f) / SR) * expdec(len(tt), 30)
    tt = t(1.8); S["Ding"] = sum(a * np.sin(2 * np.pi * 880 * m * tt) * expdec(len(tt), k) for a, m, k in [(1, 1, 2.5), (0.5, 2.76, 4), (0.25, 5.4, 7), (0.12, 8.9, 10)])
    n = int(0.03 * SR); S["Click"] = hp_fast(noise(n), 2000) * expdec(n, 250)
    tt = t(2.2); r = bp(noise(len(tt)), 800, 6000) * (tt / tt[-1]) ** 2; tone = np.sin(2 * np.pi * np.cumsum(200 + 1200 * (tt / tt[-1]) ** 2) / SR) * 0.4 * (tt / tt[-1])
    S["Riser"] = r + tone
    tt = t(1.6); f = 90 * np.exp(-tt * 3) + 38; S["Boom"] = np.sin(2 * np.pi * np.cumsum(f) / SR) * expdec(len(tt), 2.2) + 0.6 * lp_fast(noise(len(tt)), 900) * expdec(len(tt), 9)
    n1 = int(0.025 * SR); c1 = hp_fast(noise(n1), 1500) * expdec(n1, 180); sh = np.zeros(int(0.25 * SR)); sh[:n1] += c1; sh[int(0.09 * SR):int(0.09 * SR) + n1] += c1 * 0.8
    S["Camera shutter"] = sh
    tt = t(0.9); a = np.sin(2 * np.pi * 1318.5 * tt) * expdec(len(tt), 5); b = np.zeros(len(tt)); o = int(0.15 * SR); b[o:] = np.sin(2 * np.pi * 1975.5 * tt[:-o]) * expdec(len(tt) - o, 5)
    S["Notification"] = a + b
    n = int(0.6 * SR); g = np.zeros(n)
    for k in range(10):
        s0 = rng.integers(0, n - 3000); ln = rng.integers(500, 3000); fr = rng.choice([110, 220, 440, 880, 1760])
        g[s0:s0 + ln] += np.sign(np.sin(2 * np.pi * fr * np.arange(ln) / SR)) * 0.5
    S["Glitch"] = np.round(g * 4) / 4
    tt = t(0.35); S["Laser"] = np.sin(2 * np.pi * np.cumsum(2400 * np.exp(-tt * 9) + 150) / SR) * expdec(len(tt), 6)
    hb = np.zeros(int(1.2 * SR))
    for st, amp in [(0.0, 1), (0.22, 0.7)]:
        tt = t(0.18); th = np.sin(2 * np.pi * np.cumsum(70 * np.exp(-tt * 6) + 40) / SR) * expdec(len(tt), 18) * amp; o = int(st * SR); hb[o:o + len(th)] += th
    S["Heartbeat"] = hb
    ty = np.zeros(int(1.6 * SR))
    for k in range(14):
        o = int((0.05 + k * 0.1 + rng.uniform(-0.03, 0.03)) * SR); n1 = int(0.02 * SR); ty[o:o + n1] += bp(noise(n1), 1500, 7000) * expdec(n1, 300) * rng.uniform(0.5, 1)
    S["Typing"] = ty
    tt = t(1.0); S["Coins"] = sum(np.sin(2 * np.pi * f * tt) * expdec(len(tt), 7) * (tt > d) for f, d in [(2637, 0), (3136, 0.07), (3951, 0.14)])
    n = int(2.2 * SR); dr = np.zeros(n); pos = 0.0; gap = 0.12
    while pos < 2.0:
        o = int(pos * SR); n1 = int(0.06 * SR); dr[o:o + n1] += bp(noise(n1), 300, 5000) * expdec(n1, 40) * (0.4 + pos / 3); pos += gap; gap = max(0.025, gap * 0.92)
    o = int(2.0 * SR); n1 = n - o; dr[o:] += bp(noise(n1), 100, 4000) * expdec(n1, 6) * 1.4
    S["Drum roll"] = dr
    n = int(3.0 * SR); ap = np.zeros(n)
    for k in range(260):
        o = rng.integers(0, n - 3000); n1 = int(0.012 * SR); ap[o:o + n1] += bp(noise(n1), 800, 5000) * expdec(n1, 300) * rng.uniform(0.3, 1)
    S["Applause"] = ap * np.minimum(1, np.linspace(0, 6, n)) * np.minimum(1, np.linspace(5, 0, n))
    tt = t(0.45); S["Error buzz"] = np.sign(np.sin(2 * np.pi * 110 * tt)) * 0.5 * env(len(tt), 0.005, 0.05)
    for k, v in S.items(): save(f"{OUT}/sfx/{k}.m4a", v)

# ------------------------------------------------------------------ music
NOTE = {n: i for i, n in enumerate("C C# D D# E F F# G G# A A# B".split())}
def hz(name, octv): return 440 * 2 ** ((NOTE[name] + 12 * (octv + 1) - 69) / 12)
def chord(root, kind, octv=3):
    iv = {"maj": [0, 4, 7], "min": [0, 3, 7], "maj7": [0, 4, 7, 11], "min7": [0, 3, 7, 10], "7": [0, 4, 7, 10]}[kind]
    r = hz(root, octv); return [r * 2 ** (i / 12) for i in iv]
def place(buf, x, at):
    o = int(at * SR); e = min(len(buf), o + len(x))
    if o < len(buf): buf[o:e] += x[:e - o]
def kick(d=0.4, f0=120, f1=45): tt = t(d); return np.sin(2 * np.pi * np.cumsum(f1 + (f0 - f1) * np.exp(-tt * 25)) / SR) * expdec(len(tt), 7)
def snare(d=0.25): n = int(d * SR); return bp(noise(n), 1200, 7000) * expdec(n, 18) + 0.4 * np.sin(2 * np.pi * 190 * t(d)) * expdec(n, 25)
def hat(d=0.06): n = int(d * SR); return hp_fast(noise(n), 7000) * expdec(n, 60)
def clap(): n = int(0.2 * SR); x = bp(noise(n), 1000, 4000); e = np.zeros(n)
def clapx():
    n = int(0.22 * SR); x = bp(noise(n), 900, 5000); e = expdec(n, 14)
    for k in (0, 0.01, 0.02): e[int(k * SR):] += 0.5 * expdec(n - int(k * SR), 60)
    return x * e
def pad(freqs, d, bright=0.3):
    tt = t(d); x = sum(np.sin(2 * np.pi * f * tt) + bright * np.sin(4 * np.pi * f * tt + 0.3) + 0.5 * np.sin(2 * np.pi * f * 1.003 * tt) for f in freqs)
    return x * env(len(tt), 0.3, 0.5) / len(freqs)
def rhodes(freqs, d):
    tt = t(d); x = sum(np.sin(2 * np.pi * f * tt + 0.8 * np.sin(2 * np.pi * f * 2 * tt) * expdec(len(tt), 3)) for f in freqs)
    return x * expdec(len(tt), 1.2) * env(len(tt), 0.005, 0.2) * (1 + 0.15 * np.sin(2 * np.pi * 4.5 * tt)) / len(freqs)
def pluck(f, d=0.35): tt = t(d); return (np.sin(2 * np.pi * f * tt) + 0.3 * np.sin(4 * np.pi * f * tt)) * expdec(len(tt), 9)
def bass(f, d): tt = t(d); return np.tanh(2.0 * np.sin(2 * np.pi * f * tt)) * env(len(tt), 0.005, 0.06) * 0.8
def saw(f, d): tt = t(d); ph = (f * tt) % 1; return lp_fast(2 * ph - 1, 2500) * env(len(tt), 0.005, 0.08)
def logdrum(f, d=0.45):
    tt = t(d); fr = f * (1 + 0.6 * np.exp(-tt * 30)); return np.tanh(1.6 * np.sin(2 * np.pi * np.cumsum(fr) / SR)) * expdec(len(tt), 5)

def song(name, bpm, bars, progression, style):
    beat = 60 / bpm; L = bars * 4 * beat
    mix = np.zeros(int(L * SR) + SR)
    for bar in range(bars):
        root, kind = progression[bar % len(progression)]
        b0 = bar * 4 * beat
        ch = chord(root, kind)
        if style == "lofi":
            place(mix, 0.5 * rhodes(ch, 4 * beat), b0)
            sw = beat * 0.58
            for k in range(4):
                place(mix, 0.9 * kick(0.3, 90, 45), b0 + k * beat) if k in (0, 2) else place(mix, 0.5 * snare(), b0 + k * beat)
                place(mix, 0.12 * hat(), b0 + k * beat); place(mix, 0.08 * hat(), b0 + k * beat + sw)
            place(mix, 0.35 * bass(ch[0] / 2, 2 * beat), b0); place(mix, 0.35 * bass(ch[0] / 2 * 1.5, 2 * beat), b0 + 2 * beat)
        elif style == "pop":
            for k in range(4):
                place(mix, kick(0.3), b0 + k * beat); place(mix, 0.15 * hat(), b0 + k * beat + beat / 2)
                if k in (1, 3): place(mix, 0.5 * clapx(), b0 + k * beat)
            for k in range(8): place(mix, 0.3 * saw(ch[0] / 2, beat / 2 * 0.9), b0 + k * beat / 2)
            for k in (0, 1.5, 2.5): place(mix, 0.25 * pad([f * 2 for f in ch], beat * 0.8, 0.8), b0 + k * beat)
        elif style == "afro":
            pat = [0, 0.75, 1.5, 2.5, 3.0, 3.5]
            for k, p in enumerate(pat): place(mix, 0.45 * logdrum(ch[0] / 2 * (1.5 if k % 3 == 2 else 1)), b0 + p * beat)
            for k in range(4): place(mix, 0.8 * kick(0.25, 100, 50), b0 + k * beat)
            for k in range(16): place(mix, (0.09 if k % 2 else 0.05) * hat(0.04), b0 + k * beat / 4)
            place(mix, 0.3 * pad([f * 2 for f in ch], 4 * beat, 0.2), b0)
            for k in (1, 3): place(mix, 0.25 * clapx(), b0 + k * beat + beat * 0.02)
        elif style == "cinematic":
            place(mix, 0.6 * pad(ch + [ch[0] / 2], 4 * beat, 0.15), b0)
            grow = bar / bars
            for k in range(int(2 + grow * 6)): place(mix, (0.2 + grow * 0.6) * kick(0.5, 70, 35), b0 + k * 4 * beat / int(2 + grow * 6))
            if grow > 0.5:
                for k in range(8): place(mix, 0.15 * grow * snare(0.2), b0 + k * beat / 2)
        elif style == "corporate":
            arp = [0, 1, 2, 1, 0, 2, 1, 2]
            for k in range(8): place(mix, 0.35 * pluck(ch[arp[k] % len(ch)] * 2), b0 + k * beat / 2)
            for k in range(4):
                place(mix, 0.6 * kick(0.25), b0 + k * beat); place(mix, 0.1 * hat(), b0 + k * beat + beat / 2)
            place(mix, 0.25 * pad(ch, 4 * beat, 0.3), b0); place(mix, 0.3 * bass(ch[0] / 2, 4 * beat * 0.95), b0)
        elif style == "hiphop":
            for p, w in [(0, 1), (1.5, 0.7), (2.25, 0.6)]: place(mix, w * kick(0.4, 110, 42), b0 + p * beat)
            for k in (1, 3): place(mix, 0.7 * snare(0.3), b0 + k * beat)
            for k in range(8): place(mix, 0.12 * hat(), b0 + k * beat / 2)
            place(mix, 0.4 * rhodes([f * 2 for f in ch], 4 * beat), b0); place(mix, 0.45 * bass(ch[0] / 2, 3.5 * beat), b0)
    mix = mix[:int(L * SR)]
    if style == "lofi": mix = lp_fast(mix, 6000) + 0.004 * (rng.random(len(mix)) < 0.0008) * rng.uniform(-30, 30, len(mix))
    f = int(0.02 * SR); mix[:f] *= np.linspace(0, 1, f); mix[-f:] *= np.linspace(1, 0, f)
    save(f"{OUT}/music/{name}.m4a", stereo(mix, 1.0), music=True)

def music():
    song("Chill lo-fi", 80, 10, [("F", "maj7"), ("E", "min7"), ("D", "min7"), ("C", "maj7")], "lofi")
    song("Upbeat pop", 120, 16, [("C", "maj"), ("G", "maj"), ("A", "min"), ("F", "maj")], "pop")
    song("Afro groove", 112, 14, [("A", "min7"), ("D", "min7"), ("G", "7"), ("C", "maj7")], "afro")
    song("Cinematic rise", 90, 12, [("D", "min"), ("A#", "maj"), ("F", "maj"), ("C", "maj")], "cinematic")
    song("Bright corporate", 110, 14, [("C", "maj"), ("A", "min"), ("F", "maj"), ("G", "maj")], "corporate")
    song("Hip-hop beat", 90, 12, [("A", "min7"), ("F", "maj7"), ("D", "min7"), ("E", "7")], "hiphop")

if __name__ == "__main__":
    sfx(); music()
