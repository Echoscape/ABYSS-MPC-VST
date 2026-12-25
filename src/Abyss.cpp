// Abyss - subharmonic generator for the MPC by ECHOSCAPE (in the spirit of Waves LoAir + Submarine).
// SPDX-License-Identifier: MIT
//
// HOW IT WORKS
//   1. Detect: the input (L+R) is band-passed to the range set by Detect Low / Detect High, where the
//      fundamental of a kick, 808 or bass lives.
//   2. Track: rising zero crossings of that band (with hysteresis) give the period of the note. Each
//      crossing advances three phase counters that stay locked to the input:
//        Fund  = the fundamental rebuilt as a clean wave
//        Sub 1 = one octave down   (a new cycle every 2 input cycles)
//        Sub 2 = two octaves down  (a new cycle every 4 input cycles)
//   3. Shape: sine-to-square Shape, Harmonics (saturation that makes subs audible on small speakers),
//      Tone low pass. The level follows the band's envelope (Attack / Release) and a Gate.
//   4. Mix: the dry signal (with an optional Lo Boost shelf) plus the sub (Sub Mix).
//
// OUTPUT MODES
//   Stereo     dry stays stereo, the sub goes to both sides (subs are mono by nature)
//   Mono       everything summed to mono, the same on L and R
//   Mono Lows  the dry signal below "Mono Below" is summed to mono, above it stays stereo (club-safe)
//   Sub Only   just the generated sub, for checking it

#include "mpc_plugin.h"
#include "dsp/math.h"

#include <atomic>
#include <cmath>
#include <string>
#include <vector>

using namespace mpc::dsp;

namespace {

enum P
{
    pOutput = 0, pOutMode, pMonoBelow, pDry, pSubMix, pSub1, pSub2, pFund, pDetectLo, pDetectHi,
    pShape, pHarm, pTone, pAttack, pRelease, pGate, pGlide, pLoBoost, pLoFreq, pNote, kNumParams
};

struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void reset() { z1 = z2 = 0; }
    inline float tick(float x) { const float y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    void set(double B0, double B1, double B2, double A0, double A1, double A2)
    {
        b0 = (float)(B0 / A0); b1 = (float)(B1 / A0); b2 = (float)(B2 / A0); a1 = (float)(A1 / A0); a2 = (float)(A2 / A0);
    }
    void lowpass(double fc, double q, double sr)
    {
        const double w = 2 * kPi * std::fmin(fc, sr * 0.45) / sr, c = std::cos(w), al = std::sin(w) / (2 * q);
        set((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void highpass(double fc, double q, double sr)
    {
        const double w = 2 * kPi * std::fmin(fc, sr * 0.45) / sr, c = std::cos(w), al = std::sin(w) / (2 * q);
        set((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void lowShelf(double fc, double db, double sr)
    {
        const double A = std::pow(10.0, db / 40.0), w = 2 * kPi * fc / sr, c = std::cos(w), s = std::sin(w);
        const double al = s / 2 * std::sqrt(2.0), sq = 2 * std::sqrt(A) * al;
        set(A * ((A + 1) - (A - 1) * c + sq), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - sq),
            (A + 1) + (A - 1) * c + sq, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - sq);
    }
};

const char* const kNoteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

} // namespace

class Abyss : public mpc::Plugin
{
public:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo info;
        info.name = "Abyss";
        info.vendor = "ECHOSCAPE";
        info.uniqueId = MPC_FOURCC('E', 'A', 'b', 's');
        info.version = 1000;
        info.isInstrument = false;
        info.numInputs = 2;
        info.numOutputs = 2;
        return info;
    }

    Abyss() : mpc::Plugin(makeInfo())
    {
        using namespace mpc;
        addParam(floatParam ("output",   "Output",      -24.0f, 12.0f, 0.0f, "dB", 1));
        addParam(choiceParam("outmode",  "Out Mode",    { "Stereo", "Mono", "Mono Lows", "Sub Only" }, 0));
        addParam(logParam   ("monobelow","Mono Below",  60.0f, 300.0f, 120.0f, "Hz", 0));
        addParam(floatParam ("dry",      "Dry",         -60.0f, 6.0f, 0.0f, "dB", 1));
        addParam(floatParam ("submix",   "Sub Mix",     0.0f, 100.0f, 70.0f, "%", 0));
        addParam(floatParam ("sub1",     "Sub 1 Oct",   -60.0f, 12.0f, 0.0f, "dB", 1));
        addParam(floatParam ("sub2",     "Sub 2 Oct",   -60.0f, 12.0f, -60.0f, "dB", 1));
        addParam(floatParam ("fund",     "Fund",        -60.0f, 12.0f, -60.0f, "dB", 1));
        addParam(logParam   ("detlo",    "Detect Low",  20.0f, 200.0f, 35.0f, "Hz", 0));
        addParam(logParam   ("dethi",    "Detect High", 60.0f, 600.0f, 180.0f, "Hz", 0));
        addParam(floatParam ("shape",    "Shape",       0.0f, 100.0f, 0.0f, "%", 0));
        addParam(floatParam ("harm",     "Harmonics",   0.0f, 100.0f, 0.0f, "%", 0));
        addParam(logParam   ("tone",     "Tone",        40.0f, 400.0f, 150.0f, "Hz", 0));
        addParam(logParam   ("attack",   "Attack",      0.5f, 100.0f, 4.0f, "ms", 1));
        addParam(logParam   ("release",  "Release",     10.0f, 1000.0f, 120.0f, "ms", 0));
        addParam(floatParam ("gate",     "Gate",        -80.0f, -10.0f, -55.0f, "dB", 0));
        addParam(floatParam ("glide",    "Glide",       0.0f, 100.0f, 8.0f, "ms", 0));
        addParam(floatParam ("loboost",  "Lo Boost",    -12.0f, 18.0f, 0.0f, "dB", 1));
        addParam(logParam   ("lofreq",   "Lo Freq",     30.0f, 200.0f, 70.0f, "Hz", 0));
        {
            Param note = intParam("note", "Note", 0, 127, 0);     // tracked pitch readout (0 = none)
            note.automatable = false;
            addParam(note);
        }
        addPrograms();
    }

    bool formatValue(int index, float plain, std::string& out) override
    {
        if (index == pNote)
        {
            const int n = (int)std::lrint(plain);
            if (n <= 0) { out = "--"; return true; }
            char b[32];
            std::snprintf(b, sizeof b, "%s%d  %.0f Hz", kNoteNames[n % 12], n / 12 - 1, (double)midiToHz((float)n));
            out = b;
            return true;
        }
        if ((index == pSub1 || index == pSub2 || index == pFund || index == pDry) && plain <= -59.5f) { out = "Off"; return true; }
        return false;
    }

    void prepare(double sampleRate, int) override { sr_ = sampleRate; reset(); }

    void reset() override
    {
        for (auto* b : { &det1_, &det2_, &det3_, &det4_, &tone1_, &tone2_, &dcHp_, &shelfL_, &shelfR_, &xoL_, &xoR_, &xoL2_, &xoR2_, &hpL_, &hpR_, &hpL2_, &hpR2_ }) b->reset();
        env_ = 0; gateGain_ = 0; level_ = 0; positive_ = false; since_ = 0; count_ = 0; period_ = sr_ / 60.0; haveLock_ = false;
        lastNote_ = -1;
    }

    // Saved so the host calls loadExtraState on project load: the Note readout holds its saved value
    // for a moment instead of jumping while parameters are restored.
    void saveExtraState(std::vector<uint8_t>& out) override { out.assign({ 'A', 'B', 'S', '1' }); }
    void loadExtraState(const uint8_t*, size_t) override { holdNote_.store((int)(sr_ * 3.0), std::memory_order_relaxed); }

    void process(mpc::ProcessContext& ctx) override
    {
        if (ctx.numInputs < 1 || ctx.numOutputs < 2 || ctx.inputs == nullptr) return;
        const int n = ctx.numFrames;
        const float* inL = ctx.inputs[0];
        const float* inR = ctx.numInputs > 1 ? ctx.inputs[1] : ctx.inputs[0];
        float* outL = ctx.outputs[0];
        float* outR = ctx.outputs[1];
        update();

        const double minPeriod = sr_ / (get(pDetectHi) * 1.6), maxPeriod = sr_ / (get(pDetectLo) * 0.6);
        const float hyst = 0.12f;
        for (int i = 0; i < n; ++i)
        {
            const float l = inL[i], r = inR[i];

            // ---- detect + track
            float x = 0.5f * (l + r);
            x = det2_.tick(det1_.tick(x));                       // high pass, 24 dB
            x = det4_.tick(det3_.tick(x));                       // low pass, 24 dB
            const float a = std::fabs(x);
            env_ += (a > env_ ? attCoef_ : relCoef_) * (a - env_);
            const float h = std::fmax(env_ * hyst * 1.5708f, 1.0e-6f);
            ++since_;
            if (!positive_ && x > h)
            {
                positive_ = true;
                if (since_ >= minPeriod && since_ <= maxPeriod)
                {
                    period_ = haveLock_ ? period_ + glide_ * ((double)since_ - period_) : (double)since_;
                    haveLock_ = true;
                }
                since_ = 0;
                ++count_;
            }
            else if (positive_ && x < -h) positive_ = false;
            if (since_ > maxPeriod * 2.0) haveLock_ = false;

            // ---- synthesise (phases locked to the input's zero crossings)
            float sub = 0.0f;
            const float gateTarget = (haveLock_ && env_ > gateLin_) ? 1.0f : 0.0f;
            gateGain_ += 0.0015f * (gateTarget - gateGain_);
            if (gateGain_ > 1.0e-4f)
            {
                const float frac = (float)std::fmin(1.0, (double)since_ / period_);
                const float ph0 = frac;
                const float ph1 = ((float)(count_ & 1) + frac) * 0.5f;
                const float ph2 = ((float)(count_ & 3) + frac) * 0.25f;
                sub = gFund_ * wave(ph0) + gSub1_ * wave(ph1) + gSub2_ * wave(ph2);
                // harmonics: level-independent saturation (works on small speakers)
                if (harm_ > 0.001f)
                {
                    const float sh = 0.7f * fastTanh(2.5f * sub) / 0.987f + 0.3f * sub * std::fabs(sub);
                    sub = sub + harm_ * (sh - sub);
                }
                const float amp = env_ * 1.5708f * gateGain_;   // mean |x| -> peak of a sine
                sub *= amp;
            }
            sub = tone2_.tick(tone1_.tick(sub));
            sub = dcHp_.tick(sub);
            sub *= subMix_;

            // ---- dry path
            float dl = shelfOn_ ? shelfL_.tick(l) : l;
            float dr = shelfOn_ ? shelfR_.tick(r) : r;
            float yl, yr;
            switch (mode_)
            {
                case 1: { const float m = 0.5f * (dl + dr) * dry_ + sub; yl = yr = m; break; }
                case 2:
                {
                    // Linkwitz-Riley 24 dB split: low + high sum back flat, lows go mono
                    const float lowM = 0.5f * (xoL2_.tick(xoL_.tick(dl)) + xoR2_.tick(xoR_.tick(dr)));
                    yl = (lowM + hpL2_.tick(hpL_.tick(dl))) * dry_ + sub;
                    yr = (lowM + hpR2_.tick(hpR_.tick(dr))) * dry_ + sub;
                    break;
                }
                case 3: yl = yr = sub; break;
                default: yl = dl * dry_ + sub; yr = dr * dry_ + sub; break;
            }
            outGain_ += 0.002f * (outTarget_ - outGain_);
            outL[i] = safety(yl * outGain_);
            outR[i] = safety(yr * outGain_);
        }

        // ---- tracked-note readout
        int hold = holdNote_.load(std::memory_order_relaxed);
        if (hold > 0) { holdNote_.store(std::max(0, hold - n), std::memory_order_relaxed); return; }
        int note = 0;
        if (haveLock_ && env_ > gateLin_ && period_ > 1.0)
            note = mpc::clamp((int)std::lrint(69.0 + 12.0 * std::log2(sr_ / period_ / 440.0)), 1, 127);
        if (note != lastNote_) { lastNote_ = note; set(pNote, (float)note); }
    }

private:
    void update()
    {
        mode_ = getInt(pOutMode);
        outTarget_ = dbToGain(get(pOutput));
        dry_ = get(pDry) <= -59.5f ? 0.0f : dbToGain(get(pDry));
        subMix_ = get(pSubMix) * 0.01f;
        auto lvl = [this](int p) { return get(p) <= -59.5f ? 0.0f : dbToGain(get(p)); };
        gSub1_ = lvl(pSub1); gSub2_ = lvl(pSub2); gFund_ = lvl(pFund);
        shape_ = get(pShape) * 0.01f;
        harm_ = get(pHarm) * 0.01f;
        attCoef_ = 1.0f - std::exp(-1.0f / (get(pAttack) * 0.001f * (float)sr_));
        relCoef_ = 1.0f - std::exp(-1.0f / (get(pRelease) * 0.001f * (float)sr_));
        gateLin_ = dbToGain(get(pGate));
        const float g = get(pGlide);
        glide_ = g < 0.5f ? 1.0 : 1.0 - std::exp(-(period_ / sr_) / (g * 0.001));   // per detected cycle
        const double lo = get(pDetectLo), hi = std::fmax(get(pDetectHi), lo * 1.5f);
        if (lo != cLo_ || hi != cHi_ || sr_ != cSr_)
        {
            det1_.highpass(lo, 0.54, sr_); det2_.highpass(lo, 1.31, sr_);
            det3_.lowpass(hi, 0.54, sr_); det4_.lowpass(hi, 1.31, sr_);
            cLo_ = lo; cHi_ = hi;
        }
        const double tone = get(pTone);
        if (tone != cTone_ || sr_ != cSr_) { tone1_.lowpass(tone, 0.54, sr_); tone2_.lowpass(tone, 1.31, sr_); cTone_ = tone; }
        const double lb = get(pLoBoost), lf = get(pLoFreq);
        shelfOn_ = std::fabs(lb) > 0.05;
        if (lb != cLb_ || lf != cLf_ || sr_ != cSr_) { shelfL_.lowShelf(lf, lb, sr_); shelfR_.lowShelf(lf, lb, sr_); cLb_ = lb; cLf_ = lf; }
        const double mb = get(pMonoBelow);
        if (mb != cMb_ || sr_ != cSr_)
        {
            for (auto* b : { &xoL_, &xoR_, &xoL2_, &xoR2_ }) b->lowpass(mb, 0.7071, sr_);
            for (auto* b : { &hpL_, &hpR_, &hpL2_, &hpR2_ }) b->highpass(mb, 0.7071, sr_);
            cMb_ = mb;
        }
        if (sr_ != cSr_) { dcHp_.highpass(16.0, 0.707, sr_); cSr_ = sr_; }
    }

    // sine -> rounded square
    inline float wave(float ph) const
    {
        const float s = fastSin01(ph);
        if (shape_ <= 0.001f) return s;
        const float sq = fastTanh(s * 6.0f);
        return s + shape_ * (sq - s);
    }

    static inline float fastSin01(float ph) { return std::sin(2.0f * kPi * ph); }

    static float safety(float x)
    {
        if (!std::isfinite(x)) return 0.0f;
        const float a = std::fabs(x), knee = 0.85f;
        if (a <= knee) return x;
        const float over = (a - knee) / (1.0f - knee);
        const float y = knee + (1.0f - knee) * (over / (1.0f + over));
        return x < 0 ? -y : y;
    }

    void addPrograms()
    {
        auto base = [this]() { std::vector<float> v((size_t)numParams()); for (int i = 0; i < numParams(); ++i) v[(size_t)i] = param(i).def; return v; };
        struct S { const char* name; std::vector<std::pair<int, float>> set; };
        const S presets[] = {
            { "Init", {} },
            { "Kick Weight",      { { pSub1, -2 }, { pFund, -8 }, { pDetectLo, 40 }, { pDetectHi, 120 }, { pAttack, 1.5f }, { pRelease, 90 }, { pTone, 110 }, { pSubMix, 65 } } },
            { "808 Deepener",     { { pSub1, 0 }, { pDetectLo, 30 }, { pDetectHi, 160 }, { pRelease, 220 }, { pGlide, 20 }, { pHarm, 20 }, { pTone, 130 }, { pSubMix, 60 } } },
            { "Bass Octave Down", { { pSub1, 0 }, { pDetectLo, 40 }, { pDetectHi, 300 }, { pRelease, 150 }, { pTone, 180 }, { pSubMix, 75 }, { pGlide, 12 } } },
            { "Two Octave Rumble",{ { pSub1, -3 }, { pSub2, -4 }, { pDetectLo, 50 }, { pDetectHi, 260 }, { pRelease, 300 }, { pTone, 120 }, { pSubMix, 70 } } },
            { "Hyperpop Sub Slam",{ { pSub1, 2 }, { pFund, -4 }, { pShape, 35 }, { pHarm, 45 }, { pAttack, 1 }, { pRelease, 110 }, { pTone, 220 }, { pLoBoost, 3 }, { pSubMix, 70 } } },
            { "Slushwave Floor",  { { pSub1, -4 }, { pSub2, -8 }, { pRelease, 600 }, { pAttack, 25 }, { pGlide, 40 }, { pTone, 90 }, { pSubMix, 55 }, { pLoBoost, 2 }, { pLoFreq, 60 } } },
            { "Vocal Chest",      { { pSub1, -8 }, { pDetectLo, 80 }, { pDetectHi, 400 }, { pRelease, 80 }, { pTone, 200 }, { pSubMix, 40 }, { pHarm, 15 } } },
            { "Small Speaker Sub",{ { pSub1, 0 }, { pHarm, 70 }, { pTone, 320 }, { pShape, 20 }, { pSubMix, 55 } } },
            { "Lo Boost Only",    { { pSubMix, 0 }, { pLoBoost, 6 }, { pLoFreq, 80 } } },
            { "Mono Club Low End",{ { pOutMode, 2 }, { pMonoBelow, 120 }, { pSub1, -2 }, { pSubMix, 60 } } },
            { "Sub Only (check)", { { pOutMode, 3 }, { pSub1, 0 }, { pSubMix, 100 } } },
        };
        for (const auto& p : presets)
        {
            auto v = base();
            for (const auto& kv : p.set) v[(size_t)kv.first] = kv.second;
            addProgram(p.name, v);
        }
    }

    double sr_ = 44100.0;
    Biquad det1_, det2_, det3_, det4_, tone1_, tone2_, dcHp_, shelfL_, shelfR_, xoL_, xoR_, xoL2_, xoR2_, hpL_, hpR_, hpL2_, hpR2_;
    double cLo_ = -1, cHi_ = -1, cTone_ = -1, cLb_ = -99, cLf_ = -1, cMb_ = -1, cSr_ = -1;
    float env_ = 0, gateGain_ = 0, level_ = 0;
    bool positive_ = false, haveLock_ = false, shelfOn_ = false;
    long since_ = 0;
    uint32_t count_ = 0;
    double period_ = 735.0, glide_ = 1.0;
    int mode_ = 0, lastNote_ = -1;
    std::atomic<int> holdNote_ { 0 };
    float outTarget_ = 1, outGain_ = 1, dry_ = 1, subMix_ = 0.7f, gSub1_ = 1, gSub2_ = 0, gFund_ = 0, shape_ = 0, harm_ = 0;
    float attCoef_ = 0.01f, relCoef_ = 0.001f, gateLin_ = 0.001f;
};

MPC_PLUGIN_ENTRY(Abyss)
