# Noema

An eight-voice analogue-style polysynth for Akai MPC standalone hardware (an instrument, VST2, built with the MPC
Plugin SDK). Its panel follows the layout of a well-known 2010s analogue polysynth (the Behringer DeepMind 12):
- ARP/SEQ, two LFOs with their wave lights, and OSC 1 & 2;
- POLY, VCF, VCA, HPF, and ENVELOPES with their VCA / VCF / MOD and CURVES keys;
- an LCD with DATA ENTRY;
- the EDIT pages, an eight-slot modulation matrix and four effect slots.

The DSP, the drawings, the lettering and the emblem are original; no maker's name or logo is on the panel.

![The panel's left half](preview/01_arp_lfo_osc.png)
![The panel's right half](preview/02_poly_vcf_env.png)

## The sound

- **OSC 1**: a saw and a square, each switched on or off, from one phase. PWM sets the square's width, moved by an
  LFO, an envelope or set by hand. RANGE is 16', 8' or 4'. PITCH MOD comes from a source chosen on EDIT.
- **OSC 2**: a pulse. TONE MOD sets its width, PITCH tunes it from -12 to +24 semitones, LEVEL sets its level. SYNC
  restarts it with OSC 1. It has its own PITCH MOD.
- **NOISE**.
- **The oscillators are band-limited**: every edge is smoothed at its exact time by a band-limited step, including
  the saw's fall, the square's two edges and each sync restart. A 3.7 kHz saw aliases at -74 dB below 16 kHz, a
  synced OSC 2 at -79 dB.
- **DRIFT**: each voice is a little out of tune and wanders slowly. Its cutoff and envelope times differ a little too.
- **VCF**: a 4-pole ladder whose resonance self-oscillates, or a 2-pole state-variable filter (2 POLE). Its input
  saturates gently, with antiderivative anti-aliasing. ENV (INVERT turns it down), LFO (LFO 1 or 2), KYBD, and
  velocity on EDIT.
- **VCA**: LEVEL, and velocity and pan spread on EDIT. **HPF**: one pole after the voices, with BOOST (+6 dB under
  120 Hz).
- **ENVELOPES**: three ADSRs (VCA, VCF, MOD). The four faders edit the one chosen with VCA, VCF or MOD. CURVES turns
  them into the curves:
  - A, D and R go from exponential to linear;
  - S tilts the sustain up or down while it holds.
- **LFO 1 and 2**: sine, triangle, square, ramp up, ramp down, S&H, S&G. Each has a rate (0.05 to 50 Hz), a delay
  (a wait, then a fade in), key sync, and poly (each voice its own) or mono. Touch a wave light to pick a wave.
- **Voices**: POLY, UNISON 2, 4 or 8 (detuned by UNISON DETUNE, spread across the stereo field), or MONO (legato,
  last note). PORTAMENTO glides per voice.

## The keys

- **CHORD**: hold a chord and press CHORD; each key then plays that chord. With no keys held it plays a minor 7th.
- **POLY CHORD**: each key plays its own chord, the four-note chord of the C major scale on that key. A key outside
  the scale plays the chord CHORD learned.
- **TAP/HOLD**: holds the notes after the keys; a new chord replaces them. The sustain pedal works too.
- **ARP**: its modes are up, down, up-down, random and as played, over 1 to 4 octaves, with GATE TIME.
  - **ARP DIVISION**: the note value, from 1/1 to 1/32T, with dotted (D) and triplet (T) values. Pick it in the box
    under the ARP / SEQ bar on F1 (touch it), or on EDIT (F4 again).
  - **ARP CLOCK MPC**: the arpeggio follows the MPC's tempo; while the MPC plays, its notes fall on the beat.
  - **ARP CLOCK FREE**: RATE sets a tempo of its own, from 20 to 275 BPM.
- **The OCTAVE lights**: touch one to set the octave (-2 to +2).

## The matrix and the effects

- **MOD (F5)**: eight slots, each with a source, a destination and an amount (±).
  - Sources: pitch bend, mod wheel, aftertouch (pads too), velocity, key, LFO 1, LFO 2, the three envelopes, random.
  - Destinations: pitch, OSC 1 or OSC 2 pitch, PWM, tone mod, OSC 2 level, noise, VCF frequency, resonance, env and
    LFO depths, the pitch-mod depths, VCA level, pan, the LFOs' rates.
  - The programs start with the mod wheel on both pitch mods (vibrato from LFO 1).
- **FX (F3 again)**: four slots, each with a type, a mix and two parameters. ROUTING joins them: 1>2>3>4, 1+2>3>4,
  1>2 + 3>4, or all four side by side. There are 38 types, one for each of the hardware's 35 algorithms plus
  Ensemble, Drive and Ping-Pong:
  - **Reverbs** (P1 decay, P2 tone): Hall, Plate, Room, Deep Verb (long and lush, chorused), Ambience, Vintage Room,
    Chamber, Rich Plate, Gated Verb (P1: the gate's time), Reverse Verb (P1: the swell).
  - **Reverbs with another effect**: Chorus Verb, Delay Verb, Flange Verb, Mod Dly Verb (a modulated ping-pong
    into a plate).
  - **Delays** on the MPC's tempo, 1/32 to 1/2 with dotted and triplet values (P1 time, P2 feedback): Delay,
    Ping-Pong, 3-Tap Delay, 4-Tap Delay, Decimator Dly (P2: down-sampling and fewer bits).
  - **Tape Echo**: a free time (60-700 ms), wow and flutter, darkened, saturating feedback (it can be pushed past
    one).
  - **Modulation**: Chorus (bucket-brigade style), Ensemble, Dimension (four modes, P2 width), Flanger, Phaser, Mood
    Filter (a 4-pole low-pass swept by the input's envelope and a slow sine), Rotary (P1 slow or fast, P2 drive),
    Auto Pan.
  - **Pitch**: Dual Pitch (an interval of -12 to +12 semitones, the second voice detuned by P2), Vintage Pitch (two
    detuned voices with feedback).
  - **Processing**: EQ (bass and treble shelves, ±12 dB), Enhancer, Compressor (P1 threshold, P2 release, 4:1),
    Multi Dist (three bands), Amp (a preamp, a power stage, a cabinet), Stereo Width (0-200 %, the bass kept mono),
    Noise Gate, Drive.

## Pages

| Key | Page | Q-Links (four at a time) |
|---|---|---|
| F1 | ARP · LFO · OSC: the panel's left half | arp rate and gate, LFO 1; LFO 2, OSC 1; OSC 2; noise |
| F2 | POLY · VCF · ENV: the right half, the voices' lights | detune, VCF freq, res, env; VCF LFO, kybd, VCA, HPF; A D S R |
| F3 | PROGRAM: the LCD, DATA ENTRY, -/NO, +/YES, BANK (eight programs), VOLUME, PORTAMENTO | program, volume, portamento, bend |
| F3 again | FX: the four slots and their routing | each slot's type, mix, parameters |
| F4 | EDIT OSC · LFO, EDIT VCF · POLY · ARP (F4 again): what the EDIT keys open | each block of four |
| F5 | MOD 1-4, MOD 5-8 (F5 again) | each slot's source, destination, amount |

The EDIT keys on the panel pages are marked F4: their pages are there.

## Programs

86 programs set the whole synth, the matrix and the effects (not HOLD). The first 35:
- **Pads**: NOEMA PAD, WARM STRINGS, GLASS PAD, DARK MATTER, SLOW TIDE, AIR CHOIR, HALO, PWM STRINGS, ENSEMBLE SAWS,
  SPACE DRONE.
- **Brass and keys**: SOFT BRASS, BRASS STAB, FAT POLY, POLY KEYS, SYNTH PIANO, CLAVI, HARPSICHORD, SYNC BELLS, POLY
  CHORDS, CHORD STABS.
- **Basses**: DEEP BASS, ACID MONO, UNISON BASS, PLUCK BASS, SYNC BASS, WOBBLE BASS.
- **Leads**: SYNC LEAD, UNISON LEAD, SQUARE LEAD, SOLO SAW.
- **Arpeggios**: ARP PLUCKS, ARP BOUNCE.
- **Effects**: SWEEP FX, S&H RIPPLE, RISER.

Then 50 more:
- **Pads**: VELVET PAD, NORTHERN LIGHT, DUSK STRINGS, DREAM SWELL, FROZEN LAKE, WARM ANALOG, SHIMMER, OCEAN FLOOR,
  ANALOG CHOIR, SPACE CARPET.
- **Strings and brass**: STRING MACHINE, CINEMA STRINGS, PIZZICATO, BRASS SECTION, SYNTH HORNS, SOFT FLUGEL, POWER
  BRASS, SLOW BRASS.
- **Keys and plucks**: BELL KEYS, GLASS KEYS, PLUCK HARP, MUTED GUITAR, DRAWBAR ORGAN, PERC ORGAN, DIGI VIBES, HOUSE
  STAB.
- **Basses**: SUB BASS, FUNK BASS, ROLLING BASS, RESO BASS, PWM BASS, METAL BASS, DUB BASS, STAB BASS.
- **Leads**: GLIDE LEAD, SCREAMER, WHISTLE LEAD, SYNC SWEEP, BRIGHT SAWS, PIPE LEAD, ACID LEAD, TALKING LEAD.
- **Arpeggios**: ARP CRYSTAL, ARP PULSE, ARP RANDOM, ARP OCTAVES.
- **Effects and atmospheres**: WIND STORM, ALIEN RADIO, DEEP SPACE, LASER RAIN.

INIT comes last. The programs are levelled to the same loudness (their loudest 100 ms within 3 dB).

## MIDI controllers

Noema answers MIDI CC messages: the control moves on screen and in the sound, and the MPC's parameter display follows. A
switch takes its position from an equal part of 0 to 127. Where the MIDI specification has a standard number for the
job, Noema uses it (5 portamento, 7 volume, 71 resonance, 74 cutoff, 73/75/72 VCA attack/decay/release, 76 and 78 LFO 1 rate and delay, 94 OSC 2 pitch, 91, 92, 93 and 95 the four effect mixes); the other controls sit on numbers it leaves undefined or general purpose.

| CC | Control | | CC | Control |
|---|---|---|---|---|
| 2 | Chord (switch) | | 81 | VCF Sustain |
| 3 | OSC2 Level | | 82 | VCF Release |
| 4 | Poly Chord (switch) | | 83 | Mod Attack |
| 5 | Portamento | | 85 | Mod Decay |
| 7 | Volume | | 86 | Mod Sustain |
| 9 | Noise Level | | 87 | Mod Release |
| 14 | OSC1 Saw (switch) | | 89 | LFO2 Rate |
| 15 | OSC1 Square (switch) | | 90 | LFO2 Delay |
| 16 | OSC2 Sync (switch) | | 91 | FX1 Mix |
| 17 | Unison Detune | | 92 | FX2 Mix |
| 18 | OSC1 Pitch Mod | | 93 | FX3 Mix |
| 19 | OSC1 PWM | | 94 | OSC2 Pitch |
| 20 | OSC2 Pitch Mod | | 95 | FX4 Mix |
| 21 | OSC2 Tone Mod | | 102 | Octave |
| 22 | VCF Env | | 103 | Bend Range |
| 23 | VCF LFO | | 104 | OSC1 Range (switch) |
| 24 | VCF Kybd | | 105 | OSC2 Range (switch) |
| 25 | 2 Pole (switch) | | 106 | Drift |
| 26 | Env Invert (switch) | | 107 | Key Reset (switch) |
| 27 | VCA Level | | 108 | LFO1 Wave (switch) |
| 28 | HPF Freq | | 109 | LFO2 Wave (switch) |
| 29 | Boost (switch) | | 110 | VCF Velocity |
| 30 | VCA Sustain | | 111 | VCA Velocity |
| 31 | VCF Attack | | 112 | Pan Spread |
| 71 | VCF Res | | 113 | Voice Mode (switch) |
| 72 | VCA Release | | 114 | Arp On (switch) |
| 73 | VCA Attack | | 115 | Arp Rate |
| 74 | VCF Freq | | 116 | Arp Gate |
| 75 | VCA Decay | | 117 | Arp Mode (switch) |
| 76 | LFO1 Rate | | 118 | Arp Octaves |
| 78 | LFO1 Delay | | 119 | Hold (switch) |
| 80 | VCF Decay | | | |

Also, as before: the mod wheel (CC 1), sustain (CC 64), pitch bend, aftertouch, program change and all notes off. Controls not in the table (the program, the patch bay's sources and destinations, the effects' types, the
sequencer's buttons) are for the MPC's own automation.

## Differences from the hardware

- 8 voices (the hardware has 12), so the MPC's processor has room: eight voices and two effects take about 5 % of
  a core on a desktop computer.
- No 32-step control sequencer, no program banks to write (save MPC presets), no Wi-Fi or global menu.
- The effects are Noema's own algorithms, each with two parameters (the hardware's have up to twelve); four
  routings (the hardware has ten).
- POLY CHORD plays the scale's chords rather than chords assigned key by key.

## Building and testing

```
python3 tools/build.py      # the native build, the parameter check, the skin, the MPC builds, the validator
sh tests/run.sh             # every program, tuning, aliasing, voices, filter, envelopes, arp, chords, effects, 48 kHz
```

- `tools/make_skin.py` draws the pages.
- `tests/params.lock` keeps the parameters' numbers: new parameters go at the end.
- `build/tests/plugin_test build/native/noema.so --levels > src/program_levels.h` levels the programs again.

## Changes

**1.1.0**
- MIDI CC control: 63 controllers move the panel's knobs and switches, with the standard numbers where the MIDI specification has one. The screen and the MPC's parameter display follow. See "MIDI controllers".
- A CC that arrives in the middle of an audio buffer takes effect at once, not at the next buffer.
- The parameters are unchanged (same numbers): projects saved with earlier versions load as they were.

Earlier versions: see the GitHub releases.

## Licence

GPL-3.0-only. Copyright (C) 2026 Stephane Schmitz. `src/fx_blocks.h` comes from Rack-95 (same author, same licence).
