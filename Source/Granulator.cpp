#include "Granulator.h"

using namespace dsp;

namespace
{
// Grain windows: Hann, flat top (Tukey), triangle, decaying, rising
struct Windows
{
    static constexpr int N = 1024; float t[5][N + 2];
    Windows()
    {
        for (int i = 0; i <= N + 1; ++i)
        {
            const float p = juce::jmin (1.0f, (float) i / N), e = juce::jmin (1.0f, p / 0.03f, (1 - p) / 0.03f), tk = juce::jmin (1.0f, p / 0.12f, (1 - p) / 0.12f);
            t[0][i] = hann (p); t[1][i] = 0.5f - 0.5f * std::cos (pi * tk); t[2][i] = 1 - std::abs (2 * p - 1); t[3][i] = std::exp (-5 * p) * e; t[4][i] = std::exp (-5 * (1 - p)) * e;
        }
    }
    float at (int w, float p) const { const float x = p * N; const int i = juce::jlimit (0, N, (int) x); return t[w][i] + (t[w][i + 1] - t[w][i]) * (x - (float) i); }
};
const Windows& windows() { static const Windows w; return w; }

float hermite (float ym, float y0, float y1, float y2, float f)
{
    const float c1 = 0.5f * (y1 - ym), c2 = ym - 2.5f * y0 + 2 * y1 - 0.5f * y2, c3 = 0.5f * (y2 - ym) + 1.5f * (y0 - y1); return ((c3 * f + c2) * f + c1) * f + y0;
}
}

Granulator::Granulator()
{
    add (P::choice ("mode", "Mode", { "Live", "Sample" }, 0)); add (P::choice ("trig", "Play", { "Free", "FL Play", "MIDI" }, 1).cond ("mode", 1));
    add (P::lin ("pos", "Position", 0, 2000, 80, "ms").cond ("mode", 0)); add (P::pct ("fpos", "FilePos", 0).cond ("mode", 1)); add (P::pct ("spray", "Spray", 0.2f)); add (P::lin ("scan", "Scan", -2, 2, 0, "x"));
    add (P::toggle ("ssync", "Sync", false)); add (P::log ("size", "Size", 5, 600, 90, "ms").cond ("ssync", 0).twin ("sdiv")); add (P::div ("sdiv", "Size", 14).cond ("ssync", 1).twin ("size")); add (P::log ("dens", "Density", 1, 150, 25, "Hz")); add (P::choice ("win", "Window", { "Hann", "Flat", "Tri", "Decay", "Rise" }, 0));
    add (P::lin ("pitch", "Pitch", -24, 24, 0, "st")); add (P::pct ("prnd", "Jitter", 0)); add (P::toggle ("midi", "MIDI Pitch", false)); add (P::pct ("rev", "Reverse", 0)); add (P::pct ("pan", "Spread", 0.6f));
    add (P::choice ("flt", "Filter", { "Off", "LP", "HP", "BP" }, 0)); add (P::log ("cut", "Cutoff", 20, 20000, 8000, "Hz").condAny ("flt", { 1, 2, 3 })); add (P::pct ("res", "Reso", 0.1f).condAny ("flt", { 1, 2, 3 }));
    add (P::toggle ("frz", "Freeze", false).cond ("mode", 0)); add (P::pct ("fb", "Feedback", 0).cond ("mode", 0)); add (P::pct ("mix", "Mix", 0.5f));
}

void Granulator::init() { windows(); Sinc<8>::table(); Sinc<4>::table(); for (auto& x : d) x.prepare ((int) (6 * sr)); }
void Granulator::clear()
{
    for (auto& x : d) x.reset(); for (auto& g : gr) g.on = false; next = 0; z[0] = z[1] = binPeak = 0; binCount = uiCount = 0; scanPos = 0; wasGate = false; fc.reset(); fs[0].reset(); fs[1].reset(); fbR.reset(); norm.reset(); note = 60; juce::zeromem (held, sizeof (held)); numHeld = 0;
    for (auto& b : bins) b.store (0, std::memory_order_relaxed); scanUi = 0; ++waveEpoch; for (auto& a : grainAmp) a.store (0, std::memory_order_relaxed);
}

void Granulator::spawn (Grain& g, bool useSample, float len, bool frozen, bool offline)
{
    const float semis = v (pitch) + 12 * v (prnd) * rng.bip() + (on (midi) ? (float) (note - 60) : 0.0f), speed = juce::jlimit (0.03f, 16.0f, std::pow (2.0f, semis / 12.0f)), dir = rng.uni() < v (rev) ? -1.0f : 1.0f, sp = v (spray);
    g.on = true; g.smp = useSample; g.ph = 0; g.dph = 1.0f / len; g.win = ch (window); int load = 0; for (auto& o : gr) if (o.on && &o != &g) load += o.taps;
    // Grains shifted up are read band-limited. Live, the total kernel length is capped: a very dense cloud falls back to a lighter kernel, then to a plain read. No cap in a render
    auto pick = [&] { const float a = std::abs (g.rate), c = Sinc<8>::scale (a); auto taps = [c] (int lobes) { return (int) (2 * (float) lobes / c); }; g.lobes = a < 1.02f ? 0 : offline || load + taps (8) <= 300 ? 8 : load + taps (4) <= 400 ? 4 : 0; g.taps = g.lobes ? taps (g.lobes) : 0; };
    if (useSample)
    {
        const double L = (double) aud->l.size(), conv = aud->rate / sr; g.rate = (float) (speed * conv) * dir; pick(); double p = v (fpos) * (L - 1) + scanPos + sp * rng.bip() * 0.5 * aud->rate; if (dir < 0) p += std::abs (g.rate) * len; g.pos = p - std::floor (p / L) * L;
    }
    else
    {
        g.rate = speed * dir; pick(); const float reach = g.lobes ? (float) g.lobes / Sinc<8>::scale (speed) + 2 : 4, maxP = (float) d[0].size() - 64, drift = (frozen ? 0.0f : 1.0f) - g.rate, room = maxP - reach - 8; if (std::abs (drift) * len > room) { len = room / std::abs (drift); g.dph = 1.0f / len; } /* a long, fast grain covers more sound than the line holds: it ends in time instead of wrapping into old sound */ double p = v (pos) * 0.001f * sr + sp * rng.uni() * sr * 0.5;
        if (frozen) { const double W = liveSecs * sr; p -= scanPos; p -= std::floor (p / W) * W; } if (drift < 0) p = juce::jmax (p, (double) (-drift * len + reach));      // do not read sound that has not arrived yet
        g.pos = juce::jlimit (4.0, juce::jmax (4.0, (double) (maxP - juce::jmax (0.0f, drift) * len)), p);
    }
    const float pan = 0.5f + 0.5f * v (spread) * rng.bip(); g.gl = std::cos (pan * pi * 0.5f) * 1.414f; g.gr = std::sin (pan * pi * 0.5f) * 1.414f; g.speed = speed * dir; g.pan = 2 * pan - 1;
}

void Granulator::process (float* l, float* r, int n, const ChunkInfo& ci)
{
    { const juce::SpinLock::ScopedTryLockType tl (lock); if (tl.isLocked() && aud != shared) { aud = shared; for (auto& g : gr) if (g.smp) g.on = false; scanPos = 0; } }      // 'keep' holds the old sample: no memory is freed here
    bool noteOn = false;
    if (ci.midi != nullptr) for (auto it = ci.midi->findNextSamplePosition (ci.offset); it != ci.midi->cend() && (*it).samplePosition < ci.offset + n; ++it)
    {
        const auto m = (*it).getMessage(); const int k = m.getNoteNumber() & 127; if (m.isNoteOn()) { note = k; noteOn = true; if (! held[k]) { held[k] = true; ++numHeld; } } else if (m.isNoteOff() && held[k]) { held[k] = false; --numHeld; } else if (m.isAllNotesOff() || m.isAllSoundOff()) { juce::zeromem (held, sizeof (held)); numHeld = 0; }
    }
    const bool wantS = ch (mode) == 1, smp = wantS && aud != nullptr, fz = ! wantS && on (frz); const int tr = ch (trig); const bool gate = ! wantS || (smp && (tr == 0 || (tr == 1 && ci.playing) || (tr == 2 && numHeld > 0)));
    if (wantS && gate && (! wasGate || (tr == 2 && noteOn))) { scanPos = 0; next = 0; } if (! wantS && ! fz) scanPos = 0; wasGate = gate;

    const float len = juce::jlimit (32.0f, 4.0f * (float) sr, on (ssync) ? (float) (SyncDiv::beats (ch (sdiv)) * ci.samplesPerBeat()) : v (size) * 0.001f * (float) sr), iv = (float) sr / v (dens), overlap = juce::jmin ((float) G, len / iv);
    norm.to (1.0f / std::sqrt (juce::jmax (1.0f, overlap * 0.5f)), n); wet.to (v (mixp), n); fbR.to (wantS ? 0.0f : v (fb) * 0.9f, n); const int ft = ch (flt); if (ft > 0) { const float q = v (res); fc.to (v (cut), 0.7f + 11.0f * q * q, sr, n); } else fc.reset();
    const double L = smp ? (double) aud->l.size() : 1.0, scanInc = v (scan) * (wantS ? (smp ? aud->rate / sr : 0.0) : (fz ? 1.0 : 0.0)); const auto& W = windows(); const int binLen = juce::jmax (1, (int) (liveSecs * sr / liveBins));

    for (int i = 0; i < n; ++i)
    {
        const float g0 = fbR.next(), nm = norm.next(), w = wet.next(); const bool write = ! fz;
        if (write)
        {
            d[0].push (l[i] + softClip (z[0]) * g0); d[1].push (r[i] + softClip (z[1]) * g0); binPeak = juce::jmax (binPeak, std::abs (l[i]), std::abs (r[i]));
            if (++binCount >= binLen) { const auto h = binTotal.load (std::memory_order_relaxed); bins[h & (liveBins - 1)].store (binPeak, std::memory_order_relaxed); binTotal.store (h + 1, std::memory_order_release); binPeak = 0; binCount = 0; }
        }
        scanPos += scanInc; if ((next -= 1) <= 0) { next = juce::jmax (1.0f, next + iv * (1 + 0.5f * v (spray) * rng.bip())); if (gate) for (auto& g : gr) if (! g.on) { spawn (g, smp, len, fz, ci.offline); break; } }

        float a = 0, b = 0;
        for (auto& g : gr) if (g.on)
        {
            const float e = W.at (g.win, g.ph); float x, y;
            if (g.lobes > 0)
            {
                const float c = Sinc<8>::scale (std::abs (g.rate)); x = y = 0; auto sum = [&] (int lowest, auto&& get) { if (g.lobes == 8) Sinc<8>::read (g.pos, c, lowest, get); else Sinc<4>::read (g.pos, c, lowest, get); };
                if (g.smp) { const int M = (int) aud->l.size(); sum (std::numeric_limits<int>::min(), [&] (int k, float q) { while (k < 0) k += M; while (k >= M) k -= M; x += aud->l[(size_t) k] * q; y += aud->r[(size_t) k] * q; }); g.pos += g.rate; while (g.pos >= (double) M) g.pos -= (double) M; while (g.pos < 0) g.pos += (double) M; if (g.pos >= (double) M) g.pos = 0; }
                else { sum (0, [&] (int k, float q) { x += d[0].at (k) * q; y += d[1].at (k) * q; }); g.pos = juce::jmax (1.0, g.pos + (write ? 1.0 : 0.0) - g.rate); }
            }
            else if (g.smp)
            {
                const size_t M = aud->l.size(), k = (size_t) g.pos; const float f = (float) (g.pos - (double) k); const size_t km = k == 0 ? M - 1 : k - 1, k1 = k + 1 < M ? k + 1 : k + 1 - M, k2 = k + 2 < M ? k + 2 : k + 2 - M;
                x = hermite (aud->l[km], aud->l[k], aud->l[k1], aud->l[k2], f); y = hermite (aud->r[km], aud->r[k], aud->r[k1], aud->r[k2], f); g.pos += g.rate; while (g.pos >= (double) M) g.pos -= (double) M; while (g.pos < 0) g.pos += (double) M; if (g.pos >= (double) M) g.pos = 0;
            }
            else { x = d[0].cubic ((float) g.pos); y = d[1].cubic ((float) g.pos); g.pos = juce::jmax (1.0, g.pos + (write ? 1.0 : 0.0) - g.rate); }
            a += x * e * g.gl; b += y * e * g.gr; if ((g.ph += g.dph) >= 1) g.on = false;
        }
        a *= nm; b *= nm;
        if (ft > 0) { fc.next(); fs[0].tick (fc, a); fs[1].tick (fc, b); if (ft == 1) { a = fs[0].lp; b = fs[1].lp; } else if (ft == 2) { a = fs[0].hp; b = fs[1].hp; } else { a = fs[0].bp * fc.k; b = fs[1].bp * fc.k; } }
        z[0] = a; z[1] = b; l[i] = dsp::mix (l[i], a, w); r[i] = dsp::mix (r[i], b, w);
    }
    if (smp) scanPos -= std::floor (scanPos / L) * L;

    if (feed.load (std::memory_order_relaxed) > 0 && (uiCount += n) >= 512)      // ~100 Hz is enough for the UI
    {
        feed.fetch_sub (uiCount, std::memory_order_relaxed); uiCount = 0; const double lw = liveSecs * sr;
        for (int i = 0; i < G; ++i) { const auto& g = gr[i]; if (g.on) { grainPos[i].store (g.smp ? (float) (g.pos / L) : 1.0f - (float) (g.pos / lw), std::memory_order_relaxed); grainRate[i].store (g.speed, std::memory_order_relaxed); grainPan[i].store (g.pan, std::memory_order_relaxed); } grainAmp[i].store (g.on ? juce::jmax (0.05f, W.at (g.win, g.ph)) : 0.0f, std::memory_order_relaxed); }
        const double h = wantS ? scanPos / L : scanPos / lw; scanUi.store ((float) (h - std::floor (h)), std::memory_order_relaxed); gateUi.store (gate, std::memory_order_relaxed);
    }
}

//============================================================================== message thread
void Granulator::swapIn (GrainSample::Ptr s)
{
    if (s != nullptr) keep.push_back (s); shown = s; { const juce::SpinLock::ScopedLockType sl (lock); shared = s; } collect();
}
void Granulator::collect() { keep.erase (std::remove_if (keep.begin(), keep.end(), [] (auto& s) { return s->getReferenceCount() == 1; }), keep.end()); }

juce::String Granulator::loadFile (const juce::File& f)
{
    if (! f.existsAsFile()) return "File not found"; juce::AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (f)); if (rd == nullptr || rd->sampleRate < 1000 || rd->numChannels < 1) return "Could not read the audio file";
    const int len = (int) juce::jmin (rd->lengthInSamples, (juce::int64) (maxSampleSecs * rd->sampleRate)); if (len < 64) return "Audio file is too short"; juce::AudioBuffer<float> b (2, len); b.clear(); if (! rd->read (&b, 0, len, 0, true, true)) return "Could not read the audio file";
    GrainSample::Ptr s = new GrainSample(); s->file = f; s->rate = rd->sampleRate; const float *L = b.getReadPointer (0), *R = b.getReadPointer (1); s->l.assign (L, L + len); s->r.assign (R, R + len);
    for (auto* v : { &s->l, &s->r }) for (auto& x : *v) if (! finiteBits (x)) x = 0; else x = juce::jlimit (-4.0f, 4.0f, x);      // broken 32-bit float files
    s->overview.assign ((size_t) fileBins, 0.0f); for (int i = 0; i < len; ++i) { auto& o = s->overview[(size_t) ((juce::int64) i * fileBins / len)]; o = juce::jmax (o, std::abs (s->l[(size_t) i]), std::abs (s->r[(size_t) i])); }
    wanted = f; swapIn (s); return {};
}
void Granulator::removeSample() { wanted = juce::File(); swapIn (nullptr); }
void Granulator::saveExtra (juce::ValueTree& t) const { if (wanted != juce::File()) t.setProperty ("sample", wanted.getFullPathName(), nullptr); }
void Granulator::loadExtra (const juce::ValueTree& t)
{
    const auto p = t["sample"].toString(); const juce::File f = juce::File::isAbsolutePath (p) ? juce::File (p) : juce::File(); if (f == juce::File()) { if (wanted != f) removeSample(); return; }
    if (f == wanted && shown != nullptr) return; if (loadFile (f).isNotEmpty()) { swapIn (nullptr); wanted = f; }
}

Module* makeGranulator() { return new Granulator(); }
