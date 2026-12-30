#pragma once
#include "Core.h"

// Partitioned overlap-save convolution for linear phase FIRs. The stereo signal travels in one complex array (L + jR):
// a filter with real coefficients is applied to both channels with a single FFT.
// Memory is allocated in the constructor only (message thread). When a filter changes, the new design is computed on the audio thread in small
// 32-sample steps (about one block in total), then replaces the old one smoothly over one block.
class FirBank
{
public:
    using C = juce::dsp::Complex<float>;
    struct Source
    {
        virtual ~Source() = default;
        virtual void snapshot (int filter) = 0;                        // a design starts: freeze the settings
        virtual void response (int filter, const float* hz, C* out, int n) const = 0;      // wanted magnitudes (the real and imaginary parts are two separate filters)
        virtual bool isZero (int filter) const { juce::ignoreUnused (filter); return false; }      // contributes nothing: not computed
    };

    // half: half length of the FIR, block: processing block; both powers of 2
    FirBank (double sampleRate, int half, int block, int numFilters);
    int  latency() const { return half + block; }

    void designAll (Source&);                       // message thread, once before audio starts
    void reset();                                   // clears the sound in the line, designs stay
    void request (int filter) { dirty |= 1u << filter; }
    bool busy() const { return dirty != 0 || job >= 0; }
    bool active (int filter) const { return ! filters[(size_t) filter].zero[filters[(size_t) filter].cur] || filters[(size_t) filter].ready; }
    void work (Source&, int samples);               // audio thread: one step per 32 samples

    // Writes one sample; returns true when the block is full, and 'run' has to be called at that moment. at: position to read
    bool push (float l, float r, int& at) { at = pos; in[(size_t) (block + pos)] = { l, r }; if (++pos < block) return false; pos = 0; return true; }
    void transform();                               // spectrum of the block that just filled
    // 'direct' is applied to the spectrum, 'mirror' (-1 if none) to the conjugate spectrum for an L/R difference; out: 'block' samples (real: L, imaginary: R)
    void render (int direct, int mirror, C* out);
    void finish();                                  // all outputs taken: finished designs settle in

    const int half, block, size, parts;             // size: 2 x block
    double sr;

private:
    struct Filter { std::vector<C> bank[2]; int cur = 0; bool zero[2] { true, true }, ready = false; };
    void step (Source&); void add (const Filter&, int which, bool mirror); void inverse (C* out);
    juce::dsp::FFT fft, fftDesign; const int designSize; std::vector<Filter> filters; std::vector<C> in, ring, sum, time, alt, grid, taps; std::vector<float> window, hz;
    int pos = 0, slot = 0, job = -1, stage = 0, credit = 0; juce::uint32 dirty = 0;
};

// Linear phase splitter for Multiband. The low-passes have the magnitude of LR4; bands are made by subtraction, so their sum is exactly the delayed input
struct LinCrossover : juce::ReferenceCountedObject, private FirBank::Source
{
    using Ptr = juce::ReferenceCountedObjectPtr<LinCrossover>;
    LinCrossover (double sampleRate, const float* hz);
    int latency() const { return fir.latency(); }
    void process (int bands, const float* hz, const float* l, const float* r, float* const* outL, float* const* outR, int n);
    static int halfFor (double sampleRate) { return 2048 << (sampleRate > 150000 ? 2 : sampleRate > 75000 ? 1 : 0); }
    double sampleRate;
private:
    void snapshot (int f) override { used[f] = want[f]; }
    void response (int f, const float* hz, FirBank::C* out, int n) const override;
    FirBank fir; float want[3], used[3]; std::vector<FirBank::C> low[3]; DelayComp whole;
};
