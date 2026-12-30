// 2.4: the fuse at the very end (+18 dBFS, NaN, Inf), large mono blocks and the "blow it up" test
#include "Bench.h"

static const float ceil18 = std::pow (10.0f, 18.01f / 20);
static const float nan1 = std::numeric_limits<float>::quiet_NaN(), inf1 = std::numeric_limits<float>::infinity();

void fuse()
{
    // --- The fuse itself
    {
        Random rnd (4); std::vector<float> a (4096), b (4096); for (size_t i = 0; i < a.size(); ++i) { a[i] = 5.62f * (rnd.nextFloat() * 2 - 1); b[i] = i % 7 == 0 ? 1.0e-39f : 5.6234f * (i % 2 ? 1.0f : -1.0f); } auto x = a, y = b; check (::dsp::Fuse::process (x.data(), y.data(), 4096) == 0 && std::memcmp (x.data(), a.data(), 16384) == 0 && std::memcmp (y.data(), b.data(), 16384) == 0, "+15 dBFS'e kadar bit bit ayni");
        float last = 0, most = 0; bool rising = true, odd = true; for (float v = 5.6f; v < 1.0e30f; v *= 1.0007f) { float p = v, q = -v; ::dsp::Fuse::process (&p, &q, 1); rising = rising && p >= last && p <= v * 1.000001f; odd = odd && exactlyEqual (p, -q); last = p; most = jmax (most, p); } check (rising && odd, "tekduze ve simetrik"); check (dB (most) <= 18.0f, "tavan " + String (dB (most), 4) + " dBFS"); std::cout << "param sigorta: tavan " << String (dB (most), 3) << " dBFS, +16 dBFS -> "; { float p = std::pow (10.0f, 0.8f), q = p; ::dsp::Fuse::process (&p, &q, 1); std::cout << String (dB (p), 2) << " dBFS" << std::endl; }
        // Valid samples whose sum is too large for 32 bits do not count as NaN; invalid ones are cleaned one by one
        std::vector<float> h (64, 3.0e38f), g (64, 0.25f); h[5] = nan1; h[9] = inf1; g[3] = -inf1; const int bad = ::dsp::Fuse::process (h.data(), g.data(), 64); bool ok = bad == 3 && exactlyEqual (h[5], 0.0f) && exactlyEqual (h[9], 0.0f) && exactlyEqual (g[3], 0.0f); for (int i = 0; i < 64; ++i) { if (i != 5 && i != 9) ok = ok && std::abs (h[(size_t) i] - 7.9432823f) < 1.0e-5f; if (i != 3) ok = ok && exactlyEqual (g[(size_t) i], 0.25f); } check (ok, "ornek bazinda onarim, " + String (bad) + " ornek");
    }
    // --- Empty rack, Protect off: the fuse still runs, and below it the sound passes unchanged
    {
        auto p = make(); check (p->rack.protection() == 0, "Protect varsayilani Off"); const auto quiet = sine (1000, 24000, 5.6f), loud = sine (1000, 24000, 60); auto y = run (*p, quiet, { 512, 77 }); check (y.l == quiet.l && y.r == quiet.r, "bos rack, +14.96 dBFS: bit bit ayni"); y = run (*p, loud, { 512 }); check (peak (y) <= ceil18, "bos rack, +35 dBFS giris: " + String (dB (peak (y)), 2));
        p->rack.master->find ("out")->setValue (12); y = run (*p, sine (1000, 24000, 0.9f), { 512 }); check (std::abs (dB (peak (y, 12000)) - 11.085f) < 0.02f, "Output +12 dB, tavanin altinda dogrusal"); Sig bad = sine (300, 48000); bad.l[7000] = nan1; bad.r[9000] = inf1; bad.l[20000] = 1.0e5f; p->rack.repairs = 0; y = run (*p, bad, { 512 }); check (finite (y) && peak (y) <= ceil18 && p->rack.repairs.load() > 0, "bos rack NaN / Inf / +100 dB"); check (rms (y, 30000, 48000) > 0.5f, "ses suruyor");
    }
    // --- A mono block larger than announced: it used to be skipped silently
    {
        auto layout = [] (RafProcessor& p) { AudioProcessor::BusesLayout l; l.inputBuses.add (AudioChannelSet::mono()); l.inputBuses.add (AudioChannelSet::disabled()); l.outputBuses.add (AudioChannelSet::mono()); return p.setBusesLayout (l); };
        auto play = [&] (int prepared, int block) { auto p = std::make_unique<RafProcessor>(); check (layout (*p), "mono yerlesim"); p->prepareToPlay (48000, prepared); auto& r = p->rack; auto d = r.addInternal (0, -1, "chorus"); d->find ("mix")->setValue (0.5f); auto t = r.addInternal (1, -1, "tgate"); r.changed(); const auto in = testSignal (96000); std::vector<float> out; Host h; p->setPlayHead (&h); allocs = 0; for (int o = 0; o < in.size(); o += block) { const int n = jmin (block, in.size() - o); AudioBuffer<float> b (1, n); b.copyFrom (0, 0, in.l.data() + o, n); MidiBuffer m; countAllocs = true; p->processBlock (b, m); countAllocs = false; h.advance (n); out.insert (out.end(), b.getReadPointer (0), b.getReadPointer (0) + n); } p->setPlayHead (nullptr); check (allocs == 0, "mono: bellek ayirma yok"); return out; };
        const ScopedValueSetter<double> tempo (hostBpm, 137.0);      // At 140 BPM every 7th step falls exactly on sample 36000: the last digit of the host's ppq would shift the gate by one sample and spoil the measurement
        { auto stereo = [&] (int block) { auto p = make(); auto& r = p->rack; r.addInternal (0, -1, "chorus")->find ("mix")->setValue (0.5f); r.addInternal (1, -1, "tgate"); r.changed(); auto in = testSignal (96000); in.r = in.l; return run (*p, in, { block }); }; const auto a = stereo (512), b = stereo (4096), c = stereo (1024); std::cout << "param stereo 512 / 4096 blok farki " << String (diff (a, b), 7) << ", 1024 / 4096 " << String (diff (c, b), 7) << std::endl; }
        const auto a = play (512, 512), b = play (512, 4096); double d = 0, e = 0; for (size_t i = 0; i < a.size(); ++i) { d = jmax (d, (double) std::abs (a[i] - b[i])); e += a[i] * a[i]; } check (e > 1, "mono ses var"); check (d < 1.0e-6, "512'lik hazirlik, 4096'lik mono blok: ses ve tempo ayni, fark " + String (d, 7)); std::cout << "param mono 512 / 4096 blok farki " << String (d, 7) << std::endl;
    }
}

// All built-in effects, 7 lanes in series, +12 dB everywhere, Protect off, very fast modulation, NaN / Inf / +100 dB impulses; bypass, mode, band and link changes in between
void blowup (const String& part)
{
    const int k = part.upToFirstOccurrenceOf ("/", false, false).getIntValue(), N = jmax (1, part.fromFirstOccurrenceOf ("/", false, false).getIntValue()); auto& reg = getModuleRegistry(); const int count = (int) reg.size(); std::vector<int> heard ((size_t) count); int runs = 0, bad = 0, repaired = 0, wrong = 0; float top = 0, raw = 0; String worst; allocs = 0;
    const char* const shapes[] { "lfo", "random" }; const double until = Time::getMillisecondCounterHiRes() + 40000;
    for (int seed = k; seed < 48 && Time::getMillisecondCounterHiRes() < until; seed += N, ++runs)
    {
        Random r ((int64) (seed + 1) * 6364136223846793005LL); for (int i = 0; i < 20; ++i) r.nextInt(); const double sr = seed % 5 == 3 ? 96000 : seed % 5 == 4 ? 44100 : 48000; auto p = std::make_unique<RafProcessor>(); p->prepareToPlay (sr, 512); auto& rk = p->rack; rk.shownLanes = kNumLanes; String used; std::vector<Module*> all;
        for (int l = 0; l < kNumLanes; ++l) { rk.lane (l).params[Lane::gain]->setValue (12); for (int j = 0; j < 2; ++j) { const int e = (seed * 14 + l * 2 + j) % count; auto m = rk.addInternal (l, -1, reg[(size_t) e].type); ++heard[(size_t) e]; used << reg[(size_t) e].type << " "; all.push_back (m.get()); for (auto* q : m->params) q->setBase (r.nextFloat()); if (auto* x = m->find ("mix")) x->setBase (1); } }
        rk.master->find ("out")->setValue (12); std::vector<int> src; for (int i = 0; i < 8; ++i) { auto m = rk.addModulator (i < 6 ? "lfo" : shapes[1]); if (m == nullptr) m = rk.addModulator ("lfo"); if (auto* x = m->find ("sync")) x->setBase (0); if (auto* x = m->find ("rate")) x->setBase (1); if (auto* x = m->find ("shape")) x->setBase (r.nextFloat()); src.push_back (m->id); }
        for (auto* m : all) for (auto* q : m->params) if (r.nextFloat() < 0.6f) rk.connect (src[(size_t) r.nextInt (8)], m->id, q->def.id, r.nextBool() ? 1.0f : -1.0f); if (seed % 4 == 1) rk.setBands (4); if (seed % 4 == 2) rk.setBands (kMidSide); rk.changed(); check (rk.protection() == 0, "Protect kapali");
        Host h; p->setPlayHead (&h); int o = 0, turn = 0; const int total = (int) sr * 3; bool finiteAll = true; float peakHere = 0;
        while (o < total)
        {
            // Work of the message thread: between blocks, as in FL
            if (++turn % 40 == 0) { auto* m = all[(size_t) r.nextInt ((int) all.size())]; switch (r.nextInt (5)) { case 0: m->bypass = ! m->bypass; rk.changed(); break; case 1: m->delta = ! m->delta; break; case 2: { const int l = r.nextInt (kNumLanes - 1); rk.lane (l).link = ! rk.lane (l).link; rk.changed(); break; } case 3: rk.delta = ! rk.delta; break; default: for (auto* q : m->params) q->setBase (r.nextFloat()); rk.changed(); } }
            const int n = 1 + r.nextInt (700); AudioBuffer<float> b (p->getTotalNumInputChannels(), n); for (int c = 0; c < b.getNumChannels(); ++c) { const float g = c < 2 ? 1.0f : 0.7f; for (int i = 0; i < n; ++i) b.setSample (c, i, g * (0.7f * (float) std::sin (0.013 * (o + i) * (1 + c)) + 0.6f * (r.nextFloat() - 0.5f))); if (r.nextInt (4) == 0) { const float evil[] { nan1, inf1, -inf1, 1.0e5f, -1.0e5f, 1.0e-42f, 3.0e38f, -nan1 }; for (int i = 0; i < 3; ++i) b.setSample (c, r.nextInt (n), evil[r.nextInt (8)]); } }
            MidiBuffer m; if (r.nextInt (10) == 0) m.addEvent (MidiMessage::noteOn (1, r.nextInt (128), (uint8) 100), 0); countAllocs = true; p->processBlock (b, m); countAllocs = false; h.advance (n); o += n; for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) { const float x = b.getSample (c, i); if (! finiteBits (x)) { finiteAll = false; ++bad; } else peakHere = jmax (peakHere, std::abs (x)); }
        }
        p->setPlayHead (nullptr); if (! finiteAll || peakHere > ceil18) { ++wrong; std::cout << "  tohum " << seed << ": tepe " << dB (peakHere) << " dBFS, " << (finiteAll ? "sonlu" : "GECERSIZ ORNEK") << "  " << used << std::endl; } if (peakHere > top) { top = peakHere; worst = used; } raw = jmax (raw, rk.rawPeak.load()); repaired += rk.repairs.load();
    }
    int missed = 0; for (int e = 0; e < count; ++e) missed += heard[(size_t) e] == 0 ? 1 : 0;
    std::cout << "param patlatma " << part << ": " << runs << " rack, " << repaired << " onarim, modul cikisi en cok " << String (dB (raw), 1) << " dBFS, genel cikis en cok " << String (dB (top), 2) << " dBFS, gecersiz ornek " << bad << ", bellek ayirma " << allocs << std::endl;
    check (bad == 0, "0 NaN, 0 Inf"); check (wrong == 0 && top <= ceil18, "tepe " + String (dB (top), 2) + " <= +18.01 dBFS"); check (allocs == 0, "bellek ayirma " + String (allocs)); check (repaired > 0, "bozuk ornekler gercekten islendi"); check (runs * N >= 48, "butun tohumlar kosuldu: " + String (runs)); check (missed == 0, "calinmayan efekt " + String (missed));
}
