// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Stephane Schmitz
//
// Noema through the VST2 interface the MPC uses:
//   plugin_test build/native/noema.so [--wav-dir DIR]   the checks (DIR: every program's test phrase as WAVs)
//   plugin_test build/native/noema.so --levels          prints src/program_levels.h (each program's VOLUME)
//   plugin_test build/native/noema.so --report          each program's level and peak
// every program (finite, sounds, no clipping, about as loud as the others), tuning and the oscillators' aliasing,
// voices (poly, stealing, unison, mono and glide), the filter, the envelopes' faders, the arpeggiator on the
// MPC's transport, chord memory and poly chords, the program keys, every effect, a project's state, 48 kHz, the cost.
#include "mpc_vst2_abi.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <vector>

typedef AEffect* (*Entry)(audioMasterCallback);
static Entry entry;
static int fails = 0;
static double hostRate = 44100;
static std::vector<int> automated;
static int displayUpdates = 0;
// the host's transport
static bool tPlaying = false;
static double tPpq = 0, tBpm = 120;

static VstIntPtr host(AEffect*, VstInt32 op, VstInt32 index, VstIntPtr, void*, float)
{
    static VstTimeInfo ti;
    if (op == audioMasterVersion) return 2400;
    if (op == audioMasterUpdateDisplay) displayUpdates++;
    if (op == audioMasterAutomate) automated.push_back(index);
    if (op == audioMasterGetTime)
    {
        std::memset(&ti, 0, sizeof ti);
        ti.sampleRate = hostRate;
        ti.tempo = tBpm;
        ti.ppqPos = tPpq;
        ti.flags = kVstTempoValid | kVstPpqPosValid | (tPlaying ? kVstTransportPlaying : 0);
        return (VstIntPtr)&ti;
    }
    return 0;
}
static void check(bool ok, const std::string& what)
{
    std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) fails++;
}
static std::string fmt(const char* f, double a, double b = 0, double c = 0)
{
    char s[256];
    std::snprintf(s, sizeof s, f, a, b, c);
    return s;
}

struct Note { double at; int status, d1, d2; };

struct Plug
{
    AEffect* e = nullptr;
    double rate;
    explicit Plug(double r = 44100) : rate(r)
    {
        hostRate = r;
        e = entry(host);
        e->dispatcher(e, effOpen, 0, 0, nullptr, 0);
        e->dispatcher(e, effSetSampleRate, 0, 0, nullptr, (float)r);
        e->dispatcher(e, effSetBlockSize, 0, 256, nullptr, 0);
        e->dispatcher(e, effMainsChanged, 0, 1, nullptr, 0);
    }
    ~Plug()
    {
        e->dispatcher(e, effMainsChanged, 0, 0, nullptr, 0);
        e->dispatcher(e, effClose, 0, 0, nullptr, 0);
    }
    std::string name(int i) const { char b[128] = {0}; e->dispatcher(e, effGetParamName, i, 0, b, 0); return b; }
    std::string disp(int i) const { char b[128] = {0}; e->dispatcher(e, effGetParamDisplay, i, 0, b, 0); return b; }
    int find(const char* n) const
    {
        for (int i = 0; i < e->numParams; i++) if (name(i) == n) return i;
        std::printf("FAIL  no parameter %s\n", n);
        fails++;
        return 0;
    }
    float get(int i) const { return e->getParameter(e, i); }
    float get(const char* n) const { return get(find(n)); }
    void set(int i, float v) { e->setParameter(e, i, v); }
    void set(const char* n, float v) { set(find(n), v); }
    void pick(const char* n, int k, int of) { set(n, ((float)k + 0.5f) / (float)of); }
    void pct(const char* n, float p) { set(n, p / 100.0f); }               // a 0..100 % knob
    void bip(const char* n, float p) { set(n, (p + 100.0f) / 200.0f); }    // a -100..100 % knob
    void logv(const char* n, float v, float lo, float hi) { set(n, std::log(v / lo) / std::log(hi / lo)); }
    void oct(const char* n, float o) { set(n, (o + 5.0f) / 10.0f); }        // FREQUENCY in octaves from C3
    void program(int i) { e->dispatcher(e, effSetProgram, 0, i, nullptr, 0); }
    int programNow() const { return (int)e->dispatcher(e, effGetProgram, 0, 0, nullptr, 0); }
    std::string programName(int i) const { char b[64] = {0}; e->dispatcher(e, effGetProgramNameIndexed, i, 0, b, 0); return b; }
    int prog(const char* n) const
    {
        for (int i = 0; i < e->numPrograms; i++) if (programName(i) == n) return i;
        std::printf("FAIL  no program %s\n", n);
        fails++;
        return 0;
    }

    // seconds of sound (the left output), with the MIDI events at their times; the transport moves while playing
    std::vector<float> right;                       // the last render's right output
    std::vector<float> render(std::vector<Note> ev, double seconds, double* cost = nullptr)
    {
        std::sort(ev.begin(), ev.end(), [](const Note& a, const Note& b) { return a.at < b.at; });
        const size_t n = (size_t)(seconds * rate);
        std::vector<float> out(n);
        right.assign(n, 0.0f);
        float L[256], R[256];
        float* io[2] = {L, R};
        size_t k = 0;
        const auto t0 = std::chrono::steady_clock::now();
        for (size_t pos = 0; pos < n; pos += 256)
        {
            const size_t len = std::min<size_t>(256, n - pos);
            std::vector<VstMidiEvent> mes;
            // (an event at the very end, or after it, comes in the last block: a note-off is never lost)
            while (k < ev.size() && ((size_t)(ev[k].at * rate) < pos + len || pos + len >= n))
            {
                VstMidiEvent m;
                std::memset(&m, 0, sizeof m);
                m.type = kVstMidiType;
                m.byteSize = sizeof m;
                m.deltaFrames = (VstInt32)std::min<long>((long)len - 1, std::max<long>(0, (long)(ev[k].at * rate) - (long)pos));
                m.midiData[0] = (char)ev[k].status;
                m.midiData[1] = (char)ev[k].d1;
                m.midiData[2] = (char)ev[k].d2;
                mes.push_back(m);
                ++k;
            }
            if (!mes.empty())
            {
                std::vector<char> store(sizeof(VstEvents) + sizeof(VstEvent*) * mes.size());
                VstEvents* evs = reinterpret_cast<VstEvents*>(store.data());
                evs->numEvents = (VstInt32)mes.size();
                for (size_t i = 0; i < mes.size(); ++i) evs->events[i] = reinterpret_cast<VstEvent*>(&mes[i]);
                e->dispatcher(e, effProcessEvents, 0, 0, evs, 0);
            }
            std::memset(L, 0, sizeof L);
            std::memset(R, 0, sizeof R);
            e->processReplacing(e, io, io, (VstInt32)len);
            if (tPlaying) tPpq += tBpm / 60.0 * (double)len / rate;
            std::memcpy(&out[pos], L, sizeof(float) * len);
            std::memcpy(&right[pos], R, sizeof(float) * len);
        }
        if (cost) *cost = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / seconds;
        return out;
    }
    std::vector<float> quiet(double seconds) { return render({}, seconds); }
};

// ------------------------------------------------------------------------------------------------- measures
static double peak(const std::vector<float>& x, size_t a = 0, size_t b = 0)
{
    if (b == 0 || b > x.size()) b = x.size();
    double p = 0;
    for (size_t i = a; i < b; ++i) p = std::max(p, (double)std::fabs(x[i]));
    return p;
}
static double rms(const std::vector<float>& x, size_t a = 0, size_t b = 0)
{
    if (b == 0 || b > x.size()) b = x.size();
    double s = 0;
    for (size_t i = a; i < b; ++i) s += (double)x[i] * x[i];
    return b > a ? std::sqrt(s / (double)(b - a)) : 0.0;
}
static double db(double v) { return 20.0 * std::log10(std::max(v, 1e-12)); }
static bool finite(const std::vector<float>& x)
{
    for (float v : x) if (!std::isfinite(v)) return false;
    return true;
}
// onsets: where a 3 ms frame's level jumps over three times the loudest of the 30 ms before it (times in seconds)
static std::vector<double> onsets(const std::vector<float>& x, double rate, double thresh = 0.01)
{
    std::vector<double> t;
    const size_t w = (size_t)(0.003 * rate);
    std::vector<double> lv;
    for (size_t i = 0; i + w <= x.size(); i += w) lv.push_back(rms(x, i, i + w));
    size_t last = 0;
    bool first = true;
    for (size_t f = 0; f < lv.size(); ++f)
    {
        double before = 0;
        for (size_t g = f >= 10 ? f - 10 : 0; g < f; ++g) before = std::max(before, lv[g]);
        if (lv[f] > thresh && lv[f] > 3.0 * before && (first || f - last > 10))
        {
            const size_t i = f * w;
            const double p = peak(x, i, i + 2 * w);
            size_t j = f > 0 ? i - w : i;
            while (j < i + 2 * w && std::fabs(x[j]) < 0.1 * p) ++j;
            t.push_back((double)j / rate);
            last = f;
            first = false;
        }
    }
    return t;
}
// the main frequency between a and b seconds (an FFT's highest bin, refined by its neighbours)
static double mainFreq(const std::vector<float>& x, double rate, double a, double b, double lo = 20, double hi = 8000)
{
    size_t i0 = (size_t)(a * rate), n = 1;
    while (n * 2 <= (size_t)((b - a) * rate)) n *= 2;
    std::vector<std::complex<double>> f(n);
    for (size_t i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos(2 * M_PI * i / (n - 1));
        f[i] = i0 + i < x.size() ? x[i0 + i] * w : 0.0;
    }
    for (size_t j = 1, k = 0; j < n; ++j)
    {
        size_t bit = n >> 1;
        for (; k & bit; bit >>= 1) k ^= bit;
        k ^= bit;
        if (j < k) std::swap(f[j], f[k]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const std::complex<double> wl = std::polar(1.0, -2 * M_PI / (double)len);
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w = 1;
            for (size_t j = 0; j < len / 2; ++j)
            {
                const auto u = f[i + j], v = f[i + j + len / 2] * w;
                f[i + j] = u + v;
                f[i + j + len / 2] = u - v;
                w *= wl;
            }
        }
    }
    size_t best = 1;
    double bm = 0;
    for (size_t k = 1; k < n / 2 - 1; ++k)
    {
        const double fr = (double)k * rate / (double)n;
        if (fr < lo || fr > hi) continue;
        const double m = std::abs(f[k]);
        if (m > bm) { bm = m; best = k; }
    }
    const double a1 = std::abs(f[best - 1]), a2 = std::abs(f[best]), a3 = std::abs(f[best + 1]);
    const double d = 0.5 * (a1 - a3) / (a1 - 2 * a2 + a3);
    return ((double)best + d) * rate / (double)n;
}
// the spectrum's power (in dB) of the strongest bin under upTo (16 kHz: the band where an alias is heard) that is
// not within 1 % of a harmonic of f0, against the strongest bin, over [a, b] seconds
static double inharmonic(const std::vector<float>& x, double rate, double a, double b, double f0, double upTo = 16000.0)
{
    size_t i0 = (size_t)(a * rate), n = 1;
    while (n * 2 <= (size_t)((b - a) * rate)) n *= 2;
    std::vector<std::complex<double>> f(n);
    for (size_t i = 0; i < n; ++i)
    {
        // a Blackman-Harris window: its sidelobes stay under -92 dB
        const double t = 2 * M_PI * i / (n - 1);
        const double w = 0.35875 - 0.48829 * std::cos(t) + 0.14128 * std::cos(2 * t) - 0.01168 * std::cos(3 * t);
        f[i] = i0 + i < x.size() ? x[i0 + i] * w : 0.0;
    }
    for (size_t j = 1, k = 0; j < n; ++j)
    {
        size_t bit = n >> 1;
        for (; k & bit; bit >>= 1) k ^= bit;
        k ^= bit;
        if (j < k) std::swap(f[j], f[k]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const std::complex<double> wl = std::polar(1.0, -2 * M_PI / (double)len);
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w = 1;
            for (size_t j = 0; j < len / 2; ++j)
            {
                const auto u = f[i + j], v = f[i + j + len / 2] * w;
                f[i + j] = u + v;
                f[i + j + len / 2] = u - v;
                w *= wl;
            }
        }
    }
    double top = 0, worst = 0;
    for (size_t k = 2; k < n / 2; ++k)
    {
        const double fr = (double)k * rate / (double)n, m = std::abs(f[k]);
        top = std::max(top, m);
        const double h = fr / f0, near = std::fabs(h - std::round(h)) * f0;
        if (near > std::max(0.01 * fr, 6.0 * rate / (double)n) && fr > 30 && fr < upTo) worst = std::max(worst, m);
    }
    return db(worst / top);
}
// how long until the sound stays under -40 dB of its peak (seconds after a)
static double decayTo(const std::vector<float>& x, double rate, double a, double b, double belowDb = 40)
{
    const size_t i0 = (size_t)(a * rate), i1 = std::min(x.size(), (size_t)(b * rate));
    const double p = peak(x, i0, i1), th = p * std::pow(10.0, -belowDb / 20.0);
    size_t last = i0;
    for (size_t i = i0; i < i1; ++i) if (std::fabs(x[i]) > th) last = i;
    return (double)(last - i0) / rate;
}

static void writeWav(const std::string& path, const std::vector<float>& x, double rate)
{
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    const uint32_t n = (uint32_t)x.size(), bytes = n * 2, sr = (uint32_t)rate, br = sr * 2, sz = 36 + bytes;
    const uint16_t one = 1, bits = 16, align = 2;
    const uint32_t sixteen = 16;
    std::fwrite("RIFF", 1, 4, f); std::fwrite(&sz, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f);
    std::fwrite(&sixteen, 4, 1, f); std::fwrite(&one, 2, 1, f); std::fwrite(&one, 2, 1, f);
    std::fwrite(&sr, 4, 1, f); std::fwrite(&br, 4, 1, f); std::fwrite(&align, 2, 1, f); std::fwrite(&bits, 2, 1, f);
    std::fwrite("data", 1, 4, f); std::fwrite(&bytes, 4, 1, f);
    for (float v : x) { const int16_t s = (int16_t)std::max(-32767.0f, std::min(32767.0f, v * 32767.0f)); std::fwrite(&s, 2, 1, f); }
    std::fclose(f);
}

// ------------------------------------------------------------------------------------------------- phrases
static const int kChordNotes[4] = {48, 52, 55, 60};
static bool isMonoish(Plug& p) { return std::lround(p.get(p.find("Voice Mode")) * 4) == 4; }
// a program's test phrase: a chord (one note in mono) for 2 s, then 2.5 s to ring out
static std::vector<float> phrase(Plug& p, int prog, float volume = -1.0f)
{
    p.program(prog);
    if (volume >= 0) p.set(p.find("Volume"), volume);
    p.e->dispatcher(p.e, effMainsChanged, 0, 0, nullptr, 0);
    p.e->dispatcher(p.e, effMainsChanged, 0, 1, nullptr, 0);
    std::vector<Note> ev;
    const bool mono = isMonoish(p);
    for (int k = 0; k < (mono ? 1 : 4); ++k) { ev.push_back({0.0, 0x90, kChordNotes[k] - (mono ? 12 : 0), 100}); ev.push_back({2.0, 0x80, kChordNotes[k] - (mono ? 12 : 0), 0}); }
    return p.render(ev, 4.5);
}
// a program's level: the loudest 100 ms (RMS) of its first 2 s
static double level(const std::vector<float>& x, double rate)
{
    double m = 0;
    const size_t w = (size_t)(0.1 * rate);
    for (size_t i = 0; i + w <= (size_t)(2.0 * rate) && i + w <= x.size(); i += w / 2) m = std::max(m, rms(x, i, i + w));
    return m;
}
static int voicesLit(Plug& p)
{
    int n = 0;
    for (int v = 1; v <= 8; ++v) n += p.get(p.find(("Voice " + std::to_string(v)).c_str())) > 0.5f;
    return n;
}

int main(int argc, char** argv)
{
    if (argc < 2) { std::fprintf(stderr, "usage: plugin_test noema.so [--wav-dir DIR | --levels | --report]\n"); return 2; }
    void* h = dlopen(argv[1], RTLD_NOW);
    if (!h) { std::fprintf(stderr, "%s\n", dlerror()); return 2; }
    entry = (Entry)dlsym(h, "VSTPluginMain");
    if (!entry) entry = (Entry)dlsym(h, "main");
    const std::string mode = argc > 2 ? argv[2] : "";
    const std::string wavDir = (mode == "--wav-dir" && argc > 3) ? argv[3] : "";

    // ---------------------------------------------------------------- every program
    {
        Plug p;
        const int np = p.e->numPrograms;
        if (mode == "--levels" || mode == "--report")
        {
            std::vector<float> vols;
            for (int i = 0; i < np; ++i)
            {
                auto x = phrase(p, i, 0.5f);
                const double r = level(x, p.rate), pk = std::max(peak(x), peak(p.right));
                if (mode == "--report") { std::printf("%-14s rms %6.1f dB  peak %6.1f dB\n", p.programName(i).c_str(), db(r), db(pk)); continue; }
                // VOLUME (squared in the output) for a level of -16 dBFS, the peak under -3 dBFS
                double g = std::pow(10.0, (-16.0 - db(r)) / 20.0);
                g = std::min(g, std::pow(10.0, (-3.0 - db(pk)) / 20.0));
                vols.push_back((float)std::max(15.0, std::min(100.0, 50.0 * std::sqrt(g))));
            }
            if (mode == "--levels")
            {
                std::printf("// generated by: build/tests/plugin_test build/native/noema.so --levels  (each program's VOLUME; -1: the program's own)\n");
                std::printf("#pragma once\nstatic const float kProgramVolume[] = {");
                for (size_t i = 0; i < vols.size(); ++i) std::printf("%s%.1ff", i ? ", " : "", vols[i]);
                std::printf("};\n");
            }
            return 0;
        }
        double loudest = -200, softest = 200;
        std::string ln, sn;
        for (int i = 0; i < np; ++i)
        {
            const std::string nm = p.programName(i);
            auto x = phrase(p, i);
            if (!wavDir.empty()) { writeWav(wavDir + "/" + nm + ".wav", x, p.rate); writeWav(wavDir + "/" + nm + " R.wav", p.right, p.rate); }
            const double r = db(level(x, p.rate)), pk = db(std::max(peak(x), peak(p.right)));
            const double tail = db(rms(x, (size_t)(4.2 * p.rate)));
            check(finite(x) && finite(p.right) && r > -30 && pk < -0.3, fmt("program %.0f ", i) + nm + fmt(": %.1f dB (loudest 100 ms), %.1f dB peak, tail %.0f dB", r, pk, tail));
            if (r > loudest) { loudest = r; ln = nm; }
            if (r < softest) { softest = r; sn = nm; }
        }
        check(loudest - softest < 10.0, fmt("the programs within 10 dB of each other (%.1f dB): ", loudest - softest) + ln + " / " + sn);
    }

    // ---------------------------------------------------------------- the oscillators
    {
        Plug p;
        p.program(p.prog("INIT"));
        p.set("Drift", 0.0f);
        // tuning: A4 = 440 Hz; OSC2 PITCH +7: a fifth; OSC1 RANGE 16': an octave down
        auto x = p.render({{0.0, 0x90, 69, 100}, {1.0, 0x80, 69, 0}}, 1.2);
        const double a4 = mainFreq(x, p.rate, 0.2, 0.9);
        check(std::fabs(a4 - 440.0) < 1.0, fmt("A4 at %.2f Hz", a4));
        p.pick("OSC1 Range", 0, 3);
        x = p.render({{0.0, 0x90, 69, 100}, {1.0, 0x80, 69, 0}}, 1.2);
        check(std::fabs(mainFreq(x, p.rate, 0.2, 0.9) - 220.0) < 1.0, "OSC1 RANGE 16': an octave down");
        p.pick("OSC1 Range", 1, 3);
        // the saw at 3.5 kHz, the filter open: band-limited
        p.set("VCF Freq", 1.0f);
        p.set("VCF Kybd", 0.0f);
        x = p.render({{0.0, 0x90, 106, 100}, {1.0, 0x80, 106, 0}}, 1.0);     // 3729 Hz
        const double f0 = 440.0 * std::pow(2.0, (106 - 69) / 12.0);
        const double al = inharmonic(x, p.rate, 0.2, 0.9, f0);
        check(al < -60, fmt("a saw at 3.7 kHz: aliasing at %.1f dB", al));
        // the square (OSC1 SQUARE alone)
        p.pick("OSC1 Saw", 0, 2);
        p.pick("OSC1 Square", 1, 2);
        x = p.render({{0.0, 0x90, 106, 100}, {1.0, 0x80, 106, 0}}, 1.0);
        const double alq = inharmonic(x, p.rate, 0.2, 0.9, f0);
        check(alq < -60, fmt("a square at 3.7 kHz: aliasing at %.1f dB", alq));
        // OSC2 synced to OSC1: on OSC1's harmonics
        p.pick("OSC1 Square", 0, 2);
        p.pick("OSC2 Sync", 1, 2);
        p.set("OSC2 Level", 1.0f);
        p.set("OSC2 Pitch", (9.3f + 12.0f) / 36.0f);
        x = p.render({{0.0, 0x90, 81, 100}, {1.0, 0x80, 81, 0}}, 1.0);       // 880 Hz
        const double sy = inharmonic(x, p.rate, 0.2, 0.9, 880.0);
        check(sy < -55, fmt("OSC2 synced: on OSC1's harmonics (others at %.1f dB)", sy));
    }

    // ---------------------------------------------------------------- voices
    {
        Plug p;
        p.program(p.prog("INIT"));
        std::vector<Note> ev;
        for (int k = 0; k < 8; ++k) ev.push_back({0.01 * k, 0x90, 48 + 2 * k, 100});
        p.render(ev, 0.3);
        check(voicesLit(p) == 8, fmt("eight keys: eight voices lit (%.0f)", voicesLit(p)));
        auto x = p.render({{0.0, 0x90, 72, 100}}, 0.3);
        check(voicesLit(p) == 8 && finite(x), "a ninth key takes a voice (still eight)");
        p.render({{0.0, 0xB0, 123, 0}}, 2.0);
        for (int k = 0; k < 9; ++k) p.render({{0.0, 0x80, 48 + 2 * k, 0}, {0.0, 0x80, 72, 0}}, 0.01);
        p.render({}, 2.0);
        check(voicesLit(p) == 0, fmt("all released: no voice lit (%.0f)", voicesLit(p)));
        // UNISON 4: one key, four voices
        p.pick("Voice Mode", 2, 5);
        p.render({{0.0, 0x90, 60, 100}}, 0.3);
        check(voicesLit(p) == 4, fmt("UNISON 4: one key, four voices (%.0f)", voicesLit(p)));
        p.render({{0.0, 0x80, 60, 0}}, 2.0);
        // MONO with PORTAMENTO: the pitch glides from C3 to C4
        p.pick("Voice Mode", 4, 5);
        p.set("Portamento", 0.6f);
        p.set("Drift", 0.0f);
        x = p.render({{0.0, 0x90, 48, 100}, {0.5, 0x90, 60, 100}}, 1.5);
        const double mid = mainFreq(x, p.rate, 0.52, 0.6, 60, 2000), end = mainFreq(x, p.rate, 1.2, 1.45, 60, 2000);
        check(voicesLit(p) == 1 && mid > 140 && mid < 250 && std::fabs(end - 261.6) < 3.0,
              fmt("MONO with glide: one voice, %.0f Hz on the way, %.1f Hz at the end", mid, end));
        p.render({{0.0, 0x80, 48, 0}, {0.0, 0x80, 60, 0}}, 2.0);
    }

    // ---------------------------------------------------------------- the filter, the envelopes' faders
    {
        Plug p;
        p.program(p.prog("INIT"));
        p.set("Drift", 0.0f);
        p.set("VCF Kybd", 0.0f);
        // the 4-pole at the top of RES sings at its cutoff (1 kHz), a low saw under it
        p.set("VCF Freq", (float)(std::log2(1000.0 / 20.0) / 10.0));
        p.set("VCF Res", 1.0f);
        auto x = p.render({{0.0, 0x90, 36, 100}, {1.5, 0x80, 36, 0}}, 1.5);
        const double ring = mainFreq(x, p.rate, 0.4, 1.4, 300, 4000);
        check(std::fabs(ring / 1000.0 - 1.0) < 0.1 && peak(x) < 0.99, fmt("4-pole, RES at the top: it sings at %.0f Hz (cutoff 1 kHz)", ring));
        // 2-pole: more of the highs pass
        p.set("VCF Res", 0.0f);
        x = p.render({{0.0, 0x90, 48, 100}, {1.0, 0x80, 48, 0}}, 1.0);
        const double four = rms(x, (size_t)(0.3 * p.rate), (size_t)(0.9 * p.rate));
        p.pick("2 Pole", 1, 2);
        x = p.render({{0.0, 0x90, 48, 100}, {1.0, 0x80, 48, 0}}, 1.0);
        const double two = rms(x, (size_t)(0.3 * p.rate), (size_t)(0.9 * p.rate));
        check(two > four * 1.05, fmt("2 POLE lets more of a saw through than 4 (%.1f dB)", db(two / four)));
        p.pick("2 Pole", 0, 2);
        // the envelopes' faders: VCF selected, A moves VCF Attack; CURVES: A moves VCF Attack Curve
        automated.clear();
        p.pick("Env Select", 1, 3);
        p.render({}, 0.02);
        p.set("Env A", 0.7f);
        p.render({}, 0.02);
        const int vcfA = p.find("VCF Attack"), vcfAC = p.find("VCF Attack Curve");
        check(std::fabs(p.get(vcfA) - 0.7f) < 0.002f && std::count(automated.begin(), automated.end(), vcfA) > 0,
              "the faders edit the VCF envelope when VCF is chosen (the host told)");
        p.pick("Curves", 1, 2);
        p.render({}, 0.02);
        check(std::fabs(p.get(p.find("Env A")) - p.get(vcfAC)) < 0.002f, "CURVES: the faders show the curves");
        p.set("Env A", 0.9f);
        p.render({}, 0.02);
        check(std::fabs(p.get(vcfAC) - 0.9f) < 0.002f && std::fabs(p.get(vcfA) - 0.7f) < 0.002f, "CURVES: A edits the attack's curve, not its time");
        p.pick("Curves", 0, 2);
        p.pick("Env Select", 0, 3);
        p.render({}, 0.02);
        check(std::fabs(p.get(p.find("Env A")) - p.get(p.find("VCA Attack"))) < 0.002f, "VCA chosen: the faders show the VCA envelope");
        // a slow attack: the sound grows
        p.set("VCA Attack", (float)(std::log(0.5 / 0.0005) / std::log(40000.0)));
        p.render({}, 1.0);                                                      // (the last notes' tails die)
        x = p.render({{0.0, 0x90, 60, 100}, {1.0, 0x80, 60, 0}}, 1.0);
        check(peak(x, 0, (size_t)(0.05 * p.rate)) < 0.3 * peak(x, (size_t)(0.5 * p.rate), (size_t)(0.9 * p.rate)), "VCA ATTACK 0.5 s: the note swells");
    }

    // ---------------------------------------------------------------- arpeggiator, chords, keys
    {
        Plug p;
        p.program(p.prog("INIT"));
        p.set("VCA Release", 0.2f);
        p.set("VCA Sustain", 0.0f);
        p.set("VCA Decay", (float)(std::log(0.08 / 0.0005) / std::log(40000.0)));
        // ARP on the MPC's transport, 1/16 at 120 BPM: a note every 0.125 s
        p.pick("Arp On", 1, 2);
        p.pick("Arp Division", 10, 14);                                       // 1/16
        p.render({}, 0.05);
        tPpq = 0; tPlaying = true;
        auto x = p.render({{0.0, 0x90, 48, 100}, {0.0, 0x90, 52, 100}, {0.0, 0x90, 55, 100}, {1.0, 0x80, 48, 0}, {1.0, 0x80, 52, 0}, {1.0, 0x80, 55, 0}}, 1.0);
        tPlaying = false;
        auto on = onsets(x, p.rate);
        bool even = on.size() >= 7;
        for (size_t i = 1; i < on.size() && even; ++i) even = std::fabs(on[i] - on[i - 1] - 0.125) < 0.004;
        check(even, fmt("ARP on the transport: %.0f notes a 1/16 apart (the first at %.3f s)", (double)on.size(), on.empty() ? -1.0 : on[0]));
        const double n1 = mainFreq(x, p.rate, on.size() > 2 ? on[0] + 0.01 : 0, on.size() > 2 ? on[0] + 0.1 : 0.1, 60, 1000);
        const double n2 = mainFreq(x, p.rate, on.size() > 2 ? on[1] + 0.01 : 0, on.size() > 2 ? on[1] + 0.1 : 0.1, 60, 1000);
        check(n2 > n1 * 1.15, fmt("ARP UP: the second note higher (%.0f, %.0f Hz)", n1, n2));
        // 1/8 on the transport: 0.25 s apart; 1/4D: 0.75 s
        for (const auto& dv : std::vector<std::pair<int, double>>{{7, 0.25}, {3, 0.75}})
        {
            p.pick("Arp Division", dv.first, 14);
            p.render({{0.0, 0x80, 48, 0}}, 1.0);
            tPpq = 0; tPlaying = true;
            x = p.render({{0.0, 0x90, 48, 100}, {0.0, 0x90, 52, 100}, {2.4, 0x80, 48, 0}, {2.4, 0x80, 52, 0}}, 2.4);
            tPlaying = false;
            on = onsets(x, p.rate);
            bool ok = on.size() >= 3;
            for (size_t i = 1; i < on.size() && ok; ++i) ok = std::fabs(on[i] - on[i - 1] - dv.second) < 0.005;
            check(ok, "ARP DIVISION " + p.disp(p.find("Arp Division")) + fmt(": notes %.2f s apart at 120 BPM (%.0f notes)", dv.second, (double)on.size()));
        }
        // FREE: RATE's own tempo, 60 BPM in 1/4: a second apart (the MPC's transport stopped)
        p.pick("Arp Sync", 0, 2);
        p.pick("Arp Division", 4, 14);
        p.set("Arp Rate", (float)(std::log(60.0 / 20.0) / std::log(275.0 / 20.0)));
        p.render({{0.0, 0x80, 48, 0}, {0.0, 0x80, 52, 0}}, 1.0);
        x = p.render({{0.0, 0x90, 48, 100}, {0.0, 0x90, 52, 100}, {3.5, 0x80, 48, 0}, {3.5, 0x80, 52, 0}}, 3.5);
        on = onsets(x, p.rate);
        bool fr = on.size() >= 3;
        for (size_t i = 1; i < on.size() && fr; ++i) fr = std::fabs(on[i] - on[i - 1] - 1.0) < 0.005;
        check(fr && p.disp(p.find("Arp Rate")) == "60 BPM", "ARP FREE at RATE 60 BPM, 1/4: a note a second (" + p.disp(p.find("Arp Rate")) + ")");
        p.pick("Arp Sync", 1, 2);
        p.pick("Arp On", 0, 2);
        p.render({}, 1.0);
        // CHORD: hold C E G, press CHORD; then one key plays three voices
        p.render({{0.0, 0x90, 48, 100}, {0.0, 0x90, 52, 100}, {0.0, 0x90, 55, 100}}, 0.1);
        p.pick("Chord", 1, 2);
        p.render({{0.05, 0x80, 48, 0}, {0.05, 0x80, 52, 0}, {0.05, 0x80, 55, 0}}, 2.0);
        p.render({{0.0, 0x90, 62, 100}}, 0.3);
        check(voicesLit(p) == 3, fmt("CHORD learned from three keys: one key plays three voices (%.0f)", voicesLit(p)));
        p.render({{0.0, 0x80, 62, 0}}, 2.0);
        p.pick("Chord", 0, 2);
        p.pick("Poly Chord", 1, 2);
        p.render({{0.0, 0x90, 62, 100}}, 0.3);
        check(voicesLit(p) == 4, fmt("POLY CHORD: D plays its scale's chord of four (%.0f voices)", voicesLit(p)));
        p.render({{0.0, 0x80, 62, 0}}, 2.0);
        p.pick("Poly Chord", 0, 2);
        // HOLD: the notes go on after the keys
        p.pick("Hold", 1, 2);
        p.render({{0.0, 0x90, 60, 100}, {0.1, 0x80, 60, 0}}, 1.0);
        check(voicesLit(p) == 1, "HOLD: a note goes on after its key");
        p.pick("Hold", 0, 2);
        p.render({}, 2.0);
        check(voicesLit(p) == 0, "HOLD off: it ends");
        // the program keys: +/YES the next program, the host told
        automated.clear();
        const int before = p.programNow();
        p.set("+/Yes", 1.0f);
        p.render({}, 0.05);
        check(p.programNow() == (before + 1) % p.e->numPrograms && p.get(p.find("+/Yes")) < 0.5f &&
                  std::count(automated.begin(), automated.end(), p.find("Program")) > 0, "+/YES: the next program, the key springs back");
        p.set("Bank/Down", 1.0f);
        p.render({}, 0.05);
        check(p.programNow() == ((before + 1 - 8) % p.e->numPrograms + p.e->numPrograms) % p.e->numPrograms, "BANK/DOWN: eight programs back");
    }

    // ---------------------------------------------------------------- the effects
    {
        Plug p;
        const int ntypes = 39;
        for (int t = 1; t < ntypes; ++t)
        {
            p.program(p.prog("INIT"));
            for (int k = 1; k <= 4; ++k) p.pick(("FX" + std::to_string(k) + " Type").c_str(), k == 1 ? t : 0, ntypes);
            const std::string tname = p.disp(p.find("FX1 Type"));
            p.set("FX1 Mix", 0.6f);
            p.set("FX1 Param 1", 0.8f);
            p.set("FX1 Param 2", 0.9f);
            const std::string p1 = p.disp(p.find("FX1 Param 1")), p2 = p.disp(p.find("FX1 Param 2"));
            auto x = p.render({{0.0, 0x90, 48, 100}, {0.0, 0x90, 55, 100}, {0.5, 0x80, 48, 0}, {0.5, 0x80, 55, 0}}, 3.0);
            const bool ok = finite(x) && finite(p.right) && std::max(peak(x), peak(p.right)) < 0.99 && peak(x) > 0.02;
            // the reverbs and delays ring on after the note's release (0.25 s) is over
            static const std::vector<std::string> tails = {"Delay", "Ping-Pong", "Hall", "Plate", "Room", "Deep Verb", "Ambience", "Vintage Room",
                                                           "Chamber", "Rich Plate", "Chorus Verb", "Delay Verb", "Flange Verb",
                                                           "Mod Dly Verb", "3-Tap Delay", "4-Tap Delay", "Tape Echo", "Decimator Dly"};
            const bool needTail = std::find(tails.begin(), tails.end(), tname) != tails.end();
            const bool tail = !needTail || rms(x, (size_t)(1.2 * p.rate), (size_t)(2.0 * p.rate)) > 1e-4;
            check(ok && tail, "FX " + tname + " (" + p1 + ", " + p2 + "): finite, under the full scale" + (needTail ? ", its tail" : ""));
        }
        // the routings: each one finite, the effects still there
        for (int r = 0; r < 4; ++r)
        {
            p.program(p.prog("SPACE DRONE"));
            p.pick("FX Routing", r, 4);
            auto x = p.render({{0.0, 0x90, 48, 100}, {1.0, 0x80, 48, 0}}, 3.0);
            check(finite(x) && peak(x) > 0.02 && peak(x) < 0.99, "FX ROUTING " + p.disp(p.find("FX Routing")) + ": finite, sounding");
        }
        // all four slots at once, the effects at their tops
        p.program(p.prog("SPACE DRONE"));
        const int set4[4] = {3, 6, 7, 10};
        for (int k = 1; k <= 4; ++k)
        {
            const std::string n = "FX" + std::to_string(k);
            p.pick((n + " Type").c_str(), set4[k - 1], 39);
            p.set((n + " Mix").c_str(), 1.0f);
            p.set((n + " Param 1").c_str(), 1.0f);
            p.set((n + " Param 2").c_str(), 1.0f);
        }
        std::vector<Note> ev;
        for (int k = 0; k < 8; ++k) { ev.push_back({0.0, 0x90, 36 + 5 * k, 127}); ev.push_back({2.0, 0x80, 36 + 5 * k, 0}); }
        auto x = p.render(ev, 6.0);
        check(finite(x) && std::max(peak(x), peak(p.right)) <= 1.0f, fmt("four effects at their tops, eight voices: finite, held by the limiter (peak %.1f dB)", db(std::max(peak(x), peak(p.right)))));
    }

    // ---------------------------------------------------------------- programs, the host, a project
    {
        Plug p;
        automated.clear();
        const int pad = p.prog("WARM STRINGS");
        p.program(pad);
        p.render({}, 0.02);
        check(p.programNow() == pad && std::count(automated.begin(), automated.end(), p.find("VCF Freq")) > 0 &&
                  std::fabs(p.get(p.find("Program View")) * (p.e->numPrograms - 1) - pad) < 0.5,
              "a program: its values told to the host, PROGRAM VIEW shows it");
        check(displayUpdates == 0, "never a display update");
        p.set("Voice Mode", 0.5f);
        p.render({}, 0.02);
        check(std::fabs(p.get("Voice Mode") - 0.5f) < 1e-4, "a five-way choice: the middle fifth is Unison 4");
        p.pct("VCF Res", 33);
        void* chunk = nullptr;
        const VstIntPtr len = p.e->dispatcher(p.e, effGetChunk, 0, 0, &chunk, 0);
        std::vector<char> saved((char*)chunk, (char*)chunk + len);
        p.pct("VCF Res", 80);
        p.program(p.prog("SOFT BRASS"));
        p.e->dispatcher(p.e, effSetChunk, 0, (VstIntPtr)saved.size(), saved.data(), 0);
        p.program(pad);
        p.render({}, 0.02);
        check(std::fabs(p.get("VCF Res") - 0.33f) < 0.005f && p.programNow() == pad, "a project's state comes back, the program's echo changes nothing");
    }

    // ---------------------------------------------------------------- 48 kHz, the cost
    {
        Plug p(48000);
        double cost = 0;
        p.program(p.prog("NOEMA PAD"));
        std::vector<Note> ev;
        for (int k = 0; k < 8; ++k) { ev.push_back({0.0, 0x90, 40 + 4 * k, 100}); ev.push_back({3.0, 0x80, 40 + 4 * k, 0}); }
        auto x = p.render(ev, 4.0, &cost);
        check(finite(x) && peak(x) > 0.05, "48 kHz: eight voices of NOEMA PAD play");
        check(cost < 0.08, fmt("the cost, eight voices and two effects: %.2f %% of real time on this computer", cost * 100));
        p.program(p.prog("SPACE DRONE"));
        x = p.render(ev, 4.0, &cost);
        check(cost < 0.08, fmt("the cost, eight voices (unison) and three effects: %.2f %%", cost * 100));
    }

    // ---------------------------------------------------------------- MIDI CC
    {
        Plug p;
        p.render({{0.0, 0xB0, 3, 127}, {0.0, 0xB0, 5, 0}}, 0.05);
        check(std::fabs(p.get(p.find("OSC2 Level")) - 1.0) < 0.01 && std::fabs(p.get(p.find("Portamento"))) < 0.01,
              "CC 3 / CC 5 move OSC2 Level and Portamento");
        p.render({{0.0, 0xB0, 3, 64}}, 0.05);
        check(std::fabs(p.get(p.find("OSC2 Level")) - 64.0 / 127.0) < 0.01, "CC 3 at 64 is half");
        p.render({{0.0, 0xB0, 2, 127}}, 0.05);
        check(std::fabs(p.get(p.find("Chord")) - 1.0) < 0.01, "CC 2 at 127 puts the switch Chord on its last position");
    }

    std::printf(fails ? "%d FAILED\n" : "ALL PASSED (0 failures)\n", fails);
    return fails ? 1 : 0;
}
