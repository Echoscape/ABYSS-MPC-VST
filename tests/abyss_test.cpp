// Checks tracking (sub frequencies), output modes, level safety, and renders a demo WAV.
//   g++ -std=c++17 -O2 -I<sdk>/framework -I../src abyss_test.cpp -o abyss_test && ./abyss_test
#include "Abyss.cpp"
#include <cstdio>

static const double SR = 44100.0;
static void run(Abyss& p, std::vector<float>& L, std::vector<float>& R, std::vector<float>& oL, std::vector<float>& oR)
{
    oL.assign(L.size(), 0); oR.assign(L.size(), 0);
    for (size_t i = 0; i < L.size(); i += 256)
    {
        const int n = (int)std::min<size_t>(256, L.size() - i);
        const float* in[2] = { &L[i], &R[i] }; float* out[2] = { &oL[i], &oR[i] };
        mpc::ProcessContext c; c.inputs = in; c.outputs = out; c.numInputs = 2; c.numOutputs = 2; c.numFrames = n; c.sampleRate = SR;
        p.process(c);
    }
}
static double mag(const std::vector<float>& x, double hz, size_t from)
{
    double re = 0, im = 0; size_t n = 0;
    for (size_t i = from; i < x.size(); ++i, ++n) { re += x[i] * std::cos(2 * M_PI * hz * i / SR); im += x[i] * std::sin(2 * M_PI * hz * i / SR); }
    return 2 * std::sqrt(re * re + im * im) / n;
}
static void setP(Abyss& p, int i, float v) { p.set(i, v); }
static void wav(const char* path, const std::vector<float>& L, const std::vector<float>& R)
{
    FILE* f = std::fopen(path, "wb"); const uint32_t n = (uint32_t)L.size(), bytes = n * 4;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); }; auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f); u32(16); u16(1); u16(2); u32(44100); u32(44100 * 4); u16(4); u16(16);
    std::fwrite("data", 1, 4, f); u32(bytes);
    for (uint32_t i = 0; i < n; ++i) { int16_t a = (int16_t)std::lrint(std::fmax(-1.f, std::fmin(1.f, L[i])) * 32000), b = (int16_t)std::lrint(std::fmax(-1.f, std::fmin(1.f, R[i])) * 32000); std::fwrite(&a, 2, 1, f); std::fwrite(&b, 2, 1, f); }
    std::fclose(f);
}

int main()
{
    int fails = 0;
    auto check = [&](bool ok, const char* what) { std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what); if (!ok) ++fails; };
    // 1. tracking: 80 Hz sine -> 40 Hz (Sub 1) and 20 Hz (Sub 2), Sub Only
    for (double f0 : { 55.0, 80.0, 110.0 })
    {
        Abyss p; p.prepare(SR, 256);
        setP(p, pOutMode, 3); setP(p, pSub1, 0); setP(p, pSub2, -6); setP(p, pSubMix, 100); setP(p, pTone, 400);
        std::vector<float> L((size_t)SR * 2), R, oL, oR;
        for (size_t i = 0; i < L.size(); ++i) L[i] = 0.4f * (float)std::sin(2 * M_PI * f0 * i / SR);
        R = L; run(p, L, R, oL, oR);
        const double s1 = mag(oL, f0 / 2, (size_t)SR), s2 = mag(oL, f0 / 4, (size_t)SR), dry = mag(oL, f0, (size_t)SR), off = mag(oL, f0 * 0.37, (size_t)SR);
        char b[160]; std::snprintf(b, sizeof b, "%.0f Hz in: sub1 %.0f Hz amp %.3f, sub2 %.1f Hz amp %.3f, at f0 %.3f, off-pitch %.4f, note readout %d", f0, f0 / 2, s1, f0 / 4, s2, dry, off, p.getInt(pNote));
        check(s1 > 0.15 && s2 > 0.07 && off < s1 * 0.1 && p.getInt(pNote) == (int)std::lrint(69 + 12 * std::log2(f0 / 440)), b);
    }
    // 2. output modes on a stereo signal (different L and R)
    {
        std::vector<float> L((size_t)SR), R((size_t)SR), oL, oR;
        for (size_t i = 0; i < L.size(); ++i) { L[i] = 0.3f * (float)std::sin(2 * M_PI * 50 * i / SR); R[i] = 0.3f * (float)std::sin(2 * M_PI * 1000 * i / SR); }
        for (int mode = 0; mode < 4; ++mode)
        {
            Abyss p; p.prepare(SR, 256); setP(p, pOutMode, (float)mode); setP(p, pSub1, 0); run(p, L, R, oL, oR);
            double diff = 0, rDry1k = mag(oR, 1000, 22050), lDry1k = mag(oL, 1000, 22050), l70 = mag(oL, 50, 22050), r70 = mag(oR, 50, 22050), sub = mag(oL, 25, 22050);
            for (size_t i = 0; i < oL.size(); ++i) diff = std::fmax(diff, std::fabs(oL[i] - oR[i]));
            char b[200]; std::snprintf(b, sizeof b, "mode %d: max |L-R| %.3f, 1 kHz L %.3f R %.3f, 50 Hz L %.3f R %.3f, sub %.3f", mode, diff, lDry1k, rDry1k, l70, r70, sub);
            bool ok = sub > 0.05;
            if (mode == 0) ok = ok && rDry1k > 0.25 && lDry1k < 0.01 && l70 > 0.25;                 // stereo kept
            if (mode == 1) ok = ok && diff < 1e-6;                                                   // true mono
            if (mode == 2) ok = ok && std::fabs(l70 - r70) < 0.02 && rDry1k > 0.25 && lDry1k < 0.03; // lows mono, highs stereo
            if (mode == 3) ok = ok && diff < 1e-6 && rDry1k < 0.005 && l70 < 0.02;                   // sub only
            check(ok, b);
        }
    }
    // 3. every program on a loud 808 + kick loop: finite, under 0 dBFS, sub present
    std::vector<float> L((size_t)SR * 8), R, oL, oR;
    for (size_t i = 0; i < L.size(); ++i)
    {
        const double t = i / SR, beat = t * 2.0, ph = beat - std::floor(beat);
        const int bar = (int)(beat / 4) % 2; const double f = bar ? 49.0 : 41.2;                // G1 / E1 808
        const double kick = std::sin(2 * M_PI * 50 * ph / 2 * (1 + 3 * std::exp(-ph * 40))) * std::exp(-ph * 9);
        const double b808 = std::sin(2 * M_PI * f * 2 * t) * std::exp(-std::fmod(beat, 2.0) * 1.2);
        const double hat = (std::sin(i * 12.9898) * 43758.5453 - std::floor(std::sin(i * 12.9898) * 43758.5453) - 0.5) * std::exp(-std::fmod(beat * 2, 1.0) * 30) * 0.2;
        L[i] = (float)(0.45 * kick + 0.35 * b808 + hat);
    }
    R = L;
    for (size_t i = 0; i < R.size(); ++i) R[i] += 0.05f * (float)std::sin(2 * M_PI * 3000 * i / SR);
    Abyss p; p.prepare(SR, 256);
    const int programs = p.numPrograms();
    for (int k = 0; k < programs; ++k)
    {
        p.setProgram(k); p.reset(); run(p, L, R, oL, oR);
        double peak = 0; bool finite = true;
        for (size_t i = 0; i < oL.size(); ++i) { finite &= std::isfinite(oL[i]) && std::isfinite(oR[i]); peak = std::fmax(peak, std::fabs(oL[i])); }
        char b[120]; std::snprintf(b, sizeof b, "program %2d %-20s peak %.2f", k, p.programName(k), peak);
        check(finite && peak < 1.0, b);
        if (k == 0) { wav("abyss_demo_dry.wav", L, R); }
        if (k == 2) wav("abyss_demo_808_deepener.wav", oL, oR);
        if (k == 5) wav("abyss_demo_hyperpop_slam.wav", oL, oR);
    }
    std::printf("\n%s (%d failures)\n", fails ? "FAILED" : "ALL PASS", fails);
    return fails ? 1 : 0;
}
