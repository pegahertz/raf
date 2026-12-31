#pragma once
// Pro EQ with a kick on its sidechain (after ProEqView.h and UiKit.h)
// Like Tape, with a kick on the sidechain input
struct SideTape
{
    RafProcessor& p; Host h; int64 pos = 0; std::vector<float> l, r, k;
    explicit SideTape (RafProcessor& q) : p (q), l (48000 * 4), r (l.size()), k (l.size())
    {
        p.setPlayHead (&h); allocs = 0; Random rnd (3); float a = 0, b = 0;
        for (size_t i = 0; i < l.size(); ++i)
        {
            const double u = std::fmod ((double) i / 48000, 0.5); k[i] = (float) (0.9 * std::exp (-u * 16) * std::sin (MathConstants<double>::twoPi * (52 * u + 6 * (1 - std::exp (-u * 34)))) + 0.12 * std::exp (-u * 180) * (rnd.nextFloat() * 2 - 1));
            a += (rnd.nextFloat() * 2 - 1 - a) * 0.09f; b += (rnd.nextFloat() * 2 - 1 - b) * 0.09f; const float s = 0.13f * saw ((int64) i, 55) + 0.07f * saw ((int64) i, 220) + 0.05f * saw ((int64) i, 331); l[i] = s + 0.12f * a; r[i] = s * 0.9f + 0.12f * b;
        }
    }
    ~SideTape() { p.setPlayHead (nullptr); }
    void go (int blocks, int wait = 9, float side = 1)
    {
        for (int n = 0; n < blocks; ++n)
        {
            AudioBuffer<float> b (4, 512); for (int i = 0; i < 512; ++i) { const auto at = (size_t) ((pos + i) % (int64) l.size()); b.setSample (0, i, l[at]); b.setSample (1, i, r[at]); b.setSample (2, i, side * k[at]); b.setSample (3, i, side * k[at]); }
            MidiBuffer m; countAllocs = true; p.processBlock (b, m); countAllocs = false; h.advance (512); pos += 512; if (wait > 0) pump (wait);
        }
    }
};

inline void band (ProEq& q, int b, int type, float hz, float gain, float width, bool dyn = false, bool side = false)
{
    q.param (b, ProEq::type).setValue ((float) type); q.param (b, ProEq::freq).setValue (hz); q.param (b, ProEq::gain).setValue (gain); q.param (b, ProEq::q).setValue (width);
    if (dyn) { q.param (b, ProEq::dyn).setBase (1); q.param (b, ProEq::thr).setValue (-30); q.param (b, ProEq::range).setValue (-9); q.param (b, ProEq::ext).setBase (side ? 1.0f : 0.0f); } q.param (b, ProEq::on).setBase (1);
}
