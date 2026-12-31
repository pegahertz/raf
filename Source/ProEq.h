#pragma once
#include "FxBase.h"
#include "EqMath.h"
#include "LinearPhase.h"
#include "BandFollower.h"
#include "Loudness.h"

// 12-band parametric equaliser. Bands run in series; each can be Stereo / Mid / Side / Left / Right and react to level (Dynamic).
// Zero Latency and Natural Phase use the same SVF structure with different coefficients (0 samples). Linear Phase keeps its own FIR engine in a
// separate settings object: the latency changes, so the rack makes that switch with a fade.
class ProEq : public Fx
{
public:
    static constexpr int maxBands = 12;
    enum { phase, res, out, autoGain, first };
    // ext: the sidechain input triggers the dynamic band instead of its own sound; relAuto: Auto Release; scBand: the sidechain is heard through the band's own filter instead of in full
    // since26: the band has the detector made in 2.6 (BandFollower). Off in the bands of older projects, which keep their sound
    // byp: the band stays where it is but does nothing
    enum Field { on, type, freq, gain, q, slope, chan, dyn, thr, range, att, rel, ext, relAuto, scBand, since26, byp, numFields };
    enum { zeroLatency, natural, linear }; enum { stereo, mid, side, left, right };
    ProEq();

    static int index (int band, int field) { return first + band * numFields + field; }
    Param& param (int band, int field) const { return *params.getObjectPointerUnchecked (index (band, field)); }
    float  base (int band, int field) const { auto& p = param (band, field); return p.def.toValue (p.base.load (std::memory_order_relaxed)); }
    float  live (int band, int field) const { auto& p = param (band, field); return p.def.toValue (p.live.load (std::memory_order_relaxed)); }
    bool   bandOn (int band) const { return base (band, on) > 0.5f; } bool bypassed (int band) const { return base (band, byp) > 0.5f; }
    bool   heardFull (int band) const { return base (band, ext) > 0.5f && base (band, scBand) < 0.5f; }
    bool   listensToSide() const { for (int b = 0; b < maxBands; ++b) if (bandOn (b) && ! bypassed (b) && dynamic (b) && base (b, ext) > 0.5f) return true; return false; }
    bool   dynamic (int band) const { return base (band, dyn) > 0.5f && eq::canMove ((int) base (band, type)); }
    int    mode() const { return (int) params[phase]->def.toValue (params[phase]->base.load (std::memory_order_relaxed)); }
    int    heardMode() const { const int m = mode(); return m == linear && lowLatency ? natural : m; }      // Live plays Linear Phase as Natural Phase
    static float releaseMs (float norm, bool fresh) { norm = juce::jlimit (0.0f, 1.0f, norm); return fresh ? std::pow (2000.0f, norm) : 5.0f * std::pow (400.0f, norm); }      // the Release knob starts at 1 ms, in older bands at 5 ms
    static float releaseNorm (float ms, bool fresh) { return fresh ? std::log (juce::jlimit (1.0f, 2000.0f, ms)) / std::log (2000.0f) : std::log (juce::jlimit (5.0f, 2000.0f, ms) / 5.0f) / std::log (400.0f); }
    void   modernise (int band);      // gives a band of an older project the new detector; Release keeps its time
    eq::Spec spec (int band, bool withModulation) const;
    static int slopeDb (int i) { return i == 0 ? 12 : i == 1 ? 24 : 48; }

    // --- Module ---
    void init() override; void clear() override; void process (float*, float*, int, const ChunkInfo&) override;
    bool canHearSide() const override { return true; }
    int  latency() const override { return cfg != nullptr ? static_cast<Linear*> (cfg.get())->fir.latency() : 0; }
    bool addsDc() const override { return lin == nullptr || busy > 0; }      // At rest Linear Phase creates no DC, and the blocker's phase must not spoil it. While its settings move (automation, dynamic band) the blocker is on
    bool swappedInLive() const override { return mode() == linear; }
    int  config() const override { return heardMode() == linear ? 1 + (int) params[res]->def.toValue (params[res]->base.load (std::memory_order_relaxed)) : 0; }
    ModuleConfig::Ptr makeConfig (double sampleRate) override; void adopt (ModuleConfig*) override; int warmUp() const override { return lin != nullptr ? lin->fir.latency() + lin->fir.block : 0; }
    void saveExtra (juce::ValueTree&) const override; void loadExtra (const juce::ValueTree&) override;

    // --- UI ---
    std::atomic<int>   solo { -1 }, analyzer { 2 }, tilt { 2 };      // solo: band being listened to (not saved); analyzer: 0 off, 1 output (Post), 2 input + output, 3 input (Pre); tilt: slope of the spectrum, 0 / 3 / 4.5 dB/oct
    std::atomic<float> dynUi[maxBands] {}, levelUi[maxBands] {};      // current dynamic gain and the level compared with the threshold, dB
    int selected = -1;                                    // message thread
    static constexpr int tapSize = 8192;
    std::atomic<int> feed { 0 };                          // topped up while the UI looks; when it runs out the audio thread does no spectrum work
    std::atomic<juce::uint32> tapHead { 0 }; std::atomic<float> tapPre[tapSize] {}, tapPost[tapSize] {}, tapSide[tapSize] {}; double rate() const { return sr; }
    std::atomic<bool> showSide { false };                 // Spectrum menu: draw the sidechain input even if no band listens to it

private:
    struct Slot { bool on = false, dyn = false; int chan = 0; float range = 0; eq::Spec s; bool operator== (const Slot& o) const { return on == o.on && (! on || (dyn == o.dyn && chan == o.chan && s == o.s && (! dyn || range == o.range))); } };
    struct Linear : ModuleConfig, FirBank::Source      // filters: 0 = common, 1 = L/R difference, 2.. = shapes of the dynamic bands
    {
        Linear (double sr, int half, int block); bool aim (int band, const Slot&); /* true: a setting changed */ void clear();
        void snapshot (int) override { frozen = want; } bool isZero (int f) const override; void response (int f, const float* hz, FirBank::C* out, int n) const override;
        FirBank fir; DelayComp dry, side; std::vector<FirBank::C> main, move[maxBands]; std::array<Slot, maxBands> want, frozen;
    };
    struct Section { float cur[5] {}, to[5] {}; bool moving = false; dsp::SvfState s[2]; };
    struct Band
    {
        float raw[numFields] {}; bool read = false; Slot slot; eq::Spec made, glide; /* glide: sudden jumps slide over 12 ms */ int madeChan = -1; bool madeMatched = false, live = false, ext = false; float fade = 0; int secs = 0; Section sec[eq::maxSections];
        dsp::SvfCoef dc; dsp::SvfState det[2]; float thr = 0, att = 1, rel = 1, env = 0, lvl = -100, d = 0, k = 0, kNow = 0;      // d: dB, k: factor of the shape in Linear Phase
        bool fresh = false; BandFollower follow;      // fresh: made in 2.6 or later
    };
    void readFollower (Band&, int b); void read (Band&, int b); void detect (Band&, const float* l, const float* r, int n); void serial (Band&, float* l, float* r, int n, bool matched); void linearPath (float* l, float* r, int n); void soloPath (float* l, float* r, int n);
    static void run (Section&, int c, float* x, int n);

    Band bands[maxBands]; Linear* lin = nullptr; int busy = 0; float outWas = 0; bool cold = true; dsp::Ramp gainOut; AutoGain ag; int soloBand = -1; float soloFade = 0, fadeStep = 0.0026f; dsp::SvfCoef sc; dsp::SvfState ss[2];
};
