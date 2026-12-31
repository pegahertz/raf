#include "FxBase.h"

#if JUCE_MSVC
 #pragma warning (push, 0)
#endif
#include "signalsmith-stretch/signalsmith-stretch.h"
#if JUCE_MSVC
 #pragma warning (pop)
#endif

using namespace dsp;

// Pitch Shifter.  Classic: the two-head engine without latency (the code in Effects.cpp, unchanged).  Poly: shifting with signalsmith-stretch that keeps chords intact.
// Poly's memory and latency live in a separate settings object: the rack switches Classic <-> Poly with a fade.
namespace
{
struct PolyEngine : ModuleConfig
{
    static constexpr int slots = 1024;      // history of the settings, in kChunk steps
    struct Set { float st = 0, fm = 0; bool keep = false, idle = true; };
    signalsmith::stretch::SignalsmithStretch<float> core { 1 }; DelayComp dry; int lat = 0, inLat = 0, outLat = 0;
    Set past[slots]; float loop[2][kChunk] {}; juce::int64 clock = 0; int loopAt = 0, calm = 0; float rest = 1, step = 0.001f; bool awake = false, cold = true; Ramp fbAmt;

    explicit PolyEngine (double sr)
    {
        core.configure (2, (int) (sr * 0.12), (int) (sr * 0.03), true);      // the work is spread over the interval: no load spike in a single block
        inLat = core.inputLatency(); outLat = core.outputLatency(); lat = inLat + outLat; dry.setLength (lat); step = 1.0f / (0.02f * (float) sr); core.setFormantBase ((float) (300.0 / sr)); /* the library's pitch estimate wanders on a chord and makes it tremble; a fixed width suits chords and single notes */ clear();
    }
    void clear() { core.reset(); dry.reset(); for (auto& x : loop) std::fill_n (x, kChunk, 0.0f); clock = 0; loopAt = calm = 0; rest = 1; awake = false; cold = true; fbAmt.reset(); }
    const Set& at (juce::int64 age) const { return past[(size_t) ((juce::jmax ((juce::int64) 0, clock - age) / kChunk) & (slots - 1))]; }

    // Uses no CPU while asleep; on waking it fills from the last sound in the line and starts in phase with the clean sound
    struct Line
    {
        const DelayComp& d;
        struct Channel { const std::vector<float>& x; int w; float operator[] (int i) const { const int k = w + i, n = (int) x.size(); return x[(size_t) (k < n ? k : k - n)]; } };
        Channel operator[] (int c) const { return { c != 0 ? d.r : d.l, d.w }; }
    };
    void wake() { core.reset(); core.seek (Line { dry }, lat, 1.0); awake = true; }

    void process (float* l, float* r, int n, const Set& now, float fb, Ramp& wet)
    {
        if (cold) { std::fill_n (past, slots, now); rest = now.idle ? 1.0f : 0.0f; cold = false; if (! now.idle) wake(); }
        past[(size_t) ((clock / kChunk) & (slots - 1))] = now;
        // A setting is applied to the sound it belongs to: with the latency compensated, LFO and automation are heard together with the note
        const Set s = at (inLat); const bool dryTurn = at (lat - (int) (0.5f / step)).idle; calm = s.idle ? juce::jmin (calm + n, 1 << 24) : 0;
        float a[kChunk], b[kChunk], dl[kChunk], dr[kChunk]; fbAmt.to (fb, n); std::copy (l, l + n, dl); std::copy (r, r + n, dr);
        for (int i = 0; i < n; ++i) { const auto k = (size_t) ((loopAt + i) & (kChunk - 1)); const float g = fbAmt.next(); a[i] = l[i] + softClip (loop[0][k]) * g; b[i] = r[i] + softClip (loop[1][k]) * g; }

        if (! awake && ! s.idle) wake();
        if (awake)
        {
            float *in[2] { a, b }, *out[2] { l, r };
            core.setTransposeFactor (std::abs (s.st) < 1.0e-4f ? 1.0f : std::pow (2.0f, s.st / 12.0f)); core.setFormantFactor (std::abs (s.fm) < 1.0e-3f ? 1.0f : std::pow (2.0f, s.fm / 12.0f), s.keep);
            core.process (in, n, out, n);
        }
        dry.process (dl, dr, n);
        for (int i = 0; i < n; ++i)
        {
            if (awake) { rest = juce::jlimit (0.0f, 1.0f, rest + (dryTurn ? step : -step)); const float w = fade (rest); l[i] += (dl[i] - l[i]) * w; r[i] += (dr[i] - r[i]) * w; } else { l[i] = dl[i]; r[i] = dr[i]; }
            const auto k = (size_t) ((loopAt + i) & (kChunk - 1)); loop[0][k] = l[i]; loop[1][k] = r[i];
            const float w = wet.next(); l[i] = dsp::mix (dl[i], l[i], w); r[i] = dsp::mix (dr[i], r[i], w);
        }
        loopAt = (loopAt + n) & (kChunk - 1); clock += n; if (awake && rest >= 1 && calm > lat) awake = false;
    }
};

struct PitchShifter : Fx
{
    enum { semi, cent, grain, feedback, mixp, mode, formant }; enum { classicMode, poly, polyFormant };
    std::unique_ptr<Fx> classic { makeClassicPitch() }; PolyEngine* eng = nullptr; bool used = false; float entry = 1;      // entry: when the engine changes, the empty line of the new one fills smoothly

    PitchShifter()
    {
        // The settings are shared objects of both engines; their ids and order do not change
        for (int i = 0; i < classic->params.size(); ++i) { auto d = classic->params[i]->def; if (i == grain) d = d.cond ("mode", classicMode); add (d); classic->params.set (i, params[i].get()); }
        auto m = P::choice ("mode", "Mode", { "Classic", "Poly", "Poly Formant" }, poly).fixed();
        m.choiceHints = { "Classic (no latency, grainy)", "Poly (clean chords)", "Poly Formant (keeps voices natural)" }; add (m);
        add (P::lin ("form", "Formant", -12, 12, 0, "st").cond ("mode", polyFormant));
    }
    void prepare (double s, int block) override { classic->prepare (s, block); eng = nullptr; used = false; entry = 1; Fx::prepare (s, block); }
    void clear() override { classic->reset(); if (eng != nullptr) eng->clear(); }

    bool swappedInLive() const override { return params[mode]->def.toValue (params[mode]->base.load (std::memory_order_relaxed)) > 0.5f; }
    int  config() const override { return swappedInLive() && ! lowLatency ? 1 : 0; }      // Live plays the Classic engine
    ModuleConfig::Ptr makeConfig (double rate) override { return new PolyEngine (rate); }
    void adopt (ModuleConfig* c) override { auto* e = static_cast<PolyEngine*> (c); if (e == eng) return; entry = used ? 0.0f : 1.0f; eng = e; clear(); }
    int  latency() const override { return cfg != nullptr ? static_cast<PolyEngine*> (cfg.get())->lat : 0; }
    int  warmUp() const override { return eng != nullptr ? eng->lat : 0; }

    void process (float* l, float* r, int n, const ChunkInfo& ci) override
    {
        used = true; if (entry < 1) for (int i = 0; i < n; ++i) { entry = juce::jmin (1.0f, entry + (float) (100.0 / sr)); const float w = fade (entry); l[i] *= w; r[i] *= w; }
        if (eng == nullptr) { classic->process (l, r, n, ci); return; }
        PolyEngine::Set s; s.st = v (semi) + v (cent) * 0.01f; s.keep = ch (mode) == polyFormant; s.fm = s.keep ? v (formant) : 0.0f; const float fb = v (feedback) * 0.9f;
        s.idle = std::abs (s.st) < 1.0e-4f && std::abs (s.fm) < 1.0e-3f && fb < 1.0e-4f; wet.to (v (mixp), n); eng->process (l, r, n, s, fb, wet);
    }
};
} // namespace

Module* makePitchShifter() { return new PitchShifter(); }
