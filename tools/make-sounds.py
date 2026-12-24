#!/usr/bin/env python3
"""Generate original sabyOS system sounds and a fast tune.

Since version 1.6.0.19 the startup and shutdown/logoff chimes use the
"singing dot" instrument from the spinning-circles (Fourier epicycle)
drawing videos: a pen dot rides a chain of turning circles and sings. The
height of the dot sets the pitch, its sideways speed sets the loudness, and
each harmonic is one more circle around the note. Everything is synthesized
in this file (no sampled instruments, no SoundFont, no third-party audio).
The older FluidSynth startup/shutdown code stays below for reference only.
Other system chimes and the Crazy Error loop are new synthesized waveforms.

Run: python3 tools/make-sounds.py /tmp/sounds-wav
"""
import math
import os
import shutil
import struct
import subprocess
import sys
import tempfile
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
G2, B2, B3 = 98.0, 123.47, 246.94
C5, Cs5, D5, E5, F5, Fs5, G5, Gs5, A5, B5, C6, Cs6, D6, E6, Fs6, A6 = (
    523.25, 554.37, 587.33, 659.25, 698.46, 739.99, 783.99, 830.61, 880.0,
    987.77, 1046.50, 1108.73, 1174.66, 1318.51, 1479.98, 1760.0)


def _note_num(name):
    """Convert a note name like D4, F#5 or A#3 to a MIDI note number."""
    if isinstance(name, int):
        return name
    names = {"C": 0, "D": 2, "E": 4, "F": 5, "G": 7, "A": 9, "B": 11}
    i = 1
    accidental = 0
    while i < len(name) and name[i] in "#b":
        accidental += 1 if name[i] == "#" else -1
        i += 1
    return 12 * (int(name[i:]) + 1) + names[name[0]] + accidental


def _vlq(value):
    """Encode one MIDI variable-length quantity."""
    value = max(0, int(value))
    out = [value & 0x7F]
    value >>= 7
    while value:
        out.append((value & 0x7F) | 0x80)
        value >>= 7
    return bytes(reversed(out))


def _write_midi(path, parts, total_seconds, tick=480):
    """Write a format-1 MIDI file. At 60 BPM, one tick is 1/480 second."""
    tempo = 1000000  # microseconds per quarter note: 60 BPM
    tempo_track = bytearray()
    tempo_track += _vlq(0) + b"\xff\x51\x03" + tempo.to_bytes(3, "big")
    tempo_track += _vlq(0) + b"\xff\x58\x04\x04\x02\x18\x08"
    tempo_track += _vlq(int(round(total_seconds * tick))) + b"\xff\x2f\x00"

    def make_track(part):
        ch = part["channel"]
        ev = []
        ev.append((0, 0, bytes([0xC0 | ch, part.get("program", 0)])))
        for cc, key, default in ((7, "volume", 100), (10, "pan", 64),
                                 (91, "reverb", 115), (93, "chorus", 0),
                                 (11, "expression", 127)):
            ev.append((0, 0, bytes([0xB0 | ch, cc, part.get(key, default)])))
        for t, cc, val in part.get("cc", []):
            ev.append((max(0, int(round(t * tick))), 0,
                       bytes([0xB0 | ch, cc, max(0, min(127, int(val)))])))
        humanize = part.get("humanize", 0.008)
        for idx, (t, dur, name, vel) in enumerate(part.get("notes", [])):
            if humanize:
                h = ((idx * 2654435761 + ch * 97531 + 12345) & 0xFFFFFFFF) / 2**32 - 0.5
                t = max(0.0, t + h * humanize)
                vj = int((((idx * 40503 + ch * 97) % 17) - 8) * 0.55)
                vel = max(1, min(127, vel + vj))
            note = _note_num(name)
            on = max(0, int(round(t * tick)))
            off = max(on + 24, int(round((t + dur) * tick)))
            ev.append((on, 2, bytes([0x90 | ch, note, vel])))
            ev.append((off, 1, bytes([0x80 | ch, note, 0])))
        ev.sort(key=lambda item: (item[0], item[1], item[2]))
        trk = bytearray()
        last = 0
        for tk, _, data in ev:
            trk += _vlq(max(0, tk - last)) + data
            last = max(last, tk)
        end_tick = int(round(total_seconds * tick))
        trk += _vlq(max(0, end_tick - last)) + b"\xff\x2f\x00"
        return b"MTrk" + struct.pack(">I", len(trk)) + trk

    header = b"MThd" + struct.pack(">IHHH", 6, 1, 1 + len(parts), tick)
    with open(path, "wb") as fh:
        fh.write(header)
        fh.write(b"MTrk" + struct.pack(">I", len(tempo_track)) + tempo_track)
        for part in parts:
            fh.write(make_track(part))


def _render_fluidsynth(mid_path, wav_path, gain=0.55):
    """Render a MIDI file with FluidSynth and the FluidR3_GM SoundFont."""
    fs = os.environ.get("FLUIDSYNTH") or shutil.which("fluidsynth")
    if not fs or not os.path.isfile(fs):
        raise SystemExit("fluidsynth not found. Install fluidsynth and fluid-soundfont-gm, "
                         "or set FLUIDSYNTH and SABYOS_SOUNDFONT.")
    sf2 = os.environ.get("SABYOS_SOUNDFONT", "/usr/share/sounds/sf2/FluidR3_GM.sf2")
    if not os.path.isfile(sf2):
        raise SystemExit("SoundFont not found: %s (install fluid-soundfont-gm or set "
                         "SABYOS_SOUNDFONT)." % sf2)
    cmd = [fs, "-ni", "-q", "-F", wav_path, "-O", "s16", "-T", "wav",
           "-r", str(SR), "-g", str(gain), "-R", "1", "-C", "0",
           "-o", "synth.reverb.room-size=0.84",
           "-o", "synth.reverb.damp=0.30",
           "-o", "synth.reverb.width=1.0",
           "-o", "synth.reverb.level=0.62", sf2, mid_path]
    proc = subprocess.run(cmd, capture_output=True, text=True)
    if proc.returncode != 0 or not os.path.isfile(wav_path):
        raise SystemExit("fluidsynth failed (%d): %s" % (proc.returncode, proc.stderr[-800:]))


def _finish_sampled(in_wav, out_wav, duration, air, peak_level, fade_out):
    """Mix the soft air layer, trim, fade and normalize a rendered 16-bit WAV."""
    with wave.open(in_wav, "rb") as w:
        if w.getnchannels() != 2 or w.getsampwidth() != 2 or w.getframerate() != SR:
            raise SystemExit("unexpected FluidSynth output format")
        nf = w.getnframes()
        raw = w.readframes(nf)
    values = struct.unpack("<%dh" % (nf * 2), raw)
    left = [values[i] / 32768.0 for i in range(0, len(values), 2)]
    right = [values[i] / 32768.0 for i in range(1, len(values), 2)]
    total = int(round(duration * SR))
    if len(left) < total:
        pad = total - len(left)
        left.extend([0.0] * pad)
        right.extend([0.0] * pad)
    else:
        left = left[:total]
        right = right[:total]
    for spec in (air or []):
        add_air(left, right, spec[0], spec[1], spec[2], spec[3], spec[4],
                spec[5], spec[6], spec[7] if len(spec) > 7 else 7)
    fade_in = min(total, int(0.012 * SR))
    for i in range(fade_in):
        k = i / float(max(1, fade_in))
        left[i] *= k
        right[i] *= k
    fade_n = min(total, int(fade_out * SR))
    for i in range(fade_n):
        k = 0.5 * (1.0 + math.cos(math.pi * i / float(max(1, fade_n - 1))))
        idx = total - fade_n + i
        left[idx] *= k
        right[idx] *= k
    peak = max(1e-9, max(max(abs(v) for v in left), max(abs(v) for v in right)))
    scale = peak_level / peak
    frames = bytearray()
    energy = 0.0
    for i in range(total):
        l = max(-1.0, min(1.0, left[i] * scale))
        r = max(-1.0, min(1.0, right[i] * scale))
        energy += l * l + r * r
        frames += struct.pack("<hh", int(l * 32767), int(r * 32767))
    with wave.open(out_wav, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(bytes(frames))
    rms = math.sqrt(energy / (2.0 * total))
    print("wrote", out_wav, "%.2fs peak %.3f rms %.4f" % (total / SR, peak_level, rms))


def _startup_parts():
    pad_cc = [(0.0, 11, 30), (1.2, 11, 78), (2.6, 11, 105),
              (4.7, 11, 108), (6.2, 11, 86), (7.9, 11, 30)]
    parts = []

    def add(channel, program, volume, pan, notes, reverb=115, cc=None, humanize=0.008):
        parts.append({"channel": channel, "program": program, "volume": volume,
                      "pan": pan, "reverb": reverb, "cc": cc or [],
                      "notes": notes, "humanize": humanize})

    # Acoustic grand piano: gentle D-Lydian melody and soft left-hand chords.
    add(0, 0, 108, 58, [
        (0.32, 1.00, "A4", 64), (0.74, 1.00, "D5", 70),
        (1.18, 0.95, "E5", 64), (1.60, 1.25, "F#5", 74),
        (2.14, 0.80, "E5", 60), (2.46, 0.88, "G#5", 66),
        (2.84, 0.90, "F#5", 66), (3.26, 0.90, "E5", 62),
        (3.68, 1.00, "D5", 68), (4.26, 0.80, "C#5", 62),
        (4.66, 0.95, "D5", 72), (5.10, 0.95, "F#5", 74),
        (5.50, 1.00, "A5", 76), (5.90, 0.65, "G#5", 62),
        (6.16, 0.66, "F#5", 62), (6.46, 2.60, "D5", 68),
        (6.50, 2.40, "D6", 48),
        (0.36, 2.00, "D3", 43), (0.36, 2.00, "A3", 41),
        (2.45, 1.85, "E3", 40), (2.45, 1.85, "B3", 38),
        (4.85, 2.35, "D3", 44), (4.85, 2.35, "A3", 41),
        (4.90, 2.25, "F#4", 38),
    ])
    # Orchestral harp arpeggios.
    harp = []
    for i, n in enumerate(["D3", "A3", "D4", "F#4", "A4", "D5", "E5", "F#5"]):
        harp.append((0.12 + i * 0.29, 1.15, n, 52 + (i % 3) * 4))
    for i, n in enumerate(["E3", "B3", "E4", "G#4", "B4", "E5", "G#5", "B5"]):
        harp.append((2.52 + i * 0.29, 1.15, n, 48 + (i % 3) * 4))
    for i, n in enumerate(["D3", "A3", "D4", "F#4", "A4", "D5", "F#5", "A5", "D6"]):
        harp.append((4.92 + i * 0.28, 1.25, n, 50 + (i % 3) * 4))
    add(1, 46, 96, 78, harp)
    # Glockenspiel and celesta sparkles.
    add(2, 9, 82, 42, [
        (1.38, 0.55, "D6", 44), (2.18, 0.50, "A5", 40),
        (3.34, 0.60, "E6", 42), (4.30, 0.65, "F#6", 40),
        (5.42, 0.65, "A6", 38), (6.48, 0.80, "D6", 42),
        (7.00, 1.00, "A6", 32),
    ])
    add(3, 8, 78, 86, [
        (0.60, 0.60, "A5", 38), (2.58, 0.65, "B5", 36),
        (3.86, 0.65, "F#6", 34), (5.18, 0.70, "D6", 36),
        (6.82, 0.90, "F#6", 34), (7.34, 1.00, "D6", 32),
    ])
    # Choir aahs, voice oohs, slow strings and string ensemble.
    add(4, 52, 88, 64, [
        (0.25, 2.50, "D4", 50), (0.30, 2.45, "F#4", 46),
        (0.35, 2.40, "A4", 44),
        (2.60, 2.45, "E4", 48), (2.65, 2.40, "G#4", 44),
        (2.70, 2.35, "B4", 42),
        (5.00, 2.95, "F#4", 50), (5.05, 2.90, "A4", 47),
        (5.10, 2.85, "D5", 44),
    ], reverb=128, cc=pad_cc)
    add(5, 53, 82, 52, [
        (0.10, 2.70, "A3", 46), (0.15, 2.65, "E4", 42),
        (2.45, 2.65, "B3", 44), (2.50, 2.60, "E4", 42),
        (4.90, 3.00, "A3", 46), (4.95, 2.95, "D4", 44),
        (5.60, 2.40, "A4", 38),
    ], reverb=128, cc=pad_cc)
    add(6, 49, 102, 70, [
        (0.00, 2.75, "D3", 58), (0.00, 2.75, "A3", 54),
        (0.05, 2.70, "E4", 50), (0.08, 2.65, "F#4", 52),
        (0.20, 2.50, "C#5", 44),
        (2.40, 2.70, "E3", 56), (2.40, 2.70, "G#3", 52),
        (2.45, 2.65, "B3", 50), (2.50, 2.60, "C#4", 46),
        (2.55, 2.60, "E4", 48),
        (4.80, 3.15, "D3", 60), (4.80, 3.15, "A3", 56),
        (4.85, 3.10, "C#4", 48), (4.90, 3.05, "E4", 52),
        (4.95, 3.00, "F#4", 54),
    ], reverb=122, cc=pad_cc, humanize=0.004)
    add(7, 48, 98, 58, [
        (0.60, 2.00, "A4", 46), (1.10, 1.70, "D5", 44),
        (2.70, 2.20, "B4", 44), (3.20, 1.90, "E5", 46),
        (5.00, 2.90, "A4", 46), (5.50, 2.70, "D5", 48),
        (6.20, 2.40, "F#5", 42),
    ], reverb=124, cc=pad_cc, humanize=0.005)
    # Contrabass, cello, French horn and a very soft flute line.
    add(8, 43, 92, 64, [
        (0.00, 2.90, "D2", 58), (2.40, 2.70, "D2", 55),
        (4.80, 3.20, "D2", 62),
    ], reverb=85, humanize=0.004)
    add(10, 42, 90, 60, [
        (0.00, 2.80, "A2", 52), (2.40, 2.60, "B2", 50),
        (4.80, 3.20, "A2", 54),
    ], reverb=95, humanize=0.004)
    add(11, 60, 72, 68, [
        (0.05, 2.70, "D3", 44), (0.05, 2.70, "A3", 40),
        (2.45, 2.50, "E3", 40), (2.45, 2.50, "B3", 38),
        (4.90, 3.00, "D3", 44), (4.90, 3.00, "A3", 40),
    ], reverb=122, humanize=0.005)
    add(12, 72, 68, 72, [
        (5.25, 2.40, "A5", 34), (6.35, 1.80, "F#5", 30),
    ], reverb=126, humanize=0.005)
    return parts


def _shutdown_parts():
    pad_cc = [(0.0, 11, 82), (1.4, 11, 112), (3.0, 11, 96),
              (4.6, 11, 80), (5.6, 11, 100), (7.2, 11, 25)]
    parts = []

    def add(channel, program, volume, pan, notes, reverb=115, cc=None, humanize=0.008):
        parts.append({"channel": channel, "program": program, "volume": volume,
                      "pan": pan, "reverb": reverb, "cc": cc or [],
                      "notes": notes, "humanize": humanize})

    add(0, 0, 108, 58, [
        (0.26, 0.85, "A5", 76), (0.60, 0.85, "F#5", 72),
        (0.94, 0.90, "E5", 68), (1.28, 1.15, "D5", 74),
        (1.78, 0.90, "A4", 66), (2.12, 0.90, "F#4", 64),
        (2.46, 0.95, "E4", 62), (2.82, 1.35, "D4", 66),
        (0.28, 1.60, "D3", 44), (0.28, 1.60, "A3", 42),
        (1.80, 1.40, "B2", 40), (1.80, 1.40, "F#3", 38),
        (4.78, 2.40, "D3", 52), (4.86, 2.35, "A3", 54),
        (4.94, 2.30, "D4", 56), (5.02, 2.25, "F#4", 56),
        (5.10, 2.18, "A4", 52), (5.22, 2.10, "D5", 50),
    ])
    harp = []
    for i, n in enumerate(["A4", "F#4", "E4", "D4", "A3", "F#3", "D3"]):
        harp.append((0.10 + i * 0.20, 1.00, n, 56 - i * 2))
    for i, n in enumerate(["B4", "F#4", "D4", "B3", "F#3", "D3", "B2"]):
        harp.append((1.78 + i * 0.20, 1.00, n, 54 - i * 2))
    for i, n in enumerate(["A4", "G4", "E4", "D4", "B3", "G3", "D3"]):
        harp.append((3.30 + i * 0.20, 1.00, n, 52 - i * 2))
    for i, n in enumerate(["D3", "A3", "D4", "F#4", "A4", "D5", "F#5", "A5"]):
        harp.append((4.82 + i * 0.20, 1.05, n, 48 + i * 2))
    add(1, 46, 96, 78, harp)
    add(2, 9, 82, 42, [
        (1.55, 0.55, "A5", 38), (3.50, 0.60, "E6", 36),
        (4.90, 0.70, "D6", 42), (6.02, 1.00, "A6", 30),
    ])
    add(3, 8, 78, 86, [
        (0.70, 0.55, "D6", 36), (2.60, 0.55, "F#6", 34),
        (3.90, 0.55, "B5", 32), (5.35, 0.70, "F#6", 34),
        (6.30, 0.90, "D6", 32),
    ])
    add(4, 52, 88, 64, [
        (0.10, 1.75, "A3", 46), (0.12, 1.73, "D4", 48),
        (0.15, 1.70, "F#4", 44),
        (1.78, 1.70, "B3", 46), (1.80, 1.68, "D4", 44),
        (1.82, 1.66, "F#4", 42),
        (3.30, 1.70, "G3", 44), (3.32, 1.68, "B3", 46),
        (3.34, 1.66, "D4", 42),
        (4.80, 2.30, "A3", 46), (4.82, 2.28, "D4", 44),
        (4.84, 2.26, "F#4", 42),
    ], reverb=128, cc=pad_cc)
    add(5, 53, 82, 52, [
        (0.08, 1.80, "D3", 42), (1.76, 1.75, "B3", 40),
        (3.28, 1.70, "G3", 40), (4.78, 2.30, "A3", 42),
        (5.70, 1.70, "D4", 38),
    ], reverb=128, cc=pad_cc)
    add(6, 49, 102, 70, [
        (0.00, 1.95, "D3", 54), (0.00, 1.95, "A3", 52),
        (0.05, 1.90, "C#4", 46), (0.08, 1.88, "E4", 48),
        (0.10, 1.85, "F#4", 50),
        (1.72, 1.90, "B2", 52), (1.72, 1.90, "F#3", 50),
        (1.76, 1.86, "A3", 48), (1.80, 1.82, "D4", 50),
        (3.24, 1.88, "G2", 52), (3.24, 1.88, "D3", 50),
        (3.28, 1.84, "B3", 48), (3.32, 1.80, "E4", 46),
        (3.36, 1.75, "A4", 42),
        (4.76, 2.40, "D3", 56), (4.76, 2.40, "A3", 52),
        (4.80, 2.36, "D4", 50), (4.84, 2.32, "F#4", 52),
        (4.90, 2.25, "A4", 46),
    ], reverb=122, cc=pad_cc, humanize=0.004)
    add(7, 48, 98, 58, [
        (0.10, 1.60, "F#4", 44), (1.85, 1.50, "F#4", 42),
        (3.38, 1.40, "B4", 40), (4.86, 2.20, "A4", 44),
        (5.30, 2.00, "D5", 42), (5.90, 1.80, "F#5", 38),
    ], reverb=124, cc=pad_cc, humanize=0.005)
    add(8, 43, 92, 64, [
        (0.00, 1.90, "D2", 56), (1.72, 1.90, "B1", 52),
        (3.24, 1.80, "G1", 50), (4.76, 2.40, "D2", 56),
    ], reverb=85, humanize=0.004)
    add(10, 42, 90, 60, [
        (0.00, 1.80, "A2", 50), (1.72, 1.80, "B2", 48),
        (3.24, 1.70, "D3", 48), (4.76, 2.30, "A2", 50),
    ], reverb=95, humanize=0.004)
    add(11, 60, 72, 68, [
        (0.00, 1.80, "D3", 42), (0.00, 1.80, "A3", 38),
        (1.74, 1.70, "B3", 38),
        (3.26, 1.65, "G3", 38), (3.26, 1.65, "D4", 34),
        (4.78, 2.20, "D3", 42), (4.78, 2.20, "A3", 38),
    ], reverb=122, humanize=0.005)
    add(12, 72, 68, 72, [
        (4.86, 1.90, "D5", 30),
    ], reverb=126, humanize=0.005)
    return parts


# ------------------- "spinning circles" singing-dot instrument --------------
# The sound comes from an original instrument built like a Fourier epicycle
# drawing: a pen dot rides a chain of spinning circles and sings. The height
# of the dot sets the pitch, the sideways speed of the pen sets the loudness
# (loud in the middle of a fast stroke, soft at every corner where the pen
# stops), and every harmonic is one more circle that turns around the note.
# No third-party or Microsoft audio is used.

SINGER_HARMONICS = ((1.0, 1.0), (2.0, 0.20), (3.0, 0.085), (4.0, 0.038),
                    (5.0, 0.016), (6.0, 0.007))


def add_singing_dot(left, right, points, amp=1.0, pan=0.0, seed=0,
                    harmonics=SINGER_HARMONICS):
    """Add the singing dot voice. points are (time, freq_hz, speed 0..1).

    The dot stops at every point (corner of the drawing) and moves faster in
    the middle of each stroke. Pitch glides smoothly between the heights of
    the points, like a pen moving up and down while it draws.
    """
    if len(points) < 2:
        return
    two_pi = 2.0 * math.pi
    t0 = points[0][0]
    t1 = points[-1][0]
    n0 = max(0, int(t0 * SR))
    count = min(int((t1 - t0) * SR), len(left) - n0)
    if count <= 0:
        return
    seg = 0
    phase = 0.0
    attack = 0.045
    release = 0.22
    for i in range(count):
        t = t0 + i / SR
        while seg < len(points) - 2 and t >= points[seg + 1][0]:
            seg += 1
        ta, fa, sa = points[seg]
        tb, fb, sb = points[seg + 1]
        span = max(1e-6, tb - ta)
        u = max(0.0, min(1.0, (t - ta) / span))
        smooth = u * u * (3.0 - 2.0 * u)
        # Height sets the pitch (smooth portamento between the points).
        freq = fa + (fb - fa) * smooth
        # Sideways speed sets the loudness: a sine-shaped stroke swell between
        # the corners, scaled by the speed value of the stroke.
        speed = 0.5 * (sa + sb)
        stroke = 0.28 + 0.72 * math.sin(math.pi * u) ** 1.35
        loud = speed * stroke
        # The circles keep spinning: gentle vibrato and slow drift.
        vibrato = 1.0 + 0.0030 * math.sin(two_pi * 5.2 * t + seed * 0.7) \
            + 0.0009 * math.sin(two_pi * 0.29 * t + seed * 1.9)
        phase += two_pi * freq * vibrato / SR
        env = 1.0
        if t - t0 < attack:
            env = (t - t0) / attack
        if t1 - t < release:
            env = min(env, max(0.0, (t1 - t) / release))
        env = env * env * (3.0 - 2.0 * env)
        shimmer = 0.86 + 0.14 * math.sin(two_pi * 1.9 * t + seed * 1.3)
        val = 0.0
        for k, (ratio, weight) in enumerate(harmonics):
            # Every harmonic is one more circle around the note: its weight
            # breathes as the circle turns, and its phase drifts slowly.
            circle = 1.0 + 0.11 * math.sin(two_pi * (0.37 + 0.19 * k) * t
                                            + seed + k * 1.9)
            val += weight * circle * math.sin(phase * ratio
                                               + k * 0.50 * math.sin(two_pi * 0.21 * t + seed))
        val *= env * loud * shimmer * amp
        p = max(-1.0, min(1.0, pan + 0.24 * math.sin(two_pi * 0.17 * t + seed * 2.1)))
        left[n0 + i] += val * math.sqrt((1.0 - p) * 0.5)
        right[n0 + i] += val * math.sqrt((1.0 + p) * 0.5)


def _write_epicycle_wav(out_wav, left, right, duration, peak_level, fade_out,
                        echo=True):
    total = int(duration * SR)
    left = left[:total]
    right = right[:total]
    if len(left) < total:
        left.extend([0.0] * (total - len(left)))
        right.extend([0.0] * (total - len(right)))
    if echo:
        left, right = add_echo(left, right, taps=((0.115, 0.16), (0.21, 0.12),
                                                  (0.34, 0.085), (0.52, 0.055),
                                                  (0.78, 0.032)))
    fade_in = int(0.010 * SR)
    for i in range(fade_in):
        k = i / float(max(1, fade_in))
        left[i] *= k
        right[i] *= k
    fade_n = int(fade_out * SR)
    fade_n = min(fade_n, total)
    for i in range(fade_n):
        k = 0.5 * (1.0 + math.cos(math.pi * i / float(max(1, fade_n - 1))))
        idx = total - fade_n + i
        left[idx] *= k
        right[idx] *= k
    peak = max(1e-9, max(max(abs(v) for v in left), max(abs(v) for v in right)))
    scale = peak_level / peak
    frames = bytearray()
    energy = 0.0
    for i in range(total):
        l = max(-1.0, min(1.0, left[i] * scale))
        r = max(-1.0, min(1.0, right[i] * scale))
        energy += l * l + r * r
        frames += struct.pack("<hh", int(l * 32767), int(r * 32767))
    with wave.open(out_wav, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(bytes(frames))
    rms = math.sqrt(energy / (2.0 * total))
    print("wrote", out_wav, "%.2fs peak %.3f rms %.4f" % (total / SR, peak_level, rms))


def write_epicycle_startup_shutdown(out):
    """Render the startup and shutdown/logoff chimes with the singing dot."""
    startup_wav = os.path.join(out, "startup.wav")
    shutdown_wav = os.path.join(out, "shutdown.wav")
    logoff_wav = os.path.join(out, "logoff.wav")

    # Startup (5.8 s): a bright D-major / D-Lydian shape that rises and opens.
    # The dot climbs D4 A4 D5 F#5 A5 B5, turns at the top, comes back down to
    # D5 and rises again to a soft high D6 that fades into the desktop.
    dur = 5.8
    total = int(dur * SR)
    left = [0.0] * total
    right = [0.0] * total
    points = [(0.08, D4, 0.62), (0.56, A4, 0.78), (0.98, D5, 0.96),
              (1.42, Fs5, 0.88), (1.84, A5, 0.94), (2.30, B5, 0.74),
              (2.74, A5, 0.84), (3.20, Fs5, 0.78), (3.66, D5, 0.84),
              (4.10, A5, 0.70), (4.56, D6, 0.56), (5.10, D6, 0.30),
              (5.40, A5, 0.12)]
    add_singing_dot(left, right, points, amp=0.52, pan=-0.04, seed=3)
    # The lower voice is the centre of the circles, one octave down.
    add_singing_dot(left, right, [(t, f * 0.5, s * 0.80) for (t, f, s) in points],
                    amp=0.15, pan=0.18, seed=11)
    # Warm synthesized pads (no samples) under the singing dot.
    for spec in ((D3, 0.00, 3.5, 0.070, -0.25, 1.25), (A3, 0.06, 3.4, 0.055, 0.25, 1.30),
                 (Fs4, 0.12, 3.1, 0.032, 0.05, 1.40),
                 (A3, 2.55, 3.1, 0.060, 0.25, 1.30), (D4, 2.60, 3.0, 0.046, -0.20, 1.35),
                 (Fs4, 2.66, 2.9, 0.036, 0.10, 1.40)):
        add_tone(left, right, spec[0], spec[1], spec[2], spec[3], kind="pad",
                 pan=spec[4], decay=spec[5])
    # Small glass sparkles at the turns of the drawing.
    for spec in ((D6, 2.30, 0.9, 0.048, 0.32, 3.2), (A5, 4.10, 0.8, 0.040, -0.30, 3.0),
                 (D6, 4.56, 1.1, 0.048, 0.22, 3.0), (Fs6, 2.30, 0.7, 0.022, -0.25, 3.4)):
        add_tone(left, right, spec[0], spec[1], spec[2], spec[3], kind="glass",
                 pan=spec[4], decay=spec[5])
    add_air(left, right, 0.0, 5.8, 0.030, 200.0, 2800.0, 1.9, 2.6, 17)
    add_air(left, right, 3.0, 2.8, 0.013, 1300.0, 5400.0, 1.2, 2.0, 31)
    _write_epicycle_wav(startup_wav, left, right, dur, peak_level=0.76, fade_out=1.15)

    # Shutdown (5.6 s): the same dot draws a falling D-major shape and settles
    # low, like the circles slowing down until the pen rests on D.
    dur = 5.6
    total = int(dur * SR)
    left = [0.0] * total
    right = [0.0] * total
    points = [(0.08, A5, 0.68), (0.52, Fs5, 0.84), (0.94, E5, 0.80),
              (1.38, D5, 0.90), (1.90, A4, 0.80), (2.36, Fs4, 0.76),
              (2.82, E4, 0.72), (3.30, D4, 0.68), (3.86, A3, 0.56),
              (4.75, D4, 0.36), (5.30, D4, 0.12)]
    add_singing_dot(left, right, points, amp=0.50, pan=0.05, seed=5)
    add_singing_dot(left, right, [(t, f * 0.5, s * 0.78) for (t, f, s) in points],
                    amp=0.15, pan=-0.18, seed=13)
    for spec in ((D3, 0.00, 2.3, 0.066, -0.22, 1.25), (A3, 0.05, 2.2, 0.052, 0.24, 1.30),
                 (Fs4, 0.10, 2.0, 0.032, 0.04, 1.40),
                 (B2, 1.85, 1.9, 0.060, 0.22, 1.30), (Fs3, 1.90, 1.8, 0.050, -0.18, 1.32),
                 (D4, 1.95, 1.7, 0.036, 0.08, 1.40),
                 (G2, 3.25, 2.25, 0.062, -0.18, 1.28), (D3, 3.30, 2.2, 0.050, 0.20, 1.32),
                 (B3, 3.35, 2.1, 0.036, 0.02, 1.40),
                 (D2, 4.15, 1.45, 0.058, 0.10, 1.24), (A2, 4.18, 1.42, 0.046, -0.10, 1.26),
                 (D3, 4.22, 1.38, 0.040, 0.20, 1.30)):
        add_tone(left, right, spec[0], spec[1], spec[2], spec[3], kind="pad",
                 pan=spec[4], decay=spec[5])
    for spec in ((A5, 1.38, 0.8, 0.040, 0.30, 3.1), (E5, 2.82, 0.7, 0.034, -0.28, 3.2),
                 (D5, 3.86, 0.9, 0.038, 0.12, 3.0)):
        add_tone(left, right, spec[0], spec[1], spec[2], spec[3], kind="glass",
                 pan=spec[4], decay=spec[5])
    add_air(left, right, 0.0, 5.6, 0.032, 2400.0, 160.0, 0.3, 3.0, 29)
    add_air(left, right, 0.0, 5.2, 0.016, 400.0, 120.0, 0.8, 2.4, 41)
    _write_epicycle_wav(shutdown_wav, left, right, dur, peak_level=0.68, fade_out=1.30)

    shutil.copyfile(shutdown_wav, logoff_wav)
    print("wrote", logoff_wav, "(copy of shutdown)")


def write_sampled_startup_shutdown(out):
    """Old 1.6.0.8 chimes with FluidSynth samples (not used as of 1.6.0.19)."""
    startup_wav = os.path.join(out, "startup.wav")
    shutdown_wav = os.path.join(out, "shutdown.wav")
    logoff_wav = os.path.join(out, "logoff.wav")
    with tempfile.TemporaryDirectory(prefix="sabyos-sounds-") as tmp:
        startup_mid = os.path.join(tmp, "startup.mid")
        startup_raw = os.path.join(tmp, "startup-raw.wav")
        _write_midi(startup_mid, _startup_parts(), 8.3)
        _render_fluidsynth(startup_mid, startup_raw, gain=0.52)
        _finish_sampled(
            startup_raw, startup_wav, 8.2,
            [(0.0, 8.2, 0.032, 180.0, 2600.0, 2.2, 3.4, 17),
             (4.6, 3.4, 0.016, 1200.0, 5200.0, 1.4, 2.2, 31)],
            peak_level=0.76, fade_out=1.75)

        shutdown_mid = os.path.join(tmp, "shutdown.mid")
        shutdown_raw = os.path.join(tmp, "shutdown-raw.wav")
        _write_midi(shutdown_mid, _shutdown_parts(), 7.1)
        _render_fluidsynth(shutdown_mid, shutdown_raw, gain=0.52)
        _finish_sampled(
            shutdown_raw, shutdown_wav, 7.0,
            [(0.0, 7.0, 0.035, 2400.0, 160.0, 0.3, 3.2, 29),
             (0.0, 6.5, 0.018, 400.0, 120.0, 0.8, 2.5, 41)],
            peak_level=0.68, fade_out=1.85)
    shutil.copyfile(shutdown_wav, logoff_wav)
    print("wrote", logoff_wav, "(copy of shutdown)")


def write_system_sounds(out):
    # Startup, shutdown and logoff are rendered with the singing-dot epicycle
    # instrument by write_epicycle_startup_shutdown(). No Microsoft audio is
    # used and no SoundFont or sample is needed.
    write_epicycle_startup_shutdown(out)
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
