#!/usr/bin/env python3
"""Generate original Longhorn-style chime sounds and a fast tune for sabyOS.

All audio is new synthesized waveform data. No Microsoft or third-party audio
files are used. The system sounds use slow-attack choir and string pads,
warm electric-piano notes, glassy inharmonic bells, a wide stereo room echo
and long soft tails. The Crazy Error app uses its own fast original chiptune.

Run: python3 tools/make-sounds.py /tmp/sounds-wav
"""
import math
import os
import shutil
import struct
import sys
import wave

SR = 44100


def add_tone(left, right, freq, start, dur, amp, kind="bell", pan=0.0, decay=3.0):
    """Add one synthesized voice. All timbres are original waveform recipes."""
    n0 = int(start * SR)
    count = min(int(dur * SR), len(left) - n0)
    if count <= 0:
        return
    if kind == "bell":
        partials = [(1.0, 1.0, decay), (2.0, 0.34, decay * 1.35),
                    (3.01, 0.16, decay * 1.7), (4.02, 0.08, decay * 2.2),
                    (5.43, 0.05, decay * 2.8), (6.8, 0.025, decay * 3.4)]
        attack = 0.010
        voices = ((1.0, 0.0),)
    elif kind == "glass":
        partials = [(1.0, 1.0, decay * 1.1), (2.01, 0.24, decay * 1.6),
                    (3.02, 0.12, decay * 2.1), (4.98, 0.075, decay * 2.8),
                    (7.01, 0.045, decay * 3.5), (8.53, 0.02, decay * 4.2)]
        attack = 0.005
        voices = ((1.0, 0.0),)
    elif kind == "piano":
        partials = [(1.0, 1.0, decay * 0.8), (2.002, 0.46, decay * 1.2),
                    (3.008, 0.22, decay * 1.7), (4.018, 0.11, decay * 2.3),
                    (5.035, 0.055, decay * 2.9), (6.06, 0.028, decay * 3.6)]
        attack = 0.012
        voices = ((1.0, 0.0012), (1.0, -0.0012))
    elif kind == "choir":
        partials = [(1.0, 1.0, decay * 0.30), (2.0, 0.38, decay * 0.42),
                    (3.0, 0.22, decay * 0.56), (4.0, 0.11, decay * 0.72),
                    (5.0, 0.06, decay * 0.90), (6.0, 0.03, decay * 1.10)]
        attack = 0.50
        voices = ((1.0, 0.0030), (1.0, -0.0030))
    else:  # warm string pad
        partials = [(1.0, 1.0, decay * 0.26), (2.0, 0.32, decay * 0.36),
                    (3.0, 0.16, decay * 0.48), (4.0, 0.075, decay * 0.60),
                    (5.0, 0.035, decay * 0.76)]
        attack = 0.62
        voices = ((1.0, 0.0020), (1.0, -0.0020))
    two_pi = 2.0 * math.pi
    voice_count = len(voices)
    for vi, (v_gain, detune) in enumerate(voices):
        spread = 0.0 if voice_count == 1 else (vi - (voice_count - 1) / 2.0) * 0.34
        p = max(-1.0, min(1.0, pan + spread))
        gain_l = math.sqrt((1.0 - p) * 0.5) * v_gain / math.sqrt(voice_count)
        gain_r = math.sqrt((1.0 + p) * 0.5) * v_gain / math.sqrt(voice_count)
        vrate = 4.2 + 0.65 * vi
        for i in range(count):
            t = i / SR
            env_attack = min(1.0, t / attack) if attack else 1.0
            if kind in ("pad", "choir"):
                env_attack = 1.0 - math.exp(-t / (0.64 if kind == "pad" else 0.46))
            remaining = dur - t
            fade = min(1.0, remaining / 0.18) if remaining < 0.18 else 1.0
            drift = 1.0 + detune
            if kind in ("choir", "pad"):
                # Slow organic pitch drift and gentle vibrato.
                drift += 0.0022 * math.sin(two_pi * vrate * t + vi * 0.7)
                drift += 0.0009 * math.sin(two_pi * 0.37 * t + vi)
            val = 0.0
            base = two_pi * freq * drift * t
            for ratio, weight, dec in partials:
                env = env_attack * fade * math.exp(-t * dec / dur)
                val += weight * env * math.sin(base * ratio)
            val *= amp
            left[n0 + i] += val * gain_l
            right[n0 + i] += val * gain_r


def add_echo(left, right, taps=((0.13, 0.20), (0.23, 0.16), (0.37, 0.125),
                                  (0.55, 0.09), (0.81, 0.06), (1.09, 0.038))):
    """Add a wide stereo cross-echo for an airy Longhorn-style room sound."""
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


def add_air(left, right, start, dur, amp, start_hz=300.0, end_hz=2600.0,
            attack=1.8, release=2.6, seed=7):
    """Add a soft airy noise swell with a moving low-pass filter."""
    n0 = int(start * SR)
    count = min(int(dur * SR), len(left) - n0)
    if count <= 0:
        return
    two_pi = 2.0 * math.pi
    hp_a = 1.0 - math.exp(-two_pi * 95.0 / SR)
    for side, target in ((0, left), (1, right)):
        state = (seed * 1103515245 + 12345 + side * 7919) & 0x7fffffff
        lp = 0.0
        hp_lp = 0.0
        for i in range(count):
            t = i / SR
            u = min(1.0, t / max(0.001, attack))
            v = min(1.0, (dur - t) / max(0.001, release))
            env = (u * u * (3.0 - 2.0 * u)) * (v * v * (3.0 - 2.0 * v))
            frac = t / max(0.001, dur)
            fc = start_hz * (end_hz / start_hz) ** frac
            a = 1.0 - math.exp(-two_pi * fc / SR)
            state = (state * 1103515245 + 12345) & 0x7fffffff
            white = (state / float(0x7fffffff)) * 2.0 - 1.0
            lp += a * (white - lp)
            hp_lp += hp_a * (lp - hp_lp)
            target[n0 + i] += (lp - hp_lp) * env * amp


def make(duration, notes, pads=None, tail=1.0, echo=True, peak_level=0.86, air=None):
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
    for spec in (air or []):
        add_air(left, right, spec[0], spec[1], spec[2], spec[3], spec[4],
                spec[5], spec[6], spec[7] if len(spec) > 7 else 7)
    if echo:
        left, right = add_echo(left, right)
    # Smooth fade at the very end so the sound stops without a click.
    fade_samples = int(0.55 * SR)
    for i in range(max(0, total - fade_samples), total):
        k = (total - i) / float(fade_samples)
        left[i] *= k
        right[i] *= k
    peak = max(1e-9, max(max(abs(v) for v in left), max(abs(v) for v in right)))
    scale = peak_level / peak
    frames = bytearray()
    for i in range(total):
        l = max(-1.0, min(1.0, left[i] * scale))
        r = max(-1.0, min(1.0, right[i] * scale))
        frames += struct.pack("<hh", int(l * 32767), int(r * 32767))
    return frames, total


def write_wav(path, duration, notes, pads=None, tail=1.0, echo=True, peak=0.86, air=None):
    frames, total = make(duration, notes, pads, tail, echo, peak, air)
    with wave.open(path, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(bytes(frames))
    print("wrote", path, "%.2fs" % (total / SR))


# Note frequencies (Hz). The system sounds use a warm D/A/C major palette.
D2, A2, C3, D3, E3, Fs3, G3, A3, C4, D4, E4, F4, Fs4, G4, Gs4, A4, B4 = (
    73.42, 110.0, 130.81, 146.83, 164.81, 185.0, 196.0, 220.0, 261.63, 293.66,
    329.63, 349.23, 369.99, 392.0, 415.30, 440.0, 493.88)
Cs4 = 277.18
C5, Cs5, D5, E5, F5, Fs5, G5, Gs5, A5, B5, C6, Cs6, D6, E6, Fs6, A6 = (
    523.25, 554.37, 587.33, 659.25, 698.46, 739.99, 783.99, 830.61, 880.0,
    987.77, 1046.50, 1108.73, 1174.66, 1318.51, 1479.98, 1760.0)


def write_system_sounds(out):
    # Startup (about 7.3 s): original Longhorn-beta-style sound. A soft airy
    # swell opens into a dreamy D-Lydian (D-E-F#-G#-A-B-C#) choir and string
    # pad, with glassy bells, warm piano and a long hall tail. No Microsoft
    # or third-party audio is used.
    write_wav(os.path.join(out, "startup.wav"), 5.95,
              [(A4, 0.18, 4.5, 0.26, "piano", -0.12, 2.4),
               (A4, 0.18, 4.4, 0.12, "glass", 0.15, 2.8),
               (D5, 0.62, 4.4, 0.29, "bell", 0.10, 2.5),
               (D5, 0.62, 4.2, 0.15, "glass", -0.16, 2.8),
               (E5, 1.06, 4.2, 0.21, "glass", 0.08, 3.0),
               (Fs5, 1.38, 4.2, 0.30, "piano", -0.10, 2.6),
               (Fs5, 1.38, 4.0, 0.14, "glass", 0.18, 2.9),
               (Gs5, 1.84, 3.7, 0.19, "glass", 0.06, 3.2),
               (A5, 2.22, 4.0, 0.31, "bell", 0.08, 2.6),
               (A5, 2.22, 3.8, 0.16, "glass", -0.18, 2.9),
               (Cs6, 2.78, 3.2, 0.13, "glass", 0.14, 3.3),
               (D6, 3.12, 3.4, 0.20, "bell", 0.0, 2.9),
               (E6, 3.64, 2.9, 0.12, "glass", -0.10, 3.4),
               (Fs6, 3.98, 2.8, 0.085, "glass", 0.12, 3.6),
               (A6, 4.34, 2.5, 0.055, "glass", -0.08, 3.8),
               (D6, 4.84, 2.2, 0.060, "piano", 0.10, 3.3)],
              [(D2, 0.0, 5.95, 0.17, 0.0, 1.1, "pad"),
               (A2, 0.04, 5.91, 0.13, -0.18, 1.0, "pad"),
               (D3, 0.10, 5.80, 0.13, 0.22, 1.0, "choir"),
               (Fs3, 0.28, 5.65, 0.12, -0.22, 0.95, "choir"),
               (A3, 0.55, 5.40, 0.11, 0.18, 0.95, "choir"),
               (Cs4, 0.95, 5.00, 0.075, -0.12, 0.9, "choir"),
               (E4, 1.35, 4.60, 0.070, 0.14, 0.9, "choir"),
               (Gs4, 2.10, 4.00, 0.055, -0.16, 0.9, "choir"),
               (A4, 2.70, 3.20, 0.050, 0.14, 0.9, "choir"),
               (D5, 3.30, 2.60, 0.038, -0.10, 1.0, "pad")],
              tail=1.35, peak=0.62,
              air=[(0.0, 6.7, 0.055, 240.0, 2800.0, 1.9, 3.2, 17)])
    # Logon (about 4.5 s): short warm rising D-major four-note greeting.
    write_wav(os.path.join(out, "logon.wav"), 3.35,
              [(D4, 0.06, 2.5, 0.26, "piano", -0.15, 2.6),
               (Fs4, 0.32, 2.5, 0.24, "glass", 0.15, 2.8),
               (A4, 0.60, 2.5, 0.24, "bell", -0.08, 2.9),
               (D5, 0.90, 2.4, 0.22, "glass", 0.10, 3.0),
               (Fs5, 1.22, 2.3, 0.16, "piano", -0.10, 3.0),
               (A5, 1.54, 2.2, 0.11, "bell", 0.08, 3.3),
               (D6, 1.88, 2.0, 0.065, "glass", 0.0, 3.7)],
              [(D2, 0.0, 3.35, 0.15, 0.0, 1.15, "pad"),
               (A2, 0.05, 3.30, 0.11, -0.18, 1.0, "pad"),
               (D3, 0.12, 3.20, 0.12, 0.22, 1.0, "choir"),
               (A3, 0.38, 2.90, 0.095, -0.20, 0.95, "choir"),
               (Fs4, 0.95, 2.40, 0.065, 0.14, 0.9, "choir")], tail=1.10, peak=0.40)
    # Shutdown / logoff (about 6 s): original Longhorn-beta-style sound. A
    # soft descending D-major motif (A5-F#5-E5-D5-A4-F#4-D4) with glassy
    # bells, warm piano, a fading choir and a gentle falling air sweep.
    shutdown_path = os.path.join(out, "shutdown.wav")
    write_wav(shutdown_path, 4.60,
              [(A5, 0.10, 3.8, 0.26, "glass", 0.12, 2.9),
               (A5, 0.10, 3.6, 0.11, "bell", -0.12, 2.5),
               (Fs5, 0.56, 3.8, 0.27, "piano", -0.12, 2.6),
               (Fs5, 0.56, 3.6, 0.12, "glass", 0.12, 2.8),
               (E5, 1.02, 3.6, 0.21, "glass", 0.08, 3.0),
               (D5, 1.42, 3.8, 0.29, "bell", 0.10, 2.7),
               (D5, 1.42, 3.6, 0.12, "piano", -0.12, 2.5),
               (A4, 1.96, 3.4, 0.25, "glass", -0.08, 2.8),
               (A4, 1.96, 3.2, 0.11, "bell", 0.16, 2.7),
               (Fs4, 2.52, 3.0, 0.18, "piano", 0.08, 2.7),
               (D4, 3.04, 2.8, 0.18, "piano", -0.05, 2.5),
               (D4, 3.04, 2.6, 0.075, "glass", 0.07, 3.0),
               (D5, 3.48, 2.2, 0.050, "glass", 0.0, 3.5)],
              [(D2, 0.0, 4.60, 0.16, 0.0, 1.1, "pad"),
               (A2, 0.06, 4.50, 0.12, -0.16, 1.0, "pad"),
               (D3, 0.14, 4.35, 0.12, 0.22, 1.0, "choir"),
               (Fs3, 0.42, 4.00, 0.10, -0.20, 0.95, "choir"),
               (A3, 0.84, 3.55, 0.085, 0.16, 0.95, "choir"),
               (Cs4, 1.35, 3.00, 0.060, -0.12, 0.9, "choir")],
              tail=1.45, peak=0.42,
              air=[(0.0, 5.4, 0.050, 2500.0, 220.0, 0.35, 3.2, 29)])
    logoff_path = os.path.join(out, "logoff.wav")
    shutil.copyfile(shutdown_path, logoff_path)
    print("wrote", logoff_path, "(copy of shutdown)")
    # Notification (about 2.1 s): three soft sparkling glass notes.
    write_wav(os.path.join(out, "notify.wav"), 1.42,
              [(E5, 0.02, 0.95, 0.30, "glass", -0.15, 4.1),
               (B5, 0.22, 1.0, 0.235, "bell", 0.20, 4.4),
               (E6, 0.42, 0.90, 0.14, "glass", -0.06, 4.8),
               (B5, 0.64, 0.72, 0.065, "piano", 0.12, 3.8)],
              [(A3, 0.0, 1.40, 0.075, 0.0, 1.5, "pad"),
               (E4, 0.12, 1.30, 0.05, 0.14, 1.4, "choir")], tail=0.66, peak=0.15)
    # Positive (about 2.8 s): friendly rising C-major 9 sparkle chord.
    write_wav(os.path.join(out, "positive.wav"), 2.12,
              [(C5, 0.02, 1.25, 0.27, "piano", -0.20, 3.4),
               (E5, 0.18, 1.30, 0.25, "glass", -0.05, 3.5),
               (G5, 0.36, 1.35, 0.23, "bell", 0.16, 3.6),
               (B5, 0.58, 1.35, 0.18, "glass", -0.14, 3.8),
               (D6, 0.82, 1.30, 0.13, "bell", 0.10, 4.0),
               (E6, 1.08, 1.15, 0.075, "glass", -0.08, 4.3)],
              [(C3, 0.0, 2.12, 0.115, 0.0, 1.3, "pad"),
               (G3, 0.12, 2.05, 0.095, 0.22, 1.2, "choir"),
               (C4, 0.32, 1.90, 0.075, -0.22, 1.1, "choir"),
               (E4, 0.58, 1.70, 0.055, 0.12, 1.0, "choir")], tail=0.68, peak=0.32)
    # Warning (about 2.8 s): gentle falling minor motif, warm not harsh.
    write_wav(os.path.join(out, "warning.wav"), 2.18,
              [(D5, 0.02, 1.10, 0.24, "glass", -0.12, 3.7),
               (C5, 0.26, 1.15, 0.225, "bell", 0.16, 3.6),
               (A4, 0.50, 1.20, 0.23, "glass", -0.10, 3.5),
               (G4, 0.78, 1.15, 0.17, "piano", 0.10, 3.2),
               (A4, 1.12, 1.05, 0.095, "glass", 0.0, 3.8)],
              [(D3, 0.0, 2.18, 0.115, 0.02, 1.35, "pad"),
               (A3, 0.12, 2.10, 0.08, -0.14, 1.25, "choir"),
               (F4, 0.38, 1.80, 0.05, 0.16, 1.1, "pad")], tail=0.62, peak=0.18)
    # Error (about 1.85 s): soft falling D-minor electric piano phrase.
    write_wav(os.path.join(out, "error.wav"), 1.32,
              [(A4, 0.02, 0.95, 0.28, "piano", -0.20, 3.3),
               (F4, 0.24, 1.00, 0.27, "glass", 0.20, 3.2),
               (D4, 0.48, 0.95, 0.235, "piano", 0.0, 3.0),
               (A3, 0.78, 0.80, 0.10, "glass", 0.0, 3.6)],
              [(D3, 0.0, 1.32, 0.105, 0.0, 1.35, "choir"),
               (A3, 0.06, 1.25, 0.065, 0.14, 1.3, "pad")], tail=0.53, peak=0.27)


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
    "D2": 73.42, "E2": 82.41, "F#2": 92.50, "G2": 98.0, "A2": 110.0,
    "B2": 123.47, "C#3": 138.59, "D3": 146.83, "E3": 164.81,
    "F#3": 185.0, "G3": 196.0, "A3": 220.0, "B3": 246.94, "C#4": 277.18,
    "D4": 293.66, "E4": 329.63, "F#4": 369.99, "G4": 392.0, "A4": 440.0,
    "B4": 493.88, "C#5": 554.37, "D5": 587.33, "E5": 659.25, "F#5": 739.99,
    "G5": 783.99, "A5": 880.0, "B5": 987.77, "C#6": 1108.73,
    "D6": 1174.66, "E6": 1318.51, "F#6": 1479.98,
}


def write_crazy_tune(path):
    """Write a fast 170 BPM original happy chiptune loop for Crazy Error."""
    bpm = 170.0
    beat = 60.0 / bpm
    step_dur = beat / 4.0
    bars = 16
    duration = bars * 4 * beat
    total = int(duration * SR)
    left = [0.0] * total
    right = [0.0] * total
    chords = [
        ("D2", ["D4", "F#4", "A4", "D5"]),
        ("B2", ["B3", "D4", "F#4", "B4"]),
        ("G2", ["G3", "B3", "D4", "G4"]),
        ("A2", ["A3", "C#4", "E4", "A4"]),
    ]
    # Original bouncy lead patterns: 16 sixteenth-note steps per bar.
    lead_bars = [
        ["F#5", "A5", "B5", "A5", "F#5", "A5", "D6", "-",
         "C#6", "B5", "A5", "B5", "F#5", "E5", "D5", "-"],
        ["D5", "F#5", "B5", "F#5", "D5", "F#5", "B5", "-",
         "A5", "B5", "C#6", "A5", "F#5", "E5", "D5", "-"],
        ["G5", "B5", "D6", "B5", "G5", "B5", "D6", "-",
         "E6", "D6", "B5", "D6", "G5", "F#5", "E5", "-"],
        ["E5", "A5", "C#6", "A5", "E5", "A5", "E6", "-",
         "D6", "C#6", "B5", "A5", "E5", "F#5", "A5", "-"],
        ["A5", "D6", "E6", "D6", "A5", "F#5", "A5", "-",
         "B5", "A5", "F#5", "A5", "D5", "E5", "F#5", "-"],
        ["B5", "D6", "F#6", "D6", "B5", "A5", "F#5", "-",
         "E5", "F#5", "B5", "F#5", "D5", "E5", "F#5", "-"],
        ["G5", "B5", "D6", "E6", "D6", "B5", "G5", "-",
         "A5", "B5", "D6", "B5", "G5", "A5", "B5", "-"],
        ["C#6", "A5", "E5", "A5", "C#6", "E6", "D6", "C#6",
         "B5", "A5", "E5", "F#5", "A5", "B5", "C#6", "-"],
    ]
    for bar in range(bars):
        bar_start = bar * 4 * beat
        root, arp = chords[bar % 4]
        pattern = lead_bars[bar % len(lead_bars)]
        second_half = bar >= 8
        # Soft 16th-note chord arpeggio under the lead.
        for step in range(16):
            t = bar_start + step * step_dur
            note = arp[[0, 1, 2, 3, 2, 1, 0, 2][step % 8]]
            add_square(left, right, NOTE_BY_NAME[note], t, step_dur * 0.72, 0.048,
                       pan=-0.4 if step % 2 else 0.4, duty=0.25)
        # Bouncy octave bass on 8th notes.
        for step in range(8):
            t = bar_start + step * beat / 2.0
            freq = NOTE_BY_NAME[root] * (2.0 if step % 2 else 1.0)
            add_triangle(left, right, freq, t, beat * 0.34, 0.20)
            add_square(left, right, freq, t, beat * 0.20, 0.055, duty=0.25)
        # Bright, fast square-wave lead melody with a light octave sparkle.
        for step, note in enumerate(pattern):
            if note == "-":
                continue
            t = bar_start + step * step_dur
            hold = 1.65 if (step + 1 < 16 and pattern[step + 1] == "-") else 0.86
            freq = NOTE_BY_NAME[note]
            add_square(left, right, freq, t, step_dur * hold, 0.135,
                       pan=0.12 if step % 2 else -0.12, duty=0.5)
            if second_half or step % 4 == 0:
                add_square(left, right, freq * 2.0, t, step_dur * 0.68, 0.038,
                           pan=-0.25 if step % 2 else 0.25, duty=0.25)
        # Fast dance drums: four-on-floor kick, clap on 2 and 4, crisp hats.
        for b in range(4):
            t = bar_start + b * beat
            add_sine(left, right, 155.0, t, 0.115, 0.34, sweep=-0.70)
            if b in (1, 3):
                add_noise(left, right, t, 0.10, 0.19, seed=bar * 13 + b, pan=0.12)
                add_sine(left, right, 190.0, t, 0.065, 0.08, sweep=-0.45)
        if bar % 8 == 0:
            add_noise(left, right, bar_start, 0.32, 0.09, seed=bar + 101, pan=0.0)
        for step in range(16):
            t = bar_start + step * step_dur
            add_noise(left, right, t, 0.026, 0.060 if step % 2 == 0 else 0.034,
                      seed=bar * 32 + step, pan=-0.3 if step % 2 else 0.3)
            if step == 14:
                add_noise(left, right, t, 0.075, 0.045, seed=bar * 37 + step, pan=0.0)
    peak = max(1e-9, max(max(abs(v) for v in left), max(abs(v) for v in right)))
    scale = 0.82 / peak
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
