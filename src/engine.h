// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Stephane Schmitz
//
// Noema's sound: an eight-voice analogue-style polysynth, all original code.
//
//   per voice:  OSC 1 (saw and/or square with PWM) ─┐
//               OSC 2 (square, TONE MOD: its width; ├─ mixer ─ VCF (4-pole ladder or 2-pole SVF) ─ VCA ─ pan
//                      SYNC to OSC 1, PITCH, LEVEL) │        ▲ ENV (invert), LFO, KYBD, velocity
//               noise ──────────────────────────────┘
//               three ADSR envelopes (VCA, VCF, MOD) with curves; two LFOs (seven waves, delay, key sync,
//               poly or mono); portamento; drift (each voice a little out of tune, wandering)
//   then:       the high-pass (6 dB/octave, with a bass BOOST), four effect slots in series, volume
//   the keys:   poly, unison (2, 4, 8 voices a note, detuned) or mono; CHORD (a held chord on one key), POLY
//               CHORD (the scale's chords), HOLD; the arpeggiator (five modes, 1-4 octaves, free or on the MPC's
//               tempo); an eight-slot modulation matrix
//
// The oscillators are band-limited: a table of band-limited steps (a Kaiser-windowed sinc, 8 samples either side)
// smooths every edge, the saw's fall, the square's two edges and the sync's restart, at their exact time.
#pragma once

#include "fx.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace noema {

constexpr int kVoices = 8;
constexpr int kSlots = 8;
constexpr int kFx = 4;
constexpr float kPi = 3.14159265358979f;
#ifndef NOEMA_DRIVE
#define NOEMA_DRIVE 0.3f
#endif
constexpr float kDrive = NOEMA_DRIVE;          // the mixer's level into the filter

enum ModSrcSel { SelLfo1 = 0, SelLfo2, SelVcaEnv, SelVcfEnv, SelModEnv, SelManual };
enum LfoWave { WSine = 0, WTri, WSquare, WRampUp, WRampDown, WSH, WSG };
enum VoiceMode { VmPoly = 0, VmUni2, VmUni4, VmUni8, VmMono };
enum ArpMode { ArpUp = 0, ArpDown, ArpUpDown, ArpRandom, ArpPlayed };
enum MSrc { MsOff = 0, MsBend, MsWheel, MsAfter, MsVel, MsKey, MsLfo1, MsLfo2, MsVcaEnv, MsVcfEnv, MsModEnv, MsRandom, kNumMSrc };
enum MDst
{
    MdOff = 0, MdPitch, MdOsc1Pitch, MdOsc2Pitch, MdPwm, MdTone, MdOsc2Level, MdNoise, MdVcfFreq, MdVcfRes,
    MdVcfEnv, MdVcfLfo, MdOsc1Pm, MdOsc2Pm, MdVcaLevel, MdPan, MdLfo1Rate, MdLfo2Rate, kNumMDst
};
enum FxRouting { Route1234 = 0, Route12p34, Route12x34, RouteAll, kNumRoutings };

// ------------------------------------------------------------------------------------------------- helpers
inline float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
// 2^x, within 0.01 % (the octaves of a pitch or a cutoff)
inline float exp2f_fast(float x)
{
    x = clampf(x, -30.0f, 30.0f);
    const float fl = std::floor(x), f = x - fl;
    const float p = 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * (0.0096181f + f * 0.0013334f))));
    return std::ldexp(p, (int)fl);
}
// tan(x) for 0 <= x < 1.45 (the filters' prewarping), within 3 % at the top, exact low down
inline float tanPade(float x) { const float x2 = x * x; return x * (15.0f - x2) / (15.0f - 6.0f * x2); }
inline float sat(float x)
{
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}
inline float sin01(float ph) { return rack::sin01(ph); }

// a fader's time: 0.5 ms .. 20 s (attack, decay, release)
inline float envTime(float x) { return 0.0005f * std::pow(40000.0f, clampf(x, 0.0f, 1.0f)); }
// an LFO's rate: 0.05 .. 50 Hz
inline float lfoHz(float x) { return 0.05f * std::pow(1000.0f, clampf(x, 0.0f, 1.0f)); }

// ------------------------------------------------------------------------------------------------- band-limited steps
struct BlepTable
{
    static constexpr int Z = 8, R = 128, N = 2 * Z * R + 1;
    float step[N + 1];
    BlepTable()
    {
        const double fc = 0.45, beta = 8.0, pi = 3.14159265358979323846;
        auto i0 = [](double v) {
            double s = 1, t = 1;
            for (int k = 1; k < 40; ++k) { t *= (v / (2.0 * k)) * (v / (2.0 * k)); s += t; }
            return s;
        };
        std::vector<double> h((size_t)N), st((size_t)N);
        for (int i = 0; i < N; ++i)
        {
            const double t = (double)(i - Z * R) / R, x = 2.0 * fc * t;
            const double sinc = std::fabs(x) < 1e-12 ? 1.0 : std::sin(pi * x) / (pi * x);
            const double r = t / Z;
            h[(size_t)i] = sinc * i0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / i0(beta);
        }
        double acc = 0;
        for (int i = 1; i < N; ++i) { acc += 0.5 * (h[(size_t)i - 1] + h[(size_t)i]); st[(size_t)i] = acc; }
        for (int i = 0; i < N; ++i) step[i] = (float)(st[(size_t)i] / acc);
        step[N] = step[N - 1];
    }
    static const BlepTable& get() { static const BlepTable t; return t; }
};

// An oscillator of a saw and a pulse from one phase (each with its gain), its output 7 samples late so every
// edge is smoothed on both sides. OSC 1: the saw and the square (PWM: the width); OSC 2: the pulse only.
struct Osc
{
    static constexpr int Z = BlepTable::Z, L = 32, M = L - 1;
    double p = 0;
    float naive[L] = {}, corr[L] = {};
    int n = 0;
    float gSaw = 1.0f, gSq = 0.0f, w = 0.5f;

    float value(double ph) const { return gSaw * (float)(2.0 * ph - 1.0) + gSq * (ph < w ? 1.0f : -1.0f); }
    void event(float d, float J)
    {
        if (J == 0.0f) return;
        const BlepTable& T = BlepTable::get();
        d = clampf(d, 0.0f, 0.999999f);
        for (int k = -Z + 1; k < Z; ++k)
        {
            const float t = (float)k + d;
            const float u = (t + (float)Z) * (float)BlepTable::R;
            const int i = (int)u;
            if (i < 0 || i >= BlepTable::N - 1) continue;
            const float fr = u - (float)i;
            corr[(n + k) & M] += J * (T.step[i] + (T.step[i + 1] - T.step[i]) * fr - (t >= 0.0f ? 1.0f : 0.0f));
        }
    }
    void segment(double inc, float dt, float end)
    {
        const double a = p, b = p + inc;
        if (gSq != 0.0f && a < w && b >= w) event((float)((b - w) / dt) + end, -2.0f * gSq);
        if (b >= 1.0)
        {
            const double c = b - 1.0;
            event((float)(c / dt) + end, -2.0f * gSaw + 2.0f * gSq);
            p = c;
            if (gSq != 0.0f && c >= w) event((float)((c - w) / dt) + end, -2.0f * gSq);
        }
        else p = b;
    }
    void restart(float d)
    {
        event(d, value(0.0) - value(p));
        p = 0.0;
    }
    float tick(float dt, bool& wrapped, float& ago)
    {
        const double before = p;
        segment(dt, dt, 0.0f);
        wrapped = p < before;
        ago = wrapped ? (float)(p / dt) : 0.0f;
        return finish();
    }
    float tickSynced(float dt, bool sync, float ago)
    {
        if (!sync) { segment(dt, dt, 0.0f); return finish(); }
        segment((double)dt * std::max(0.0f, 1.0f - ago), dt, ago);
        restart(ago);
        segment((double)dt * ago, dt, 0.0f);
        return finish();
    }
    float finish()
    {
        naive[n & M] = value(p);
        const int o = (n - Z + 1) & M;
        const float out = naive[o] + corr[o];
        corr[o] = 0.0f;
        ++n;
        return out;
    }
    // new gains (a switch): the step they make, smoothed; a new width moves the next edges (no step of its own
    // unless the width passes the phase, which a band-limited step would hardly change)
    void set(float saw, float sq, float width)
    {
        w = clampf(width, 0.02f, 0.98f);
        if (saw == gSaw && sq == gSq) return;
        const float before = value(p);
        gSaw = saw;
        gSq = sq;
        event(0.0f, value(p) - before);
    }
};

// ------------------------------------------------------------------------------------------------- envelopes
// ADSR with curves: each segment a one-pole that aims past its goal (a little past: the exponential curve of an
// analogue envelope; far past: a straight line). SUSTAIN's curve tilts the sustain up or down while it holds.
struct Adsr
{
    enum Stage { Idle = 0, Attack, Decay, Sustain, Release };
    int stage = Idle;
    float y = 0.0f;
    // per block
    float aCoef = 0, aTarget = 1, dCoef = 0, dOver = 0, rCoef = 0, rOver = 0, sus = 0.5f, slope = 0;
    static float over(float curve) { return std::pow(10.0f, -2.5f + 3.5f * clampf(curve, 0.0f, 1.0f)); }
    static float coefFor(float seconds, float o, float fs) { return 1.0f - std::exp(std::log(o / (1.0f + o)) / std::max(1.0f, seconds * fs)); }
    void setup(float a, float d, float s, float r, const float curve[4], float fs, float timeScale)
    {
        const float oa = over(curve[0]), od = over(curve[1]), orr = over(curve[3]);
        aCoef = coefFor(a * timeScale, oa, fs);
        aTarget = 1.0f + oa;
        dCoef = coefFor(d * timeScale, od, fs);
        dOver = od;
        rCoef = coefFor(r * timeScale, orr, fs);
        rOver = orr;
        sus = s;
        slope = (clampf(curve[2], 0.0f, 1.0f) - 0.5f) * 0.6f / fs;    // up to 0.3 of the range a second
    }
    void gate(bool on)
    {
        if (on) stage = Attack;
        else if (stage != Idle) stage = Release;
    }
    float tick()
    {
        switch (stage)
        {
            case Attack:
                y += (aTarget - y) * aCoef;
                if (y >= 1.0f) { y = 1.0f; stage = Decay; }
                break;
            case Decay:
            {
                const float goal = sus - dOver * (1.0f - sus);
                y += (goal - y) * dCoef;
                if (y <= sus) { y = sus; stage = Sustain; }
                break;
            }
            case Sustain:
                y = clampf(y + slope, 0.0f, 1.0f);
                break;
            case Release:
                y += (-rOver - y) * rCoef;
                if (y <= 0.0f) { y = 0.0f; stage = Idle; }
                break;
            default: break;
        }
        return y;
    }
};

// ------------------------------------------------------------------------------------------------- LFO
struct Lfo
{
    float ph = 0.0f, held = 0.0f, glide = 0.0f, out = 0.0f;
    uint32_t rng = 0x2545F491u;
    float rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (float)(int32_t)rng * (1.0f / 2147483648.0f); }
    float tick(int wave, float inc, float glideCoef)
    {
        ph += inc;
        bool wrap = false;
        if (ph >= 1.0f) { ph -= std::floor(ph); wrap = true; }
        if (wrap) held = rnd();
        switch (wave)
        {
            case WSine: out = sin01(ph); break;
            case WTri: out = ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph; break;
            case WSquare: out = ph < 0.5f ? 1.0f : -1.0f; break;
            case WRampUp: out = 2.0f * ph - 1.0f; break;
            case WRampDown: out = 1.0f - 2.0f * ph; break;
            case WSH: out = held; break;
            default: glide += (held - glide) * glideCoef; out = glide; break;
        }
        return out;
    }
};

// a cubic soft clip (slope 1 at 0, flat at +-1 from +-1.5) with first-order antiderivative anti-aliasing: the
// mean of the curve between two samples, so its new harmonics fold back far less
struct SoftClipAdaa
{
    float x1 = 0.0f, F1 = 0.0f;
    static float f(float x)
    {
        const float v = x * (1.0f / 1.5f);
        if (v >= 1.0f) return 1.0f;
        if (v <= -1.0f) return -1.0f;
        return 1.5f * (v - v * v * v * (1.0f / 3.0f));
    }
    static float F(float x)
    {
        const float v = x * (1.0f / 1.5f);
        const float a = std::fabs(v);
        return 2.25f * (a >= 1.0f ? (2.0f / 3.0f) * a - 0.25f : 0.5f * v * v - v * v * v * v * (1.0f / 12.0f));
    }
    float tick(float x)
    {
        const float Fx = F(x), d = x - x1;
        const float y = std::fabs(d) < 1e-4f ? f(0.5f * (x + x1)) : (Fx - F1) / d;
        x1 = x;
        F1 = Fx;
        return y;
    }
    void reset() { x1 = F1 = 0.0f; }
};

// ------------------------------------------------------------------------------------------------- filters
// the 4-pole: a zero-delay-feedback ladder of one-pole stages, saturating at its input; its resonance
// self-oscillates at the top. The 2-pole: a state-variable filter, saturating gently, never self-oscillating hard.
struct VoiceFilter
{
    float s[4] = {0, 0, 0, 0};
    float ic1 = 0, ic2 = 0;
    SoftClipAdaa clip;
    float ladder(float x, float g, float res)
    {
        const float k = 4.3f * res;
        const float G = g / (1.0f + g), b = 1.0f - G;
        const float S = G * G * G * b * s[0] + G * G * b * s[1] + G * b * s[2] + b * s[3];
        float u = clip.tick((x - k * S) / (1.0f + k * G * G * G * G));
        for (int i = 0; i < 4; ++i)
        {
            const float v = (u - s[i]) * G;
            const float lp = v + s[i];
            s[i] = lp + v;
            u = lp;
        }
        return u * (1.0f + 0.5f * k);
    }
    float svf(float x, float g, float res)
    {
        const float k = 2.0f - 1.94f * res;                 // damping: 2 (none) .. 0.06 (a sharp peak)
        const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const float v3 = clip.tick(x) - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        return v2;
    }
    void reset() { s[0] = s[1] = s[2] = s[3] = 0.0f; ic1 = ic2 = 0.0f; clip.reset(); }
    void flush()
    {
        for (float& v : s) if (std::fabs(v) < 1e-20f) v = 0.0f;
        if (std::fabs(ic1) < 1e-20f) ic1 = 0.0f;
        if (std::fabs(ic2) < 1e-20f) ic2 = 0.0f;
    }
};

// ------------------------------------------------------------------------------------------------- settings
struct Settings
{
    // OSC
    bool saw = true, square = false, sync = false, keyReset = false;
    float osc1Pm = 0, pwm = 0, osc2Pm = 0, tone = 0, osc2Pitch = 0, osc2Level = 0, noise = 0;
    int osc1Range = 1, osc2Range = 1, osc1PmSrc = SelLfo1, pwmSrc = SelLfo2, osc2PmSrc = SelLfo1, toneSrc = SelLfo2;
    float drift = 0.2f;
    // LFOs
    float lfoRate[2] = {0.5f, 0.5f}, lfoDelay[2] = {0, 0};
    int lfoWave[2] = {WTri, WSine};
    bool lfoKeySync[2] = {false, false}, lfoMono[2] = {false, false};
    // VCF, VCA, HPF
    float vcfFreq = 0.8f, vcfRes = 0, vcfEnv = 0, vcfLfo = 0, vcfKybd = 0.5f, vcfVel = 0;
    bool twoPole = false, invert = false;
    int vcfLfoSel = 0;
    float vcaLevel = 0.8f, vcaVel = 0.5f, panSpread = 0.3f;
    float hpf = 0;
    bool boost = false;
    // envelopes: VCA, VCF, MOD; A D S R (faders 0..1), curves A D S R (0..1)
    float env[3][4] = {{0, 0.5f, 1, 0.3f}, {0, 0.5f, 0.5f, 0.3f}, {0, 0.5f, 0.5f, 0.3f}};
    float curve[3][4] = {{0.5f, 0.3f, 0.5f, 0.3f}, {0.5f, 0.3f, 0.5f, 0.3f}, {0.5f, 0.3f, 0.5f, 0.3f}};
    // the keys
    int voiceMode = VmPoly;
    float detune = 0.2f, portamento = 0, bendRange = 2, volume = 0.7f;
    int octave = 0;
    // the matrix
    int mSrc[kSlots] = {}, mDst[kSlots] = {};
    float mAmt[kSlots] = {};
    // effects
    int fxType[kFx] = {};
    float fxMix[kFx] = {}, fxP1[kFx] = {}, fxP2[kFx] = {};
    int fxRouting = Route1234;
    double bpm = 120.0;
};

// ------------------------------------------------------------------------------------------------- a voice
struct Voice
{
    Osc o1, o2;
    VoiceFilter f;
    Adsr env[3];
    Lfo lfo[2];
    float lfoAge = 0.0f;                  // seconds since the note began (the LFO delay)
    int note = -1;                        // the key that plays it (-1: free)
    bool gate = false;
    uint32_t age = 0;
    float vel = 0, after = 0, pitch = 60, target = 60, detune = 0, pan = 0, panNow = 0, gain = 1, rand = 0;
    float driftOff = 0, driftWander = 0, driftV = 0, cutOff = 0, timeScale = 1;
    uint32_t rng = 1;
    float rnd() { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (float)(int32_t)rng * (1.0f / 2147483648.0f); }
    bool active() const { return env[0].stage != Adsr::Idle; }
};

// ------------------------------------------------------------------------------------------------- the synth
class Engine
{
public:
    void prepare(double sampleRate)
    {
        sr_ = (float)sampleRate;
        for (auto& s : fx_) s.prepare(sr_);
        uint32_t seed = 0x9E3779B9u;
        for (int v = 0; v < kVoices; ++v)
        {
            Voice& vc = voices_[v];
            seed = seed * 1664525u + 1013904223u;
            vc.rng = seed | 1u;
            vc.lfo[0].rng = (seed >> 3) | 1u;
            vc.lfo[1].rng = (seed >> 5) | 3u;
            // each voice a little different: its tuning, cutoff and envelope times (scaled by DRIFT)
            vc.driftOff = vc.rnd();
            vc.cutOff = vc.rnd();
            vc.timeScale = vc.rnd();
            vc.o2.p = 0.5 * (1.0 + vc.rnd());
            vc.o1.p = 0.5 * (1.0 + vc.rnd());
        }
        reset();
    }
    void reset()
    {
        for (auto& v : voices_)
        {
            for (auto& e : v.env) { e.stage = Adsr::Idle; e.y = 0.0f; }
            v.f.reset();
            v.note = -1;
            v.gate = false;
            v.lfoAge = 0;
            v.panNow = v.pan;
        }
        for (auto& s : fx_) s.reset();
        hpZ_[0] = hpZ_[1] = boostZ_[0] = boostZ_[1] = 0.0f;
        held_.clear();
        arpNotes_.clear();
        arpPlaying_ = -1;
        sounding_.clear();
        sustain_ = false;
    }

    // ---- the keys
    void setChordMode(bool chord, bool polyChord) { chordOn_ = chord; polyChordOn_ = polyChord; }
    // CHORD pressed: the keys held now become the chord (their intervals over the lowest)
    void learnChord()
    {
        if (held_.size() < 2) return;
        std::vector<int> k;
        for (const auto& h : held_) k.push_back(h.first);
        std::sort(k.begin(), k.end());
        chord_.clear();
        for (int n : k) chord_.push_back(n - k[0]);
    }
    void setHold(bool on)
    {
        hold_ = on;
        if (!on) releaseLatched();
    }
    void setArp(bool on)
    {
        if (on == arpOn_) return;
        arpOn_ = on;
        allSoundOff(false);
        arpStep_ = 0;
        arpPhase_ = 1.0;                                  // the first step at once
    }
    void setSustain(bool on)
    {
        sustain_ = on;
        if (!on) releaseLatched();
    }
    void noteOn(int key, float vel)
    {
        // a new chord after every key was let go: HOLD's latched notes make room
        if (hold_ && heldDown_ == 0) { latched_.clear(); if (arpOn_) arpNotes_.clear(); else releaseAllGates(); }
        ++heldDown_;
        held_.push_back({key, vel});
        for (int n : expand(key))
        {
            if (arpOn_) addArpNote(n, vel);
            else startNote(n, vel);
        }
    }
    void noteOff(int key)
    {
        heldDown_ = std::max(0, heldDown_ - 1);
        for (size_t i = 0; i < held_.size(); ++i)
            if (held_[i].first == key) { held_.erase(held_.begin() + (long)i); break; }
        for (int n : expand(key))
        {
            if (hold_ || sustain_) { latched_.push_back(n); continue; }
            if (arpOn_) removeArpNote(n);
            else stopNote(n);
        }
    }
    void allSoundOff(bool hard)
    {
        for (auto& v : voices_)
        {
            v.gate = false;
            for (auto& e : v.env) e.gate(false);
            if (hard) { for (auto& e : v.env) { e.stage = Adsr::Idle; e.y = 0.0f; } }
            v.note = -1;
        }
        sounding_.clear();
        if (hard) { held_.clear(); heldDown_ = 0; arpNotes_.clear(); latched_.clear(); }
    }
    void setPitchBend(float v) { bend_ = v; }               // -1..1
    void setModWheel(float v) { wheel_ = v; }
    void setAftertouch(float v) { after_ = v; }
    void setPolyAftertouch(int key, float v)
    {
        for (auto& vc : voices_) if (vc.note == key) vc.after = v;
    }
    uint32_t activeVoices() const
    {
        uint32_t m = 0;
        for (int v = 0; v < kVoices; ++v) if (voices_[v].active()) m |= 1u << v;
        return m;
    }

    // ---- the sound: the block's settings first (before its notes), then stereo out
    void begin(const Settings& s, int blockFrames) { blockN_ = blockFrames; prepareBlock(s); }
    void render(const Settings& s, bool transportPlaying, double ppq, double ppqPerSample, double stepQuarters, double freeHz,
                float gate, int arpMode, int arpOct, bool synced, float* outL, float* outR, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            tickMonoLfos(s);
            if (arpOn_) arpTick(s, transportPlaying, ppq + ppqPerSample * i, ppqPerSample, stepQuarters, freeHz, gate, arpMode, arpOct, synced);
            float l = 0.0f, r = 0.0f;
            for (int v = 0; v < kVoices; ++v)
            {
                Voice& vc = voices_[v];
                if (!vc.active() && vc.note < 0) continue;
                const float y = voiceTick(vc, s);
                l += y * (1.0f - vc.panNow);
                r += y * (1.0f + vc.panNow);
            }
            // the high-pass (one pole) with the BOOST (a low shelf, +6 dB under 120 Hz)
            float io[2] = {l * 0.32f, r * 0.32f};
            for (int c = 0; c < 2; ++c)
            {
                float x = io[c];
                hpZ_[c] += hpA_ * (x - hpZ_[c]);
                x -= hpZ_[c];
                if (s.boost) { boostZ_[c] += boostA_ * (x - boostZ_[c]); x += boostZ_[c]; }
                io[c] = x;
            }
            float L = io[0], R = io[1];
            effects(s.fxRouting, L, R);
            const float vol = s.volume * s.volume * 3.2f;         // 50 %: the programs' reference level
            outL[i] = limit(L * vol);
            outR[i] = limit(R * vol);
        }
        for (auto& vc : voices_) vc.f.flush();
    }

private:
    // ---------------------------------------------------------------- per block
    void prepareBlock(const Settings& s)
    {
        set_ = s;
        const float fs = sr_;
        for (int v = 0; v < kVoices; ++v)
        {
            Voice& vc = voices_[v];
            const float ts = 1.0f + 0.08f * s.drift * vc.timeScale;
            for (int e = 0; e < 3; ++e)
                vc.env[e].setup(envTime(s.env[e][0]), envTime(s.env[e][1]), s.env[e][2], envTime(s.env[e][3]), s.curve[e], fs, ts);
        }
        hpA_ = 1.0f - std::exp(-2.0f * kPi * (12.0f * std::pow(100.0f, s.hpf)) / fs);
        boostA_ = 1.0f - std::exp(-2.0f * kPi * 120.0f / fs);
        lfoInc_[0] = lfoHz(s.lfoRate[0]) / fs;
        lfoInc_[1] = lfoHz(s.lfoRate[1]) / fs;
        portaCoef_ = s.portamento <= 0.001f ? 1.0f : 1.0f - std::exp(-1.0f / (0.0015f * std::pow(2000.0f, s.portamento) * fs));
        for (int k = 0; k < kFx; ++k) fx_[k].setup(s.fxType[k], s.fxMix[k], s.fxP1[k], s.fxP2[k], s.bpm, blockN_);
        // the matrix's slots in use
        nSlots_ = 0;
        for (int k = 0; k < kSlots; ++k)
            if (s.mSrc[k] > MsOff && s.mSrc[k] < kNumMSrc && s.mDst[k] > MdOff && s.mDst[k] < kNumMDst) slot_[nSlots_++] = k;
        // the mono LFOs (one for every voice) and a random value for MsRandom
        for (int l = 0; l < 2; ++l) monoLfoInc_[l] = lfoInc_[l];
    }

    // ---------------------------------------------------------------- the keys to the voices
    std::vector<int> expand(int key) const
    {
        std::vector<int> out;
        if (polyChordOn_)
        {
            // the chord of the C major scale on that key (a triad and its seventh), a key off the scale: the chord
            static const int deg[12] = {0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6};
            static const int major[7] = {0, 2, 4, 5, 7, 9, 11};
            const int pc = ((key % 12) + 12) % 12, d = deg[pc];
            if (d >= 0)
            {
                const int base = key - pc;
                for (int t : {0, 2, 4, 6})
                {
                    const int idx = d + t;
                    out.push_back(base + major[idx % 7] + 12 * (idx / 7));
                }
                return out;
            }
        }
        if (chordOn_ || polyChordOn_) { for (int iv : chord_) out.push_back(key + iv); return out; }
        out.push_back(key);
        return out;
    }

    int voicesPerNote(int mode) const { static const int k[5] = {1, 2, 4, 8, 1}; return k[mode < 0 || mode > 4 ? 0 : mode]; }

    void startNote(int key, float vel)
    {
        const Settings& s = set_;
        if (s.voiceMode == VmMono)
        {
            // one voice, the last key; legato: the envelopes go on while a key is down
            Voice& vc = voices_[0];
            const bool legato = vc.gate;
            sounding_.push_back(key);
            vc.note = key;
            vc.target = (float)key;
            if (!legato || s.portamento <= 0.001f) { if (!legato) vc.pitch = (float)key; }
            vc.vel = vel;
            vc.detune = 0.0f;
            vc.pan = 0.0f;
            vc.gain = 1.0f;
            if (!legato) trigger(vc, s);
            vc.gate = true;
            return;
        }
        const int per = voicesPerNote(s.voiceMode);
        for (int u = 0; u < per; ++u)
        {
            Voice& vc = voices_[pickVoice(per)];
            const float spread = per > 1 ? ((float)u / (float)(per - 1) * 2.0f - 1.0f) : 0.0f;
            const float last = vc.note >= 0 || vc.active() ? vc.pitch : (float)key;
            vc.note = key;
            vc.target = (float)key;
            vc.pitch = s.portamento > 0.001f ? last : (float)key;
            vc.vel = vel;
            vc.after = 0.0f;
            vc.detune = spread * s.detune * 0.5f;                 // up to half a semitone either side
            static const float kPlace[kVoices] = {-0.9f, 0.9f, -0.5f, 0.5f, -0.2f, 0.2f, -0.7f, 0.7f};
            vc.pan = per > 1 ? spread * (0.25f + 0.75f * s.panSpread) : s.panSpread * kPlace[&vc - voices_];
            vc.gain = 1.0f / std::sqrt((float)per);
            trigger(vc, s);
            vc.gate = true;
        }
        sounding_.push_back(key);
    }
    void stopNote(int key)
    {
        const Settings& s = set_;
        for (size_t i = 0; i < sounding_.size(); ++i)
            if (sounding_[i] == key) { sounding_.erase(sounding_.begin() + (long)i); break; }
        if (s.voiceMode == VmMono)
        {
            Voice& vc = voices_[0];
            if (vc.note != key) return;
            if (!sounding_.empty())
            {
                vc.note = sounding_.back();
                vc.target = (float)vc.note;
                if (s.portamento <= 0.001f) vc.pitch = vc.target;
                return;
            }
            vc.gate = false;
            for (auto& e : vc.env) e.gate(false);
            return;
        }
        for (auto& vc : voices_)
            if (vc.note == key && vc.gate)
            {
                vc.gate = false;
                for (auto& e : vc.env) e.gate(false);
            }
    }
    void releaseAllGates()
    {
        for (auto& vc : voices_) { vc.gate = false; for (auto& e : vc.env) e.gate(false); }
        sounding_.clear();
    }
    void releaseLatched()
    {
        if (hold_ || sustain_) return;
        for (int n : latched_)
        {
            bool down = false;
            for (const auto& h : held_) for (int m : expand(h.first)) if (m == n) down = true;
            if (down) continue;
            if (arpOn_) removeArpNote(n); else stopNote(n);
        }
        latched_.clear();
    }
    int pickVoice(int per)
    {
        (void)per;
        // a free voice, else the oldest released, else the oldest
        int best = -1;
        uint32_t bestAge = 0;
        for (int v = 0; v < kVoices; ++v)
            if (!voices_[v].active() && !voices_[v].gate) { if (best < 0 || voices_[v].age < bestAge) { best = v; bestAge = voices_[v].age; } }
        if (best >= 0) return best;
        for (int v = 0; v < kVoices; ++v)
            if (!voices_[v].gate && (best < 0 || voices_[v].age < bestAge)) { best = v; bestAge = voices_[v].age; }
        if (best >= 0) return best;
        for (int v = 0; v < kVoices; ++v)
            if (best < 0 || voices_[v].age < bestAge) { best = v; bestAge = voices_[v].age; }
        return best;
    }
    void trigger(Voice& vc, const Settings& s)
    {
        vc.age = ++clock_;
        for (auto& e : vc.env) e.gate(true);
        vc.lfoAge = 0.0f;
        vc.rand = vc.rnd();
        for (int l = 0; l < 2; ++l)
            if (s.lfoKeySync[l]) { vc.lfo[l].ph = 0.0f; monoLfo_[l].ph = s.lfoMono[l] ? 0.0f : monoLfo_[l].ph; }
        if (s.keyReset) { vc.o1.restart(0.0f); vc.o2.restart(0.0f); }
    }

    // ---------------------------------------------------------------- the arpeggiator
    void addArpNote(int n, float vel)
    {
        for (auto& a : arpNotes_) if (a.first == n) return;
        arpNotes_.push_back({n, vel});
    }
    void removeArpNote(int n)
    {
        for (size_t i = 0; i < arpNotes_.size(); ++i)
            if (arpNotes_[i].first == n) { arpNotes_.erase(arpNotes_.begin() + (long)i); break; }
    }
    void arpTick(const Settings& s, bool playing, double ppq, double ppqPerSample, double stepQ, double freeHz, float gate,
                 int mode, int octaves, bool synced)
    {
        bool step = false;
        double stepLen;
        if (synced && playing)
        {
            const double pos = ppq / stepQ;
            const long k = (long)std::floor(pos + 1e-9);
            if (k != arpK_) { arpK_ = k; step = true; }
            stepLen = stepQ / std::max(1e-9, ppqPerSample);
        }
        else
        {
            arpK_ = -1;
            const double hz = synced ? (s.bpm / 60.0 / stepQ) : freeHz;
            arpPhase_ += hz / sr_;
            if (arpPhase_ >= 1.0) { arpPhase_ -= std::floor(arpPhase_); step = true; }
            stepLen = sr_ / std::max(0.01, hz);
        }
        if (arpPlaying_ >= 0 && --arpGateLeft_ <= 0) { stopNote(arpPlaying_); arpPlaying_ = -1; }
        if (!step || arpNotes_.empty()) return;
        // the pattern: the notes (sorted, or as played) over the octaves
        std::vector<std::pair<int, float>> base = arpNotes_;
        if (mode != ArpPlayed) std::sort(base.begin(), base.end());
        std::vector<std::pair<int, float>> seq;
        for (int o = 0; o < std::max(1, octaves); ++o) for (auto& b : base) seq.push_back({b.first + 12 * o, b.second});
        const int len = (int)seq.size();
        int idx;
        switch (mode)
        {
            case ArpDown: idx = len - 1 - (arpStep_ % len); break;
            case ArpUpDown:
            {
                const int cyc = len > 1 ? 2 * len - 2 : 1;
                const int k = arpStep_ % cyc;
                idx = k < len ? k : cyc - k;
                break;
            }
            case ArpRandom: idx = (int)((voices_[0].rnd() * 0.5f + 0.5f) * (float)len) % len; break;
            default: idx = arpStep_ % len; break;
        }
        ++arpStep_;
        if (arpPlaying_ >= 0) stopNote(arpPlaying_);
        arpPlaying_ = seq[(size_t)idx].first;
        arpGateLeft_ = std::max(1, (int)(stepLen * clampf(0.05f + 0.95f * gate, 0.05f, 1.0f)));
        startNote(arpPlaying_, seq[(size_t)idx].second);
    }

    // ---------------------------------------------------------------- a voice's sample
    float modSel(int sel, const Voice& vc, const float lfo[2], const float env[3]) const
    {
        switch (sel)
        {
            case SelLfo1: return lfo[0];
            case SelLfo2: return lfo[1];
            case SelVcaEnv: return env[0];
            case SelVcfEnv: return env[1];
            case SelModEnv: return env[2];
            default: (void)vc; return 1.0f;
        }
    }

    float voiceTick(Voice& vc, const Settings& s)
    {
        // envelopes, LFOs (with their delay: a wait, then a fade in)
        float env[3];
        for (int e = 0; e < 3; ++e) env[e] = vc.env[e].tick();
        float lfo[2];
        vc.lfoAge += 1.0f / sr_;
        for (int l = 0; l < 2; ++l)
        {
            const float d = 10.0f * s.lfoDelay[l] * s.lfoDelay[l];
            const float fade = d <= 0.0f ? 1.0f : clampf((vc.lfoAge - 0.5f * d) / (0.5f * d), 0.0f, 1.0f);
            float w;
            if (s.lfoMono[l]) w = monoOut_[l];
            else w = vc.lfo[l].tick(s.lfoWave[l], lfoInc_[l] * exp2f_fast(vcRate_[l]), 30.0f * lfoInc_[l]);
            lfo[l] = w * fade;
        }
        // the matrix
        float m[kNumMDst] = {};
        for (int k = 0; k < nSlots_; ++k)
        {
            const int sl = slot_[k];
            float v;
            switch (s.mSrc[sl])
            {
                case MsBend: v = bend_; break;
                case MsWheel: v = wheel_; break;
                case MsAfter: v = std::max(after_, vc.after); break;
                case MsVel: v = vc.vel; break;
                case MsKey: v = (vc.pitch - 60.0f) / 48.0f; break;
                case MsLfo1: v = lfo[0]; break;
                case MsLfo2: v = lfo[1]; break;
                case MsVcaEnv: v = env[0]; break;
                case MsVcfEnv: v = env[1]; break;
                case MsModEnv: v = env[2]; break;
                default: v = vc.rand; break;
            }
            m[s.mDst[sl]] += v * s.mAmt[sl];
        }
        vcRate_[0] = 3.0f * m[MdLfo1Rate];
        vcRate_[1] = 3.0f * m[MdLfo2Rate];

        // pitch: the key gliding, bend, drift, octave, range, modulations
        vc.pitch += (vc.target - vc.pitch) * portaCoef_;
        vc.driftV += 2e-6f * vc.rnd() - vc.driftV * 4e-5f;
        vc.driftWander = clampf(vc.driftWander * 0.99999f + vc.driftV, -1.0f, 1.0f);
        const float driftSemi = s.drift * (0.09f * vc.driftOff + 0.06f * vc.driftWander);
        const float base = vc.pitch + vc.detune + driftSemi + bend_ * s.bendRange + 12.0f * (float)s.octave - 69.0f;
        const float d1 = clampf(s.osc1Pm + m[MdOsc1Pm], 0.0f, 1.0f), d2 = clampf(s.osc2Pm + m[MdOsc2Pm], 0.0f, 1.0f);
        const float pm1 = 2.0f * d1 * d1 * modSel(s.osc1PmSrc, vc, lfo, env);    // up to two octaves
        const float pm2 = 2.0f * d2 * d2 * modSel(s.osc2PmSrc, vc, lfo, env);
        const float semi1 = base + 12.0f * (float)(s.osc1Range - 1) + 12.0f * (pm1 + m[MdPitch] + m[MdOsc1Pitch]);
        const float semi2 = base + 12.0f * (float)(s.osc2Range - 1) + s.osc2Pitch + 12.0f * (pm2 + m[MdPitch] + m[MdOsc2Pitch]);
        const float dt1 = clampf(440.0f * exp2f_fast(semi1 / 12.0f) / sr_, 1e-6f, 0.45f);
        const float dt2 = clampf(440.0f * exp2f_fast(semi2 / 12.0f) / sr_, 1e-6f, 0.45f);
        // the widths: OSC 1's square from PWM, OSC 2's pulse from TONE MOD
        const float pw = 0.5f - 0.45f * clampf(s.pwm * std::fabs(modSel(s.pwmSrc, vc, lfo, env)) + m[MdPwm], 0.0f, 1.0f);
        const float tw = 0.5f - 0.45f * clampf(s.tone * std::fabs(modSel(s.toneSrc, vc, lfo, env)) + m[MdTone], 0.0f, 1.0f);
        vc.o1.set(s.saw ? 1.0f : 0.0f, s.square ? 1.0f : 0.0f, pw);
        vc.o2.set(0.0f, 1.0f, tw);
        bool wrapped = false;
        float ago = 0.0f;
        const float a = vc.o1.tick(dt1, wrapped, ago);
        const float b = vc.o2.tickSynced(dt2, s.sync && wrapped, ago);
        const float nz = vc.rnd();
        const float lvl2 = clampf(s.osc2Level + m[MdOsc2Level], 0.0f, 1.0f);
        const float lvlN = clampf(s.noise + m[MdNoise], 0.0f, 1.0f);
        // into the filter at a level where its saturation only colours (heard as drive when the mixer is full)
        const float mix = kDrive * (a + lvl2 * lvl2 * b + 0.8f * lvlN * lvlN * nz);

        // the filter
        const float envAmt = (s.invert ? -1.0f : 1.0f) * clampf(s.vcfEnv + m[MdVcfEnv], 0.0f, 1.0f);
        const float lfoAmt = clampf(s.vcfLfo + m[MdVcfLfo], 0.0f, 1.0f);
        float oct = 10.0f * s.vcfFreq                                             // 20 Hz .. 20 kHz
                    + 9.0f * envAmt * env[1] * (1.0f - s.vcfVel + s.vcfVel * vc.vel)
                    + 4.0f * lfoAmt * lfoAmt * lfo[s.vcfLfoSel]
                    + s.vcfKybd * (vc.pitch + 12.0f * (float)s.octave - 60.0f) / 12.0f
                    + 7.0f * m[MdVcfFreq] + 0.25f * s.drift * vc.cutOff;
        const float fc = clampf(20.0f * exp2f_fast(oct), 15.0f, 0.45f * sr_);
        const float g = tanPade(kPi * fc / sr_);
        const float res = clampf(s.vcfRes + m[MdVcfRes], 0.0f, 1.0f);
        const float y = (s.twoPole ? vc.f.svf(mix, g, res) : vc.f.ladder(mix, g, res)) * (0.55f / kDrive);

        // the VCA
        const float velGain = 1.0f - s.vcaVel + s.vcaVel * vc.vel;
        const float lvl = clampf(s.vcaLevel + m[MdVcaLevel], 0.0f, 1.2f);
        vc.panNow = clampf(vc.pan + m[MdPan], -1.0f, 1.0f);           // the voice's place, moved by the matrix
        if (vc.env[0].stage == Adsr::Idle && !vc.gate) vc.note = -1;
        return y * env[0] * velGain * lvl * vc.gain;
    }

    // the four slots: in series, or side by side (a parallel pair gives its two results less the dry sound once)
    void effects(int routing, float& L, float& R)
    {
        auto chain = [this](int a, int b, float l, float r, float& ol, float& or_) {
            for (int k = a; k <= b; ++k) fx_[k].process(l, r);
            ol = l;
            or_ = r;
        };
        float l1, r1, l2, r2;
        switch (routing)
        {
            case Route12p34:                                  // 1 and 2 side by side, then 3, then 4
                chain(0, 0, L, R, l1, r1);
                chain(1, 1, L, R, l2, r2);
                L = l1 + l2 - L;
                R = r1 + r2 - R;
                chain(2, 3, L, R, L, R);
                break;
            case Route12x34:                                  // 1 then 2, beside 3 then 4
                chain(0, 1, L, R, l1, r1);
                chain(2, 3, L, R, l2, r2);
                L = l1 + l2 - L;
                R = r1 + r2 - R;
                break;
            case RouteAll:                                    // all four side by side
            {
                float sl = 0.0f, sr = 0.0f;
                for (int k = 0; k < kFx; ++k) { float a = L, b = R; fx_[k].process(a, b); sl += a - L; sr += b - R; }
                L += sl;
                R += sr;
                break;
            }
            default: chain(0, 3, L, R, L, R); break;
        }
    }

    // linear to 0.8, then a soft knee to 1
    static float limit(float x)
    {
        const float a = std::fabs(x);
        if (a <= 0.8f) return x;
        return (x > 0 ? 1.0f : -1.0f) * (0.8f + 0.2f * sat((a - 0.8f) / 0.2f));
    }

public:
    // the mono LFOs run once a sample for all voices: called by render's loop
    void tickMonoLfos(const Settings& s)
    {
        for (int l = 0; l < 2; ++l)
            if (s.lfoMono[l]) monoOut_[l] = monoLfo_[l].tick(s.lfoWave[l], monoLfoInc_[l], 30.0f * monoLfoInc_[l]);
    }

private:
    float sr_ = 44100.0f;
    int blockN_ = 256;
    Voice voices_[kVoices];
    FxSlot fx_[kFx];
    Settings set_;
    float hpA_ = 0, boostA_ = 0, hpZ_[2] = {}, boostZ_[2] = {};
    float lfoInc_[2] = {}, monoLfoInc_[2] = {}, monoOut_[2] = {}, vcRate_[2] = {};
    Lfo monoLfo_[2];
    float portaCoef_ = 1.0f;
    float bend_ = 0, wheel_ = 0, after_ = 0;
    int slot_[kSlots] = {}, nSlots_ = 0;
    uint32_t clock_ = 0;
    // the keys
    std::vector<std::pair<int, float>> held_, arpNotes_;
    std::vector<int> sounding_, latched_;
    std::vector<int> chord_ = {0, 3, 7, 10};            // CHORD before one is learned: a minor seventh
    int heldDown_ = 0;
    bool chordOn_ = false, polyChordOn_ = false, hold_ = false, sustain_ = false, arpOn_ = false;
    int arpStep_ = 0, arpPlaying_ = -1, arpGateLeft_ = 0;
    long arpK_ = -1;
    double arpPhase_ = 0.0;
};

}  // namespace noema
