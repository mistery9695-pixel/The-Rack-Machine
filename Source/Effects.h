#pragma once
#include <juce_dsp/juce_dsp.h>
#include "Params.h"

namespace rm
{
constexpr float kPi = juce::MathConstants<float>::pi;

struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void reset() { z1 = z2 = 0; }
    inline float tick (float x)
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    // shape: 0 low shelf, 1 peak, 2 high shelf, 3 low cut, 4 high cut, 5 bandpass, 6 allpass
    void set (int shape, double sr, float f, float q, float gainDb)
    {
        const float w = 2 * kPi * juce::jlimit (10.0f, (float) sr * 0.47f, f) / (float) sr;
        const float c = std::cos (w), s = std::sin (w), al = s / (2 * juce::jmax (0.05f, q));
        const float A = std::pow (10.0f, gainDb / 40.0f), k = 2 * std::sqrt (A) * al;
        float n0, n1, n2, d0, d1, d2;
        switch (shape)
        {
            case 0:  n0 = A*((A+1)-(A-1)*c+k); n1 = 2*A*((A-1)-(A+1)*c); n2 = A*((A+1)-(A-1)*c-k);
                     d0 = (A+1)+(A-1)*c+k; d1 = -2*((A-1)+(A+1)*c); d2 = (A+1)+(A-1)*c-k; break;
            case 1:  n0 = 1+al*A; n1 = -2*c; n2 = 1-al*A; d0 = 1+al/A; d1 = -2*c; d2 = 1-al/A; break;
            case 2:  n0 = A*((A+1)+(A-1)*c+k); n1 = -2*A*((A-1)+(A+1)*c); n2 = A*((A+1)+(A-1)*c-k);
                     d0 = (A+1)-(A-1)*c+k; d1 = 2*((A-1)-(A+1)*c); d2 = (A+1)-(A-1)*c-k; break;
            case 3:  n0 = (1+c)/2; n1 = -(1+c); n2 = n0; d0 = 1+al; d1 = -2*c; d2 = 1-al; break;
            case 4:  n0 = (1-c)/2; n1 = 1-c;    n2 = n0; d0 = 1+al; d1 = -2*c; d2 = 1-al; break;
            case 5:  n0 = al; n1 = 0; n2 = -al; d0 = 1+al; d1 = -2*c; d2 = 1-al; break;
            default: n0 = 1-al; n1 = -2*c; n2 = 1+al; d0 = 1+al; d1 = -2*c; d2 = 1-al; break;
        }
        b0 = n0/d0; b1 = n1/d0; b2 = n2/d0; a1 = d1/d0; a2 = d2/d0;
    }
};

// Filtro de estado variable TPT (estable al modular)
struct Svf
{
    float s1 = 0, s2 = 0, g = 0.1f, R = 1, h = 1, lp = 0, bp = 0, hp = 0;
    void reset() { s1 = s2 = 0; }
    void set (double sr, float f, float q)
    {
        g = std::tan (kPi * juce::jlimit (10.0f, (float) sr * 0.47f, f) / (float) sr);
        R = 1.0f / (2.0f * juce::jmax (0.1f, q));
        h = 1.0f / (1.0f + 2 * R * g + g * g);
    }
    inline void tick (float x)
    {
        hp = (x - (2 * R + g) * s1 - s2) * h;
        bp = g * hp + s1; s1 = g * hp + bp;
        lp = g * bp + s2; s2 = g * bp + lp;
    }
};

inline float fold (float x) { const float t = (x + 1) * 0.25f; return 4 * std::abs (t - std::floor (t + 0.5f)) - 1; }

// Curva estática de cada algoritmo (también alimenta el visualizador)
inline float shapeSample (int type, float x, float drive)
{
    const float g = 1 + drive * drive * 30;
    const float u = x * g;
    switch (type)
    {
        case 0:  return std::tanh (u);
        case 1:  return juce::jlimit (-1.0f, 1.0f, u);
        case 2:  return u > 0 ? 1 - std::exp (-u) : -0.6f * (1 - std::exp (u * 1.6f));
        case 3:  return (u > 0 ? 1 : -1) * (1 - std::exp (-std::pow (std::abs (u), 1.7f)));
        case 4:  return std::tanh (std::abs (u));
        case 5:  return std::tanh (juce::jmax (0.0f, u));
        case 6:  return fold (u);
        case 7:  return std::sin (u * kPi * 0.75f);
        case 8:  return std::abs (u) <= 1 ? u : fold (u) * 0.8f;
        case 9:  { const float c = juce::jlimit (-1.0f, 1.0f, x * (1 + drive * 3)); return juce::jlimit (-1.0f, 1.0f, (4*c*c*c - 3*c) * drive + c * (1 - drive)); }
        case 10: { const float steps = std::pow (2.0f, 9 - drive * 8); return std::round (juce::jlimit (-1.0f, 1.0f, x) * steps) / steps; }
        case 11: return juce::jlimit (-1.0f, 1.0f, x);          // el hold se hace fuera
        case 12: return (2 / kPi) * std::atan (u * 0.9f);
        case 13: return std::tanh (u + 0.3f) - std::tanh (0.3f);
        case 14: return u / (1 + std::abs (u));
        case 15: return juce::jlimit (-0.8f, 1.0f, (u > 0 ? 1.0f : -1.0f) * (1 - std::exp (-std::abs (u) * 3)));
        case 16: return u > 0 ? std::tanh (u) : std::tanh (u * 0.35f);
        case 17: return std::sin (juce::jlimit (-1.0f, 1.0f, u * 0.5f) * kPi * 0.5f);
        case 18: return (u > 0 ? 1 : -1) * (std::pow (2.0f, juce::jmin (1.0f, std::abs (u))) - 1);
        default: { const float c = juce::jlimit (-1.0f, 1.0f, u); return std::abs (c) < drive * 0.15f ? 0.0f : c * std::abs (c); }
    }
}

// Estado de un slot. Un mismo slot sirve para cualquier efecto: nada se reserva en el hilo de audio.
struct FxSlot
{
    static constexpr int kLines = 3;
    std::vector<float> mem;
    int len = 0, w = 0;
    double sr = 44100;
    Biquad bq[2][8];
    float apz[2][65][2] {};
    Svf svf[2][8];
    float z[2][16] {};
    float phase = 0, env = 0, env2 = 0, hold[2] {}, holdCount = 0, dt[3] {}, mixZ = -1;
    juce::dsp::LinkwitzRileyFilter<float> xLo, xHi, apHi;
    juce::dsp::Oversampling<float> os { 2, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, false };
    float bandEnv[3] {};

    void prepare (double rate)
    {
        sr = rate;
        len = (int) (sr * 2.1) + 8;
        mem.assign ((size_t) len * kLines, 0.0f);
        os.initProcessing ((size_t) kSub);
        const juce::dsp::ProcessSpec spec { sr, (juce::uint32) kSub, 2 };
        for (auto* f : { &xLo, &xHi, &apHi }) f->prepare (spec);
        xLo.setCutoffFrequency (120); xHi.setCutoffFrequency (2500); apHi.setCutoffFrequency (2500);
        apHi.setType (juce::dsp::LinkwitzRileyFilterType::allpass);
        reset();
    }
    // clearMem: solo hace falta para los efectos con líneas de retardo (evita borrar MB en el hilo de audio)
    void reset (bool clearMem = true)
    {
        if (clearMem) std::fill (mem.begin(), mem.end(), 0.0f);
        w = 0;
        for (auto& c : bq) for (auto& f : c) f.reset();
        for (auto& c : svf) for (auto& f : c) f.reset();
        std::fill (&apz[0][0][0], &apz[0][0][0] + 2 * 65 * 2, 0.0f);
        std::fill (&z[0][0], &z[0][0] + 32, 0.0f);
        phase = env = env2 = holdCount = hold[0] = hold[1] = 0;
        dt[0] = dt[1] = dt[2] = -1; mixZ = -1;
        std::fill (std::begin (dpos), std::end (dpos), 0); std::fill (std::begin (fpos), std::end (fpos), 0);
        bandEnv[0] = bandEnv[1] = bandEnv[2] = 0;
        os.reset(); xLo.reset(); xHi.reset(); apHi.reset();
    }

    float* line (int i) { return mem.data() + (size_t) i * (size_t) len; }
    float read (const float* d, float delay) const
    {
        float p = (float) w - juce::jlimit (1.0f, (float) len - 3, delay);
        if (p < 0) p += (float) len;
        int i = (int) p; const float f = p - (float) i;
        if (i >= len) i -= len;
        const int j = i + 1 < len ? i + 1 : 0;
        return d[i] + f * (d[j] - d[i]);
    }
    void advance() { if (++w >= len) w = 0; }
    float coef (float ms) const { return std::exp (-1.0f / (0.001f * ms * (float) sr)); }

    float lfoStep (bool bpmSync, float rateNorm, float rateHz, double bpm, int n)
    {
        const float hz = bpmSync ? (float) (bpm / 60.0) / divisionBeats (rateNorm) : rateHz;
        const float p = phase;
        phase += hz * (float) n / (float) sr;
        phase -= std::floor (phase);
        return p;
    }

    // L/R in-place, n <= kSub. v = valores reales, nv = normalizados (ya modulados)
    void process (int type, float* L, float* R, int n, const float* v, const float* nv, double bpm)
    {
        float dry[2][kSub];
        std::copy (L, L + n, dry[0]); std::copy (R, R + n, dry[1]);
        float* io[2] { L, R };
        float mix = 1, duckAmt = 0, duckRel = 200;

        switch (type)
        {
        case Distortion:
        {
            const int algo = (int) v[0], fm = (int) v[1];
            const float drive = v[4];
            juce::dsp::AudioBlock<float> block (io, 2, (size_t) n);
            auto up = os.processSamplesUp (block);
            const double osr = sr * 4;
            for (int c = 0; c < 2; ++c) svf[c][0].set (osr, v[2], v[3]);
            const float holdLen = 4.0f * (1 + drive * drive * 40);
            const float comp = algo == 10 || algo == 11 ? 1.0f : 1.0f / (1 + drive * 0.6f);
            const float target = v[5], start = mixZ < 0 ? target : mixZ;
            const int m = (int) up.getNumSamples();
            float hc = holdCount;
            for (int c = 0; c < 2; ++c)
            {
                auto* d = up.getChannelPointer ((size_t) c);
                hc = holdCount;
                for (int i = 0; i < m; ++i)
                {
                    const float in = d[i];
                    float x = in;
                    if (fm == 1) { svf[c][0].tick (x); x = svf[c][0].lp; }
                    if (algo == 11) { if (hc <= 0) { hold[c] = x; hc += holdLen; } hc -= 1; x = hold[c]; }
                    float y = shapeSample (algo, x, drive) * comp;
                    if (fm == 2) { svf[c][0].tick (y); y = svf[c][0].lp; }
                    const float dc = y - z[c][0] + 0.9995f * z[c][1];          // bloqueo de DC
                    z[c][0] = y; z[c][1] = dc;
                    const float k = start + (target - start) * (float) (i + 1) / (float) m;
                    d[i] = in + k * (dc - in);                                 // mezcla en fase dentro del oversampling
                }
            }
            holdCount = hc; mixZ = target;
            os.processSamplesDown (block);
            return;
        }
        case Phaser:
        {
            const float p = lfoStep (v[0] > 0.5f, nv[1], v[1], bpm, n);
            for (int c = 0; c < 2; ++c)
            {
                const float m = std::sin (2 * kPi * (p + (float) c * v[5] / 360.0f));
                const float f = juce::jlimit (20.0f, (float) sr * 0.45f, v[3] * std::pow (2.0f, m * v[2] * 2.5f));
                const float t = std::tan (kPi * f / (float) sr), a = (t - 1) / (t + 1);
                const float target = a, start = dt[c] < -0.999f ? a : dt[c];
                for (int i = 0; i < n; ++i)
                {
                    const float k = start + (target - start) * (float) (i + 1) / (float) n;
                    float x = io[c][i] + z[c][8] * v[4] * 0.9f;
                    for (int s = 0; s < 6; ++s) { const float y = k * x + z[c][s]; z[c][s] = x - k * y; x = y; }
                    z[c][8] = x; io[c][i] = x;
                }
                dt[c] = a;
            }
            mix = v[6];
            break;
        }
        case Filter: processFilter (io, n, v); mix = v[5]; break;
        case HyperDim:
        {
            const int voices = (int) v[2];
            const float p = lfoStep (false, 0, v[0], bpm, n), dp = v[0] / (float) sr, ms = (float) sr * 0.001f;
            for (int i = 0; i < n; ++i)
            {
                line (0)[w] = L[i]; line (1)[w] = R[i];
                float out[2] {};
                for (int c = 0; c < 2; ++c)
                {
                    float sum = 0;
                    for (int u = 0; u < voices; ++u)
                    {
                        const float ph = p + dp * (float) i + (float) u / (float) voices + (float) c * 0.25f;
                        const float d = (8 + (float) u * 1.7f + std::sin (2 * kPi * ph) * v[1] * 5) * ms;
                        sum += read (line (c), d);
                    }
                    out[c] = io[c][i] + v[3] * (sum / std::sqrt ((float) voices) - io[c][i]);
                }
                const float d1 = (5 + v[4] * 25) * ms, d2 = (7 + v[4] * 31) * ms;
                const float wl = read (line (0), d1) - read (line (1), d2), wr = read (line (1), d1 * 1.13f) - read (line (0), d2 * 0.91f);
                L[i] = out[0] + v[5] * wl * 0.6f; R[i] = out[1] + v[5] * wr * 0.6f;
                advance();
            }
            return;
        }
        case Flanger:
        case Chorus:
        {
            const bool fl = type == Flanger;
            const float p = lfoStep (v[0] > 0.5f, nv[1], v[1], bpm, n), ms = (float) sr * 0.001f;
            const float depth = fl ? v[2] : v[4], feed = (fl ? v[3] : v[5]) * 0.92f;
            const float lpA = fl ? 1.0f : 1 - std::exp (-2 * kPi * juce::jmin (v[6], (float) sr * 0.45f) / (float) sr);
            float target[2][2];
            for (int c = 0; c < 2; ++c)
                for (int t = 0; t < 2; ++t)
                {
                    const float off = fl ? (float) c * v[4] / 360.0f : (float) c * 0.25f + (float) t * 0.5f;
                    const float m = std::sin (2 * kPi * (p + off));
                    target[c][t] = (fl ? 0.2f + depth * 4.0f * (1 + m) : v[2 + t] + depth * juce::jmin (v[2 + t] * 0.8f, 6.0f) * m) * ms;
                }
            for (int c = 0; c < 2; ++c)
            {
                const float s0 = z[c][4] > 0 ? z[c][4] : target[c][0], s1 = z[c][5] > 0 ? z[c][5] : target[c][1];
                const int saved = w;
                for (int i = 0; i < n; ++i)
                {
                    const float a = (float) (i + 1) / (float) n;
                    float y = read (line (c), s0 + (target[c][0] - s0) * a);
                    if (! fl) y = 0.5f * (y + read (line (c), s1 + (target[c][1] - s1) * a));
                    z[c][0] += lpA * (y - z[c][0]);
                    line (c)[w] = io[c][i] + z[c][0] * feed;
                    io[c][i] = z[c][0];
                    advance();
                }
                z[c][4] = target[c][0]; z[c][5] = target[c][1];
                if (c == 0) w = saved;
            }
            mix = fl ? v[5] : v[7];
            if (! fl) { duckAmt = v[8]; duckRel = v[9]; }
            break;
        }
        case Disperser:
        {
            const float amt = juce::jlimit (0.0f, 63.999f, v[1]);
            const int whole = (int) amt; const float frac = amt - (float) whole;
            // 8 grupos de coeficientes repartidos según Spread
            for (int g = 0; g < 8; ++g)
            {
                const float f = v[0] * std::pow (2.0f, v[3] * ((float) g - 3.5f) * 0.6f);
                bq[0][g].set (6, sr, f, v[2], 0);
            }
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i)
                {
                    float x = io[c][i], atWhole = x;
                    for (int s = 0; s <= whole; ++s)
                    {
                        if (s == whole) atWhole = x;
                        const Biquad& k = bq[0][s & 7];
                        auto* st = apz[c][s];
                        const float y = k.b0 * x + st[0];
                        st[0] = k.b1 * x - k.a1 * y + st[1];
                        st[1] = k.b2 * x - k.a2 * y;
                        x = y;
                    }
                    io[c][i] = atWhole + frac * (x - atWhole);
                }
            mix = v[4];
            break;
        }
        case Delay:
        {
            const int mode = (int) v[0];
            const bool synced = v[1] > 0.5f, linked = v[2] > 0.5f;
            auto time = [&] (float norm)
            {
                const float sec = synced ? divisionBeats (norm) * 60.0f / (float) bpm : std::pow (2000.0f, norm) * 0.001f;
                return juce::jlimit (1.0f, (float) len - 4, sec * (float) sr);
            };
            const float tl = time (nv[3]), tr = linked ? tl : time (nv[4]), fb = v[5] * 0.98f;
            for (int c = 0; c < 2; ++c) svf[c][0].set (sr, v[6], v[7]);
            const float glide = 1 - coef (60);
            if (dt[0] < 0) { dt[0] = tl; dt[1] = tr; }
            for (int i = 0; i < n; ++i)
            {
                dt[0] += glide * (tl - dt[0]); dt[1] += glide * (tr - dt[1]);
                float yl = read (line (0), dt[0]), yr = read (line (1), dt[1]), tap = 0;
                svf[0][0].tick (yl); yl = svf[0][0].bp * 2 * svf[0][0].R;
                svf[1][0].tick (yr); yr = svf[1][0].bp * 2 * svf[1][0].R;
                const float mono = 0.5f * (L[i] + R[i]);
                if (mode == 1)      { line (0)[w] = mono + yr * fb; line (1)[w] = yl * fb; }
                else if (mode == 2) { line (2)[w] = mono; tap = read (line (2), dt[0]);
                                      line (0)[w] = tap + yl * fb; line (1)[w] = tap + yr * fb; }
                else                { line (0)[w] = L[i] + yl * fb; line (1)[w] = R[i] + yr * fb; }
                L[i] = yl + tap * 0.8f; R[i] = yr;
                advance();
            }
            mix = v[8]; duckAmt = v[9]; duckRel = v[10];
            break;
        }
        case Compressor: processComp (io, n, v); return;
        case Reverb:
        {
            processReverb (io, n, v);
            mix = v[8]; duckAmt = v[9]; duckRel = v[10];
            break;
        }
        case EQ:
        {
            for (int c = 0; c < 2; ++c)
                for (int b = 0; b < 3; ++b)
                {
                    const int shape = (int) v[b * 4];
                    bq[c][b].set (shape, sr, v[b * 4 + 1], v[b * 4 + 2], v[b * 4 + 3]);
                    for (int i = 0; i < n; ++i) io[c][i] = bq[c][b].tick (io[c][i]);
                }
            return;
        }
        default: return;
        }

        const float start = mixZ < 0 ? mix : mixZ;
        const float att = coef (5), rel = coef (duckRel);
        for (int i = 0; i < n; ++i)
        {
            const float in = juce::jmax (std::abs (dry[0][i]), std::abs (dry[1][i]));
            env2 = in + (in > env2 ? att : rel) * (env2 - in);
            const float duck = 1 - duckAmt * juce::jmin (1.0f, env2 * 4);
            const float k = start + (mix - start) * (float) (i + 1) / (float) n;
            L[i] = (dry[0][i] * (1 - k) + L[i] * k * duck);
            R[i] = (dry[1][i] * (1 - k) + R[i] * k * duck);
        }
        mixZ = mix;
    }

    void processFilter (float** io, int n, const float* v)
    {
        const int t = (int) v[0];
        const float fc = juce::jmin (v[1], (float) sr * 0.45f), res = v[2], var = v[4];
        const float pre = 1 + v[3] * 8, post = 1 / std::sqrt (pre);
        const float q = 0.707f + res * res * 14;
        const float ladderG = 1 - std::exp (-2 * kPi * fc / (float) sr);
        static constexpr float vowels[5][3] { {800,1150,2900}, {400,1600,2700}, {350,1700,2700}, {450,800,2830}, {325,700,2530} };

        for (int c = 0; c < 2; ++c)
        {
            auto* s = svf[c];
            if (t == 17 || t == 18)
            {
                const float pos = juce::jlimit (0.0f, 3.999f, var * 4);
                const int a = (int) pos; const float f = pos - (float) a;
                const float shift = std::pow (2.0f, std::log2 (fc / 1000.0f) * 0.35f) * (t == 18 ? 1.25f : 1.0f);
                for (int k = 0; k < 3; ++k) s[k].set (sr, (vowels[a][k] + f * (vowels[a + 1][k] - vowels[a][k])) * shift, 5 + res * 20);
            }
            else if (t == 21) for (int k = 0; k < 4; ++k) s[k].set (sr, fc * std::pow (2.0f, (float) (k - 1) * var), 0.5f + res * 6);
            else { s[0].set (sr, fc, q); s[1].set (sr, fc, t == 9 || t == 5 || t == 11 || t == 13 ? 0.707f : q); }
            if (t >= 24) bq[c][0].set (t == 24 ? 0 : 2, sr, fc, 0.5f + res * 3, (var - 0.5f) * 36);
            float ph = z[c][10];

            for (int i = 0; i < n; ++i)
            {
                float x = io[c][i] * pre;
                if (v[3] > 0.001f) x = std::tanh (x);
                float y = x;
                if (t <= 3)          // ladder tipo MG
                {
                    float u = std::tanh (x * (1 + res * 1.5f) - res * 4.0f * z[c][3]);
                    for (int k = 0; k < 4; ++k) { z[c][k] += ladderG * (u - z[c][k]); u = z[c][k]; }
                    y = z[c][t];
                }
                else if (t == 15 || t == 16)   // comb
                {
                    const float d = (float) sr / juce::jmax (20.0f, fc);
                    const float fb = (t == 15 ? 1.0f : -1.0f) * (0.3f + res * 0.68f);
                    float rp = (float) z[c][11] - juce::jlimit (1.0f, (float) len - 3, d);
                    if (rp < 0) rp += (float) len;
                    const int a = (int) rp % len; const float f = rp - std::floor (rp);
                    const float del = line (c)[a] + f * (line (c)[(a + 1) % len] - line (c)[a]);
                    z[c][9] += (0.05f + 0.95f * var) * (del - z[c][9]);
                    y = x + fb * z[c][9];
                    line (c)[(int) z[c][11]] = y;
                    z[c][11] = (float) (((int) z[c][11] + 1) % len);
                    y *= 0.6f;
                }
                else if (t == 17 || t == 18)
                {
                    y = 0;
                    for (int k = 0; k < 3; ++k) { s[k].tick (x); y += s[k].bp * 2 * s[k].R * (k == 0 ? 2.0f : k == 1 ? 1.4f : 0.8f); }
                }
                else if (t == 19)    // ring mod: Cutoff = portadora, Res = profundidad, Var = forma
                {
                    ph += fc / (float) sr; ph -= std::floor (ph);
                    const float sine = std::sin (2 * kPi * ph);
                    const float car = sine + var * ((sine >= 0 ? 1.0f : -1.0f) - sine);
                    y = x * (1 - (0.25f + 0.75f * res) * (1 - car));
                }
                else if (t == 21) { for (int k = 0; k < 4; ++k) { s[k].tick (y); y = y - 4 * s[k].R * s[k].bp; } }
                else if (t == 22 || t == 23)   // French / German: resonancia saturada
                {
                    s[0].tick (t == 23 ? std::tanh (x * (1 + var * 4)) : x);
                    s[0].s1 = std::tanh (s[0].s1 * (1 + var * 0.3f));
                    s[1].tick (s[0].lp); y = s[1].lp / (1 + res * 2);
                }
                else if (t >= 24) y = bq[c][0].tick (x);
                else
                {
                    s[0].tick (x);
                    switch (t)
                    {
                        case 4:  y = s[0].lp; break;
                        case 5:  s[1].tick (s[0].lp); y = s[1].lp; break;
                        case 6:  z[c][0] += ladderG * (x - z[c][0]); y = x - z[c][0]; break;
                        case 7:  y = s[0].hp; break;
                        case 8:  z[c][0] += ladderG * (s[0].hp - z[c][0]); y = s[0].hp - z[c][0]; break;
                        case 9:  s[1].tick (s[0].hp); y = s[1].hp; break;
                        case 10: y = s[0].bp * 2 * s[0].R; break;
                        case 11: s[1].tick (s[0].bp * 2 * s[0].R); y = s[1].bp * 2 * s[1].R; break;
                        case 12: y = s[0].lp + s[0].hp; break;
                        case 13: s[1].tick (s[0].lp + s[0].hp); y = s[1].lp + s[1].hp; break;
                        case 14: y = x + s[0].bp * res * 3 * 2 * s[0].R; break;
                        default: y = x - 4 * s[0].R * s[0].bp; break;
                    }
                }
                io[c][i] = y * post;
            }
            z[c][10] = ph;
        }
    }

    void processComp (float** io, int n, const float* v)
    {
        const int mode = (int) v[0];
        const float th = v[1], ratio = v[2], mix = v[6];
        const float gain = juce::Decibels::decibelsToGain (v[5]);
        const float att = coef (mode == 2 ? v[3] * 0.1f : v[3]), rel = coef (mode == 2 ? v[4] * 0.5f : v[4]);
        const float slope = 1 - 1 / ratio;
        const float start = mixZ < 0 ? mix : mixZ;
        const float bandGain[3] { juce::Decibels::decibelsToGain (v[7]), juce::Decibels::decibelsToGain (v[8]), juce::Decibels::decibelsToGain (v[9]) };

        for (int i = 0; i < n; ++i)
        {
            const float k = start + (mix - start) * (float) (i + 1) / (float) n;
            if (mode == 0)
            {
                float band[3][2], det[3] {};
                for (int c = 0; c < 2; ++c)
                {
                    float lo, rest, mid, hi;
                    xLo.processSample (c, io[c][i], lo, rest);
                    xHi.processSample (c, rest, mid, hi);
                    band[0][c] = apHi.processSample (c, lo); band[1][c] = mid; band[2][c] = hi;
                    for (int b = 0; b < 3; ++b) det[b] = juce::jmax (det[b], std::abs (band[b][c]));
                }
                float wet[2] {}, dry[2] {};
                for (int b = 0; b < 3; ++b)
                {
                    bandEnv[b] = det[b] + (det[b] > bandEnv[b] ? att : rel) * (bandEnv[b] - det[b]);
                    const float db = juce::Decibels::gainToDecibels (bandEnv[b], -90.0f);
                    float g = db > th ? -(db - th) * slope                          // compresión descendente
                                      : juce::jmin (18.0f, (th - 6 - db) * slope * 0.6f);   // ascendente
                    if (db < th) g = juce::jmax (0.0f, g);
                    if (db < -65) g *= juce::jmax (0.0f, (db + 80) / 15);           // no levanta el silencio
                    const float lin = juce::Decibels::decibelsToGain (g) * bandGain[b];
                    for (int c = 0; c < 2; ++c) { wet[c] += band[b][c] * lin; dry[c] += band[b][c]; }
                }
                for (int c = 0; c < 2; ++c) io[c][i] = dry[c] + k * (wet[c] * gain - dry[c]);
            }
            else
            {
                const float dl = io[0][i], dr = io[1][i];
                float det = juce::jmax (std::abs (dl), std::abs (dr));
                if (mode == 2) det *= bandEnv[1] > 0 ? juce::jmax (0.3f, bandEnv[1]) : 1.0f;     // realimentado (FET)
                if (mode == 3) det *= det;                                                        // RMS (Glue)
                const float autoRel = mode == 3 && env2 > env * 0.5f ? std::pow (rel, 0.25f) : rel;   // auto-release
                env = det + (det > env ? att : autoRel) * (env - det);
                env2 = env + 0.9999f * (env2 - env);
                const float db = juce::Decibels::gainToDecibels (mode == 3 ? std::sqrt (env) : env, -90.0f);
                const float knee = mode == 3 ? 8.0f : mode == 1 ? 2.0f : 0.5f, over = db - th;
                const float red = over >= knee / 2 ? over * slope
                                : over > -knee / 2 ? slope * (over + knee / 2) * (over + knee / 2) / (2 * knee) : 0.0f;
                const float lin = juce::Decibels::decibelsToGain (-red);
                bandEnv[1] = lin;
                float wl = dl * lin * gain, wr = dr * lin * gain;
                if (mode == 2) { wl = std::tanh (wl); wr = std::tanh (wr); }
                io[0][i] = dl + k * (wl - dl);
                io[1][i] = dr + k * (wr - dr);
            }
        }
        mixZ = mix;
    }

    // FDN de 8 líneas (Hadamard) con 4 difusores; todo dentro de la memoria del slot
    void processReverb (float** io, int n, const float* v)
    {
        const bool plate = v[0] > 0.5f;
        const int seg = len / 4;                  // ~0.5 s por línea
        const int dseg = len / 16;
        static constexpr float hallMs[8] { 41.3f, 47.9f, 55.1f, 61.7f, 68.9f, 77.3f, 83.9f, 97.1f };
        static constexpr float plateMs[8] { 19.1f, 23.3f, 29.9f, 34.7f, 39.5f, 44.9f, 51.1f, 58.7f };
        static constexpr float diffMs[4] { 4.7f, 3.6f, 12.7f, 9.3f };
        const float ms = (float) sr * 0.001f, size = 0.3f + v[1] * 1.5f;
        const float dampA = 1 - std::exp (-2 * kPi * juce::jmin (v[4], (float) sr * 0.45f) / (float) sr);
        const float lcA = 1 - std::exp (-2 * kPi * v[3] / (float) sr);
        float dl[8], g[8];
        for (int k = 0; k < 8; ++k)
        {
            dl[k] = juce::jmin ((plate ? plateMs[k] : hallMs[k]) * size * ms, (float) seg - 64.0f * ms / 48.0f - 8);
            g[k] = std::pow (10.0f, -3.0f * dl[k] / (v[2] * (float) sr));
        }
        auto* diffBase = line (1);                // líneas 1 = difusores, 0 = FDN L, 2 = FDN R
        for (int i = 0; i < n; ++i)
        {
            phase += v[5] / (float) sr; if (phase >= 1) phase -= 1;
            float in = 0.5f * (io[0][i] + io[1][i]);
            z[0][14] += lcA * (in - z[0][14]); in -= z[0][14];
            for (int d = 0; d < 4; ++d)
            {
                float* b = diffBase + d * dseg;
                int& pos = dpos[d];
                const int L = juce::jlimit (1, dseg - 1, (int) (diffMs[d] * (plate ? 1.4f : 1.0f) * ms));
                if (pos >= L) pos = 0;
                const float out = b[pos], k = plate ? 0.72f : 0.6f;
                const float y = out - k * in;
                b[pos] = in + k * y; in = y; ++pos;
            }
            float y[8];
            for (int k = 0; k < 8; ++k)
            {
                float* b = (k < 4 ? line (0) : line (2)) + (k % 4) * seg;
                const float mod = std::sin (2 * kPi * (phase + (float) k * 0.125f)) * v[6] * 1.2f * ms;
                int& pos = fpos[k];
                if (pos >= seg) pos = 0;
                float rp = (float) pos - juce::jlimit (1.0f, (float) seg - 2, dl[k] + mod);
                if (rp < 0) rp += (float) seg;
                const int a = juce::jmin ((int) rp, seg - 1); const float f = rp - (float) a;
                y[k] = b[a] + f * (b[(a + 1) % seg] - b[a]);
            }
            const float wl = (y[0] - y[2] + y[4] - y[6]) * 0.7f, wr = (y[1] - y[3] + y[5] - y[7]) * 0.7f;
            for (int k = 0; k < 8; ++k) { z[k >> 2][k & 3] += dampA * (y[k] * g[k] - z[k >> 2][k & 3]); y[k] = z[k >> 2][k & 3]; }
            for (int h = 1; h < 8; h *= 2)
                for (int a = 0; a < 8; a += h * 2)
                    for (int j = a; j < a + h; ++j) { const float p = y[j], q = y[j + h]; y[j] = p + q; y[j + h] = p - q; }
            for (int k = 0; k < 8; ++k)
            {
                float* b = (k < 4 ? line (0) : line (2)) + (k % 4) * seg;
                int& pos = fpos[k];
                b[pos] = in + y[k] * 0.35355339f; ++pos;
            }
            const float mid = 0.5f * (wl + wr), side = 0.5f * (wl - wr) * v[7];
            io[0][i] = mid + side; io[1][i] = mid - side;
        }
    }
    int dpos[4] {}, fpos[8] {};
};
}
