// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Stephane Schmitz
//
// Noema - an eight-voice analogue-style polysynth for the MPC (engine.h has the sound). Its front panel's
// controls are parameters here: the faders, the lit switches, the envelopes' faders that edit the envelope chosen
// with VCA / VCF / MOD (or its curves, with CURVES), the program keys; the hardware's EDIT pages are the EDIT
// pages; the modulation matrix and four effect slots.
//
// Host patterns (as Felis, Terrarium and Anvil): a choice is an equal part of a Q-Link's turn (zone()); the
// plugin's answers to the host are told from process(); never a display update.

#include "mpc_plugin.h"

#include "engine.h"
#include "program_levels.h"
#include "trace.h"

#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

using namespace noema;

// ------------------------------------------------------------------------------------- parameters
// The order is permanent (projects keep parameter numbers): new parameters go at the end.
enum P
{
    kArpOn = 0, kArpRate, kArpGate, kChord, kPolyChord, kHold,
    kLfo1Rate, kLfo1Delay, kLfo2Rate, kLfo2Delay,
    kOsc1Pm, kPwm, kOsc2Pm, kTone, kOsc2Pitch, kOsc2Level, kNoise, kSaw, kSquare, kSync,
    kDetune,
    kVcfFreq, kVcfRes, kVcfEnv, kVcfLfo, kVcfKybd, kTwoPole, kInvert,
    kVcaLevel, kHpf, kBoost,
    kEnv = 31,                                   // VCA, VCF, MOD: A D S R each
    kCurve = 43,                                 // their curves
    kEnvSel = 55, kCurves, kFaderA, kFaderD, kFaderS, kFaderR,
    kVolume = 61, kPorta, kOctave, kBendRange,
    kOsc1Range = 65, kOsc2Range, kOsc1PmSrc, kPwmSrc, kOsc2PmSrc, kToneSrc, kDrift, kKeyReset,
    kLfo1Wave = 73, kLfo1Sync, kLfo1Mode, kLfo2Wave, kLfo2Sync, kLfo2Mode,
    kVcfLfoSel = 79, kVcfVel, kVcaVel, kPanSpread,
    kVoiceMode = 83, kArpMode, kArpOct, kArpSync,
    kMod = 87,                                   // eight slots: source, destination, amount
    kFxBase = 111,                               // four slots: type, mix, two parameters
    kVoiceLed = 127,                             // eight: a voice sounding (the panel's lights)
    kProgDown = 135, kProgUp, kBankDown, kBankUp,
    kProgram = 139, kProgramView,
    kFxRouting = 141,                            // how the four effect slots are connected
    kArpDiv = 142,                               // the arpeggio's note value (of the MPC's tempo, or of RATE's)
    kNumParams
};
static_assert(kFxBase + 4 * kFx == kVoiceLed && kNumParams == 143, "the parameters' numbers are permanent");

// the arpeggio's note values (D: dotted, T: triplet) and their lengths in quarter notes
const std::vector<std::string> kArpDivNames = {"1/1", "1/2", "1/2T", "1/4D", "1/4", "1/4T", "1/8D", "1/8", "1/8T", "1/16D", "1/16", "1/16T", "1/32", "1/32T"};
const double kArpDivQ[14] = {4.0, 2.0, 4.0 / 3.0, 1.5, 1.0, 2.0 / 3.0, 0.75, 0.5, 1.0 / 3.0, 0.375, 0.25, 1.0 / 6.0, 0.125, 1.0 / 12.0};
enum { Div8 = 7, Div16 = 10, Div16T = 11 };
// RATE (FREE): 20 .. 275 BPM
inline double arpBpm(float x) { return 20.0 * std::pow(275.0 / 20.0, (double)x); }

// for the programs: a fader for a time, a rate, a frequency
inline float T(float s) { return 100.0f * std::log(s / 0.0005f) / std::log(40000.0f); }
inline float LR(float hz) { return 100.0f * std::log(hz / 0.05f) / std::log(1000.0f); }
inline float F(float hz) { return 10.0f * std::log2(hz / 20.0f); }
inline float DDIV(int k) { return ((float)k + 0.5f) / 12.0f * 100.0f; }

// ------------------------------------------------------------------------------------- factory programs
struct Set { int p; float v; };
struct ProgramDef { const char* name; std::vector<Set> sets; };

#define VCA_ENV(a, d, s, r) {kEnv + 0, T(a)}, {kEnv + 1, T(d)}, {kEnv + 2, s}, {kEnv + 3, T(r)}
#define VCF_ENV(a, d, s, r) {kEnv + 4, T(a)}, {kEnv + 5, T(d)}, {kEnv + 6, s}, {kEnv + 7, T(r)}
#define MOD_ENV(a, d, s, r) {kEnv + 8, T(a)}, {kEnv + 9, T(d)}, {kEnv + 10, s}, {kEnv + 11, T(r)}
#define VCF(hz, res, env, kybd) {kVcfFreq, F(hz)}, {kVcfRes, res}, {kVcfEnv, env}, {kVcfKybd, kybd}
#define FX(k, type, mix, p1, p2) {kFxBase + 4 * (k), (float)(type)}, {kFxBase + 4 * (k) + 1, mix}, {kFxBase + 4 * (k) + 2, p1}, {kFxBase + 4 * (k) + 3, p2}
#define MOD(k, src, dst, amt) {kMod + 3 * (k), (float)(src)}, {kMod + 3 * (k) + 1, (float)(dst)}, {kMod + 3 * (k) + 2, amt}
#define OSC2(level, pitch) {kOsc2Level, level}, {kOsc2Pitch, pitch}

const std::vector<ProgramDef>& factoryPrograms()
{
    static const std::vector<ProgramDef> progs = {
        // ---- pads
        {"NOEMA PAD", {{kSquare, 1}, {kPwm, 35}, OSC2(70, 0.08f), {kTone, 20}, VCF(1800, 15, 25, 40), VCA_ENV(0.6f, 2, 80, 1.8f),
                       VCF_ENV(1.2f, 3, 40, 2), {kDrift, 35}, FX(0, FxDimension, 55, 40, 50), FX(1, FxDeepVerb, 35, 40, 45)}},
        {"WARM STRINGS", {OSC2(60, -0.1f), {kTone, 30}, VCF(2500, 5, 15, 60), VCA_ENV(0.35f, 1, 90, 0.9f), VCF_ENV(0.4f, 1, 70, 0.9f),
                          {kLfo1Delay, 40}, FX(0, FxEnsemble, 60, 40, 70), FX(1, FxHall, 25, 45, 50)}},
        {"GLASS PAD", {{kSaw, 0}, {kSquare, 1}, {kPwm, 25}, OSC2(50, 12), {kTone, 40}, {kTwoPole, 1}, VCF(3500, 45, 20, 50),
                       VCA_ENV(0.25f, 2.5f, 60, 2.5f), FX(0, FxChorus, 35, 20, 50), FX(1, FxRichPlate, 40, 55, 70)}},
        {"DARK MATTER", {{kSquare, 1}, {kOsc1Range, 0}, OSC2(70, 7), VCF(250, 40, 55, 40), VCF_ENV(2.5f, 4, 30, 3), VCA_ENV(1.5f, 3, 90, 3),
                         {kLfo1Wave, WSG}, {kLfo1Rate, LR(0.8f)}, {kVcfLfo, 25}, FX(0, FxTapeEcho, 25, 55, 45), FX(1, FxHall, 45, 80, 30)}},
        {"SLOW TIDE", {OSC2(80, -12), VCF(600, 55, 10, 40), {kVcfLfo, 45}, {kVcfLfoSel, 1}, {kLfo2Rate, LR(0.15f)},
                       VCA_ENV(1, 1, 100, 2.5f), FX(0, FxPhaser, 40, 20, 50), FX(1, FxHall, 35, 60, 50)}},
        {"AIR CHOIR", {{kSaw, 0}, {kSquare, 1}, {kPwm, 45}, {kLfo2Rate, LR(0.7f)}, OSC2(55, 0), {kTone, 40}, {kToneSrc, SelLfo1},
                       {kNoise, 12}, {kTwoPole, 1}, VCF(2200, 30, 0, 50), VCA_ENV(0.5f, 1, 85, 1.2f), FX(0, FxEnsemble, 50, 30, 60),
                       FX(1, FxHall, 40, 65, 40)}},
        {"HALO", {{kVoiceMode, VmUni2}, {kDetune, 25}, OSC2(60, 12), VCF(4500, 10, 15, 50), VCA_ENV(0.8f, 2, 85, 3),
                  FX(0, FxChorus, 40, 30, 50), FX(1, FxPlate, 45, 75, 70)}},
        {"PWM STRINGS", {{kSaw, 0}, {kSquare, 1}, {kPwm, 55}, {kLfo2Rate, LR(0.6f)}, OSC2(60, 0), {kTone, 45}, {kToneSrc, SelLfo2},
                         VCF(2800, 10, 15, 50), VCA_ENV(0.3f, 1, 90, 1), FX(0, FxChorus, 40, 20, 70), FX(1, FxHall, 30, 55, 45)}},
        {"ENSEMBLE SAWS", {OSC2(60, 0.12f), VCF(3500, 5, 10, 50), VCA_ENV(0.05f, 1, 85, 0.6f), FX(0, FxEnsemble, 55, 45, 60), FX(1, FxRoom, 20, 40, 60)}},
        {"SPACE DRONE", {{kVoiceMode, VmUni4}, {kDetune, 45}, OSC2(80, 7), {kNoise, 10}, VCF(900, 50, 0, 30), {kVcfLfo, 30}, {kVcfLfoSel, 1},
                         {kLfo2Wave, WSG}, {kLfo2Rate, LR(0.3f)}, VCA_ENV(3, 1, 100, 5), FX(0, FxPhaser, 30, 8, 60), FX(1, FxModDelayVerb, 40, DDIV(7), 55),
                         FX(2, FxDeepVerb, 45, 80, 40)}},
        // ---- brass, keys
        {"SOFT BRASS", {OSC2(70, 0.1f), VCF(500, 10, 55, 60), VCF_ENV(0.08f, 0.9f, 45, 0.4f), VCA_ENV(0.04f, 1, 90, 0.35f),
                        FX(0, FxChorus, 30, 25, 50), FX(1, FxRoom, 25, 40, 50)}},
        {"BRASS STAB", {{kVoiceMode, VmUni2}, {kDetune, 20}, OSC2(70, 0.12f), VCF(700, 15, 60, 50), VCF_ENV(0.01f, 0.35f, 30, 0.2f),
                        VCA_ENV(0.005f, 0.5f, 70, 0.2f), FX(0, FxGatedVerb, 30, 40, 60)}},
        {"FAT POLY", {{kVoiceMode, VmUni2}, {kDetune, 18}, {kSquare, 1}, {kPwm, 10}, OSC2(60, -12), VCF(1200, 25, 40, 50),
                      VCF_ENV(0.005f, 0.7f, 40, 0.4f), VCA_ENV(0.005f, 1, 80, 0.4f), {kBoost, 1}, FX(0, FxChorus, 30, 25, 50)}},
        {"POLY KEYS", {{kSquare, 1}, {kPwm, 15}, OSC2(40, 12), VCF(900, 15, 45, 60), {kVcfVel, 40}, VCF_ENV(0.002f, 0.8f, 25, 0.5f),
                       VCA_ENV(0.002f, 1.5f, 50, 0.5f), FX(0, FxRotary, 60, 30, 20), FX(1, FxPlate, 25, 40, 60)}},
        {"SYNTH PIANO", {{kSaw, 0}, {kSquare, 1}, OSC2(45, 12), {kTone, 35}, {kToneSrc, SelManual}, {kTwoPole, 1}, VCF(1500, 0, 35, 60),
                         {kVcfVel, 50}, VCF_ENV(0.002f, 1.2f, 10, 0.8f), VCA_ENV(0.002f, 2.5f, 0, 0.8f), {kVcaVel, 70},
                         FX(0, FxChorus, 30, 15, 40), FX(1, FxRoom, 20, 40, 60)}},
        {"CLAVI", {{kSaw, 0}, {kSquare, 1}, {kPwm, 30}, {kPwmSrc, SelManual}, OSC2(30, 12), VCF(1800, 25, 40, 80),
                   VCF_ENV(0.001f, 0.25f, 0, 0.1f), VCA_ENV(0.001f, 0.6f, 0, 0.15f), FX(0, FxMoodFilter, 60, 35, 60), FX(1, FxAmp, 30, 25, 50)}},
        {"HARPSICHORD", {{kSquare, 1}, {kPwm, 35}, {kPwmSrc, SelManual}, OSC2(50, 12), VCF(3000, 10, 30, 70), VCF_ENV(0.001f, 0.5f, 0, 0.3f),
                         VCA_ENV(0.001f, 1.2f, 0, 0.4f), FX(0, FxRoom, 20, 35, 70)}},
        {"SYNC BELLS", {{kSaw, 0}, {kSquare, 0}, {kSync, 1}, OSC2(100, 19), {kOsc2Pm, 40}, {kOsc2PmSrc, SelModEnv},
                        MOD_ENV(0.001f, 0.4f, 0, 0.4f), VCF(5000, 10, 20, 50), VCA_ENV(0.001f, 2.5f, 0, 2),
                        FX(0, FxPlate, 40, 60, 70), FX(1, FxDelay, 25, DDIV(5), 35)}},
        {"POLY CHORDS", {{kPolyChord, 1}, OSC2(50, 0.1f), VCF(1500, 10, 25, 50), VCA_ENV(0.01f, 1.5f, 50, 0.6f),
                         FX(0, FxChorus, 35, 25, 50), FX(1, FxPlate, 30, 50, 60)}},
        {"CHORD STABS", {{kChord, 1}, {kSquare, 1}, OSC2(40, 12), VCF(800, 30, 50, 50), VCF_ENV(0.001f, 0.3f, 0, 0.2f),
                         VCA_ENV(0.001f, 0.5f, 0, 0.3f), FX(0, FxDelay, 25, DDIV(7), 40), FX(1, FxHall, 30, 50, 50)}},
        // ---- basses
        {"DEEP BASS", {{kVoiceMode, VmMono}, {kSquare, 1}, {kOsc1Range, 0}, {kOsc2Range, 0}, OSC2(80, 0), VCF(200, 25, 45, 40),
                       VCF_ENV(0.002f, 0.35f, 20, 0.15f), VCA_ENV(0.002f, 0.5f, 85, 0.12f), {kBoost, 1}, FX(0, FxCompressor, 100, 45, 30)}},
        {"ACID MONO", {{kVoiceMode, VmMono}, {kPorta, 25}, VCF(250, 75, 60, 40), VCF_ENV(0.001f, 0.25f, 10, 0.1f),
                       VCA_ENV(0.001f, 0.3f, 70, 0.08f), FX(0, FxMultiDist, 40, 35, 55), FX(1, FxDecimator, 20, DDIV(2), 30)}},
        {"UNISON BASS", {{kVoiceMode, VmUni8}, {kDetune, 35}, {kOsc1Range, 0}, VCF(350, 20, 45, 40), VCF_ENV(0.002f, 0.4f, 30, 0.15f),
                         VCA_ENV(0.002f, 0.6f, 80, 0.15f), {kBoost, 1}}},
        {"PLUCK BASS", {{kSaw, 0}, {kSquare, 1}, {kPwm, 25}, {kPwmSrc, SelManual}, OSC2(60, 0), {kOsc2Range, 0}, {kTone, 25},
                        {kToneSrc, SelManual}, VCF(300, 30, 50, 40), VCF_ENV(0.001f, 0.3f, 0, 0.2f), VCA_ENV(0.001f, 0.7f, 0, 0.2f)}},
        {"SYNC BASS", {{kVoiceMode, VmMono}, {kSaw, 0}, {kSquare, 0}, {kSync, 1}, OSC2(100, 10), {kOsc2Pm, 35}, {kOsc2PmSrc, SelVcfEnv},
                       {kOsc1Range, 0}, {kOsc2Range, 0}, VCF(1200, 15, 30, 40), VCF_ENV(0.001f, 0.3f, 20, 0.1f),
                       VCA_ENV(0.001f, 0.5f, 80, 0.1f), FX(0, FxDrive, 25, 30, 50)}},
        {"WOBBLE BASS", {{kVoiceMode, VmMono}, {kSquare, 1}, {kOsc1Range, 0}, {kOsc2Range, 0}, OSC2(60, 0.1f), VCF(150, 45, 0, 40),
                         {kVcfLfo, 70}, {kLfo1Wave, WSine}, {kLfo1Rate, LR(3)}, {kLfo1Sync, 1}, VCA_ENV(0.002f, 0.5f, 100, 0.1f),
                         FX(0, FxDrive, 30, 35, 50)}},
        // ---- leads
        {"SYNC LEAD", {{kVoiceMode, VmMono}, {kPorta, 15}, {kSync, 1}, OSC2(80, 7), {kOsc2Pm, 30}, {kOsc2PmSrc, SelModEnv},
                       MOD_ENV(0.001f, 0.6f, 20, 0.3f), VCF(4000, 15, 20, 50), VCA_ENV(0.003f, 1, 85, 0.25f), {kLfo1Delay, 50},
                       FX(0, FxDualPitch, 30, 50.1f, 62), FX(1, FxDelayVerb, 30, DDIV(5), 35)}},
        {"UNISON LEAD", {{kVoiceMode, VmUni4}, {kDetune, 30}, {kPorta, 10}, OSC2(50, 12), VCF(3000, 20, 25, 50), VCA_ENV(0.005f, 1, 90, 0.3f),
                         FX(0, FxChorus, 25, 30, 40), FX(1, FxDelay, 25, DDIV(7), 40)}},
        {"SQUARE LEAD", {{kVoiceMode, VmMono}, {kPorta, 20}, {kSaw, 0}, {kSquare, 1}, {kPwm, 20}, {kLfo2Rate, LR(0.4f)}, OSC2(50, -12),
                         VCF(2500, 25, 20, 50), VCA_ENV(0.005f, 1, 90, 0.2f), {kLfo1Delay, 45}, MOD(2, MsLfo1, MdPitch, 3),
                         FX(0, FxDelay, 20, DDIV(5), 30)}},
        {"SOLO SAW", {{kVoiceMode, VmMono}, {kPorta, 12}, OSC2(70, 0.1f), VCF(1500, 35, 35, 50), VCF_ENV(0.01f, 0.8f, 40, 0.3f),
                      VCA_ENV(0.005f, 1, 90, 0.3f), FX(0, FxDelay, 25, DDIV(5), 40), FX(1, FxHall, 20, 50, 50)}},
        // ---- arpeggios
        {"ARP PLUCKS", {{kArpOn, 1}, {kArpDiv, Div16}, {kArpGate, 40}, {kArpOct, 1}, {kSaw, 0}, {kSquare, 1}, {kPwm, 20},
                        {kPwmSrc, SelManual}, OSC2(50, 12), VCF(700, 35, 55, 50), VCF_ENV(0.001f, 0.25f, 0, 0.2f),
                        VCA_ENV(0.001f, 0.4f, 0, 0.3f), FX(0, FxDelay, 30, DDIV(7), 45), FX(1, FxHall, 25, 50, 50)}},
        {"ARP BOUNCE", {{kArpOn, 1}, {kArpMode, ArpUpDown}, {kArpOct, 2}, {kArpDiv, Div16T}, {kArpGate, 60}, VCF(900, 45, 45, 50),
                        VCF_ENV(0.001f, 0.2f, 10, 0.2f), VCA_ENV(0.001f, 0.3f, 40, 0.2f), FX(0, FxPingPong, 30, DDIV(5), 40)}},
        // ---- effects
        {"SWEEP FX", {{kNoise, 80}, VCF(150, 80, 85, 40), VCF_ENV(2.5f, 3, 0, 2), VCA_ENV(0.5f, 4, 50, 3), FX(0, FxFlanger, 40, 10, 70),
                      FX(1, FxHall, 40, 70, 50)}},
        {"S&H RIPPLE", {{kSquare, 1}, OSC2(50, 7), VCF(800, 65, 0, 50), {kVcfLfo, 55}, {kLfo1Wave, WSH}, {kLfo1Rate, LR(8)}, {kLfo1Mode, 1},
                        VCA_ENV(0.01f, 1, 100, 0.5f), FX(0, Fx4Tap, 30, DDIV(5), 45), FX(1, FxAutoPan, 50, 55, 70)}},
        {"RISER", {{kSquare, 1}, OSC2(80, 0.2f), {kOsc1Pm, 50}, {kOsc1PmSrc, SelModEnv}, {kOsc2Pm, 50}, {kOsc2PmSrc, SelModEnv},
                   MOD_ENV(6, 1, 100, 1), {kCurve + 8, 85}, {kNoise, 30}, VCF(400, 40, 70, 40), VCF_ENV(6, 1, 100, 1), {kCurve + 4, 85},
                   VCA_ENV(0.5f, 1, 100, 2), FX(0, FxFlangeVerb, 45, 70, 40), FX(1, FxWidth, 100, 75, 30)}},
        // ==== 1.0: fifty more ====
        // ---- pads
        {"VELVET PAD", {{kSquare, 1}, {kPwm, 30}, OSC2(65, 0.06f), {kTone, 25}, VCF(1500, 20, 30, 40), VCF_ENV(1, 2.5f, 45, 2),
                        VCA_ENV(0.8f, 2, 85, 2.2f), {kDrift, 40}, FX(0, FxEnsemble, 50, 35, 60), FX(1, FxHall, 35, 60, 45)}},
        {"NORTHERN LIGHT", {{kVoiceMode, VmUni2}, {kDetune, 30}, OSC2(55, 12), VCF(2800, 25, 20, 50), {kLfo2Rate, LR(0.12f)}, {kVcfLfo, 30},
                            {kVcfLfoSel, 1}, VCA_ENV(1.5f, 2, 90, 3.5f), FX(0, FxChorus, 35, 20, 60), FX(1, FxDeepVerb, 45, 70, 55)}},
        {"DUSK STRINGS", {OSC2(70, -0.08f), {kTone, 35}, VCF(1800, 10, 20, 60), VCA_ENV(0.6f, 1.5f, 85, 1.6f), {kLfo1Delay, 50},
                          FX(0, FxDimension, 60, 55, 40), FX(1, FxChamber, 30, 50, 45)}},
        {"DREAM SWELL", {{kSquare, 1}, {kPwm, 40}, OSC2(60, 7), VCF(700, 35, 60, 40), VCF_ENV(2.5f, 3, 40, 2.5f), VCA_ENV(2, 2, 95, 3),
                         FX(0, FxFlangeVerb, 40, 60, 30)}},
        {"FROZEN LAKE", {{kSaw, 0}, {kSquare, 1}, {kPwm, 20}, OSC2(50, 19), {kTwoPole, 1}, VCF(4500, 40, 10, 50), VCA_ENV(1.2f, 3, 70, 4),
                         FX(0, FxRichPlate, 50, 85, 75), FX(1, FxWidth, 100, 70, 30)}},
        {"WARM ANALOG", {OSC2(70, 0.1f), VCF(1200, 15, 25, 50), VCA_ENV(0.4f, 1.5f, 85, 1.2f), {kDrift, 50}, FX(0, FxChorus, 40, 25, 55),
                         FX(1, FxHall, 30, 50, 45)}},
        {"SHIMMER", {OSC2(60, 12), {kNoise, 8}, VCF(3200, 15, 15, 50), VCA_ENV(1, 2, 85, 3), FX(0, FxVintagePitch, 25, 100, 45),
                     FX(1, FxDeepVerb, 50, 80, 60)}},
        {"OCEAN FLOOR", {{kSquare, 1}, {kOsc1Range, 0}, OSC2(70, -12), VCF(350, 45, 20, 40), {kLfo2Wave, WSG}, {kLfo2Rate, LR(0.2f)},
                         {kVcfLfoSel, 1}, {kVcfLfo, 35}, VCA_ENV(2.5f, 2, 100, 4), FX(0, FxPhaser, 25, 5, 50), FX(1, FxHall, 50, 90, 25)}},
        {"ANALOG CHOIR", {{kSaw, 0}, {kSquare, 1}, {kPwm, 50}, {kLfo2Rate, LR(0.8f)}, OSC2(50, 0), {kTone, 50}, {kToneSrc, SelLfo1},
                          {kNoise, 15}, {kTwoPole, 1}, VCF(1900, 35, 0, 50), VCA_ENV(0.6f, 1, 85, 1.4f), FX(0, FxEnsemble, 55, 25, 70),
                          FX(1, FxChamber, 40, 55, 40)}},
        {"SPACE CARPET", {{kVoiceMode, VmUni4}, {kDetune, 35}, OSC2(60, 7), VCF(1300, 30, 15, 40), VCA_ENV(1.8f, 2, 95, 4),
                          FX(0, FxModDelayVerb, 40, DDIV(7), 50), FX(1, FxDeepVerb, 40, 75, 45)}},
        // ---- strings and brass
        {"STRING MACHINE", {OSC2(60, 12), VCF(3500, 5, 0, 60), VCA_ENV(0.25f, 1, 90, 0.8f), FX(0, FxEnsemble, 70, 45, 75), FX(1, FxRoom, 20, 40, 55)}},
        {"CINEMA STRINGS", {{kVoiceMode, VmUni2}, {kDetune, 22}, OSC2(65, -0.1f), VCF(2200, 10, 20, 60), VCF_ENV(0.6f, 1.5f, 70, 1),
                            VCA_ENV(0.5f, 1.5f, 90, 1.4f), FX(0, FxChorus, 30, 20, 50), FX(1, FxHall, 40, 65, 45)}},
        {"PIZZICATO", {OSC2(50, 0.08f), VCF(900, 20, 55, 70), VCF_ENV(0.001f, 0.15f, 0, 0.15f), VCA_ENV(0.001f, 0.3f, 0, 0.25f),
                       FX(0, FxRoom, 30, 40, 60)}},
        {"BRASS SECTION", {{kVoiceMode, VmUni2}, {kDetune, 25}, OSC2(75, 0.15f), VCF(450, 15, 60, 60), VCF_ENV(0.06f, 0.8f, 50, 0.35f),
                           VCA_ENV(0.03f, 1, 90, 0.3f), FX(0, FxChamber, 25, 40, 50)}},
        {"SYNTH HORNS", {OSC2(70, -12), VCF(600, 25, 55, 50), VCF_ENV(0.03f, 0.5f, 40, 0.3f), VCA_ENV(0.01f, 0.8f, 80, 0.25f),
                         FX(0, FxChorus, 25, 25, 40), FX(1, FxPlate, 20, 35, 55)}},
        {"SOFT FLUGEL", {{kSaw, 0}, {kSquare, 1}, {kPwm, 15}, OSC2(40, 0), {kTwoPole, 1}, VCF(900, 10, 40, 60), VCF_ENV(0.12f, 1, 50, 0.5f),
                         VCA_ENV(0.09f, 1, 85, 0.4f), {kLfo1Delay, 55}, FX(0, FxRoom, 25, 40, 45)}},
        {"POWER BRASS", {{kVoiceMode, VmUni4}, {kDetune, 25}, {kSquare, 1}, OSC2(70, 7), VCF(500, 20, 65, 50), VCF_ENV(0.02f, 0.4f, 35, 0.2f),
                         VCA_ENV(0.005f, 0.6f, 75, 0.2f), FX(0, FxCompressor, 100, 50, 30), FX(1, FxPlate, 20, 40, 55)}},
        {"SLOW BRASS", {OSC2(70, 0.1f), VCF(350, 15, 60, 50), VCF_ENV(0.8f, 1.5f, 60, 0.8f), VCA_ENV(0.5f, 1.5f, 90, 0.8f),
                        FX(0, FxChorus, 30, 20, 50), FX(1, FxHall, 30, 55, 45)}},
        // ---- keys and plucks
        {"BELL KEYS", {{kSaw, 0}, {kSquare, 1}, OSC2(60, 24), {kTone, 30}, {kToneSrc, SelManual}, VCF(4000, 10, 30, 60),
                       VCA_ENV(0.001f, 2, 0, 1.5f), FX(0, FxChorus, 30, 20, 40), FX(1, FxPlate, 30, 55, 70)}},
        {"GLASS KEYS", {{kSaw, 0}, {kSquare, 1}, {kPwm, 35}, {kPwmSrc, SelManual}, OSC2(45, 12), {kTwoPole, 1}, VCF(2500, 40, 35, 70),
                        VCF_ENV(0.001f, 0.6f, 10, 0.6f), VCA_ENV(0.001f, 1.8f, 10, 1), FX(0, FxDimension, 50, 30, 50), FX(1, FxRichPlate, 30, 50, 70)}},
        {"PLUCK HARP", {OSC2(40, 12), VCF(1100, 25, 50, 70), VCF_ENV(0.001f, 0.35f, 0, 0.4f), VCA_ENV(0.001f, 1.4f, 0, 1),
                        FX(0, FxDelay, 20, DDIV(7), 30), FX(1, FxHall, 30, 55, 55)}},
        {"MUTED GUITAR", {{kSaw, 0}, {kSquare, 1}, {kPwm, 25}, {kPwmSrc, SelManual}, OSC2(40, 0.1f), VCF(800, 30, 45, 70),
                          VCF_ENV(0.001f, 0.12f, 0, 0.1f), VCA_ENV(0.001f, 0.25f, 0, 0.12f), FX(0, FxAmp, 40, 35, 40), FX(1, FxRoom, 20, 30, 50)}},
        {"DRAWBAR ORGAN", {{kSaw, 0}, {kSquare, 1}, OSC2(70, 12), {kTwoPole, 1}, VCF(5000, 0, 0, 50), VCA_ENV(0.002f, 0.1f, 100, 0.05f),
                           {kVcaVel, 0}, FX(0, FxRotary, 70, 20, 30)}},
        {"PERC ORGAN", {{kSaw, 0}, {kSquare, 1}, OSC2(60, 19), VCF(4000, 5, 25, 50), VCF_ENV(0.001f, 0.25f, 0, 0.1f),
                        VCA_ENV(0.002f, 0.4f, 70, 0.06f), {kVcaVel, 0}, FX(0, FxRotary, 60, 70, 40)}},
        {"DIGI VIBES", {{kSaw, 0}, {kSquare, 1}, {kPwm, 30}, {kPwmSrc, SelManual}, OSC2(55, 24), {kTwoPole, 1}, VCF(3000, 15, 25, 60),
                        VCA_ENV(0.001f, 1.6f, 0, 1.2f), {kLfo2Rate, LR(5)}, MOD(2, MsLfo2, MdVcaLevel, 25), FX(0, FxChorus, 25, 25, 40),
                        FX(1, FxPlate, 25, 45, 70)}},
        {"HOUSE STAB", {{kChord, 1}, OSC2(50, 12), VCF(1200, 40, 45, 50), VCF_ENV(0.001f, 0.2f, 0, 0.2f), VCA_ENV(0.001f, 0.35f, 0, 0.25f),
                        FX(0, FxDelay, 25, DDIV(7), 35), FX(1, FxRoom, 25, 40, 55)}},
        // ---- basses
        {"SUB BASS", {{kVoiceMode, VmMono}, {kSaw, 0}, {kSquare, 1}, {kOsc1Range, 0}, VCF(250, 0, 20, 30), VCA_ENV(0.002f, 0.5f, 95, 0.08f),
                      {kBoost, 1}}},
        {"FUNK BASS", {{kVoiceMode, VmMono}, {kSaw, 0}, {kSquare, 1}, {kPwm, 30}, {kPwmSrc, SelManual}, {kOsc1Range, 0}, {kOsc2Range, 0},
                       OSC2(50, 0.1f), VCF(400, 45, 55, 40), VCF_ENV(0.001f, 0.18f, 15, 0.08f), VCA_ENV(0.001f, 0.4f, 70, 0.08f),
                       FX(0, FxCompressor, 100, 40, 25)}},
        {"ROLLING BASS", {{kVoiceMode, VmMono}, {kOsc1Range, 0}, {kOsc2Range, 0}, OSC2(60, -12), VCF(300, 35, 45, 40),
                          VCF_ENV(0.001f, 0.25f, 0, 0.1f), VCA_ENV(0.001f, 0.3f, 40, 0.1f)}},
        {"RESO BASS", {{kVoiceMode, VmMono}, {kPorta, 15}, {kOsc1Range, 0}, VCF(200, 65, 55, 40), VCF_ENV(0.001f, 0.3f, 20, 0.1f),
                       VCA_ENV(0.001f, 0.5f, 85, 0.1f), FX(0, FxMultiDist, 25, 30, 40)}},
        {"PWM BASS", {{kVoiceMode, VmMono}, {kSaw, 0}, {kSquare, 1}, {kPwm, 45}, {kLfo2Rate, LR(0.7f)}, {kOsc1Range, 0}, {kOsc2Range, 0},
                      OSC2(40, 0), VCF(500, 25, 40, 40), VCA_ENV(0.002f, 0.6f, 85, 0.15f)}},
        {"METAL BASS", {{kVoiceMode, VmMono}, {kSaw, 0}, {kSquare, 0}, {kSync, 1}, OSC2(100, 7), {kOsc2Pm, 30}, {kOsc2PmSrc, SelVcfEnv},
                        {kOsc1Range, 0}, {kOsc2Range, 0}, VCF(900, 20, 35, 40), VCF_ENV(0.001f, 0.2f, 10, 0.1f), VCA_ENV(0.001f, 0.4f, 70, 0.1f)}},
        {"DUB BASS", {{kVoiceMode, VmMono}, {kSaw, 0}, {kSquare, 1}, {kOsc1Range, 0}, OSC2(50, -12), VCF(180, 30, 30, 30),
                      VCA_ENV(0.005f, 0.8f, 90, 0.25f), FX(0, FxTapeEcho, 20, 35, 40)}},
        {"STAB BASS", {{kVoiceMode, VmUni4}, {kDetune, 25}, {kOsc1Range, 0}, OSC2(60, 0.1f), VCF(450, 30, 55, 40), VCF_ENV(0.001f, 0.25f, 10, 0.1f),
                       VCA_ENV(0.001f, 0.35f, 30, 0.12f), {kBoost, 1}}},
        // ---- leads
        {"GLIDE LEAD", {{kVoiceMode, VmMono}, {kPorta, 20}, {kSaw, 0}, {kSquare, 1}, {kPwm, 10}, VCF(2000, 30, 30, 50), VCA_ENV(0.005f, 1, 90, 0.3f),
                        {kLfo1Delay, 60}, MOD(2, MsLfo1, MdPitch, 3), FX(0, FxDelay, 25, DDIV(7), 40), FX(1, FxHall, 20, 50, 50)}},
        {"SCREAMER", {{kVoiceMode, VmUni4}, {kDetune, 20}, {kPorta, 10}, OSC2(70, 7), VCF(1500, 60, 40, 50), VCA_ENV(0.005f, 1, 90, 0.3f),
                      FX(0, FxMultiDist, 35, 45, 60), FX(1, FxDelay, 20, DDIV(5), 35)}},
        {"WHISTLE LEAD", {{kVoiceMode, VmMono}, {kPorta, 15}, {kSaw, 0}, {kSquare, 1}, {kNoise, 10}, {kTwoPole, 1}, VCF(900, 30, 0, 100),
                          VCA_ENV(0.05f, 1, 90, 0.3f), {kLfo1Delay, 40}, MOD(2, MsLfo1, MdPitch, 4), FX(0, FxPlate, 25, 45, 60)}},
        {"SYNC SWEEP", {{kVoiceMode, VmMono}, {kSync, 1}, OSC2(90, 12), {kOsc2Pm, 45}, {kOsc2PmSrc, SelLfo2}, {kLfo2Wave, WTri},
                        {kLfo2Rate, LR(0.3f)}, VCF(5000, 15, 10, 50), VCA_ENV(0.005f, 1, 90, 0.3f), FX(0, FxPingPong, 25, DDIV(5), 40)}},
        {"BRIGHT SAWS", {{kVoiceMode, VmUni2}, {kDetune, 15}, {kPorta, 8}, OSC2(70, 12), VCF(4000, 20, 20, 50), VCA_ENV(0.005f, 1, 90, 0.25f),
                         FX(0, FxChorus, 25, 30, 45), FX(1, FxDelayVerb, 30, DDIV(7), 35)}},
        {"PIPE LEAD", {{kVoiceMode, VmMono}, {kSaw, 0}, {kSquare, 1}, {kPwm, 20}, {kPwmSrc, SelManual}, {kTwoPole, 1}, VCF(1800, 20, 15, 60),
                       VCA_ENV(0.03f, 1, 90, 0.2f), {kNoise, 6}, MOD(2, MsLfo1, MdPitch, 3), {kLfo1Delay, 45}, FX(0, FxRoom, 25, 40, 50)}},
        {"ACID LEAD", {{kVoiceMode, VmMono}, {kPorta, 30}, {kSaw, 0}, {kSquare, 1}, VCF(400, 80, 65, 40), VCF_ENV(0.001f, 0.3f, 15, 0.1f),
                       VCA_ENV(0.001f, 0.5f, 80, 0.1f), FX(0, FxDrive, 35, 45, 55), FX(1, FxPingPong, 25, DDIV(2), 40)}},
        {"TALKING LEAD", {{kVoiceMode, VmMono}, OSC2(60, 0.1f), VCF(600, 55, 0, 50), {kVcfLfo, 50}, {kLfo1Rate, LR(4)},
                          VCA_ENV(0.005f, 1, 90, 0.2f), FX(0, FxMoodFilter, 40, 40, 70), FX(1, FxDelay, 20, DDIV(5), 30)}},
        // ---- arpeggios
        {"ARP CRYSTAL", {{kArpOn, 1}, {kArpDiv, Div16}, {kArpMode, ArpUpDown}, {kArpOct, 1}, {kSaw, 0}, {kSquare, 1}, {kPwm, 20},
                         {kPwmSrc, SelManual}, OSC2(50, 12), {kTwoPole, 1}, VCF(2500, 30, 30, 60), VCF_ENV(0.001f, 0.2f, 0, 0.2f),
                         VCA_ENV(0.001f, 0.25f, 0, 0.3f), FX(0, FxPingPong, 30, DDIV(5), 45), FX(1, FxHall, 25, 55, 55)}},
        {"ARP PULSE", {{kArpOn, 1}, {kArpDiv, Div16T}, VCF(800, 45, 50, 50), VCF_ENV(0.001f, 0.15f, 0, 0.1f), VCA_ENV(0.001f, 0.2f, 0, 0.15f),
                       FX(0, FxDelay, 25, DDIV(7), 40)}},
        {"ARP RANDOM", {{kArpOn, 1}, {kArpDiv, Div16}, {kArpMode, ArpRandom}, {kArpOct, 2}, {kSquare, 1}, OSC2(40, 7),
                        VCF(1500, 25, 35, 50), VCF_ENV(0.001f, 0.2f, 0, 0.2f), VCA_ENV(0.001f, 0.3f, 0, 0.3f), FX(0, FxDelayVerb, 35, DDIV(7), 45)}},
        {"ARP OCTAVES", {{kArpOn, 1}, {kArpDiv, Div8}, {kArpGate, 70}, {kArpOct, 3}, {kVoiceMode, VmUni2}, {kDetune, 15},
                         VCF(1100, 30, 40, 50), VCF_ENV(0.002f, 0.3f, 10, 0.2f), VCA_ENV(0.002f, 0.4f, 40, 0.3f), FX(0, FxModDelayVerb, 30, DDIV(5), 40)}},
        // ---- effects and atmospheres
        {"WIND STORM", {{kSaw, 0}, {kNoise, 100}, VCF(800, 70, 0, 0), {kVcfLfo, 60}, {kLfo1Wave, WSG}, {kLfo1Rate, LR(0.5f)},
                        VCA_ENV(1.5f, 1, 100, 3), FX(0, FxPhaser, 30, 10, 60), FX(1, FxHall, 50, 80, 40)}},
        {"ALIEN RADIO", {{kSaw, 0}, {kSquare, 1}, {kSync, 1}, OSC2(80, 10), {kOsc2Pm, 60}, {kOsc2PmSrc, SelLfo1}, {kLfo1Wave, WSH},
                         {kLfo1Rate, LR(6)}, VCF(2000, 50, 0, 50), VCA_ENV(0.01f, 1, 100, 0.5f), FX(0, FxDecimator, 35, DDIV(5), 60),
                         FX(1, FxWidth, 100, 80, 30)}},
        {"DEEP SPACE", {{kVoiceMode, VmUni8}, {kDetune, 50}, OSC2(70, 7), {kNoise, 15}, VCF(500, 55, 30, 30), {kLfo2Wave, WSG},
                        {kLfo2Rate, LR(0.15f)}, {kVcfLfoSel, 1}, {kVcfLfo, 35}, VCA_ENV(4, 2, 100, 6), FX(0, FxReverseVerb, 30, 80, 50),
                        FX(1, FxDeepVerb, 55, 95, 40)}},
        {"LASER RAIN", {{kArpOn, 1}, {kArpDiv, Div16T}, {kArpMode, ArpRandom}, {kArpOct, 3}, {kSaw, 0}, {kSquare, 1}, {kOsc1Pm, 60},
                        {kOsc1PmSrc, SelModEnv}, MOD_ENV(0.001f, 0.1f, 0, 0.1f), VCF(3000, 40, 20, 50), VCA_ENV(0.001f, 0.15f, 0, 0.2f),
                        FX(0, FxPingPong, 35, DDIV(3), 50), FX(1, FxHall, 30, 60, 60)}},
        {"INIT", {}},
    };
    return progs;
}
#undef VCA_ENV
#undef VCF_ENV
#undef MOD_ENV
#undef VCF
#undef FX
#undef MOD
#undef OSC2

const int kNumPrograms = 86;

class Noema : public mpc::Plugin
{
public:
    Noema() : mpc::Plugin(makeInfo())
    {
        std::vector<std::string> programs;
        for (const ProgramDef& p : factoryPrograms()) programs.push_back(p.name);
        if ((int)programs.size() != kNumPrograms) std::fprintf(stderr, "Noema: %d programs, not %d\n", (int)programs.size(), kNumPrograms);

        auto add = [this](mpc::Param p, int expect) {
            units_[(size_t)expect] = p.unit;
            p.unit.clear();
            const int i = addParam(p);
            if (i != expect) std::fprintf(stderr, "Noema: parameter %s at %d, not %d\n", p.id.c_str(), i, expect);
        };
        auto pct = [&](const char* id, const char* name, float def, int expect) { add(mpc::floatParam(id, name, 0.0f, 100.0f, def, "%", 0), expect); };
        auto sw = [&](const char* id, const char* name, bool def, int expect) { add(mpc::choiceParam(id, name, {"Off", "On"}, def ? 1 : 0), expect); };
        auto plugOnly = [](mpc::Param p) { p.automatable = false; return p; };
        const std::vector<std::string> srcSel = {"LFO 1", "LFO 2", "VCA Env", "VCF Env", "Mod Env", "Manual"};
        const std::vector<std::string> waves = {"Sine", "Triangle", "Square", "Ramp Up", "Ramp Down", "S&H", "S&G"};
        const std::vector<std::string> ranges = {"16'", "8'", "4'"};

        sw("arp_on", "Arp On", false, kArpOn);
        pct("arp_rate", "Arp Rate", (float)(100.0 * std::log(120.0 / 20.0) / std::log(275.0 / 20.0)), kArpRate);
        pct("arp_gate", "Arp Gate", 50, kArpGate);
        sw("chord", "Chord", false, kChord);
        sw("poly_chord", "Poly Chord", false, kPolyChord);
        sw("hold", "Hold", false, kHold);
        pct("lfo1_rate", "LFO1 Rate", LR(5), kLfo1Rate);
        pct("lfo1_delay", "LFO1 Delay", 0, kLfo1Delay);
        pct("lfo2_rate", "LFO2 Rate", LR(0.5f), kLfo2Rate);
        pct("lfo2_delay", "LFO2 Delay", 0, kLfo2Delay);
        pct("osc1_pm", "OSC1 Pitch Mod", 0, kOsc1Pm);
        pct("osc1_pwm", "OSC1 PWM", 0, kPwm);
        pct("osc2_pm", "OSC2 Pitch Mod", 0, kOsc2Pm);
        pct("osc2_tone", "OSC2 Tone Mod", 0, kTone);
        add(mpc::floatParam("osc2_pitch", "OSC2 Pitch", -12.0f, 24.0f, 0.0f, "st", 2), kOsc2Pitch);
        pct("osc2_level", "OSC2 Level", 0, kOsc2Level);
        pct("noise", "Noise Level", 0, kNoise);
        sw("osc1_saw", "OSC1 Saw", true, kSaw);
        sw("osc1_square", "OSC1 Square", false, kSquare);
        sw("sync", "OSC2 Sync", false, kSync);
        pct("unison_detune", "Unison Detune", 20, kDetune);
        add(mpc::floatParam("vcf_freq", "VCF Freq", 0.0f, 100.0f, 100.0f, "%", 1), kVcfFreq);
        pct("vcf_res", "VCF Res", 0, kVcfRes);
        pct("vcf_env", "VCF Env", 0, kVcfEnv);
        pct("vcf_lfo", "VCF LFO", 0, kVcfLfo);
        pct("vcf_kybd", "VCF Kybd", 50, kVcfKybd);
        sw("two_pole", "2 Pole", false, kTwoPole);
        sw("env_invert", "Env Invert", false, kInvert);
        pct("vca_level", "VCA Level", 80, kVcaLevel);
        pct("hpf_freq", "HPF Freq", 0, kHpf);
        sw("boost", "Boost", false, kBoost);
        const char* envName[3] = {"VCA", "VCF", "Mod"};
        const char* seg[4] = {"Attack", "Decay", "Sustain", "Release"};
        const float envDef[3][4] = {{T(0.002f), T(0.5f), 100, T(0.25f)}, {T(0.002f), T(0.6f), 50, T(0.3f)}, {T(0.002f), T(0.6f), 50, T(0.3f)}};
        for (int e = 0; e < 3; ++e)
            for (int k = 0; k < 4; ++k)
            {
                const std::string id = std::string(envName[e]) + "_env_" + seg[k], nm = std::string(envName[e]) + " " + seg[k];
                add(mpc::floatParam(id.c_str(), nm.c_str(), 0.0f, 100.0f, envDef[e][k], "%", 1), kEnv + 4 * e + k);
            }
        const float curveDef[4] = {55, 30, 50, 30};
        for (int e = 0; e < 3; ++e)
            for (int k = 0; k < 4; ++k)
            {
                const std::string id = std::string(envName[e]) + "_curve_" + seg[k], nm = std::string(envName[e]) + " " + seg[k] + " Curve";
                pct(id.c_str(), nm.c_str(), curveDef[k], kCurve + 4 * e + k);
            }
        add(plugOnly(mpc::choiceParam("env_select", "Env Select", {"VCA", "VCF", "Mod"}, 0)), kEnvSel);
        add(plugOnly(mpc::choiceParam("curves", "Curves", {"Off", "On"}, 0)), kCurves);
        add(plugOnly(mpc::floatParam("fader_a", "Env A", 0.0f, 100.0f, envDef[0][0], "%", 1)), kFaderA);
        add(plugOnly(mpc::floatParam("fader_d", "Env D", 0.0f, 100.0f, envDef[0][1], "%", 1)), kFaderD);
        add(plugOnly(mpc::floatParam("fader_s", "Env S", 0.0f, 100.0f, envDef[0][2], "%", 1)), kFaderS);
        add(plugOnly(mpc::floatParam("fader_r", "Env R", 0.0f, 100.0f, envDef[0][3], "%", 1)), kFaderR);
        pct("volume", "Volume", 50, kVolume);
        pct("portamento", "Portamento", 0, kPorta);
        add(mpc::choiceParam("octave", "Octave", {"-2", "-1", "0", "+1", "+2"}, 2), kOctave);
        add(mpc::choiceParam("bend_range", "Bend Range", {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12"}, 2), kBendRange);
        add(mpc::choiceParam("osc1_range", "OSC1 Range", ranges, 1), kOsc1Range);
        add(mpc::choiceParam("osc2_range", "OSC2 Range", ranges, 1), kOsc2Range);
        add(mpc::choiceParam("osc1_pm_src", "OSC1 PM Source", srcSel, SelLfo1), kOsc1PmSrc);
        add(mpc::choiceParam("pwm_src", "PWM Source", srcSel, SelLfo2), kPwmSrc);
        add(mpc::choiceParam("osc2_pm_src", "OSC2 PM Source", srcSel, SelLfo1), kOsc2PmSrc);
        add(mpc::choiceParam("tone_src", "Tone Mod Source", srcSel, SelLfo2), kToneSrc);
        pct("drift", "Drift", 25, kDrift);
        sw("key_reset", "Key Reset", false, kKeyReset);
        add(mpc::choiceParam("lfo1_wave", "LFO1 Wave", waves, WTri), kLfo1Wave);
        sw("lfo1_key_sync", "LFO1 Key Sync", false, kLfo1Sync);
        add(mpc::choiceParam("lfo1_mode", "LFO1 Mode", {"Poly", "Mono"}, 0), kLfo1Mode);
        add(mpc::choiceParam("lfo2_wave", "LFO2 Wave", waves, WSine), kLfo2Wave);
        sw("lfo2_key_sync", "LFO2 Key Sync", false, kLfo2Sync);
        add(mpc::choiceParam("lfo2_mode", "LFO2 Mode", {"Poly", "Mono"}, 0), kLfo2Mode);
        add(mpc::choiceParam("vcf_lfo_select", "VCF LFO Select", {"LFO 1", "LFO 2"}, 0), kVcfLfoSel);
        pct("vcf_velocity", "VCF Velocity", 0, kVcfVel);
        pct("vca_velocity", "VCA Velocity", 50, kVcaVel);
        pct("pan_spread", "Pan Spread", 30, kPanSpread);
        add(mpc::choiceParam("voice_mode", "Voice Mode", {"Poly", "Unison 2", "Unison 4", "Unison 8", "Mono"}, VmPoly), kVoiceMode);
        add(mpc::choiceParam("arp_mode", "Arp Mode", {"Up", "Down", "Up-Down", "Random", "As Played"}, ArpUp), kArpMode);
        add(mpc::choiceParam("arp_octaves", "Arp Octaves", {"1", "2", "3", "4"}, 0), kArpOct);
        add(mpc::choiceParam("arp_sync", "Arp Sync", {"Free", "MPC"}, 1), kArpSync);
        const std::vector<std::string> msrc = {"Off", "Pitch Bend", "Mod Wheel", "Aftertouch", "Velocity", "Key", "LFO 1", "LFO 2",
                                               "VCA Env", "VCF Env", "Mod Env", "Random"};
        const std::vector<std::string> mdst = {"Off", "Pitch", "OSC1 Pitch", "OSC2 Pitch", "OSC1 PWM", "OSC2 Tone", "OSC2 Level", "Noise",
                                               "VCF Freq", "VCF Res", "VCF Env", "VCF LFO", "OSC1 PM Depth", "OSC2 PM Depth", "VCA Level",
                                               "Pan", "LFO1 Rate", "LFO2 Rate"};
        const int defSrc[kSlots] = {MsWheel, MsWheel, 0, 0, 0, 0, 0, 0}, defDst[kSlots] = {MdOsc1Pm, MdOsc2Pm, 0, 0, 0, 0, 0, 0};
        const float defAmt[kSlots] = {15, 15, 0, 0, 0, 0, 0, 0};
        for (int k = 0; k < kSlots; ++k)
        {
            const std::string n = std::to_string(k + 1);
            add(mpc::choiceParam(("mod" + n + "_src").c_str(), ("Mod " + n + " Source").c_str(), msrc, defSrc[k]), kMod + 3 * k);
            add(mpc::choiceParam(("mod" + n + "_dst").c_str(), ("Mod " + n + " Dest").c_str(), mdst, defDst[k]), kMod + 3 * k + 1);
            add(mpc::floatParam(("mod" + n + "_amt").c_str(), ("Mod " + n + " Amount").c_str(), -100.0f, 100.0f, defAmt[k], "%", 0), kMod + 3 * k + 2);
        }
        const std::vector<std::string> fxNames(noema::fxNames(), noema::fxNames() + kNumFx);
        for (int k = 0; k < kFx; ++k)
        {
            const std::string n = std::to_string(k + 1);
            add(mpc::choiceParam(("fx" + n + "_type").c_str(), ("FX" + n + " Type").c_str(), fxNames, 0), kFxBase + 4 * k);
            pct(("fx" + n + "_mix").c_str(), ("FX" + n + " Mix").c_str(), 30, kFxBase + 4 * k + 1);
            pct(("fx" + n + "_p1").c_str(), ("FX" + n + " Param 1").c_str(), 50, kFxBase + 4 * k + 2);
            pct(("fx" + n + "_p2").c_str(), ("FX" + n + " Param 2").c_str(), 50, kFxBase + 4 * k + 3);
        }
        for (int v = 0; v < kVoices; ++v)
        {
            const std::string n = std::to_string(v + 1);
            add(plugOnly(mpc::boolParam(("voice" + n).c_str(), ("Voice " + n).c_str(), false)), kVoiceLed + v);
        }
        add(plugOnly(mpc::boolParam("prog_down", "-/No", false)), kProgDown);
        add(plugOnly(mpc::boolParam("prog_up", "+/Yes", false)), kProgUp);
        add(plugOnly(mpc::boolParam("bank_down", "Bank/Down", false)), kBankDown);
        add(plugOnly(mpc::boolParam("bank_up", "Bank/Up", false)), kBankUp);
        add(mpc::choiceParam("program", "Program", programs, 0), kProgram);
        add(plugOnly(mpc::choiceParam("program_view", "Program View", programs, 0)), kProgramView);
        add(mpc::choiceParam("fx_routing", "FX Routing", {"1>2>3>4", "1+2>3>4", "1>2 + 3>4", "1+2+3+4"}, 0), kFxRouting);
        add(mpc::choiceParam("arp_division", "Arp Division", kArpDivNames, Div16), kArpDiv);

        for (int i = 0; i < kNumParams; ++i) defaults_[(size_t)i] = param(i).def;
        int k = 0;
        for (const ProgramDef& d : factoryPrograms())
        {
            std::array<float, kNumParams> v = defaults_;
            for (const Set& s : d.sets) v[(size_t)s.p] = s.v;
            if (k < (int)(sizeof(kProgramVolume) / sizeof(kProgramVolume[0])) && kProgramVolume[k] >= 0.0f) v[kVolume] = kProgramVolume[k];
            v[kProgram] = (float)k;
            programValues_.push_back(v);
            addProgram(d.name, {});
            ++k;
        }
        for (int i = 0; i < kNumParams; ++i)
            if (i != kProgramView) setNormalised(i, param(i).toNormalised(programValues_[0][(size_t)i]));
        showFaders(false);
        buildCcMap();
        built_ = true;
        trace_.start([this](int i) { return i >= 0 && i < numParams() ? param(i).name : std::string(); });
    }
    ~Noema() override { trace_.stop(); }

    void prepare(double sampleRate, int maxBlockSize) override
    {
        (void)maxBlockSize;
        sr_ = sampleRate;
        engine_.prepare(sampleRate);
    }
    void reset() override { engine_.reset(); }

    void process(mpc::ProcessContext& ctx) override
    {
        inAudio_ = true;
        tellHost();
        const int n = ctx.numFrames;
        if (ctx.numOutputs < 1 || ctx.outputs[0] == nullptr) { inAudio_ = false; return; }
        mirroring_.fetch_add(1, std::memory_order_relaxed);
        // the program keys
        const uint32_t keys = keys_.exchange(0, std::memory_order_relaxed);
        if (keys)
        {
            const int step = (keys & 1u) ? -1 : (keys & 2u) ? 1 : (keys & 4u) ? -8 : 8;
            const int to = ((programIndex() + step) % kNumPrograms + kNumPrograms) % kNumPrograms;
            mirror(kProgram, (float)to / (float)(kNumPrograms - 1), true);
            applyProgram(to);
            for (int p = kProgDown; p <= kBankUp; ++p) mirror(p, 0.0f, true);
        }
        Settings s = settings();
        const mpc::Transport& t = ctx.transport;
        s.bpm = t.tempoValid && t.bpm > 1.0 ? t.bpm : 120.0;
        // the switches that act on the keys
        engine_.setChordMode(getInt(kChord) == 1, getInt(kPolyChord) == 1);
        if (getInt(kChord) == 1 && !chordShown_) engine_.learnChord();
        chordShown_ = getInt(kChord) == 1;
        engine_.setHold(getInt(kHold) == 1);
        engine_.setArp(getInt(kArpOn) == 1);
        const bool synced = getInt(kArpSync) == 1;
        // a step: the division's length, of the MPC's tempo (MPC) or of RATE's (FREE)
        const double stepQ = kArpDivQ[mpc::clamp(getInt(kArpDiv), 0, 13)];
        const double freeHz = arpBpm(get(kArpRate) * 0.01f) / 60.0 / stepQ;
        hostBpm_.store((float)s.bpm, std::memory_order_relaxed);
        const double ppqPerSample = s.bpm / 60.0 / sr_;

        engine_.begin(s, n);
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;
        float scratch[4096];
        float* R = outR ? outR : scratch;
        int pos = 0;
        for (int e = 0; e <= ctx.numMidiEvents; ++e)
        {
            const int at = e < ctx.numMidiEvents ? mpc::clamp(ctx.midi[e].sampleOffset, pos, n) : n;
            if (ccMoved_) { ccMoved_ = false; s = settings(); }   // (a CC moved a control)
            while (at > pos)
            {
                const int len = std::min(at - pos, 4096);
                engine_.render(s, t.valid && t.playing && t.ppqValid, t.ppqPos + ppqPerSample * pos, ppqPerSample, stepQ, freeHz,
                               get(kArpGate) * 0.01f, getInt(kArpMode), getInt(kArpOct) + 1, synced, outL + pos, R + pos, len);
                pos += len;
            }
            if (e < ctx.numMidiEvents) midi(ctx.midi[e]);
        }
        for (int i = 0; i < n; ++i)
            if (!std::isfinite(outL[i]) || !std::isfinite(R[i]))
            {
                engine_.reset();
                std::memset(outL, 0, sizeof(float) * (size_t)n);
                if (outR) std::memset(outR, 0, sizeof(float) * (size_t)n);
                break;
            }
        // the voices' lights (at most every 40 ms)
        sinceLeds_ += n;
        if (sinceLeds_ >= (int)(0.04 * sr_))
        {
            sinceLeds_ = 0;
            const uint32_t on = engine_.activeVoices();
            for (int v = 0; v < kVoices; ++v) mirror(kVoiceLed + v, (on >> v) & 1u ? 1.0f : 0.0f, true);
        }
        mirroring_.fetch_sub(1, std::memory_order_relaxed);
        tellHost();
        inAudio_ = false;
    }

    bool formatValue(int index, float plain, std::string& out) override
    {
        char b[40];
        auto time = [&](float s) {
            if (s < 1.0f) std::snprintf(b, sizeof b, "%.0f ms", s * 1000.0f);
            else std::snprintf(b, sizeof b, "%.2f s", s);
            out = b;
        };
        auto hz = [&](float f) {
            if (f >= 1000.0f) std::snprintf(b, sizeof b, "%.2f kHz", f / 1000.0f);
            else if (f >= 10.0f) std::snprintf(b, sizeof b, "%.0f Hz", f);
            else std::snprintf(b, sizeof b, "%.2f Hz", f);
            out = b;
        };
        const float x = plain * 0.01f;
        // the envelopes' faders: a time, a level, or a curve
        int envIdx = -1;
        if (index >= kEnv && index < kEnv + 12) envIdx = (index - kEnv) % 4;
        if (index >= kFaderA && index <= kFaderR && getInt(kCurves) == 0) envIdx = index - kFaderA;
        if (envIdx >= 0)
        {
            if (envIdx == 2) { std::snprintf(b, sizeof b, "%.0f%%", plain); out = b; }
            else time(envTime(x));
            return true;
        }
        if ((index >= kCurve && index < kCurve + 12) || (index >= kFaderA && index <= kFaderR))
        {
            const int sg = index >= kCurve && index < kCurve + 12 ? (index - kCurve) % 4 : index - kFaderA;
            if (sg == 2) std::snprintf(b, sizeof b, "%+.0f", plain - 50.0f);
            else std::snprintf(b, sizeof b, "%s %.0f", plain < 35 ? "exp" : (plain > 75 ? "lin" : "curve"), plain);
            out = b;
            return true;
        }
        if (index >= kFxBase && index < kFxBase + 4 * kFx && (index - kFxBase) % 4 >= 2)
        {
            const int slot = (index - kFxBase) / 4, which = (index - kFxBase) % 4 - 2;
            fxParamText(getInt(kFxBase + 4 * slot), which, x, b, sizeof b);
            out = b;
            return true;
        }
        switch (index)
        {
            case kVcfFreq: hz(20.0f * std::exp2(10.0f * x)); return true;
            case kHpf: hz(12.0f * std::pow(100.0f, x)); return true;
            case kLfo1Rate: case kLfo2Rate: hz(lfoHz(x)); return true;
            case kLfo1Delay: case kLfo2Delay: time(10.0f * x * x); return true;
            case kPorta: if (plain <= 0.1f) out = "Off"; else time(0.0015f * std::pow(2000.0f, x)); return true;
            case kOsc2Pitch: std::snprintf(b, sizeof b, "%+.2f st", plain); out = b; return true;
            case kArpRate:
                if (getInt(kArpSync) == 1) std::snprintf(b, sizeof b, "MPC %.0f BPM", hostBpm_.load(std::memory_order_relaxed));
                else std::snprintf(b, sizeof b, "%.0f BPM", arpBpm(x));
                out = b;
                return true;
            default: break;
        }
        const mpc::Param& p = param(index);
        const std::string& u = units_[(size_t)index];
        if (u.empty() || p.kind == mpc::Param::Kind::Choice || p.kind == mpc::Param::Kind::Bool) return false;
        out = p.display(plain) + (u == "%" ? "%" : " " + u);
        return true;
    }

    // What the host changes, the plugin answers: a choice to its part of the knob's turn; a program loads; the
    // envelopes' faders follow the envelope chosen.
    void parameterChanged(int index, float /*plain*/) override
    {
        if (!built_ || index < 0 || index >= kNumParams || index == kProgramView) return;
        if (index >= kVoiceLed && index < kVoiceLed + kVoices) return;
        const bool own = mirroring_.load(std::memory_order_relaxed) > 0 && !ccSet_;
        trace_.add(own ? mttrace::OwnSet : mttrace::HostSet, index, getNormalised(index), inAudio_);
        if (own) return;
        mirroring_.fetch_add(1, std::memory_order_relaxed);
        const int steps = stepsOf(index);
        int k = -1;
        if (steps >= 2)
        {
            k = zone(getNormalised(index), steps);
            mirror(index, (float)k / (float)(steps - 1), false);
        }
        if (index == kProgram) applyProgram(k);
        else if (index >= kFaderA && index <= kFaderR) mirror(target(index - kFaderA), getNormalised(index), true);
        else if (index == kEnvSel || index == kCurves) showFaders(true);
        else if (index >= kEnv && index < kCurve + 12) showFaders(true);
        if (index >= kProgDown && index <= kBankUp && k == 1) keys_.fetch_or(1u << (index - kProgDown), std::memory_order_relaxed);
        if (index == kArpSync) notify(kArpRate);
        if (index >= kFxBase && index < kFxBase + 4 * kFx && (index - kFxBase) % 4 == 0)
        {
            notify(index + 2);
            notify(index + 3);
        }
        if (index == kCurves) for (int f = kFaderA; f <= kFaderR; ++f) notify(f);
        mirroring_.fetch_sub(1, std::memory_order_relaxed);
    }

    // ------------------------------------------------------------------ used by the dispatcher below
    void selectProgram(int i)
    {
        if (i < 0 || i >= kNumPrograms) return;
        const bool skip = skipSameProgram_ && i == programIndex();
        skipSameProgram_ = false;
        if (skip) return;
        mirroring_.fetch_add(1, std::memory_order_relaxed);
        mirror(kProgram, (float)i / (float)(kNumPrograms - 1), true);
        applyProgram(i);
        mirroring_.fetch_sub(1, std::memory_order_relaxed);
        trace_.add(mttrace::Program, -1, (float)i, inAudio_);
    }
    int programIndex() const { return mpc::clamp(getInt(kProgram), 0, kNumPrograms - 1); }
    const char* programNameOf(int i) const
    {
        const auto& p = factoryPrograms();
        return (i >= 0 && i < (int)p.size()) ? p[(size_t)i].name : "";
    }
    void beginLoad() { mirroring_.fetch_add(1, std::memory_order_relaxed); }
    void endLoad()
    {
        showFaders(false);
        mirroring_.fetch_sub(1, std::memory_order_relaxed);
        skipSameProgram_ = true;
    }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo info;
        info.name = "Noema";
        info.vendor = "Stephane Schmitz";                  // = plugin.json "manufacturer"
        info.uniqueId = MPC_FOURCC('S', 'k', 'N', 'M');    // = plugin.json "uid"
        info.version = 1100;
        info.isInstrument = true;
        info.numInputs = 0;
        info.numOutputs = 2;
        info.tailSamples = 44100 * 12;                     // the longest release and reverb
        return info;
    }

    static int zone(float v, int n) { return mpc::clamp((int)(v * (float)n), 0, n - 1); }
    int stepsOf(int t) const
    {
        const mpc::Param& p = param(t);
        if (p.kind == mpc::Param::Kind::Choice) return (int)p.choices.size();
        if (p.kind == mpc::Param::Kind::Bool) return 2;
        return 0;
    }

    // the envelope parameter the A/D/S/R faders edit now
    int target(int seg) const { return (getInt(kCurves) == 1 ? kCurve : kEnv) + 4 * mpc::clamp(getInt(kEnvSel), 0, 2) + seg; }
    void showFaders(bool tell)
    {
        for (int k = 0; k < 4; ++k) mirror(kFaderA + k, getNormalised(target(k)), tell);
    }

    Settings settings() const
    {
        Settings s;
        auto pc = [this](int i) { return get(i) * 0.01f; };
        auto on = [this](int i) { return getInt(i) == 1; };
        s.saw = on(kSaw); s.square = on(kSquare); s.sync = on(kSync); s.keyReset = on(kKeyReset);
        s.osc1Pm = pc(kOsc1Pm); s.pwm = pc(kPwm); s.osc2Pm = pc(kOsc2Pm); s.tone = pc(kTone);
        s.osc2Pitch = get(kOsc2Pitch); s.osc2Level = pc(kOsc2Level); s.noise = pc(kNoise);
        s.osc1Range = getInt(kOsc1Range); s.osc2Range = getInt(kOsc2Range);
        s.osc1PmSrc = getInt(kOsc1PmSrc); s.pwmSrc = getInt(kPwmSrc); s.osc2PmSrc = getInt(kOsc2PmSrc); s.toneSrc = getInt(kToneSrc);
        s.drift = pc(kDrift);
        s.lfoRate[0] = pc(kLfo1Rate); s.lfoRate[1] = pc(kLfo2Rate);
        s.lfoDelay[0] = pc(kLfo1Delay); s.lfoDelay[1] = pc(kLfo2Delay);
        s.lfoWave[0] = getInt(kLfo1Wave); s.lfoWave[1] = getInt(kLfo2Wave);
        s.lfoKeySync[0] = on(kLfo1Sync); s.lfoKeySync[1] = on(kLfo2Sync);
        s.lfoMono[0] = getInt(kLfo1Mode) == 1; s.lfoMono[1] = getInt(kLfo2Mode) == 1;
        s.vcfFreq = pc(kVcfFreq); s.vcfRes = pc(kVcfRes); s.vcfEnv = pc(kVcfEnv); s.vcfLfo = pc(kVcfLfo); s.vcfKybd = pc(kVcfKybd);
        s.vcfVel = pc(kVcfVel); s.twoPole = on(kTwoPole); s.invert = on(kInvert); s.vcfLfoSel = getInt(kVcfLfoSel);
        s.vcaLevel = pc(kVcaLevel); s.vcaVel = pc(kVcaVel); s.panSpread = pc(kPanSpread);
        s.hpf = pc(kHpf); s.boost = on(kBoost);
        for (int e = 0; e < 3; ++e)
            for (int k = 0; k < 4; ++k)
            {
                s.env[e][k] = pc(kEnv + 4 * e + k);
                s.curve[e][k] = pc(kCurve + 4 * e + k);
            }
        s.voiceMode = getInt(kVoiceMode);
        s.detune = pc(kDetune);
        s.portamento = pc(kPorta);
        s.bendRange = (float)getInt(kBendRange);
        s.volume = pc(kVolume);
        s.octave = getInt(kOctave) - 2;
        for (int k = 0; k < kSlots; ++k)
        {
            s.mSrc[k] = getInt(kMod + 3 * k);
            s.mDst[k] = getInt(kMod + 3 * k + 1);
            s.mAmt[k] = pc(kMod + 3 * k + 2);
        }
        for (int k = 0; k < kFx; ++k)
        {
            s.fxType[k] = getInt(kFxBase + 4 * k);
            s.fxMix[k] = pc(kFxBase + 4 * k + 1);
            s.fxP1[k] = pc(kFxBase + 4 * k + 2);
            s.fxP2[k] = pc(kFxBase + 4 * k + 3);
        }
        s.fxRouting = getInt(kFxRouting);
        return s;
    }

    // MIDI CC -> control, by the control's name (README: "MIDI controllers"). The standard "sound controller" numbers
    // where one fits, the rest on numbers the MIDI spec leaves undefined or general purpose. CCs the plugin handles
    // itself (mod wheel, sustain, expression ...) are not in the map. Keep README.md's table in step.
    struct CcMap { int cc; const char* name; };
    static const CcMap* ccMap(int& n)
    {
        static const CcMap map[] = {
            {2, "Chord"},
            {3, "OSC2 Level"},
            {4, "Poly Chord"},
            {5, "Portamento"},
            {7, "Volume"},
            {9, "Noise Level"},
            {14, "OSC1 Saw"},
            {15, "OSC1 Square"},
            {16, "OSC2 Sync"},
            {17, "Unison Detune"},
            {18, "OSC1 Pitch Mod"},
            {19, "OSC1 PWM"},
            {20, "OSC2 Pitch Mod"},
            {21, "OSC2 Tone Mod"},
            {22, "VCF Env"},
            {23, "VCF LFO"},
            {24, "VCF Kybd"},
            {25, "2 Pole"},
            {26, "Env Invert"},
            {27, "VCA Level"},
            {28, "HPF Freq"},
            {29, "Boost"},
            {30, "VCA Sustain"},
            {31, "VCF Attack"},
            {71, "VCF Res"},
            {72, "VCA Release"},
            {73, "VCA Attack"},
            {74, "VCF Freq"},
            {75, "VCA Decay"},
            {76, "LFO1 Rate"},
            {78, "LFO1 Delay"},
            {80, "VCF Decay"},
            {81, "VCF Sustain"},
            {82, "VCF Release"},
            {83, "Mod Attack"},
            {85, "Mod Decay"},
            {86, "Mod Sustain"},
            {87, "Mod Release"},
            {89, "LFO2 Rate"},
            {90, "LFO2 Delay"},
            {91, "FX1 Mix"},
            {92, "FX2 Mix"},
            {93, "FX3 Mix"},
            {94, "OSC2 Pitch"},
            {95, "FX4 Mix"},
            {102, "Octave"},
            {103, "Bend Range"},
            {104, "OSC1 Range"},
            {105, "OSC2 Range"},
            {106, "Drift"},
            {107, "Key Reset"},
            {108, "LFO1 Wave"},
            {109, "LFO2 Wave"},
            {110, "VCF Velocity"},
            {111, "VCA Velocity"},
            {112, "Pan Spread"},
            {113, "Voice Mode"},
            {114, "Arp On"},
            {115, "Arp Rate"},
            {116, "Arp Gate"},
            {117, "Arp Mode"},
            {118, "Arp Octaves"},
            {119, "Hold"}
        };
        n = (int)(sizeof(map) / sizeof(map[0]));
        return map;
    }
    void buildCcMap()
    {
        ccParam_.fill(-1);
        int n = 0;
        const CcMap* map = ccMap(n);
        for (int k = 0; k < n; ++k)
        {
            for (int i = 0; i < numParams(); ++i)
                if (param(i).name == map[k].name) { ccParam_[(size_t)map[k].cc] = (short)i; break; }
            if (ccParam_[(size_t)map[k].cc] < 0) std::fprintf(stderr, "CC %d: no parameter \"%s\"\n", map[k].cc, map[k].name);
        }
    }

    // A controller moves its control (and the host's screen with it); a switch takes its position from an equal part
    // of 0..127. True if one moved.
    bool controlChange(int cc, int value)
    {
        if (cc < 0 || cc > 127 || ccParam_[(size_t)cc] < 0) return false;
        const int i = ccParam_[(size_t)cc], steps = stepsOf(i);
        const float x = (float)mpc::clamp(value, 0, 127) / 127.0f;
        ccSet_ = true;                       // parameterChanged() treats it as a change from the host: switches snap, readouts follow
        setNormalised(i, steps >= 2 ? (float)zone(x, steps) / (float)(steps - 1) : x);
        ccSet_ = false;
        notify(i);
        ccMoved_ = true;
        return true;
    }

    void midi(const mpc::MidiEvent& m)
    {
        if (m.isController() && controlChange(m.controller(), m.controllerValue())) return;
        const int status = m.data[0] & 0xF0;
        if (m.isNoteOn()) engine_.noteOn(m.note(), (float)m.velocity() / 127.0f);
        else if (m.isNoteOff()) engine_.noteOff(m.note());
        else if (m.isPitchBend()) engine_.setPitchBend((float)m.pitchBend() / 8192.0f);
        else if (m.isController() && m.controller() == 1) engine_.setModWheel((float)m.controllerValue() / 127.0f);
        else if (m.isController() && m.controller() == 64) engine_.setSustain(m.controllerValue() >= 64);
        else if (m.isAllNotesOff()) engine_.allSoundOff(false);
        else if (status == 0xD0) engine_.setAftertouch((float)(m.data[1] & 0x7F) / 127.0f);
        else if (status == 0xA0) engine_.setPolyAftertouch(m.data[1] & 0x7F, (float)(m.data[2] & 0x7F) / 127.0f);
        else if (m.isProgramChange()) selectProgram(m.data[1]);
    }

    // program k's values to every parameter but the program itself and the panel's state, told to the host
    void applyProgram(int k)
    {
        if (k < 0 || k >= (int)programValues_.size()) return;
        const auto& v = programValues_[(size_t)k];
        for (int i = 0; i < kNumParams; ++i)
        {
            if (i == kProgram || i == kProgramView || i == kHold || (i >= kEnvSel && i <= kFaderR) || i >= kVoiceLed) continue;
            mirror(i, param(i).toNormalised(v[(size_t)i]), true);
        }
        showFaders(true);
        mirror(kProgramView, (float)k / (float)(kNumPrograms - 1), true);
    }

    void notify(int i) { notify_[(size_t)(i >> 5)].fetch_or(1u << (i & 31), std::memory_order_relaxed); }
    void mirror(int i, float n, bool tell)
    {
        if (std::fabs(getNormalised(i) - n) < 1e-6f) return;
        setNormalised(i, n);
        if (tell) notify(i);
    }
    void tellHost()
    {
        for (int w = 0; w < (int)notify_.size(); ++w)
            for (uint32_t bits = notify_[(size_t)w].exchange(0, std::memory_order_relaxed); bits != 0; bits &= bits - 1)
            {
                const int i = w * 32 + __builtin_ctz(bits);
                trace_.add(mttrace::Automate, i, getNormalised(i), true);
                notifyHostParameterChanged(i);
            }
    }

    Engine engine_;
    double sr_ = 44100.0;
    std::array<float, kNumParams> defaults_{};
    std::array<std::string, kNumParams> units_{};
    std::vector<std::array<float, kNumParams>> programValues_;
    bool built_ = false, skipSameProgram_ = false, inAudio_ = false, chordShown_ = false;
    int sinceLeds_ = 0;
    std::atomic<float> hostBpm_{120.0f};
    std::atomic<int> mirroring_{0};
    std::array<short, 128> ccParam_{};
    bool ccMoved_ = false, ccSet_ = false;                 // a CC moved a control: the block's settings are read again
    std::atomic<uint32_t> keys_{0};
    std::array<std::atomic<uint32_t>, (kNumParams + 31) / 32> notify_{};
    mttrace::Trace trace_;
};

}  // namespace

// ---------------------------------------------------------------------------------------------
// Entry point. The framework's dispatcher does everything but: a program is a factory program of the PROGRAM
// parameter (the values it sets are told to the host), and a project's state loads with nothing following until
// it is all in.
// ---------------------------------------------------------------------------------------------
static VstIntPtr noemaDispatcher(AEffect* e, VstInt32 opcode, VstInt32 index, VstIntPtr value, void* ptr, float opt)
{
    Noema* p = static_cast<Noema*>(static_cast<mpc::Plugin*>(e->object));
    if (p != nullptr)
    {
        switch (opcode)
        {
            case effSetProgram:
                p->selectProgram((int)value);
                return 0;
            case effGetProgram:
                return p->programIndex();
            case effGetProgramName:
                mpc::copyString(static_cast<char*>(ptr), kVstMaxProgNameLen + 1, p->programNameOf(p->programIndex()));
                return 0;
            case effSetChunk:
            {
                p->beginLoad();
                const VstIntPtr r = mpc::detail::dispatcher(e, opcode, index, value, ptr, opt);
                p->endLoad();
                return r;
            }
            default:
                break;
        }
    }
    return mpc::detail::dispatcher(e, opcode, index, value, ptr, opt);
}

extern "C" MPC_EXPORT AEffect* VSTPluginMain(audioMasterCallback host)
{
    if (host != nullptr && host(nullptr, audioMasterVersion, 0, 0, nullptr, 0.0f) == 0) return nullptr;
    AEffect* e = mpc::detail::createEffect(new Noema(), host);
    if (e != nullptr) e->dispatcher = &noemaDispatcher;
    return e;
}
