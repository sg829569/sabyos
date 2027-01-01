// sabyOS system sound generator (C++ port of tools/make-sounds.py).
// All sounds are synthesized here: no samples, no SoundFont, no third-party
// or Microsoft audio. Usage: tools/make-sounds [OUTPUT_DIR] (default
// /tmp/sounds-wav).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <utility>
#include <vector>

static const int SR = 44100;
static const double PI = 3.14159265358979323846;

using Buf = std::vector<double>;

static int isec(double x) { return static_cast<int>(x); } // Python int() truncates toward 0

static void write_wav(const std::string &path, const Buf &left, const Buf &right) {
    const uint32_t n = static_cast<uint32_t>(std::min(left.size(), right.size()));
    const uint32_t data_size = n * 4;
    std::ofstream f(path, std::ios::binary);
    if (!f) {
        std::fprintf(stderr, "could not write %s\n", path.c_str());
        return;
    }
    auto u32 = [&](uint32_t v) { char b[4] = {char(v & 255), char((v >> 8) & 255), char((v >> 16) & 255), char((v >> 24) & 255)}; f.write(b, 4); };
    auto u16 = [&](uint16_t v) { char b[2] = {char(v & 255), char((v >> 8) & 255)}; f.write(b, 2); };
    f.write("RIFF", 4);
    u32(36 + data_size);
    f.write("WAVE", 4);
    f.write("fmt ", 4);
    u32(16);
    u16(1);
    u16(2);
    u32(SR);
    u32(SR * 4);
    u16(4);
    u16(16);
    f.write("data", 4);
    u32(data_size);
    std::vector<char> out(data_size);
    for (uint32_t i = 0; i < n; ++i) {
        int l = static_cast<int>(std::max(-1.0, std::min(1.0, left[i])) * 32767.0);
        int r = static_cast<int>(std::max(-1.0, std::min(1.0, right[i])) * 32767.0);
        int16_t ls = static_cast<int16_t>(l), rs = static_cast<int16_t>(r);
        out[i * 4 + 0] = char(ls & 255);
        out[i * 4 + 1] = char((ls >> 8) & 255);
        out[i * 4 + 2] = char(rs & 255);
        out[i * 4 + 3] = char((rs >> 8) & 255);
    }
    f.write(out.data(), out.size());
}

static std::string join_path(const std::string &dir, const std::string &name) {
    if (dir.empty()) return name;
    if (dir.back() == '/') return dir + name;
    return dir + "/" + name;
}

static bool copy_file(const std::string &from, const std::string &to) {
    std::ifstream in(from, std::ios::binary);
    std::ofstream out(to, std::ios::binary);
    if (!in || !out) return false;
    out << in.rdbuf();
    return true;
}

// ---------------------------------------------------------------------------
// Timbres
// ---------------------------------------------------------------------------
static void add_tone(Buf &left, Buf &right, double freq, double start, double dur, double amp,
                     const std::string &kind = "bell", double pan = 0.0, double decay = 3.0) {
    const int n0 = isec(start * SR);
    const int count = std::min(isec(dur * SR), static_cast<int>(left.size()) - n0);
    if (count <= 0 || n0 < 0) return;
    struct Partial { double ratio, weight, dec; };
    std::vector<Partial> partials;
    double attack = 0.010;
    std::vector<std::pair<double, double>> voices;
    if (kind == "bell") {
        partials = {{1.0, 1.0, decay}, {2.0, 0.34, decay * 1.35}, {3.01, 0.16, decay * 1.7},
                    {4.02, 0.08, decay * 2.2}, {5.43, 0.05, decay * 2.8}, {6.8, 0.025, decay * 3.4}};
        voices = {{1.0, 0.0}};
    } else if (kind == "glass") {
        partials = {{1.0, 1.0, decay * 1.1}, {2.01, 0.24, decay * 1.6}, {3.02, 0.12, decay * 2.1},
                    {4.98, 0.075, decay * 2.8}, {7.01, 0.045, decay * 3.5}, {8.53, 0.02, decay * 4.2}};
        attack = 0.005;
        voices = {{1.0, 0.0}};
    } else if (kind == "piano") {
        partials = {{1.0, 1.0, decay * 0.8}, {2.002, 0.46, decay * 1.2}, {3.008, 0.22, decay * 1.7},
                    {4.018, 0.11, decay * 2.3}, {5.035, 0.055, decay * 2.9}, {6.06, 0.028, decay * 3.6}};
        attack = 0.012;
        voices = {{1.0, 0.0012}, {1.0, -0.0012}};
    } else if (kind == "choir") {
        partials = {{1.0, 1.0, decay * 0.30}, {2.0, 0.38, decay * 0.42}, {3.0, 0.22, decay * 0.56},
                    {4.0, 0.11, decay * 0.72}, {5.0, 0.06, decay * 0.90}, {6.0, 0.03, decay * 1.10}};
        attack = 0.50;
        voices = {{1.0, 0.0030}, {1.0, -0.0030}};
    } else {
        partials = {{1.0, 1.0, decay * 0.26}, {2.0, 0.32, decay * 0.36}, {3.0, 0.16, decay * 0.48},
                    {4.0, 0.075, decay * 0.60}, {5.0, 0.035, decay * 0.76}};
        attack = 0.62;
        voices = {{1.0, 0.0020}, {1.0, -0.0020}};
    }
    const double two_pi = 2.0 * PI;
    const int voice_count = static_cast<int>(voices.size());
    for (int vi = 0; vi < voice_count; ++vi) {
        const double v_gain = voices[vi].first, detune = voices[vi].second;
        const double spread = voice_count == 1 ? 0.0 : (vi - (voice_count - 1) / 2.0) * 0.34;
        const double p = std::max(-1.0, std::min(1.0, pan + spread));
        const double gain_l = std::sqrt((1.0 - p) * 0.5) * v_gain / std::sqrt(static_cast<double>(voice_count));
        const double gain_r = std::sqrt((1.0 + p) * 0.5) * v_gain / std::sqrt(static_cast<double>(voice_count));
        const double vrate = 4.2 + 0.65 * vi;
        for (int i = 0; i < count; ++i) {
            const double t = i / double(SR);
            double env_attack = attack ? std::min(1.0, t / attack) : 1.0;
            if (kind == "pad" || kind == "choir")
                env_attack = 1.0 - std::exp(-t / (kind == "pad" ? 0.64 : 0.46));
            const double remaining = dur - t;
            const double fade = remaining < 0.18 ? std::min(1.0, remaining / 0.18) : 1.0;
            double drift = 1.0 + detune;
            if (kind == "choir" || kind == "pad") {
                drift += 0.0022 * std::sin(two_pi * vrate * t + vi * 0.7);
                drift += 0.0009 * std::sin(two_pi * 0.37 * t + vi);
            }
            double val = 0.0;
            const double base = two_pi * freq * drift * t;
            for (const Partial &pr : partials) {
                const double env = env_attack * fade * std::exp(-t * pr.dec / dur);
                val += pr.weight * env * std::sin(base * pr.ratio);
            }
            val *= amp;
            left[n0 + i] += val * gain_l;
            right[n0 + i] += val * gain_r;
        }
    }
}

static void add_echo(Buf &left, Buf &right,
                     const std::vector<std::pair<double, double>> &taps = {
                         {0.13, 0.20}, {0.23, 0.16}, {0.37, 0.125}, {0.55, 0.09},
                         {0.81, 0.06}, {1.09, 0.038}}) {
    const size_t n = left.size();
    Buf out_l = left, out_r = right;
    for (const auto &tap : taps) {
        const int d = isec(tap.first * SR);
        if (d <= 0 || static_cast<size_t>(d) >= n) continue;
        for (size_t i = d; i < n; ++i) {
            out_l[i] += right[i - d] * tap.second;
            out_r[i] += left[i - d] * tap.second;
        }
    }
    left.swap(out_l);
    right.swap(out_r);
}

static void add_air(Buf &left, Buf &right, double start, double dur, double amp,
                    double start_hz = 300.0, double end_hz = 2600.0, double attack = 1.8,
                    double release = 2.6, long seed = 7) {
    const int n0 = isec(start * SR);
    const int count = std::min(isec(dur * SR), static_cast<int>(left.size()) - n0);
    if (count <= 0 || n0 < 0) return;
    const double two_pi = 2.0 * PI;
    const double hp_a = 1.0 - std::exp(-two_pi * 95.0 / SR);
    for (int side = 0; side < 2; ++side) {
        Buf &target = side == 0 ? left : right;
        int64_t state = (seed * 1103515245LL + 12345LL + side * 7919LL) & 0x7fffffffLL;
        double lp = 0.0, hp_lp = 0.0;
        for (int i = 0; i < count; ++i) {
            const double t = i / double(SR);
            const double u = std::min(1.0, t / std::max(0.001, attack));
            const double v = std::min(1.0, (dur - t) / std::max(0.001, release));
            const double env = (u * u * (3.0 - 2.0 * u)) * (v * v * (3.0 - 2.0 * v));
            const double frac = t / std::max(0.001, dur);
            const double fc = start_hz * std::pow(end_hz / start_hz, frac);
            const double a = 1.0 - std::exp(-two_pi * fc / SR);
            state = (state * 1103515245LL + 12345LL) & 0x7fffffffLL;
            const double white = (state / double(0x7fffffff)) * 2.0 - 1.0;
            lp += a * (white - lp);
            hp_lp += hp_a * (lp - hp_lp);
            target[n0 + i] += (lp - hp_lp) * env * amp;
        }
    }
}

struct PadSpec { double freq, start, dur, amp, pan, decay; std::string kind; };
struct NoteSpec { double freq, start, dur, amp; std::string kind; double pan, decay; };

static void make_sound(double duration, const std::vector<NoteSpec> &notes,
                       const std::vector<PadSpec> &pads, double tail, bool echo,
                       double peak_level, std::vector<char> &frames, int &total) {
    total = isec((duration + tail) * SR);
    Buf left(total, 0.0), right(total, 0.0);
    for (const PadSpec &s : pads)
        add_tone(left, right, s.freq, s.start, s.dur, s.amp, s.kind.empty() ? "pad" : s.kind, s.pan, s.decay);
    for (const NoteSpec &s : notes)
        add_tone(left, right, s.freq, s.start, s.dur, s.amp, s.kind, s.pan, s.decay);
    if (echo) add_echo(left, right);
    const int fade_samples = isec(0.55 * SR);
    for (int i = std::max(0, total - fade_samples); i < total; ++i) {
        const double k = (total - i) / double(fade_samples);
        left[i] *= k;
        right[i] *= k;
    }
    double peak = 1e-9;
    for (double v : left) peak = std::max(peak, std::fabs(v));
    for (double v : right) peak = std::max(peak, std::fabs(v));
    const double scale = peak_level / peak;
    frames.assign(static_cast<size_t>(total) * 4, 0);
    for (int i = 0; i < total; ++i) {
        const double l = std::max(-1.0, std::min(1.0, left[i] * scale));
        const double r = std::max(-1.0, std::min(1.0, right[i] * scale));
        const int16_t ls = static_cast<int16_t>(static_cast<int>(l * 32767.0));
        const int16_t rs = static_cast<int16_t>(static_cast<int>(r * 32767.0));
        frames[i * 4 + 0] = char(ls & 255);
        frames[i * 4 + 1] = char((ls >> 8) & 255);
        frames[i * 4 + 2] = char(rs & 255);
        frames[i * 4 + 3] = char((rs >> 8) & 255);
    }
}

static void write_wav_pcm(const std::string &path, const std::vector<char> &data) {
    const uint32_t data_size = static_cast<uint32_t>(data.size());
    std::ofstream f(path, std::ios::binary);
    if (!f) {
        std::fprintf(stderr, "could not write %s\n", path.c_str());
        return;
    }
    auto u32 = [&](uint32_t v) { char b[4] = {char(v & 255), char((v >> 8) & 255), char((v >> 16) & 255), char((v >> 24) & 255)}; f.write(b, 4); };
    auto u16 = [&](uint16_t v) { char b[2] = {char(v & 255), char((v >> 8) & 255)}; f.write(b, 2); };
    f.write("RIFF", 4); u32(36 + data_size); f.write("WAVE", 4);
    f.write("fmt ", 4); u32(16); u16(1); u16(2); u32(SR); u32(SR * 4); u16(4); u16(16);
    f.write("data", 4); u32(data_size);
    f.write(data.data(), data.size());
}

static void write_sound(const std::string &path, double duration, const std::vector<NoteSpec> &notes,
                        const std::vector<PadSpec> &pads, double tail, bool echo = true,
                        double peak = 0.86) {
    std::vector<char> frames;
    int total = 0;
    make_sound(duration, notes, pads, tail, echo, peak, frames, total);
    write_wav_pcm(path, frames);
    std::printf("wrote %s %.2fs\n", path.c_str(), total / double(SR));
}

// ------------------- singing-dot epicycle instrument -----------------------
static const std::vector<std::pair<double, double>> SINGER_HARMONICS = {
    {1.0, 1.0}, {2.0, 0.20}, {3.0, 0.085}, {4.0, 0.038}, {5.0, 0.016}, {6.0, 0.007}};

struct DotPoint { double t, freq, speed; };

static void add_singing_dot(Buf &left, Buf &right, const std::vector<DotPoint> &points,
                            double amp = 1.0, double pan = 0.0, long seed = 0) {
    if (points.size() < 2) return;
    const double two_pi = 2.0 * PI;
    const double t0 = points.front().t, t1 = points.back().t;
    const int n0 = std::max(0, isec(t0 * SR));
    const int count = std::min(isec((t1 - t0) * SR), static_cast<int>(left.size()) - n0);
    if (count <= 0) return;
    size_t seg = 0;
    double phase = 0.0;
    const double attack = 0.045, release = 0.22;
    for (int i = 0; i < count; ++i) {
        const double t = t0 + i / double(SR);
        while (seg < points.size() - 2 && t >= points[seg + 1].t) ++seg;
        const DotPoint &a = points[seg], &b = points[seg + 1];
        const double span = std::max(1e-6, b.t - a.t);
        const double u = std::max(0.0, std::min(1.0, (t - a.t) / span));
        const double smooth = u * u * (3.0 - 2.0 * u);
        const double freq = a.freq + (b.freq - a.freq) * smooth;
        const double speed = 0.5 * (a.speed + b.speed);
        const double stroke = 0.28 + 0.72 * std::pow(std::sin(PI * u), 1.35);
        const double loud = speed * stroke;
        const double vibrato = 1.0 + 0.0030 * std::sin(two_pi * 5.2 * t + seed * 0.7)
                               + 0.0009 * std::sin(two_pi * 0.29 * t + seed * 1.9);
        phase += two_pi * freq * vibrato / SR;
        double env = 1.0;
        if (t - t0 < attack) env = (t - t0) / attack;
        if (t1 - t < release) env = std::min(env, std::max(0.0, (t1 - t) / release));
        env = env * env * (3.0 - 2.0 * env);
        const double shimmer = 0.86 + 0.14 * std::sin(two_pi * 1.9 * t + seed * 1.3);
        double val = 0.0;
        for (size_t k = 0; k < SINGER_HARMONICS.size(); ++k) {
            const double ratio = SINGER_HARMONICS[k].first, weight = SINGER_HARMONICS[k].second;
            const double circle = 1.0 + 0.11 * std::sin(two_pi * (0.37 + 0.19 * k) * t + seed + k * 1.9);
            val += weight * circle * std::sin(phase * ratio + k * 0.50 * std::sin(two_pi * 0.21 * t + seed));
        }
        val *= env * loud * shimmer * amp;
        const double p = std::max(-1.0, std::min(1.0, pan + 0.24 * std::sin(two_pi * 0.17 * t + seed * 2.1)));
        left[n0 + i] += val * std::sqrt((1.0 - p) * 0.5);
        right[n0 + i] += val * std::sqrt((1.0 + p) * 0.5);
    }
}

static void write_epicycle_wav(const std::string &out_wav, Buf left, Buf right, double duration,
                               double peak_level, double fade_out, bool echo = true) {
    const int total = isec(duration * SR);
    left.resize(total, 0.0);
    right.resize(total, 0.0);
    if (echo)
        add_echo(left, right, {{0.115, 0.16}, {0.21, 0.12}, {0.34, 0.085}, {0.52, 0.055}, {0.78, 0.032}});
    const int fade_in = isec(0.010 * SR);
    for (int i = 0; i < fade_in && i < total; ++i) {
        const double k = i / double(std::max(1, fade_in));
        left[i] *= k;
        right[i] *= k;
    }
    int fade_n = isec(fade_out * SR);
    fade_n = std::min(fade_n, total);
    for (int i = 0; i < fade_n; ++i) {
        const double k = 0.5 * (1.0 + std::cos(PI * i / double(std::max(1, fade_n - 1))));
        const int idx = total - fade_n + i;
        left[idx] *= k;
        right[idx] *= k;
    }
    double peak = 1e-9;
    for (double v : left) peak = std::max(peak, std::fabs(v));
    for (double v : right) peak = std::max(peak, std::fabs(v));
    const double scale = peak_level / peak;
    std::vector<char> frames(static_cast<size_t>(total) * 4, 0);
    double energy = 0.0;
    for (int i = 0; i < total; ++i) {
        const double l = std::max(-1.0, std::min(1.0, left[i] * scale));
        const double r = std::max(-1.0, std::min(1.0, right[i] * scale));
        energy += l * l + r * r;
        const int16_t ls = static_cast<int16_t>(static_cast<int>(l * 32767.0));
        const int16_t rs = static_cast<int16_t>(static_cast<int>(r * 32767.0));
        frames[i * 4 + 0] = char(ls & 255);
        frames[i * 4 + 1] = char((ls >> 8) & 255);
        frames[i * 4 + 2] = char(rs & 255);
        frames[i * 4 + 3] = char((rs >> 8) & 255);
    }
    write_wav_pcm(out_wav, frames);
    const double rms = std::sqrt(energy / (2.0 * total));
    std::printf("wrote %s %.2fs peak %.3f rms %.4f\n", out_wav.c_str(), total / double(SR), peak_level, rms);
}

// Note frequencies (Hz).
static const double D2 = 73.42, A2 = 110.0, C3 = 130.81, D3 = 146.83, E3 = 164.81,
                    Fs3 = 185.0, G3 = 196.0, A3 = 220.0, C4 = 261.63, D4 = 293.66,
                    E4 = 329.63, F4 = 349.23, Fs4 = 369.99, G4 = 392.0, Gs4 = 415.30,
                    A4 = 440.0, B4 = 493.88, G2 = 98.0, B2 = 123.47, B3 = 246.94,
                    C5 = 523.25, Cs5 = 554.37, D5 = 587.33, E5 = 659.25, F5 = 698.46,
                    Fs5 = 739.99, G5 = 783.99, Gs5 = 830.61, A5 = 880.0, B5 = 987.77,
                    C6 = 1046.50, Cs6 = 1108.73, D6 = 1174.66, E6 = 1318.51,
                    Fs6 = 1479.98, A6 = 1760.0;

static void write_epicycle_startup_shutdown(const std::string &out) {
    const std::string startup_wav = join_path(out, "startup.wav");
    const std::string shutdown_wav = join_path(out, "shutdown.wav");
    const std::string logoff_wav = join_path(out, "logoff.wav");

    {
        const double dur = 5.8;
        Buf left(isec(dur * SR), 0.0), right(isec(dur * SR), 0.0);
        const std::vector<DotPoint> points = {
            {0.08, D4, 0.62}, {0.56, A4, 0.78}, {0.98, D5, 0.96}, {1.42, Fs5, 0.88},
            {1.84, A5, 0.94}, {2.30, B5, 0.74}, {2.74, A5, 0.84}, {3.20, Fs5, 0.78},
            {3.66, D5, 0.84}, {4.10, A5, 0.70}, {4.56, D6, 0.56}, {5.10, D6, 0.30},
            {5.40, A5, 0.12}};
        add_singing_dot(left, right, points, 0.52, -0.04, 3);
        std::vector<DotPoint> low;
        for (const DotPoint &p : points) low.push_back({p.t, p.freq * 0.5, p.speed * 0.80});
        add_singing_dot(left, right, low, 0.15, 0.18, 11);
        for (const PadSpec &s : std::vector<PadSpec>{
                 {D3, 0.00, 3.5, 0.070, -0.25, 1.25, "pad"},
                 {A3, 0.06, 3.4, 0.055, 0.25, 1.30, "pad"},
                 {Fs4, 0.12, 3.1, 0.032, 0.05, 1.40, "pad"},
                 {A3, 2.55, 3.1, 0.060, 0.25, 1.30, "pad"},
                 {D4, 2.60, 3.0, 0.046, -0.20, 1.35, "pad"},
                 {Fs4, 2.66, 2.9, 0.036, 0.10, 1.40, "pad"}})
            add_tone(left, right, s.freq, s.start, s.dur, s.amp, s.kind, s.pan, s.decay);
        for (const NoteSpec &s : std::vector<NoteSpec>{
                 {D6, 2.30, 0.9, 0.048, "glass", 0.32, 3.2},
                 {A5, 4.10, 0.8, 0.040, "glass", -0.30, 3.0},
                 {D6, 4.56, 1.1, 0.048, "glass", 0.22, 3.0},
                 {Fs6, 2.30, 0.7, 0.022, "glass", -0.25, 3.4}})
            add_tone(left, right, s.freq, s.start, s.dur, s.amp, s.kind, s.pan, s.decay);
        add_air(left, right, 0.0, 5.8, 0.030, 200.0, 2800.0, 1.9, 2.6, 17);
        add_air(left, right, 3.0, 2.8, 0.013, 1300.0, 5400.0, 1.2, 2.0, 31);
        write_epicycle_wav(startup_wav, left, right, dur, 0.76, 1.15);
    }
    {
        const double dur = 5.6;
        Buf left(isec(dur * SR), 0.0), right(isec(dur * SR), 0.0);
        const std::vector<DotPoint> points = {
            {0.08, A5, 0.68}, {0.52, Fs5, 0.84}, {0.94, E5, 0.80}, {1.38, D5, 0.90},
            {1.90, A4, 0.80}, {2.36, Fs4, 0.76}, {2.82, E4, 0.72}, {3.30, D4, 0.68},
            {3.86, A3, 0.56}, {4.75, D4, 0.36}, {5.30, D4, 0.12}};
        add_singing_dot(left, right, points, 0.50, 0.05, 5);
        std::vector<DotPoint> low;
        for (const DotPoint &p : points) low.push_back({p.t, p.freq * 0.5, p.speed * 0.78});
        add_singing_dot(left, right, low, 0.15, -0.18, 13);
        for (const PadSpec &s : std::vector<PadSpec>{
                 {D3, 0.00, 2.3, 0.066, -0.22, 1.25, "pad"},
                 {A3, 0.05, 2.2, 0.052, 0.24, 1.30, "pad"},
                 {Fs4, 0.10, 2.0, 0.032, 0.04, 1.40, "pad"},
                 {B2, 1.85, 1.9, 0.060, 0.22, 1.30, "pad"},
                 {Fs3, 1.90, 1.8, 0.050, -0.18, 1.32, "pad"},
                 {D4, 1.95, 1.7, 0.036, 0.08, 1.40, "pad"},
                 {G2, 3.25, 2.25, 0.062, -0.18, 1.28, "pad"},
                 {D3, 3.30, 2.2, 0.050, 0.20, 1.32, "pad"},
                 {B3, 3.35, 2.1, 0.036, 0.02, 1.40, "pad"},
                 {D2, 4.15, 1.45, 0.058, 0.10, 1.24, "pad"},
                 {A2, 4.18, 1.42, 0.046, -0.10, 1.26, "pad"},
                 {D3, 4.22, 1.38, 0.040, 0.20, 1.30, "pad"}})
            add_tone(left, right, s.freq, s.start, s.dur, s.amp, s.kind, s.pan, s.decay);
        for (const NoteSpec &s : std::vector<NoteSpec>{
                 {A5, 1.38, 0.8, 0.040, "glass", 0.30, 3.1},
                 {E5, 2.82, 0.7, 0.034, "glass", -0.28, 3.2},
                 {D5, 3.86, 0.9, 0.038, "glass", 0.12, 3.0}})
            add_tone(left, right, s.freq, s.start, s.dur, s.amp, s.kind, s.pan, s.decay);
        add_air(left, right, 0.0, 5.6, 0.032, 2400.0, 160.0, 0.3, 3.0, 29);
        add_air(left, right, 0.0, 5.2, 0.016, 400.0, 120.0, 0.8, 2.4, 41);
        write_epicycle_wav(shutdown_wav, left, right, dur, 0.68, 1.30);
    }
    copy_file(shutdown_wav, logoff_wav);
    std::printf("wrote %s (copy of shutdown)\n", logoff_wav.c_str());
}

// ------------------------- Crazy Error original tune -----------------------
static void add_square(Buf &left, Buf &right, double freq, double start, double dur, double amp,
                       double pan = 0.0, double duty = 0.5) {
    const int n0 = isec(start * SR);
    const int count = std::min(isec(dur * SR), static_cast<int>(left.size()) - n0);
    if (count <= 0 || n0 < 0) return;
    const double gl = std::sqrt((1.0 - pan) * 0.5);
    const double gr = std::sqrt((1.0 + pan) * 0.5);
    const double scale = amp * 2.0 * PI * freq / SR;
    double phase = 0.0;
    for (int i = 0; i < count; ++i) {
        const double t = i / double(SR);
        const double env = std::min(1.0, t / 0.004) * std::pow(std::max(0.0, 1.0 - t / dur), 0.55);
        phase += scale;
        double v = (std::fmod(phase, 2.0 * PI) < (2.0 * PI * duty)) ? 1.0 : -1.0;
        v *= env * amp;
        left[n0 + i] += v * gl;
        right[n0 + i] += v * gr;
    }
}

static void add_triangle(Buf &left, Buf &right, double freq, double start, double dur, double amp,
                         double pan = 0.0) {
    const int n0 = isec(start * SR);
    const int count = std::min(isec(dur * SR), static_cast<int>(left.size()) - n0);
    if (count <= 0 || n0 < 0) return;
    const double gl = std::sqrt((1.0 - pan) * 0.5);
    const double gr = std::sqrt((1.0 + pan) * 0.5);
    const double step = freq / SR;
    double phase = 0.0;
    for (int i = 0; i < count; ++i) {
        const double t = i / double(SR);
        const double env = std::min(1.0, t / 0.006) * std::pow(std::max(0.0, 1.0 - t / dur), 0.7);
        phase = std::fmod(phase + step, 1.0);
        double v = 4.0 * std::fabs(phase - 0.5) - 1.0;
        v *= env * amp;
        left[n0 + i] += v * gl;
        right[n0 + i] += v * gr;
    }
}

static void add_sine(Buf &left, Buf &right, double freq, double start, double dur, double amp,
                     double sweep = 0.0) {
    const int n0 = isec(start * SR);
    const int count = std::min(isec(dur * SR), static_cast<int>(left.size()) - n0);
    if (count <= 0 || n0 < 0) return;
    const double two_pi = 2.0 * PI;
    for (int i = 0; i < count; ++i) {
        const double t = i / double(SR);
        const double f = freq * (1.0 + sweep * t / dur);
        const double env = std::min(1.0, t / 0.002) * std::pow(std::max(0.0, 1.0 - t / dur), 1.4);
        const double v = std::sin(two_pi * f * t) * env * amp;
        left[n0 + i] += v;
        right[n0 + i] += v;
    }
}

static void add_noise(Buf &left, Buf &right, double start, double dur, double amp, long seed = 1,
                      double pan = 0.0) {
    const int n0 = isec(start * SR);
    const int count = std::min(isec(dur * SR), static_cast<int>(left.size()) - n0);
    if (count <= 0 || n0 < 0) return;
    int64_t state = (seed * 1103515245LL + 12345LL) & 0x7fffffffLL;
    const double gl = std::sqrt((1.0 - pan) * 0.5);
    const double gr = std::sqrt((1.0 + pan) * 0.5);
    double prev = 0.0;
    for (int i = 0; i < count; ++i) {
        state = (state * 1103515245LL + 12345LL) & 0x7fffffffLL;
        const double noise = (state / double(0x7fffffff)) * 2.0 - 1.0;
        const double out = noise - prev * 0.55;
        prev = noise;
        const double t = i / double(SR);
        const double env = std::min(1.0, t / 0.001) * std::pow(std::max(0.0, 1.0 - t / dur), 1.5);
        left[n0 + i] += out * env * amp * gl;
        right[n0 + i] += out * env * amp * gr;
    }
}

static double note_freq(const std::string &name) {
    static const std::map<std::string, double> notes = {
        {"D2", 73.42}, {"E2", 82.41}, {"F#2", 92.50}, {"G2", 98.0}, {"A2", 110.0},
        {"B2", 123.47}, {"C#3", 138.59}, {"D3", 146.83}, {"E3", 164.81}, {"F#3", 185.0},
        {"G3", 196.0}, {"A3", 220.0}, {"B3", 246.94}, {"C#4", 277.18}, {"D4", 293.66},
        {"E4", 329.63}, {"F#4", 369.99}, {"G4", 392.0}, {"A4", 440.0}, {"B4", 493.88},
        {"C#5", 554.37}, {"D5", 587.33}, {"E5", 659.25}, {"F#5", 739.99}, {"G5", 783.99},
        {"A5", 880.0}, {"B5", 987.77}, {"C#6", 1108.73}, {"D6", 1174.66}, {"E6", 1318.51},
        {"F#6", 1479.98}};
    auto it = notes.find(name);
    return it == notes.end() ? 0.0 : it->second;
}

static void write_crazy_tune(const std::string &path) {
    const double bpm = 170.0;
    const double beat = 60.0 / bpm;
    const double step_dur = beat / 4.0;
    const int bars = 16;
    const double duration = bars * 4 * beat;
    const int total = isec(duration * SR);
    Buf left(total, 0.0), right(total, 0.0);
    const std::vector<std::pair<std::string, std::vector<std::string>>> chords = {
        {"D2", {"D4", "F#4", "A4", "D5"}},
        {"B2", {"B3", "D4", "F#4", "B4"}},
        {"G2", {"G3", "B3", "D4", "G4"}},
        {"A2", {"A3", "C#4", "E4", "A4"}}};
    const std::vector<std::vector<std::string>> lead_bars = {
        {"F#5", "A5", "B5", "A5", "F#5", "A5", "D6", "-", "C#6", "B5", "A5", "B5", "F#5", "E5", "D5", "-"},
        {"D5", "F#5", "B5", "F#5", "D5", "F#5", "B5", "-", "A5", "B5", "C#6", "A5", "F#5", "E5", "D5", "-"},
        {"G5", "B5", "D6", "B5", "G5", "B5", "D6", "-", "E6", "D6", "B5", "D6", "G5", "F#5", "E5", "-"},
        {"E5", "A5", "C#6", "A5", "E5", "A5", "E6", "-", "D6", "C#6", "B5", "A5", "E5", "F#5", "A5", "-"},
        {"A5", "D6", "E6", "D6", "A5", "F#5", "A5", "-", "B5", "A5", "F#5", "A5", "D5", "E5", "F#5", "-"},
        {"B5", "D6", "F#6", "D6", "B5", "A5", "F#5", "-", "E5", "F#5", "B5", "F#5", "D5", "E5", "F#5", "-"},
        {"G5", "B5", "D6", "E6", "D6", "B5", "G5", "-", "A5", "B5", "D6", "B5", "G5", "A5", "B5", "-"},
        {"C#6", "A5", "E5", "A5", "C#6", "E6", "D6", "C#6", "B5", "A5", "E5", "F#5", "A5", "B5", "C#6", "-"}};
    const int arp_idx[8] = {0, 1, 2, 3, 2, 1, 0, 2};
    for (int bar = 0; bar < bars; ++bar) {
        const double bar_start = bar * 4 * beat;
        const auto &chord = chords[bar % 4];
        const std::string &root = chord.first;
        const auto &arp = chord.second;
        const auto &pattern = lead_bars[bar % lead_bars.size()];
        const bool second_half = bar >= 8;
        for (int step = 0; step < 16; ++step) {
            const double t = bar_start + step * step_dur;
            const std::string &note = arp[arp_idx[step % 8]];
            add_square(left, right, note_freq(note), t, step_dur * 0.72, 0.048,
                       step % 2 ? -0.4 : 0.4, 0.25);
        }
        for (int step = 0; step < 8; ++step) {
            const double t = bar_start + step * beat / 2.0;
            const double freq = note_freq(root) * (step % 2 ? 2.0 : 1.0);
            add_triangle(left, right, freq, t, beat * 0.34, 0.20);
            add_square(left, right, freq, t, beat * 0.20, 0.055, 0.0, 0.25);
        }
        for (int step = 0; step < 16; ++step) {
            const std::string &note = pattern[step];
            if (note == "-") continue;
            const double t = bar_start + step * step_dur;
            const double hold = (step + 1 < 16 && pattern[step + 1] == "-") ? 1.65 : 0.86;
            const double freq = note_freq(note);
            add_square(left, right, freq, t, step_dur * hold, 0.135,
                       step % 2 ? 0.12 : -0.12, 0.5);
            if (second_half || step % 4 == 0)
                add_square(left, right, freq * 2.0, t, step_dur * 0.68, 0.038,
                           step % 2 ? -0.25 : 0.25, 0.25);
        }
        for (int b = 0; b < 4; ++b) {
            const double t = bar_start + b * beat;
            add_sine(left, right, 155.0, t, 0.115, 0.34, -0.70);
            if (b == 1 || b == 3) {
                add_noise(left, right, t, 0.10, 0.19, bar * 13 + b, 0.12);
                add_sine(left, right, 190.0, t, 0.065, 0.08, -0.45);
            }
        }
        if (bar % 8 == 0) add_noise(left, right, bar_start, 0.32, 0.09, bar + 101, 0.0);
        for (int step = 0; step < 16; ++step) {
            const double t = bar_start + step * step_dur;
            add_noise(left, right, t, 0.026, step % 2 == 0 ? 0.060 : 0.034,
                      bar * 32 + step, step % 2 ? -0.3 : 0.3);
            if (step == 14) add_noise(left, right, t, 0.075, 0.045, bar * 37 + step, 0.0);
        }
    }
    double peak = 1e-9;
    for (double v : left) peak = std::max(peak, std::fabs(v));
    for (double v : right) peak = std::max(peak, std::fabs(v));
    const double scale = 0.82 / peak;
    std::vector<char> frames(static_cast<size_t>(total) * 4, 0);
    for (int i = 0; i < total; ++i) {
        const double l = std::max(-1.0, std::min(1.0, left[i] * scale));
        const double r = std::max(-1.0, std::min(1.0, right[i] * scale));
        const int16_t ls = static_cast<int16_t>(static_cast<int>(l * 32767.0));
        const int16_t rs = static_cast<int16_t>(static_cast<int>(r * 32767.0));
        frames[i * 4 + 0] = char(ls & 255);
        frames[i * 4 + 1] = char((ls >> 8) & 255);
        frames[i * 4 + 2] = char(rs & 255);
        frames[i * 4 + 3] = char((rs >> 8) & 255);
    }
    write_wav_pcm(path, frames);
    std::printf("wrote %s %.2fs\n", path.c_str(), total / double(SR));
}

static void write_system_sounds(const std::string &out) {
    write_epicycle_startup_shutdown(out);
    write_sound(join_path(out, "logon.wav"), 3.35,
        {{D4, 0.06, 2.5, 0.26, "piano", -0.15, 2.6}, {Fs4, 0.32, 2.5, 0.24, "glass", 0.15, 2.8},
         {A4, 0.60, 2.5, 0.24, "bell", -0.08, 2.9}, {D5, 0.90, 2.4, 0.22, "glass", 0.10, 3.0},
         {Fs5, 1.22, 2.3, 0.16, "piano", -0.10, 3.0}, {A5, 1.54, 2.2, 0.11, "bell", 0.08, 3.3},
         {D6, 1.88, 2.0, 0.065, "glass", 0.0, 3.7}},
        {{D2, 0.0, 3.35, 0.15, 0.0, 1.15, "pad"}, {A2, 0.05, 3.30, 0.11, -0.18, 1.0, "pad"},
         {D3, 0.12, 3.20, 0.12, 0.22, 1.0, "choir"}, {A3, 0.38, 2.90, 0.095, -0.20, 0.95, "choir"},
         {Fs4, 0.95, 2.40, 0.065, 0.14, 0.9, "choir"}}, 1.10, true, 0.40);
    write_sound(join_path(out, "notify.wav"), 1.42,
        {{E5, 0.02, 0.95, 0.30, "glass", -0.15, 4.1}, {B5, 0.22, 1.0, 0.235, "bell", 0.20, 4.4},
         {E6, 0.42, 0.90, 0.14, "glass", -0.06, 4.8}, {B5, 0.64, 0.72, 0.065, "piano", 0.12, 3.8}},
        {{A3, 0.0, 1.40, 0.075, 0.0, 1.5, "pad"}, {E4, 0.12, 1.30, 0.05, 0.14, 1.4, "choir"}},
        0.66, true, 0.15);
    write_sound(join_path(out, "positive.wav"), 2.12,
        {{C5, 0.02, 1.25, 0.27, "piano", -0.20, 3.4}, {E5, 0.18, 1.30, 0.25, "glass", -0.05, 3.5},
         {G5, 0.36, 1.35, 0.23, "bell", 0.16, 3.6}, {B5, 0.58, 1.35, 0.18, "glass", -0.14, 3.8},
         {D6, 0.82, 1.30, 0.13, "bell", 0.10, 4.0}, {E6, 1.08, 1.15, 0.075, "glass", -0.08, 4.3}},
        {{C3, 0.0, 2.12, 0.115, 0.0, 1.3, "pad"}, {G3, 0.12, 2.05, 0.095, 0.22, 1.2, "choir"},
         {C4, 0.32, 1.90, 0.075, -0.22, 1.1, "choir"}, {E4, 0.58, 1.70, 0.055, 0.12, 1.0, "choir"}},
        0.68, true, 0.32);
    write_sound(join_path(out, "warning.wav"), 2.18,
        {{D5, 0.02, 1.10, 0.24, "glass", -0.12, 3.7}, {C5, 0.26, 1.15, 0.225, "bell", 0.16, 3.6},
         {A4, 0.50, 1.20, 0.23, "glass", -0.10, 3.5}, {G4, 0.78, 1.15, 0.17, "piano", 0.10, 3.2},
         {A4, 1.12, 1.05, 0.095, "glass", 0.0, 3.8}},
        {{D3, 0.0, 2.18, 0.115, 0.02, 1.35, "pad"}, {A3, 0.12, 2.10, 0.08, -0.14, 1.25, "choir"},
         {F4, 0.38, 1.80, 0.05, 0.16, 1.1, "pad"}}, 0.62, true, 0.18);
    write_sound(join_path(out, "error.wav"), 1.32,
        {{A4, 0.02, 0.95, 0.28, "piano", -0.20, 3.3}, {F4, 0.24, 1.00, 0.27, "glass", 0.20, 3.2},
         {D4, 0.48, 0.95, 0.235, "piano", 0.0, 3.0}, {A3, 0.78, 0.80, 0.10, "glass", 0.0, 3.6}},
        {{D3, 0.0, 1.32, 0.105, 0.0, 1.35, "choir"}, {A3, 0.06, 1.25, 0.065, 0.14, 1.3, "pad"}},
        0.53, true, 0.27);
}

int main(int argc, char **argv) {
    const std::string out = argc > 1 ? argv[1] : "/tmp/sounds-wav";
    std::error_code ec;
    std::filesystem::create_directories(out, ec);
    write_system_sounds(out);
    write_crazy_tune(join_path(out, "crazy-error.wav"));
    return 0;
}
