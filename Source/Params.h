#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <vector>

namespace rm
{
constexpr int kMaxSlots = 50, kMaxParams = 16, kNumLfos = 4, kNumMacros = 4;
constexpr int kNumSources = kNumLfos + kNumMacros;   // 0..3 LFO, 4..7 Macro
constexpr int kSub = 32;                             // bloque de control

enum Type { Distortion, Phaser, Filter, HyperDim, Flanger, Chorus, Disperser, Delay, Compressor, Reverb, EQ, kNumTypes };
enum class Kind { Lin, Log, Int, Choice };

struct Param
{
    juce::String name;
    Kind kind = Kind::Lin;
    float lo = 0, hi = 1, def = 0;
    juce::String unit;
    juce::StringArray choices;

    float map (float n) const
    {
        n = juce::jlimit (0.0f, 1.0f, n);
        if (kind == Kind::Log)    return lo * std::pow (hi / lo, n);
        if (kind == Kind::Int)    return std::round (lo + (hi - lo) * n);
        if (kind == Kind::Choice) return std::round (n * (float) (choices.size() - 1));
        return lo + (hi - lo) * n;
    }
    float unmap (float v) const
    {
        if (kind == Kind::Log)    return juce::jlimit (0.0f, 1.0f, std::log (v / lo) / std::log (hi / lo));
        if (kind == Kind::Choice) return choices.size() > 1 ? v / (float) (choices.size() - 1) : 0.0f;
        return juce::jlimit (0.0f, 1.0f, (v - lo) / (hi - lo));
    }
    juce::String text (float n) const
    {
        const float v = map (n);
        if (kind == Kind::Choice) return choices[(int) v];
        if (unit == "%")  return juce::String (juce::roundToInt (v * 100)) + "%";
        if (unit == "Hz" && v >= 1000) return juce::String (v / 1000, 2) + " kHz";
        return juce::String (v, std::abs (v) < 10 && kind != Kind::Int ? 2 : (std::abs (v) < 100 && kind != Kind::Int ? 1 : 0))
               + (unit.isEmpty() ? "" : " " + unit);
    }
};

inline bool usesDelayLines (int t) { return t == Filter || t == HyperDim || t == Flanger || t == Chorus || t == Delay || t == Reverb; }

struct FxInfo { const char* name; juce::uint32 colour; std::vector<Param> params; };

inline const juce::StringArray& divisionNames()
{
    static const juce::StringArray d { "4/1","2/1","1/1","1/2","1/4.","1/2T","1/4","1/8.","1/4T","1/8","1/16.","1/8T","1/16","1/32" };
    return d;
}
inline float divisionBeats (float n)
{
    static constexpr float b[] { 16, 8, 4, 2, 1.5f, 4.f / 3, 1, .75f, 2.f / 3, .5f, .375f, 1.f / 3, .25f, .125f };
    return b[juce::jlimit (0, 13, juce::roundToInt (n * 13))];
}

inline const std::array<FxInfo, kNumTypes>& fxInfo()
{
    using K = Kind; using S = juce::StringArray;
    auto pct  = [] (const char* n, float d)                  { return Param { n, K::Lin, 0, 1, d, "%", {} }; };
    auto bip  = [] (const char* n, float d)                  { return Param { n, K::Lin, -1, 1, d, "%", {} }; };
    auto lg   = [] (const char* n, float a, float b, float d, const char* u) { return Param { n, K::Log, a, b, d, u, {} }; };
    auto ln   = [] (const char* n, float a, float b, float d, const char* u) { return Param { n, K::Lin, a, b, d, u, {} }; };
    auto ch   = [] (const char* n, S c, int d)               { return Param { n, K::Choice, 0, 1, (float) d, "", c }; };
    auto rate = [&] (float d)                                { return lg ("Rate", 0.02f, 20, d, "Hz"); };
    auto sync = [&]                                          { return ch ("Sync", S { "Hz", "BPM" }, 0); };
    const S shapes { "Low Shelf", "Peak", "High Shelf", "Low Cut", "High Cut" };

    static const std::array<FxInfo, kNumTypes> info {{
        { "DISTORTION", 0xffe8924a, {
            ch ("Type", S { "Soft Clip","Hard Clip","Diode 1","Diode 2","Rectify","Half Rectify","Wavefolder","Sine Fold","Foldback","Chebyshev",
                            "Bitcrush","Downsample","Tape Sat","Tube","Overdrive","Fuzz","Asym","Sine Shaper","Exponential","Zero Square" }, 0),
            ch ("Filter", S { "OFF", "PRE", "POST" }, 0), lg ("F Freq", 20, 20000, 2000, "Hz"), lg ("F Q", 0.3f, 8, 0.7f, ""),
            pct ("Drive", 0.3f), pct ("Mix", 1) } },
        { "PHASER", 0xff6cc98a, { sync(), rate (0.4f), pct ("Depth", 0.7f), lg ("Freq", 50, 8000, 600, "Hz"), bip ("Feed", 0.4f),
            ln ("Phase", 0, 180, 90, "deg"), pct ("Mix", 0.5f) } },
        { "FILTER", 0xff45b4c9, {
            ch ("Type", S { "MG Low 6","MG Low 12","MG Low 18","MG Low 24","Low 12","Low 24","High 6","High 12","High 18","High 24",
                            "Band 12","Band 24","Notch 12","Notch 24","Peak","Comb +","Comb -","Formant I","Formant II","Ring Mod",
                            "Allpass","Allpass x4","French LP","German LP","Low Shelf","High Shelf" }, 3),
            lg ("Cutoff", 20, 20000, 1200, "Hz"), pct ("Res", 0.25f), pct ("Drive", 0), pct ("Var", 0.5f), pct ("Mix", 1) } },
        { "HYPER / DIM", 0xff8f86e0, { rate (0.6f), pct ("Detune", 0.4f), Param { "Unison", K::Int, 1, 7, 4, "", {} }, pct ("Hyper Mix", 0.5f),
            pct ("Size", 0.4f), pct ("Dim Mix", 0.3f) } },
        { "FLANGER", 0xffc77ad1, { sync(), rate (0.25f), pct ("Depth", 0.7f), bip ("Feed", 0.5f), ln ("Phase", 0, 180, 90, "deg"), pct ("Mix", 0.5f) } },
        { "CHORUS", 0xff4fc4b0, { sync(), rate (0.5f), lg ("Delay 1", 1, 30, 7, "ms"), lg ("Delay 2", 1, 30, 12, "ms"), pct ("Depth", 0.4f),
            bip ("Feed", 0.1f), lg ("LPF", 200, 20000, 9000, "Hz"), pct ("Mix", 0.5f), pct ("Duck Amt", 0), lg ("Duck Rel", 20, 1000, 200, "ms") } },
        { "DISPERSER", 0xffe36d6d, { lg ("Freq", 30, 12000, 300, "Hz"), Param { "Amount", K::Lin, 0, 64, 24, "", {} }, lg ("Pinch", 0.2f, 12, 1.5f, ""),
            pct ("Spread", 0), pct ("Mix", 1) } },
        { "DELAY", 0xffa57ae0, { ch ("Mode", S { "Normal", "Ping-Pong", "Tap -> Delay" }, 0), ch ("Time", S { "ms", "BPM" }, 1),
            ch ("Link", S { "Unlinked", "Linked" }, 0), pct ("Left", 6.f / 13), pct ("Right", 9.f / 13), pct ("Feedback", 0.4f),
            lg ("Freq", 80, 12000, 1500, "Hz"), lg ("Q", 0.2f, 6, 0.5f, ""), pct ("Mix", 0.3f), pct ("Duck Amt", 0),
            lg ("Duck Rel", 20, 1000, 200, "ms") } },
        { "COMPRESSOR", 0xffdcbc4a, { ch ("Mode", S { "MULTIBAND (OTT)", "NORMAL", "VINTAGE FET", "GLUE BUS" }, 0),
            ln ("Thresh", -60, 0, -24, "dB"), lg ("Ratio", 1, 20, 4, ""), lg ("Attack", 0.1f, 200, 10, "ms"), lg ("Release", 10, 1000, 120, "ms"),
            ln ("Gain", -12, 24, 0, "dB"), pct ("Mix", 1), ln ("Low", -12, 12, 0, "dB"), ln ("Mid", -12, 12, 0, "dB"), ln ("High", -12, 12, 0, "dB") } },
        { "REVERB", 0xffb9c24e, { ch ("Mode", S { "Hall", "Plate" }, 0), pct ("Size", 0.6f), lg ("Decay", 0.2f, 20, 2.5f, "s"),
            lg ("Low Cut", 20, 1000, 120, "Hz"), lg ("Damp", 1000, 18000, 6000, "Hz"), lg ("Spin", 0.05f, 5, 0.5f, "Hz"),
            pct ("Spin Depth", 0.2f), pct ("Width", 1), pct ("Mix", 0.25f), pct ("Duck Amt", 0), lg ("Duck Rel", 20, 1000, 250, "ms") } },
        { "EQ", 0xff5b93e0, {
            ch ("Low Shape", shapes, 0),  lg ("L Freq", 20, 20000, 120, "Hz"),  lg ("L Q", 0.2f, 10, 0.7f, ""), ln ("L Gain", -18, 18, 0, "dB"),
            ch ("Mid Shape", shapes, 1),  lg ("M Freq", 20, 20000, 1000, "Hz"), lg ("M Q", 0.2f, 10, 1.0f, ""), ln ("M Gain", -18, 18, 0, "dB"),
            ch ("High Shape", shapes, 2), lg ("H Freq", 20, 20000, 5000, "Hz"), lg ("H Q", 0.2f, 10, 0.7f, ""), ln ("H Gain", -18, 18, 0, "dB") } },
    }};
    return info;
}
inline float defaultNorm (int type, int p) { auto& q = fxInfo()[(size_t) type].params[(size_t) p]; return q.unmap (q.def); }
}
