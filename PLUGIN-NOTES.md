# Abyss (ECHOSCAPE): subharmonic generator for the MPC

An original ECHOSCAPE plugin in the spirit of Waves LoAir and Submarine combined:
* **From LoAir:** pitch-tracked sub synthesis plus a Lo shelf on the dry signal.
* **From Submarine:** subs one and two octaves down, with harmonics so they read on small speakers.

## How it works

1. **Detect:** L+R is band-passed between **Detect Low** and **Detect High** (24 dB/oct each side), where a kick, 808 or bass fundamental lives.
2. **Track:** rising zero crossings of that band (with hysteresis) give the note's period. Each crossing advances three phase counters, so the subs stay phase-locked to the input:
   * **Fund**: the fundamental rebuilt as a clean wave (adds weight to thin kicks)
   * **Sub 1 Oct**: one octave down
   * **Sub 2 Oct**: two octaves down
3. **Shape:**
   * **Shape** goes from a sine to a rounded square.
   * **Harmonics** adds level-independent saturation, so the sub is heard on phones and laptop speakers.
   * **Tone** is a 24 dB low pass on the sub.
4. **Dynamics:** the sub follows the band's level (**Attack**, **Release**). **Gate** silences it below a threshold. **Glide** smooths the tracking between notes.
5. **Mix:**
   * **Dry**, with **Lo Boost** at **Lo Freq** (a low shelf), plus the sub at **Sub Mix**.
   * The **Note** readout shows the tracked pitch, e.g. "E1 41 Hz".

## Output modes

| Mode | What comes out |
|---|---|
| Stereo | The dry signal stays stereo. The sub (mono by nature) goes to both sides |
| Mono | Everything summed to mono, identical on L and R |
| Mono Lows | The dry signal below **Mono Below** (60–300 Hz, Linkwitz-Riley 24 dB split) is summed to mono; above it stays stereo. Club-safe low end |
| Sub Only | Just the generated sub, for checking it |

## Presets

Init · Kick Weight · 808 Deepener · Bass Octave Down · Two Octave Rumble · Hyperpop Sub Slam · Slushwave Floor · Vocal Chest · Small Speaker Sub · Lo Boost Only · Mono Club Low End · Sub Only (check)

## Pages

| Key | Page | Controls |
|---|---|---|
| F1 | PERFORM | Tracked note, sub level readouts, the four output-mode buttons, XY pad (X = Harmonics, Y = Sub Mix) |
| F2 | MAIN | Sub 1 Oct · Sub 2 Oct · Fund · Sub Mix · Dry · Shape · Harmonics · Tone · Lo Boost · Lo Freq · Out Mode · Mono Below · Output |
| F3 | DETECT | Detect Low · Detect High · Attack · Release · Gate · Glide · Note |

PERFORM Q-Links: Sub 1, Sub 2, Fund, Sub Mix · Dry, Harmonics, Shape, Tone · Detect Low/High, Release, Glide · Lo Boost, Lo Freq, Out Mode, Output.

## Tips

* **One note at a time:** like any tracking sub generator, it follows a single fundamental. Put it on the kick, 808 or bass channel, not the full mix.
* **Setting the range:** set the Detect range around your 808's notes. 30–160 Hz covers E0–E3 fundamentals. Narrow it if the sub jumps octaves.
* **808s:** Glide 10–30 ms keeps slides smooth. Short Release values (60–120 ms) keep kicks tight.

## Build

```
python3 tools/build.py <this>/plugins/Abyss --target native
python3 <this>/plugins/Abyss/skin/build_skins.py --sdk .
python3 tools/build.py <this>/plugins/Abyss
```

Copy `ECHOSCAPE - VST - Abyss` to `VST2 Plugins/` on the MPC drive.

## Tested (native build)

* **Tracking:** `tests/abyss_test.cpp` feeds 55, 80 and 110 Hz tones.
  * Sub 1 lands exactly one octave down and Sub 2 two octaves down.
  * Off-pitch energy is under 3% of the sub, and the Note readout is correct.
* **Output modes:** checked on a signal with different content on each side.
  * Stereo keeps the sides apart. Mono is bit-identical on L and R.
  * Mono Lows makes the lows mono and keeps the highs stereo. Sub Only has no dry signal.
* **Presets:** all 12 play an 808 + kick loop with no NaN and peaks under 0 dBFS.
* **host_sim:** passes on 4 seeds, including a byte-identical state round-trip.
* **Not yet run on hardware.**
