#!/usr/bin/env python3
"""Generate original Longhorn-style chime sounds for sabyOS.

The sounds are made from soft pads, glassy bells and warm piano-like chords.
They are inspired by the Longhorn/Vista era sound style, but they are all
new synthesized waveforms (no Microsoft audio files are used).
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
                    (5.43, 0.05, decay * 2.8)]
        attack = 0.012
    elif kind == "piano":
        partials = [(1.0, 1.0, decay * 0.8), (2.0, 0.45, decay * 1.2),
                    (3.0, 0.2, decay * 1.7), (4.0, 0.1, decay * 2.3),
                    (5.98, 0.05, decay * 3.0)]
        attack = 0.02
    else:  # warm pad / strings
        partials = [(1.0, 1.0, decay * 0.25), (2.0, 0.28, decay * 0.35),
                    (3.0, 0.12, decay * 0.45), (4.0, 0.05, decay * 0.55)]
        attack = 0.55
    two_pi = 2.0 * math.pi
    for i in range(count):
        t = i / SR
        env_attack = min(1.0, t / attack) if attack else 1.0
        if kind == "pad":
            env_attack = 1.0 - math.exp(-t / 0.55)
        # smooth fade out at the end of the note
        remaining = dur - t
        fade = min(1.0, remaining / 0.12) if remaining < 0.12 else 1.0
        val = 0.0
        for ratio, weight, dec in partials:
            env = env_attack * fade * math.exp(-t * dec / dur)
            val += weight * env * math.sin(two_pi * freq * ratio * t)
        val *= amp
        left[n0 + i] += val * gain_l
        right[n0 + i] += val * gain_r


def make(duration, notes, pads=None):
    total = int(duration * SR)
    left = [0.0] * total
    right = [0.0] * total
    for spec in (pads or []):
        add_tone(left, right, spec[0], spec[1], spec[2], spec[3],
                 kind="pad", pan=spec[4] if len(spec) > 4 else 0.0, decay=spec[5] if len(spec) > 5 else 1.0)
    for spec in notes:
        add_tone(left, right, spec[0], spec[1], spec[2], spec[3],
                 kind=spec[4] if len(spec) > 4 else "bell",
                 pan=spec[5] if len(spec) > 5 else 0.0,
                 decay=spec[6] if len(spec) > 6 else 3.0)
    peak = max(1e-9, max(max(abs(v) for v in left), max(abs(v) for v in right)))
    scale = 0.86 / peak
    frames = bytearray()
    for i in range(total):
        l = max(-1.0, min(1.0, left[i] * scale))
        r = max(-1.0, min(1.0, right[i] * scale))
        frames += struct.pack("<hh", int(l * 32767), int(r * 32767))
    return frames, total


def write_wav(path, duration, notes, pads=None):
    frames, total = make(duration, notes, pads)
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
F4, C5, F5 = 349.23, 523.25, 698.46


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "/tmp/sounds-wav"
    os.makedirs(out, exist_ok=True)
    # Startup / welcome: airy pad, rising glass arpeggio, warm resolve.
    write_wav(os.path.join(out, "startup.wav"), 4.4,
              [(D4, 0.15, 2.4, 0.50, "piano", -0.25, 3.0),
               (Fs4, 0.45, 2.2, 0.42, "bell", 0.20, 3.2),
               (A4, 0.75, 2.2, 0.40, "piano", -0.10, 3.0),
               (D5, 1.05, 2.4, 0.36, "bell", 0.35, 3.4),
               (Fs5, 1.40, 2.1, 0.28, "bell", -0.30, 3.8),
               (A5, 1.75, 1.9, 0.22, "bell", 0.20, 4.0),
               (D6, 2.25, 1.8, 0.13, "bell", -0.15, 4.6)],
              [(D3, 0.0, 4.4, 0.30, -0.2, 1.1),
               (A3, 0.2, 4.2, 0.22, 0.25, 1.0),
               (Fs4, 0.9, 3.5, 0.15, -0.1, 0.9)])
    # Logon: shorter bright chime.
    write_wav(os.path.join(out, "logon.wav"), 2.8,
              [(A4, 0.08, 1.6, 0.48, "piano", -0.2, 3.1),
               (Cs5, 0.34, 1.6, 0.40, "bell", 0.25, 3.3),
               (E5, 0.60, 1.7, 0.34, "bell", -0.15, 3.5),
               (A5, 0.92, 1.7, 0.25, "bell", 0.20, 3.9)],
              [(A3, 0.0, 2.8, 0.26, 0.0, 1.2), (E4, 0.15, 2.5, 0.16, 0.1, 1.0)])
    # Logoff / shutdown: gentle falling chime.
    write_wav(os.path.join(out, "logoff.wav"), 2.6,
              [(A5, 0.05, 1.3, 0.30, "bell", 0.2, 3.6),
               (Fs5, 0.32, 1.5, 0.35, "bell", -0.2, 3.4),
               (D5, 0.62, 1.7, 0.40, "piano", 0.15, 3.0),
               (A4, 0.98, 1.5, 0.42, "piano", -0.1, 2.8)],
              [(D3, 0.0, 2.6, 0.26, 0.0, 1.2), (A3, 0.3, 2.2, 0.14, 0.1, 1.0)])
    # Notification: two soft sparkle notes.
    write_wav(os.path.join(out, "notify.wav"), 1.3,
              [(E5, 0.02, 0.8, 0.44, "bell", -0.15, 4.5),
               (B5, 0.22, 0.9, 0.34, "bell", 0.20, 4.8)],
              [(A3, 0.0, 1.2, 0.10, 0.0, 1.5)])
    # Positive: friendly rising triad.
    write_wav(os.path.join(out, "positive.wav"), 1.6,
              [(C5, 0.02, 0.9, 0.36, "bell", -0.2, 4.0),
               (E5, 0.16, 0.9, 0.34, "bell", 0.0, 4.0),
               (G5, 0.30, 1.0, 0.30, "bell", 0.2, 4.2),
               (C5 * 2, 0.48, 0.9, 0.16, "bell", -0.1, 4.8)],
              [(C5 / 2, 0.0, 1.5, 0.10, 0.0, 1.4)])
    # Warning: soft minor second-like pair.
    write_wav(os.path.join(out, "warning.wav"), 1.1,
              [(F5, 0.02, 0.6, 0.36, "bell", -0.1, 4.5),
               (E5, 0.24, 0.7, 0.34, "bell", 0.15, 4.5)])
    # Error: low gentle falling pair with a soft pulse.
    write_wav(os.path.join(out, "error.wav"), 1.2,
              [(A4, 0.02, 0.7, 0.42, "piano", -0.2, 4.0),
               (F4, 0.26, 0.8, 0.46, "piano", 0.2, 3.8),
               (D4, 0.55, 0.6, 0.34, "piano", 0.0, 3.5)],
              [(D3, 0.0, 1.2, 0.16, 0.0, 1.6)])


if __name__ == "__main__":
    main()
