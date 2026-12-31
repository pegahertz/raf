#pragma once
#include "FxBase.h"

struct LiveTap;

// Settings object of an effect whose latency depends on its settings
struct LatentConfig : ModuleConfig { int latency = 0; };

// An effect with two engines on one set of knobs: the one made before 2.7, whose code is not touched, and the one made in 2.7.
// The hidden switch "v27" chooses. New effects start with it on; a project saved before 2.7 opens with it off and sounds the same bit for bit (upgradeEngines in Rack.cpp).
struct TwoEngines : Fx
{
    TwoEngines (Fx* before27, Fx* since27, bool ownLatency = false);      // ownLatency: the new engine always comes as a settings object, because its latency differs from the old one's
    void prepare (double sampleRate, int block) override { past->prepare (sampleRate, block); now->prepare (sampleRate, block); Fx::prepare (sampleRate, block); }
    void clear() override;
    void process (float* l, float* r, int n, const ChunkInfo& ci) override { pick().process (l, r, n, ci); }
    int  latency() const override { return cfg != nullptr ? static_cast<LatentConfig*> (cfg.get())->latency : past->latency(); }
    int  config() const override { return wantsNew() ? now->config() : 0; }
    ModuleConfig::Ptr makeConfig (double sampleRate) override { return now->makeConfig (sampleRate); }
    void adopt (ModuleConfig* c) override { hasConfig = c != nullptr; now->adopt (c); }
    int  warmUp() const override { return now->warmUp(); }
    LiveTap* live() override { return past->live(); }

    float dcHz() const override { return used().dcHz(); }
    void clearReference() override { used().clearReference(); }
    void reference (const float* l, const float* r, float* a, float* b, int n, const ChunkInfo& ci) override { used().reference (l, r, a, b, n, ci); }
    bool canHearSide() const override { return past->canHearSide(); }
    bool softCeiling() const override { return past->softCeiling(); }
    bool dcFree() const override { return past->dcFree(); }
    bool addsDc() const override { return past->addsDc(); }

private:
    bool wantsNew() const { return params.getObjectPointerUnchecked (gate)->base.load (std::memory_order_relaxed) >= 0.5f; }
    Fx& used() const { return isNew ? *now : *past; }
    Fx& pick();
    std::unique_ptr<Fx> past, now; int gate = 0; const bool latent; bool isNew = true, hasConfig = false;
};

// The effects below keep long lines of sound: both engines read the same line, so an instance does not need twice the memory
namespace fx27
{
struct Settings { double sr; dsp::Ramp& wet; float mix; };

void warmTables();                                         // message thread: the read-out tables are built once

struct DelayState { dsp::DelayLine* d; dsp::OnePole *lc, *hc, *tl; float *cur, *ph, *rp, *rv; float &duckEnv, duckA, duckR; dsp::Ramp &fb, &mod, &duck; };
struct DelayKnobs { float target[2]; int mode; bool reverse; float feedback, glideMs, lowCut, highCut, wobble, duck; };
void delay (const DelayState&, const DelayKnobs&, const Settings&, float* l, float* r, int n);

struct StutterState { std::vector<float>* b; int& wr; double& pos; bool& act; float &fade, &gain, &rate; };
struct StutterKnobs { bool repeat, reverse; int len; float gate, decay, semis; };
void stutter (const StutterState&, const StutterKnobs&, const Settings&, float* l, float* r, int n);

void reverser (dsp::DelayLine* d, float& p, float len, float smooth, const Settings&, float* l, float* r, int n);
void tapeStop (dsp::DelayLine* d, float& speed, double& lag, bool& was, bool stop, float downMs, float upMs, const Settings&, float* l, float* r, int n);
}

// Engines made before 2.7 (at the end of the file each lives in) and since
Fx* makeDrive26();                                                              // FxDrive.cpp
Fx* makeLadder26(); Fx* makeFormant26();                                        // FxFilter.cpp
Fx* makeLimiter26();                                                            // FxDynamics.cpp
Fx* makeReverb26();                                                             // FxSpace.cpp
Fx* makeChorus26(); Fx* makeFlanger26(); Fx* makePhaser26(); Fx* makeTransient26();   // Effects.cpp

Module* makeDrive();                                                            // Fx27Drive.cpp
Module* makeLimiter(); Module* makeTransient();                                 // Fx27Dynamics.cpp
Module* makeLadder(); Module* makeFormant();                                    // Fx27Filter.cpp
Module* makeReverb();                                                           // Fx27Space.cpp
Module* makeChorus(); Module* makeFlanger(); Module* makePhaser();              // Fx27Motion.cpp
