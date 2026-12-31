#include "ProEqView.h"
#include "UiKit.h"
#include "Round3Kit.h"

// CPU share of the large Pro EQ with everything on (method of liveCost2). Judged is what 2.6 adds to the screen of 2.5: the sidechain line and the ghost
void liveCost3()
{
    auto p = make(); auto& r = p->rack; auto m = r.addInternal (0, -1, "proeq"); auto& q = dynamic_cast<ProEq&> (*m); band (q, 0, eq::bell, 60, 0, 3, true); band (q, 1, eq::bell, 420, 4, 1.2f, true); band (q, 2, eq::lowCut, 30, 0, 0.707f); band (q, 3, eq::highShelf, 7000, 4, 0.707f); band (q, 4, eq::bell, 2100, -4, 2); q.selected = 0; q.analyzer = 2; r.changed();
    Desk d (*p); SetWindowPos ((HWND) d.ed->getWindowHandle(), HWND_TOPMOST, GetSystemMetrics (SM_XVIRTUALSCREEN) + 60, 40, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE); SideTape t (*p); d.raf().toggleEditor (m.get()); pump (100); auto* e = dynamic_cast<ProEqEditor*> (d.raf().getEditor()); if (e == nullptr) { check (false, "editor"); return; } auto& g = e->graph;
    struct Scene { const char* name; bool shown, side, hover, over = false; std::vector<double> each {}, frames {}; }; std::vector<Scene> cs { { "graph hidden", false, false, false }, { "as in 2.5: two bands working, Pre + Post", true, false, false }, { "+ sidechain line", true, true, false }, { "(mouse moving over the macros, as in 2.5)", true, false, true, false }, { "+ ghost under a moving mouse", true, false, true, true } };
    Image canvas (Image::ARGB, g.getWidth(), g.getHeight(), true, NativeImageType());
    for (int n = 0; n < 5; ++n) for (auto& s : cs)
    {
        g.setVisible (s.shown); q.showSide = s.side; d.send ({ 300, 20 }, 0); pump (120); auto draw = [&] { Graphics c (canvas); g.paintEntireComponent (c, true); }; for (int k = 0; k < 40; ++k) { t.go (1, 5); if (s.shown) draw(); }      /* warm up: the first pictures after a hidden scene take much longer */
        const double t0 = Time::getMillisecondCounterHiRes(), c0 = cpuSeconds(); int o = 0, frames = 0; double shown = t0; while (Time::getMillisecondCounterHiRes() - t0 < 1250) { if (Time::getMillisecondCounterHiRes() - shown > 33) { shown = Time::getMillisecondCounterHiRes(); if (s.shown) { draw(); ++frames; } } /* a locked or covered screen paints nothing by itself */ while (o * 512 / 48.0 < Time::getMillisecondCounterHiRes() - t0) { t.go (1, 0); ++o; } if (s.hover) { const float x = (float) std::fmod ((Time::getMillisecondCounterHiRes() - t0) * 0.0008, 1.0); d.send (s.over ? d.at (g, { g.xOf (120 * std::pow (60.0f, x)), g.yOf (-6) }) : juce::Point<float> (120 + 700 * x, 75), 0); } else pump (4); } s.frames.push_back (frames); s.each.push_back ((cpuSeconds() - c0) / ((Time::getMillisecondCounterHiRes() - t0) * 0.001) * 100);
    }
    auto median = [] (std::vector<double> v) { std::sort (v.begin(), v.end()); return v[v.size() / 2]; };
    for (auto& s : cs) { auto v = s.each; for (size_t i = 0; i < v.size(); ++i) v[i] -= cs[s.over ? 3 : &s - cs.data() > 1 ? 1 : 0].each[i]; const double more = median (v); say (String (s.name).paddedRight (' ', 46) + "CPU " + String (median (s.each), 2) + " %   frames " + String (median (s.frames), 0) + "/round   " + String (&s - cs.data() > 1 ? "adds " : "share ") + String (more, 2) + " %"); if (s.side || s.over) check (more < 1.5, String (s.name) + " " + String (more, 2) + " %"); }
    check (allocs == 0, "no allocation on the audio thread");
}
