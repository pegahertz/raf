#pragma once
#include "FxBase.h"
#include "ScaleLock.h"

// 2048-point STFT with a Hann window, 75% overlap. With all settings neutral the input comes out unchanged (2047 samples late).
struct Spectral : Fx
{
    enum { freeze, blur, shift, prism, formant, tilt, gate, mixp, scale, root, lock };
    static constexpr int order = 11, N = 1 << order, hop = N / 4, B = N / 2 + 1; using C = juce::dsp::Complex<float>;

    Spectral(); bool swappedInLive() const override { return true; } bool bypassedInLive() const override { return true; } int latency() const override { return N - 1; } void init() override; void clear() override; void process (float* l, float* r, int n, const ChunkInfo&) override;

    // --- audio -> UI ---  Written ~47 times a second while a screen looks (feed). Power per bin: input (before Gate) and output; note: power of the locked notes
    std::atomic<int> feed { 0 }; std::atomic<juce::uint32> seq { 0 }; std::atomic<float> tapIn[B] {}, tapOut[B] {}, note[ScaleLock::notes] {}, lockUi { 0 }, gateUi { -90 };

private:
    void frame(); void move (float ratio, float prism); void keepToScale(); void publishIn(); void publishOut();
    juce::dsp::FFT fft { order }; std::vector<float> win, logF, in[2], ola[2], M[2], phi[2], last[2], om[2], gs, rot, rotN, power, envl; std::vector<C> buf, spec, X[2], Y[2]; DelayComp dry; int pos = 0, count = 0; bool shifting = false, locking = false, showing = false; ScaleLock keeper;
};
