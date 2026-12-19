#!/usr/bin/env python3
"""Generate original Longhorn-style chime sounds and a fast tune for sabyOS.

All audio is new synthesized waveform data. No Microsoft or third-party audio
files are used. The system sounds use soft choir pads, glassy bells, warm
piano-like chords and a short stereo echo. The Crazy Error app uses its own
fast original chiptune loop.

Run: python3 tools/make-sounds.py /tmp/sounds-wav
"""
import math
import os
import struct
import sys
import wave

SR = 44100


def add_tone(left, right, freq, start, dur, amp, kind="bell", pan=0.0, decay=3.0):
    n0 = int(start * SR)
    count = min(int(dur * SR), len(left) - n0)
    if count <= 0:
        return
    gain_l = math.sqrt((1.0 - pan) * 0.5)
    gain_r = math.sqrt((1.0 + pan) * 0.5)
    if kind == "bell":
        partials = [(1.0, 1.0, decay), (2.0, 0.34, decay * 1.35),
                    (3.01, 0.16, decay * 1.7), (4.02, 0.08, decay * 2.2),
                    (5.43, 0.05, decay * 2.8), (6.8, 0.025, decay * 3.4)]
        attack = 0.008
    elif kind == "glass":
        partials = [(1.0, 1.0, decay * 1.1), (2.01, 0.22, decay * 1.6),
                    (3.02, 0.10, decay * 2.1), (4.98, 0.06, decay * 2.8),
                    (7.01, 0.035, decay * 3.5)]
        attack = 0.004
    elif kind == "piano":
        partials = [(1.0, 1.0, decay * 0.8), (2.0, 0.45, decay * 1.2),
                    (3.0, 0.2, decay * 1.7), (4.0, 0.1, decay * 2.3),
                    (5.98, 0.05, decay * 3.0)]
        attack = 0.018
    elif kind == "choir":
        partials = [(1.0, 1.0, decay * 0.3), (2.0, 0.30, decay * 0.42),
                    (3.0, 0.16, decay * 0.55), (4.0, 0.07, decay * 0.7),
                    (5.0, 0.03, decay * 0.9)]
        attack = 0.42
    else:  # warm pad / strings
        partials = [(1.0, 1.0, decay * 0.25), (2.0, 0.28, decay * 0.35),
                    (3.0, 0.12, decay * 0.45), (4.0, 0.05, decay * 0.55)]
        attack = 0.55
    two_pi = 2.0 * math.pi
    for i in range(count):
        t = i / SR
        env_attack = min(1.0, t / attack) if attack else 1.0
        if kind in ("pad", "choir"):
            env_attack = 1.0 - math.exp(-t / (0.55 if kind == "pad" else 0.38))
        remaining = dur - t
        fade = min(1.0, remaining / 0.16) if remaining < 0.16 else 1.0
        val = 0.0
        # Small pitch drift on sustained voices gives an organic choir feel.
        drift = 1.0
        if kind in ("choir", "pad"):
            drift = 1.0 + 0.0018 * math.sin(two_pi * 4.7 * t)
        for ratio, weight, dec in partials:
            env = env_attack * fade * math.exp(-t * dec / dur)
            val += weight * env * math.sin(two_pi * freq * ratio * drift * t)
        val *= amp
        left[n0 + i] += val * gain_l
        right[n0 + i] += val * gain_r


def add_echo(left, right, taps=((0.19, 0.24), (0.33, 0.16), (0.51, 0.10), (0.79, 0.06))):
    """Add a simple stereo cross-echo for a larger room sound."""
    n = len(left)
    out_l = list(left)
    out_r = list(right)
    for delay, gain in taps:
        d = int(delay * SR)
        if d <= 0 or d >= n:
            continue
        for i in range(d, n):
            out_l[i] += right[i - d] * gain
            out_r[i] += left[i - d] * gain
    return out_l, out_r


def make(duration, notes, pads=None, tail=1.0, echo=True):
    total = int((duration + tail) * SR)
    left = [0.0] * total
    right = [0.0] * total
    for spec in (pads or []):
        add_tone(left, right, spec[0], spec[1], spec[2], spec[3],
                 kind="pad" if len(spec) < 7 else spec[6],
                 pan=spec[4] if len(spec) > 4 else 0.0,
                 decay=spec[5] if len(spec) > 5 else 1.0)
    for spec in notes:
        add_tone(left, right, spec[0], spec[1], spec[2], spec[3],
                 kind=spec[4] if len(spec) > 4 else "bell",
                 pan=spec[5] if len(spec) > 5 else 0.0,
                 decay=spec[6] if len(spec) > 6 else 3.0)
    if echo:
        left, right = add_echo(left, right)
    # Smooth fade at the very end so the sound stops without a click.
    fade_samples = int(0.55 * SR)
    for i in range(max(0, total - fade_samples), total):
        k = (total - i) / float(fade_samples)
        left[i] *= k
        right[i] *= k
    peak = max(1e-9, max(max(abs(v) for v in left), max(abs(v) for v in right)))
    scale = 0.86 / peak
    frames = bytearray()
    for i in range(total):
        l = max(-1.0, min(1.0, left[i] * scale))
        r = max(-1.0, min(1.0, right[i] * scale))
        frames += struct.pack("<hh", int(l * 32767), int(r * 32767))
    return frames, total


def write_wav(path, duration, notes, pads=None, tail=1.0, echo=True):
    frames, total = make(duration, notes, pads, tail, echo)
    with wave.open(path, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(bytes(frames))
    print("wrote", path, "%.2fs" % (total / SR))


# Note frequencies (Hz) for a warm D major / A major palette.
D3, A3, D4, E4, Fs4, G4, A4, B4, Cs5, D5, E5, Fs5, G5, A5, B5, D6 = (
    146.83, 220.0, 293.66, 329.63, 369.99, 392.0, 440.0, 493.88, 554.37,
    587.33, 659.25, 739.99, 783.99, 880.0, 987.77, 1174.66)
C4, F4, C5, F5, C6 = 261.63, 349.23, 523.25, 698.46, 1046.50


def write_system_sounds(out):
    # Startup / welcome: airy choir, rising glass motif and warm resolve.
    write_wav(os.path.join(out, "startup.wav"), 5.2,
              [(D4, 0.18, 2.5, 0.44, "piano", -0.25, 2.8),
               (Fs4, 0.52, 2.3, 0.40, "glass", 0.22, 3.0),
               (A4, 0.88, 2.3, 0.38, "bell", -0.12, 3.0),
               (D5, 1.26, 2.5, 0.36, "glass", 0.34, 3.3),
               (Fs5, 1.70, 2.2, 0.29, "bell", -0.28, 3.6),
               (A5, 2.10, 2.0, 0.24, "glass", 0.18, 4.0),
               (B5, 2.58, 1.8, 0.17, "bell", -0.15, 4.2),
               (D6, 2.98, 1.9, 0.15, "glass", 0.12, 4.6),
               (A5, 3.55, 1.7, 0.12, "bell", -0.18, 4.0)],
              [(D3, 0.0, 5.2, 0.30, -0.2, 1.1, "pad"),
               (A3, 0.15, 5.0, 0.24, 0.25, 1.0, "choir"),
               (Fs4, 0.75, 4.3, 0.18, -0.1, 0.9, "choir"),
               (E5, 2.2, 3.6, 0.10, 0.2, 1.0, "pad")], tail=1.2)
    # Logon: bright four-note glass chime with a soft choir bed.
    write_wav(os.path.join(out, "logon.wav"), 3.2,
              [(A4, 0.08, 1.7, 0.46, "piano", -0.2, 2.8),
               (Cs5, 0.36, 1.7, 0.40, "glass", 0.25, 3.1),
               (E5, 0.65, 1.8, 0.35, "bell", -0.15, 3.4),
               (A5, 0.98, 1.8, 0.28, "glass", 0.20, 3.8),
               (Cs5 * 2, 1.38, 1.5, 0.16, "bell", 0.0, 4.2)],
              [(A3, 0.0, 3.2, 0.26, 0.0, 1.2, "pad"),
               (E4, 0.15, 2.9, 0.18, 0.1, 1.0, "choir")], tail=1.0)
    # Logoff / shutdown: gentle falling glass chime.
    write_wav(os.path.join(out, "logoff.wav"), 3.0,
              [(A5, 0.05, 1.4, 0.30, "glass", 0.2, 3.5),
               (Fs5, 0.34, 1.6, 0.34, "bell", -0.2, 3.3),
               (D5, 0.66, 1.8, 0.38, "piano", 0.15, 2.9),
               (A4, 1.04, 1.6, 0.40, "glass", -0.1, 2.7),
               (D4, 1.48, 1.5, 0.26, "piano", 0.05, 2.6)],
              [(D3, 0.0, 3.0, 0.26, 0.0, 1.2, "pad"),
               (A3, 0.3, 2.6, 0.16, 0.1, 1.0, "choir")], tail=1.0)
    # Notification: three soft sparkle notes.
    write_wav(os.path.join(out, "notify.wav"), 1.5,
              [(E5, 0.02, 0.8, 0.42, "glass", -0.15, 4.2),
               (B5, 0.20, 0.9, 0.33, "bell", 0.20, 4.6),
               (E5 * 2, 0.40, 0.8, 0.18, "glass", -0.05, 5.0)],
              [(A3, 0.0, 1.4, 0.10, 0.0, 1.5, "pad")], tail=0.9)
    # Positive: friendly rising chord.
    write_wav(os.path.join(out, "positive.wav"), 1.8,
              [(C5, 0.02, 0.9, 0.34, "glass", -0.2, 3.8),
               (E5, 0.16, 0.9, 0.32, "bell", 0.0, 3.9),
               (G5, 0.30, 1.0, 0.29, "glass", 0.2, 4.0),
               (C5 * 2, 0.48, 0.9, 0.18, "bell", -0.1, 4.5)],
              [(C4, 0.0, 1.7, 0.12, 0.0, 1.4, "choir")], tail=0.9)
    # Warning: soft descending minor pair.
    write_wav(os.path.join(out, "warning.wav"), 1.3,
              [(F5, 0.02, 0.6, 0.34, "glass", -0.1, 4.2),
               (E5, 0.25, 0.7, 0.33, "bell", 0.15, 4.2),
               (D5, 0.52, 0.7, 0.24, "glass", 0.0, 4.4)],
              [(D4, 0.0, 1.2, 0.10, 0.0, 1.6, "pad")], tail=0.8)
    # Error: warm falling three-note motif with a low pulse.
    write_wav(os.path.join(out, "error.wav"), 1.5,
              [(A4, 0.02, 0.8, 0.40, "piano", -0.2, 3.7),
               (F4, 0.28, 0.9, 0.44, "glass", 0.2, 3.4),
               (D4, 0.58, 0.8, 0.34, "piano", 0.0, 3.2)],
              [(D3, 0.0, 1.4, 0.18, 0.0, 1.5, "choir")], tail=0.9)


# ------------------------- Crazy Error original tune -------------------------

def add_square(left, right, freq, start, dur, amp, pan=0.0, duty=0.5):
    n0 = int(start * SR)
    count = min(int(dur * SR), len(left) - n0)
    if count <= 0:
        return
    gl = math.sqrt((1.0 - pan) * 0.5)
    gr = math.sqrt((1.0 + pan) * 0.5)
    scale = amp * 2.0 * math.pi * freq / SR
    phase = 0.0
    for i in range(count):
        t = i / SR
        env = min(1.0, t / 0.004) * max(0.0, 1.0 - t / dur) ** 0.55
        phase += scale
        v = 1.0 if (phase % (2.0 * math.pi)) < (2.0 * math.pi * duty) else -1.0
        v *= env * amp
        left[n0 + i] += v * gl
        right[n0 + i] += v * gr


def add_triangle(left, right, freq, start, dur, amp, pan=0.0):
    n0 = int(start * SR)
    count = min(int(dur * SR), len(left) - n0)
    if count <= 0:
        return
    gl = math.sqrt((1.0 - pan) * 0.5)
    gr = math.sqrt((1.0 + pan) * 0.5)
    step = freq / SR
    phase = 0.0
    for i in range(count):
        t = i / SR
        env = min(1.0, t / 0.006) * max(0.0, 1.0 - t / dur) ** 0.7
        phase = (phase + step) % 1.0
        v = 4.0 * abs(phase - 0.5) - 1.0
        v *= env * amp
        left[n0 + i] += v * gl
        right[n0 + i] += v * gr


def add_sine(left, right, freq, start, dur, amp, sweep=0.0):
    n0 = int(start * SR)
    count = min(int(dur * SR), len(left) - n0)
    if count <= 0:
        return
    two_pi = 2.0 * math.pi
    for i in range(count):
        t = i / SR
        f = freq * (1.0 + sweep * t / dur)
        env = min(1.0, t / 0.002) * max(0.0, 1.0 - t / dur) ** 1.4
        v = math.sin(two_pi * f * t) * env * amp
        left[n0 + i] += v
        right[n0 + i] += v


def add_noise(left, right, start, dur, amp, seed=1, pan=0.0):
    n0 = int(start * SR)
    count = min(int(dur * SR), len(left) - n0)
    if count <= 0:
        return
    state = (seed * 1103515245 + 12345) & 0x7fffffff
    gl = math.sqrt((1.0 - pan) * 0.5)
    gr = math.sqrt((1.0 + pan) * 0.5)
    prev = 0.0
    for i in range(count):
        state = (state * 1103515245 + 12345) & 0x7fffffff
        noise = (state / float(0x7fffffff)) * 2.0 - 1.0
        # Slight high-pass for a crisp chip hi-hat or snare.
        out = noise - prev * 0.55
        prev = noise
        t = i / SR
        env = min(1.0, t / 0.001) * max(0.0, 1.0 - t / dur) ** 1.5
        left[n0 + i] += out * env * amp * gl
        right[n0 + i] += out * env * amp * gr


NOTE_BY_NAME = {
    "A2": 110.0, "B2": 123.47, "C#3": 138.59, "D3": 146.83, "E3": 164.81,
    "F#3": 185.0, "G3": 196.0, "A3": 220.0, "B3": 246.94, "C#4": 277.18,
    "D4": 293.66, "E4": 329.63, "F#4": 369.99, "G4": 392.0, "A4": 440.0,
    "B4": 493.88, "C#5": 554.37, "D5": 587.33, "E5": 659.25, "F#5": 739.99,
    "G5": 783.99, "A5": 880.0, "B5": 987.77, "D6": 1174.66,
}


def write_crazy_tune(path):
    """Write a 24 second, 160 BPM original chiptune loop for Crazy Error."""
    bpm = 160.0
    beat = 60.0 / bpm
    bars = 16
    total_beats = bars * 4
    duration = total_beats * beat
    total = int(duration * SR)
    left = [0.0] * total
    right = [0.0] * total
    # D major / G / Bm / A progression with original melodies.
    chords = [
        ("D3", ["D4", "F#4", "A4", "D5"]),
        ("G3", ["G4", "B4", "D5", "G5"]),
        ("B2", ["B3", "D4", "F#4", "B4"]),
        ("A2", ["A3", "C#4", "E4", "A4"]),
    ]
    lead_phrases = [
        ["F#5", "A5", "B5", "A5", "F#5", "D5", "E5", "F#5"],
        ["G5", "B5", "D6", "B5", "A5", "F#5", "E5", "D5"],
        ["D5", "F#5", "B5", "A5", "F#5", "E5", "D5", "F#5"],
        ["E5", "A5", "C#5", "E5", "A5", "B5", "A5", "E5"],
    ]
    for bar in range(bars):
        bar_start = bar * 4 * beat
        root, arp = chords[bar % 4]
        phrase = lead_phrases[(bar // 4 + bar) % 4]
        # Driving 16th-note square arpeggio.
        for step in range(16):
            t = bar_start + step * beat / 4.0
            note = arp[[0, 1, 2, 3, 2, 1, 0, 2][step % 8]]
            add_square(left, right, NOTE_BY_NAME[note], t, beat * 0.24, 0.105,
                       pan=-0.35 if step % 2 else 0.35, duty=0.25)
        # Triangle bass on 8th notes.
        for step in range(8):
            t = bar_start + step * beat / 2.0
            add_triangle(left, right, NOTE_BY_NAME[root], t, beat * 0.42,
                         0.19 if step % 2 == 0 else 0.13)
        # Original lead melody on 8th notes.
        for step, note in enumerate(phrase):
            t = bar_start + step * beat / 2.0
            add_square(left, right, NOTE_BY_NAME[note], t, beat * 0.44, 0.115,
                       pan=0.1 if step % 2 else -0.1, duty=0.5)
        # Chip drums: kick, snare and 16th hi-hats.
        for b in range(4):
            t = bar_start + b * beat
            if b in (0, 2):
                add_sine(left, right, 150.0, t, 0.12, 0.26, sweep=-0.65)
            if b in (1, 3):
                add_noise(left, right, t, 0.10, 0.14, seed=bar * 7 + b, pan=0.15)
        for step in range(16):
            t = bar_start + step * beat / 4.0
            add_noise(left, right, t, 0.03, 0.035 if step % 2 else 0.055,
                      seed=bar * 16 + step, pan=-0.25 if step % 2 else 0.25)
    peak = max(1e-9, max(max(abs(v) for v in left), max(abs(v) for v in right)))
    scale = 0.78 / peak
    frames = bytearray()
    for i in range(total):
        l = max(-1.0, min(1.0, left[i] * scale))
        r = max(-1.0, min(1.0, right[i] * scale))
        frames += struct.pack("<hh", int(l * 32767), int(r * 32767))
    with wave.open(path, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(bytes(frames))
    print("wrote", path, "%.2fs" % (total / SR))


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "/tmp/sounds-wav"
    os.makedirs(out, exist_ok=True)
    write_system_sounds(out)
    write_crazy_tune(os.path.join(out, "crazy-error.wav"))


if __name__ == "__main__":
    main()
