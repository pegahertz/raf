#include "Rack.h"
#include "Envelope.h"
#include "PitchTracker.h"

Rack::Rack()
{
    for (int i = 0; i < kNumLanes; ++i) lanes.add (new Lane (i));
    macros = new Node(); macros->id = kMacroNodeId; macros->type = "macros"; macros->name = "Macro";
    for (int i = 0; i < kNumMacros; ++i) { macros->add (P::pct (("m" + juce::String (i + 1)).toRawUTF8(), "Macro", 0)); macroNames[i] = "Macro " + juce::String (i + 1); }
    master = new Node(); master->id = kMasterId; master->type = "master"; master->name = "Master";
    master->add (P::pct ("mix", "Dry/Wet", 1)); master->add (P::lin ("out", "Output", -60, 12, 0, "dB")); master->add (P::choice ("prot", "Protect", OutputGuard::names(), OutputGuard::off).fixed());
    split = new Node(); split->id = kSplitId; split->type = "split"; split->name = "Crossover"; split->add (P::log ("x1", "X-Over 1", 30, 16000, 150, "Hz")); split->add (P::log ("x2", "X-Over 2", 30, 16000, 1200, "Hz")); split->add (P::log ("x3", "X-Over 3", 30, 16000, 5000, "Hz"));
    presetName = "Init";
    for (auto* v : { &laneL, &laneR, &dryL, &dryR, &modL, &modR, &inL, &inR, &sumL, &sumR, &mDryL, &mDryR, &sideL, &sideR, &refL, &refR }) v->assign ((size_t) kMaxBlock, 0.0f); bandBuf.assign ((size_t) kMaxBlock * 8, 0.0f); histL.assign ((size_t) kHist, 0.0f); histR.assign ((size_t) kHist, 0.0f);
    segMidi.ensureSize (8192);
    for (int i = 0; i < kNumHostSlots; ++i) hostSeen[i] = idleSeen[i] = -1; rebuild(); resetHistory(); startTimerHz (10);
}

Rack::~Rack()
{
    stopTimer();
    for (auto* l : lanes) for (auto* m : l->modules) if (auto* h = dynamic_cast<HostedModule*> (m)) h->closeWindow();
}

//============================================================================== graph
Rack::DelayNode::Ptr Rack::getDelay (int key, int length)
{
    if (length <= 0) { delays.erase (key); return nullptr; }
    auto& d = delays[key]; if (d == nullptr || d->d.len != length) { d = new DelayNode(); d->d.setLength (length); } return d;
}

Rack::GraphNode Rack::makeNode (Node* n) const
{
    GraphNode g; g.node = n;
    for (auto* c : conns)
    {
        if (c->target != n->id) continue; const int p = n->indexOf (c->param); if (p < 0) continue; int src = -1;
        if (c->source >= kMacroIdBase && c->source < kMacroIdBase + kNumMacros) src = c->source - kMacroIdBase;
        else for (int i = 0; i < mods.size(); ++i) if (mods.getObjectPointerUnchecked (i)->id == c->source) src = kNumMacros + i;
        if (src < 0 || src >= kMaxSources) continue; GraphConn gc { c, src, p }; auto& def = n->params.getObjectPointerUnchecked (p)->def;
        if (src >= kNumMacros && mods.getObjectPointerUnchecked (src - kNumMacros)->tracksPitch() && PitchLink::applies (def)) { gc.pitch = true; gc.scale = PitchLink::scale (def); gc.offset = PitchLink::offset (def); } g.conns.push_back (gc);
    }
    std::stable_sort (g.conns.begin(), g.conns.end(), [] (auto& a, auto& b) { return a.param < b.param; });
    return g;
}

// For two-faced settings such as Rate (Hz / note) the slot drives the knob that is valid at the moment. If the other one is bound to another slot it is left alone
Param* Rack::slotTarget (int s, Node& n) const
{
    auto* a = n.find (hostSlots[s].param); if (a == nullptr || a->def.twinId.isEmpty()) return a; auto* b = n.find (a->def.twinId); if (b == nullptr) return a;
    for (int o = 0; o < kNumHostSlots; ++o) if (o != s && hostSlots[o].node == n.id && hostSlots[o].param == b->def.id) return a; return twinActive (*a, n.find (a->def.condId)) ? b : a;
}

// Audio thread (message thread while audio is not running). Only when a new value arrives from FL: a knob turned in the UI is not overwritten
void Rack::drive (const HostBind& b, float v)
{
    if (b.hosted != nullptr) { b.hosted->automate (b.param, v); return; } auto* p = b.b != nullptr && twinActive (*b.a, b.mode) ? b.b : b.a; p->base.store (v, std::memory_order_relaxed);
}
void Rack::applyHostSlotsIdle()
{
    const auto last = lastProcess.load(); if (last != 0 && juce::Time::getMillisecondCounter() - last < 150) return; Graph::Ptr g; { const juce::SpinLock::ScopedLockType sl (graphLock); g = current; } if (g == nullptr) return;
    for (auto& b : g->binds) { const float v = hostValue[b.slot]; if (juce::exactlyEqual (v, idleSeen[b.slot])) continue; idleSeen[b.slot] = v; drive (b, v); }
}

// Binds the slots to the current knobs. The value on FL's side is matched before the audio thread sees the new graph.
void Rack::bindHostSlots()
{
    for (int s = 0; s < kNumHostSlots; ++s)
    {
        auto& h = hostSlots[s]; Node* n = h.node != 0 ? findNode (h.node) : nullptr; if (n == nullptr) { h.node = 0; h.param = {}; }
        Param::Ptr p = n != nullptr ? slotTarget (s, *n) : nullptr; h.label = p != nullptr ? n->name + " " + p->def.name : juce::String();
        if (p == h.bound) continue;
        if (h.bound != nullptr && h.bound->hostSlot == s) { h.bound->hostSlot = -1; h.bound->onHost = nullptr; h.bound->onHostGesture = nullptr; }
        h.bound = p; if (p == nullptr) continue;
        p->hostSlot = s; p->onHost = [this, s] (float v) { hostValue[s] = v; if (onHostValue) onHostValue (s, v); }; p->onHostGesture = [this, s] (bool b) { if (onHostGesture) onHostGesture (s, b); };
        p->onHost (p->base.load());
    }
}

int Rack::assignHostSlot (int nodeId, const juce::String& param)
{
    auto* n = findNode (nodeId); auto* p = n != nullptr && isDynamic (nodeId) ? n->find (param) : nullptr; if (p == nullptr || p->def.noMod) return -1; if (p->hostSlot >= 0) return p->hostSlot;
    for (int s = 0; s < kNumHostSlots; ++s) if (hostSlots[s].node == 0) { { const juce::ScopedLock ml (modelLock); hostSlots[s].node = nodeId; hostSlots[s].param = param; } changed(); return s; }
    return -1;
}
void Rack::clearHostSlot (int s) { { const juce::ScopedLock ml (modelLock); hostSlots[s].node = 0; hostSlots[s].param = {}; } changed(); }
bool Rack::hasFreeHostSlot() const { for (auto& h : hostSlots) if (h.node == 0) return true; return false; }
juce::String Rack::hostSlotLabel (int s) const { const juce::ScopedLock ml (modelLock); return hostSlots[s].label; }

void Rack::rebuild()
{
    buildGraph(); juce::String now; for (auto& h : hostSlots) now << h.label << "\n"; for (auto& m : macroNames) now << m << "\n";
    if (now != shownNames) { shownNames = now; if (onHostSlotsChanged) onHostSlotsChanged(); }      // parameter names in FL
}

// If a modulator drives a setting of another modulator the source is computed first. In a loop the first modulator of the list starts and
// reads its source from the previous 32-sample chunk (lastMods): no endless loop, all values stay within 0..1
void Rack::orderMods (Graph& g) const
{
    const int n = (int) g.mods.size(); g.order.clear();
    if (! modOrder) { for (int i = 0; i < n; ++i) g.order.push_back (i); return; }

    std::vector<std::vector<int>> needs ((size_t) n);
    for (int i = 0; i < n; ++i)
        for (auto& c : g.mods[(size_t) i].conns)
            if (const int s = c.src - kNumMacros; s >= 0 && s != i && s < n) needs[(size_t) i].push_back (s);

    std::vector<bool> done ((size_t) n);
    auto waits = [&] (int i) { for (int s : needs[(size_t) i]) if (! done[(size_t) s]) return true; return false; };
    auto inLoop = [&] (int i)
    {
        std::vector<bool> seen ((size_t) n); std::vector<int> todo { i };
        while (! todo.empty()) { const int k = todo.back(); todo.pop_back(); for (int s : needs[(size_t) k]) { if (s == i) return true; if (! done[(size_t) s] && ! seen[(size_t) s]) { seen[(size_t) s] = true; todo.push_back (s); } } }
        return false;
    };
    while ((int) g.order.size() < n)
    {
        int next = -1;
        for (int i = 0; i < n && next < 0; ++i) if (! done[(size_t) i] && ! waits (i)) next = i;
        for (int i = 0; i < n && next < 0; ++i) if (! done[(size_t) i] && inLoop (i)) next = i;
        done[(size_t) next] = true; g.order.push_back (next);
    }
}

// Tells the host how long to keep rendering after the last note. Reverb decays for up to 30 s; a Delay, a frozen Spectral FX or a hosted plugin can go on for longer than any number, and 32 s is where we stop
static double tailOf (const Module& m)
{
    if (m.isHosted()) return 32; for (auto* t : { "reverb", "delay", "grain", "spect", "reson", "comb" }) if (m.type == t) return 32;
    for (auto* t : { "revers", "stutter", "tape", "vari", "tshape" }) if (m.type == t) return 8;      // play back up to a few bars
    for (auto* t : { "chorus", "flanger", "phaser", "disp", "pitch" }) if (m.type == t) return 1; return 0;
}

void Rack::buildGraph (bool rendering)
{
    const juce::ScopedLock ml (modelLock); if (! rendering) bindHostSlots(); const bool fast = wantsLive();
    Graph::Ptr g = new Graph(); int laneLat[kNumLanes] {}; juce::uint64 modes = 0;
    for (int i = 0; i < kNumLanes; ++i)
    {
        auto* L = lanes.getObjectPointerUnchecked (i); auto& gl = g->lanes[i]; static_cast<GraphNode&> (gl) = makeNode (L); gl.lane = L; gl.link = i < bands ? i < bands - 1 : L->link && i < kNumLanes - 1; gl.mono = bands == kMidSide && i < kMidSide;
        for (auto* m : L->modules)
        {
            GraphModule gm; static_cast<GraphNode&> (gm) = makeNode (m); gm.m = m; gm.hosted = dynamic_cast<HostedModule*> (m); m->lowLatency = fast; gm.skip = fast && m->bypassedInLive(); if (gm.skip) modes = modes * 1000003u + (juce::uint64) (m->id * 16 + 15); m->syncConfig (sampleRate); gm.cfg = m->cfg; if (m->cfgKey != 0) modes = modes * 1000003u + (juce::uint64) (m->id * 16 + m->cfgKey);
            const int lat = gm.skip ? 0 : m->latency(); gm.sideAt = sideAlign && m->canHearSide() ? laneLat[i] : -1; laneLat[i] += lat; gm.dly = getDelay (1000 + m->id, lat); gl.modules.push_back (std::move (gm));
        }
        gl.dry = getDelay (i, laneLat[i]);
    }
    for (int i = 0; i < kNumLanes;)
    {
        int e = i; while (g->lanes[e].link) ++e; int mx = 0; for (int k = i; k <= e; ++k) mx = juce::jmax (mx, laneLat[k]);
        for (int k = i; k <= e; ++k) { g->lanes[k].align = getDelay (100 + k, mx - laneLat[k]); for (auto& gm : g->lanes[k].modules) if (gm.sideAt >= 0) gm.sideAt += g->latency; }     // latency alignment of parallel paths
        if (i == 0) g->msDry = getDelay (997, bands == kMidSide ? mx : 0); g->latency += mx; i = e + 1;
    }
    // The latency reported to FL is the sum of all lanes; a parallel path fills up the difference. So FL's PDC does not move when the mode or serial/parallel changes
    { int sum = 0; for (int x : laneLat) sum += x; g->pad = getDelay (998, sum - g->latency); g->latency = sum; }
    if (bands > kMidSide && linSplit && ! fast)
    {
        if (linXover == nullptr || ! juce::exactlyEqual (linXover->sampleRate, sampleRate)) { float hz[3]; for (int k = 0; k < 3; ++k) { auto* p = split->params[k].get(); hz[k] = p->def.toValue (p->base.load()); if (k > 0) hz[k] = juce::jmax (hz[k], hz[k - 1] * 1.25f); } linXover = new LinCrossover (sampleRate, hz); }
        g->lin = linXover; g->latency += linXover->latency();
    }
    else linXover = nullptr;
    // The sidechain is read with the same delay as the sound that reaches the module's input; the reported latency does not change
    { const int first = g->lin != nullptr ? g->lin->latency() : 0; int far = 0; for (auto& gl : g->lanes) for (auto& gm : gl.modules) if (gm.sideAt >= 0) { gm.sideAt += first; far = juce::jmax (far, gm.sideAt); }
      if (far == 0) sideRing = nullptr; else if (sideRing == nullptr || sideRing->mask + 1 < far + kMaxBlock) sideRing = new SideRing (juce::nextPowerOfTwo (far + kMaxBlock)); g->side = sideRing; }
    if (const int m = fast ? (int) OutputGuard::off : protection(); m == OutputGuard::off) guard = nullptr; else if (guard == nullptr || guard->mode != m || ! juce::exactlyEqual (guard->sampleRate, sampleRate)) guard = new OutputGuard (m, sampleRate);
    g->guard = guard;
    if (const int need = juce::nextPowerOfTwo (juce::jmax (8192, g->fullLatency() + kMaxBlock)); pastInput == nullptr || pastInput->mask + 1 < need) pastInput = new SideRing (need); g->past = pastInput;
    { double tail = 0; for (auto* l : lanes) for (auto* m : l->modules) tail = juce::jmax (tail, tailOf (*m)); tailSec = tail; }
    for (auto* m : mods) { GraphMod gm; static_cast<GraphNode&> (gm) = makeNode (m); gm.m = m; g->mods.push_back (std::move (gm)); } orderMods (*g);
    // Host Param bindings. Pairs go last: if Sync changes in the same block it is applied first
    for (int pass = 0; pass < 2; ++pass) for (int s = 0; s < kNumHostSlots; ++s)
    {
        auto& h = hostSlots[s]; auto* n = h.node != 0 ? findNode (h.node) : nullptr; const int i = n != nullptr ? n->indexOf (h.param) : -1; if (i < 0) continue; auto* a = n->params[i].get(); auto* b = a->def.twinId.isEmpty() ? nullptr : n->find (a->def.twinId);
        for (int o = 0; b != nullptr && o < kNumHostSlots; ++o) if (o != s && hostSlots[o].node == h.node && hostSlots[o].param == b->def.id) b = nullptr;
        if ((b != nullptr) == (pass == 1)) g->binds.push_back ({ n, s, i, a, b, b != nullptr ? n->find (a->def.condId) : nullptr, dynamic_cast<HostedModule*> (n) });
    }
    // Modulators whose chain never reaches a sound are not computed at all (including A -> B -> nowhere)
    for (bool again = true; again;)
    {
        again = false;
        for (auto& gm : g->mods) if (! gm.used) for (auto* c : conns)
        {
            if (c->source != gm.m->id) continue; auto* target = findNode (c->target); if (target == nullptr || target->indexOf (c->param) < 0) continue;
            bool live = true; for (auto& o : g->mods) if (o.m->id == c->target) live = o.used; if (live) { gm.used = again = true; break; }
        }
    }
    for (auto& gm : g->mods) gm.m->connected = gm.used;
    g->bands = bands; g->layout = (juce::uint64) bands | (g->lin != nullptr ? 1u << 20 : 0u) | (juce::uint64) (guard != nullptr ? guard->mode : 0) << 21 | modes << 24; for (int i = bands; i < kNumLanes; ++i) if (g->lanes[i].link) g->layout |= 16u << i; g->split = makeNode (split.get()); g->master = makeNode (master.get()); g->macros = makeNode (macros.get()); g->masterDry = getDelay (999, g->latency);
    Graph::Ptr old; { const juce::SpinLock::ScopedLockType sl (graphLock); old = current; current = g; }
    liveBuilt = fast; if (old != nullptr) retired.push_back (old);
    if (const int all = g->latency + guardLatency(); all != latency) { latency = all; if (rendering) latencyOwed = true; else if (onLatencyChanged) onLatencyChanged (latency); }
}
// Does the phase mode or the protection differ from the one in the built graph (knob, automation, undo)
bool Rack::configStale() const
{
    const juce::ScopedLock ml (modelLock); if (liveBuilt != wantsLive()) return true; if (! liveBuilt && protection() != (guard != nullptr ? guard->mode : 0)) return true; for (auto* l : lanes) for (auto* m : l->modules) if (m->config() != m->cfgKey) return true; return false;
}

void Rack::collectGarbage()
{
    const juce::ScopedLock ml (modelLock);
    // Old graphs that only we still reference are deleted here (on the message thread)
    retired.erase (std::remove_if (retired.begin(), retired.end(), [] (auto& g) { return g->getReferenceCount() == 1; }), retired.end());
    for (auto* l : lanes) for (auto* m : l->modules) m->sweep(); for (auto& m : parked) m.second->sweep();
}

void Rack::timerCallback()
{
    if (latencyOwed.exchange (false) && onLatencyChanged) onLatencyChanged (latency);
    if (pending != nullptr) { if (muted || juce::Time::getMillisecondCounter() - switchStart > 300) flushSwitch(); return; }
    bool dirty = false;
    for (auto* l : lanes) for (auto* m : l->modules) if (auto* h = dynamic_cast<HostedModule*> (m)) if (h->latencyDirty.exchange (false)) dirty = true;
    for (int s = 0; s < kNumHostSlots && ! dirty; ++s) if (auto* n = hostSlots[s].node != 0 ? findNode (hostSlots[s].node) : nullptr) dirty = slotTarget (s, *n) != hostSlots[s].bound.get();      // Sync changed: the slot moves to the other Rate
    if (dirty || configStale()) rebuild();
    collectGarbage(); finishMatch();
}

//============================================================================== Match
void Rack::startMatch() { matchFrom = master->params[1]->base.load(); matchStart = juce::Time::getMillisecondCounter(); match.start(); }
void Rack::finishMatch()
{
    const int s = match.state.load(); if (s == LoudnessMatch::idle) return; auto& p = *master->params[1];
    if (! juce::exactlyEqual (p.base.load(), matchFrom)) { match.cancel(); return; }      // Output was turned while measuring: the user's hand wins
    if (s == LoudnessMatch::listening) { if (juce::Time::getMillisecondCounter() - matchStart < 4000) return; }      // no audio is running
    const bool ok = s == LoudnessMatch::done; const float db = match.result.load(), now = p.def.toValue (matchFrom), to = juce::jlimit (-60.0f, 12.0f, now + db); match.cancel(); matchNote.ok = ok; matchNote.db = ok ? to - now : 0; matchNote.limited = ok && std::abs (now + db - to) > 0.05f; ++matchNote.serial; if (! ok) return;
    commit(); p.setByUser (p.def.toNorm (to)); commit();      // a single undo step: a half-finished change gets its own step first
}

void Rack::changed() { rebuild(); sendChangeMessage(); }

static int bandMode (int n) { return n >= 4 ? 4 : n >= kMidSide ? n : 0; }
void Rack::setSideAligned (bool b) { if (b == sideAlign) return; { const juce::ScopedLock ml (modelLock); sideAlign = b; } changed(); }
void Rack::setLive (bool b) { if (b == live) return; live = b; changed(); }
void Rack::setBands (int n) { n = bandMode (n); if (n == bands) return; { const juce::ScopedLock ml (modelLock); bands = n; } changed(); }
void Rack::setLinearSplit (bool b) { if (b == linSplit) return; { const juce::ScopedLock ml (modelLock); linSplit = b; } changed(); }

bool Rack::laneUsed (int i) const
{
    auto& l = lane (i); if (! l.modules.isEmpty() || ! l.on || l.mute || l.solo || (l.link && i < kNumLanes - 1) || (i > 0 && lane (i - 1).link)) return true;
    for (auto* p : l.params) if (std::abs (p->base.load() - p->defaultNorm()) > 1.0e-4f) return true;
    for (auto* c : conns) if (c->target == l.id) return true; return false;
}
int Rack::usedLanes() const { for (int i = kNumLanes; --i >= 0;) if (laneUsed (i)) return i + 1; return 0; }

//============================================================================== model
Module::Ptr Rack::addInternal (int li, int pos, const juce::String& type)
{
    auto m = createInternalModule (type); if (m == nullptr) return nullptr;
    m->prepare (sampleRate, kMaxBlock);
    { const juce::ScopedLock ml (modelLock); m->id = newId(); lane (li).modules.insert (pos, m.get()); }
    changed(); return m;
}

Module::Ptr Rack::addHosted (int li, int pos, const juce::PluginDescription& d, juce::String& error)
{
    HostedModule::Ptr h = new HostedModule(); error = h->load (d, sampleRate, true); if (error.isNotEmpty()) return nullptr;
    h->setNonRealtime (nonRealtime);
    { const juce::ScopedLock ml (modelLock); h->id = newId(); lane (li).modules.insert (pos, h.get()); }
    changed(); return h.get();
}

bool Rack::findModule (int id, int& li, int& pos) const
{
    for (int i = 0; i < kNumLanes; ++i) for (int k = 0; k < lane (i).modules.size(); ++k) if (lane (i).modules.getObjectPointerUnchecked (k)->id == id) { li = i; pos = k; return true; }
    return false;
}

void Rack::removeModule (int id)
{
    int li, pos; if (! findModule (id, li, pos)) return;
    if (auto* h = dynamic_cast<HostedModule*> (lane (li).modules.getObjectPointerUnchecked (pos))) h->closeWindow();
    {
        const juce::ScopedLock ml (modelLock); lane (li).modules.remove (pos); delays.erase (1000 + id);
        for (int i = conns.size(); --i >= 0;) if (conns.getObjectPointerUnchecked (i)->target == id) conns.remove (i);
    }
    changed();
}

void Rack::moveModule (int id, int li, int pos)
{
    int a, b; if (! findModule (id, a, b)) return; if (a == li && (pos == b || pos == b + 1)) return;
    { const juce::ScopedLock ml (modelLock); Module::Ptr m = lane (a).modules.getObjectPointerUnchecked (b); lane (a).modules.remove (b); if (a == li && pos > b) --pos; lane (li).modules.insert (pos, m.get()); }
    changed();
}

Module::Ptr Rack::duplicateModule (int id, int li, int pos)
{
    int a, b; if (! findModule (id, a, b)) return nullptr;
    auto t = moduleToTree (*lane (a).modules.getObjectPointerUnchecked (b), false); auto m = moduleFromTree (t, newId()); if (m == nullptr) return nullptr;
    {
        const juce::ScopedLock ml (modelLock); lane (li).modules.insert (pos, m.get()); juce::ReferenceCountedArray<Connection> add;
        for (auto* c : conns) if (c->target == id) { Connection::Ptr n = new Connection(); n->source = c->source; n->target = m->id; n->param = c->param; n->amount = c->amount.load(); add.add (n.get()); }
        conns.addArray (add);
    }
    changed(); return m;
}

void Rack::retryHosted (int id)
{
    int li, pos; if (! findModule (id, li, pos)) return; auto* old = dynamic_cast<HostedModule*> (lane (li).modules.getObjectPointerUnchecked (pos)); if (old == nullptr || old->inst != nullptr) return;
    const auto saved = old->savedTree; HostedModule::Ptr h = new HostedModule(); h->id = id; h->load (HostedModule::descriptionFrom (saved), sampleRate, true); h->restoreFrom (saved); h->setNonRealtime (nonRealtime);
    { const juce::ScopedLock ml (modelLock); lane (li).modules.set (pos, h.get()); } changed();
}

Modulator::Ptr Rack::addModulator (const juce::String& type)
{
    if (mods.size() >= kMaxMods) return nullptr; auto m = createModulator (type); if (m == nullptr) return nullptr; m->prepare (sampleRate);
    { const juce::ScopedLock ml (modelLock); m->id = newId(); mods.add (m.get()); }
    changed(); return m;
}

void Rack::removeModulator (int id)
{
    {
        const juce::ScopedLock ml (modelLock);
        for (int i = mods.size(); --i >= 0;) if (mods.getObjectPointerUnchecked (i)->id == id) mods.remove (i);
        for (int i = conns.size(); --i >= 0;) { auto* c = conns.getObjectPointerUnchecked (i); if (c->source == id || c->target == id) conns.remove (i); }
    }
    changed();
}

Connection::Ptr Rack::findConnection (int s, int t, const juce::String& p) const
{
    for (auto* c : conns) if (c->source == s && c->target == t && c->param == p) return c; return nullptr;
}

Connection::Ptr Rack::connect (int s, int t, const juce::String& p, float amt)
{
    if (auto c = findConnection (s, t, p)) { c->amount = juce::jlimit (-1.0f, 1.0f, amt); return c; }
    auto* n = findNode (t); if (n == nullptr || n->find (p) == nullptr || n->find (p)->def.noMod || t == kMacroNodeId) return nullptr;
    Connection::Ptr c = new Connection(); c->source = s; c->target = t; c->param = p; c->amount = juce::jlimit (-1.0f, 1.0f, amt);
    { const juce::ScopedLock ml (modelLock); conns.add (c.get()); for (auto* m : mods) if (m->id == t && s >= kFirstDynamicId) modOrder = true; } changed(); return c;
}

Connection::Ptr Rack::link (int s, Node& n, Param& p)
{
    auto* m = dynamic_cast<Modulator*> (findNode (s)); if (m == nullptr || ! m->tracksPitch() || ! PitchLink::applies (p.def)) return connect (s, n.id, p.def.id, 0.3f);
    auto c = connect (s, n.id, p.def.id, 1.0f); if (c != nullptr) p.setByUser (0); return c;      // knob at the bottom: the target is the note itself
}

float Rack::modulation (const Connection& c, const ParamDef& d) const
{
    const float a = c.amount; if (c.source >= kMacroIdBase && c.source < kMacroIdBase + kNumMacros) return a * macroOut[c.source - kMacroIdBase].load();
    for (auto* m : mods) if (m->id == c.source) { if (! m->connected) return 0; if (! m->tracksPitch() || ! PitchLink::applies (d)) return a * m->out.load(); auto* g = m->find ("depth"); return a * (g != nullptr ? g->live.load() : 1.0f) * (PitchLink::offset (d) + PitchLink::scale (d) * m->noteUi.load()); }
    return 0;
}

void Rack::disconnect (const Connection* c) { { const juce::ScopedLock ml (modelLock); conns.removeObject (const_cast<Connection*> (c)); } changed(); }

Node* Rack::findNode (int id) const
{
    if (id == kSplitId) return split.get(); if (id == kMasterId) return master.get(); if (id == kMacroNodeId) return macros.get();
    for (auto* l : lanes) { if (l->id == id) return l; for (auto* m : l->modules) if (m->id == id) return m; }
    for (auto* m : mods) if (m->id == id) return m; return nullptr;
}

juce::String Rack::sourceName (int id) const
{
    if (id >= kMacroIdBase && id < kMacroIdBase + kNumMacros) return macroNames[id - kMacroIdBase];
    int n = 0; for (auto* m : mods) { ++n; if (m->id == id) return m->name + " " + juce::String (n); } return "?";
}

void Rack::clear()
{
    juce::ValueTree t ("RAF"); t.setProperty ("name", "Init", nullptr); fromTree (t);
}

//============================================================================== state
void Rack::paramsToTree (const Node& n, juce::ValueTree& t) { for (auto* p : n.params) t.setProperty ("p_" + p->def.id, p->base.load(), nullptr); }
void Rack::paramsFromTree (Node& n, const juce::ValueTree& t)
{
    for (auto* p : n.params) { const juce::Identifier k ("p_" + p->def.id); p->setBase (t.hasProperty (k) ? (float) t[k] : p->defaultNorm()); }
}

juce::ValueTree Rack::moduleToTree (Module& m, bool allowCached)
{
    juce::ValueTree t ("MODULE"); t.setProperty ("type", m.type, nullptr); t.setProperty ("id", m.id, nullptr); t.setProperty ("bypass", m.bypass.load(), nullptr); t.setProperty ("collapsed", m.collapsed, nullptr);
    if (auto* h = dynamic_cast<HostedModule*> (&m)) h->saveTo (t, allowCached); else { paramsToTree (m, t); m.saveExtra (t); }
    return t;
}

Module::Ptr Rack::moduleFromTree (const juce::ValueTree& t, int id)
{
    Module::Ptr m; const auto type = t["type"].toString();
    if (type == "vst3")
    {
        HostedModule::Ptr h = new HostedModule(); h->load (HostedModule::descriptionFrom (t), sampleRate, false); h->restoreFrom (t); h->setNonRealtime (nonRealtime); m = h.get();
    }
    else { m = createInternalModule (type); if (m == nullptr) return nullptr; paramsFromTree (*m, t); m->prepare (sampleRate, kMaxBlock); m->loadExtra (t); }
    m->id = id; m->bypass = (bool) t["bypass"]; m->collapsed = (bool) t["collapsed"]; return m;
}

juce::ValueTree Rack::toTree (bool allowCached)
{
    const juce::ScopedLock ml (modelLock); juce::ValueTree t ("RAF"); t.setProperty ("version", kStateVersion, nullptr); t.setProperty ("bands", bands, nullptr); if (linSplit) t.setProperty ("linSplit", true, nullptr); t.setProperty ("sideAlign", sideAlign, nullptr); t.setProperty ("modOrder", modOrder, nullptr); t.setProperty ("lanes", shownLanes, nullptr); t.setProperty ("name", presetName, nullptr);
    for (int i = 0; i < kNumMacros; ++i) t.setProperty ("macro" + juce::String (i + 1), macroNames[i], nullptr);
    juce::ValueTree mt ("MACROS"), ms ("MASTER"); paramsToTree (*macros, mt); paramsToTree (*master, ms); juce::ValueTree st ("SPLIT"); paramsToTree (*split, st); t.appendChild (mt, nullptr); t.appendChild (ms, nullptr); t.appendChild (st, nullptr);
    for (auto* l : lanes)
    {
        juce::ValueTree lt ("LANE"); lt.setProperty ("on", l->on.load(), nullptr); lt.setProperty ("mute", l->mute.load(), nullptr); lt.setProperty ("solo", l->solo.load(), nullptr); lt.setProperty ("link", l->link.load(), nullptr); paramsToTree (*l, lt);
        for (auto* m : l->modules) lt.appendChild (moduleToTree (*m, allowCached), nullptr); t.appendChild (lt, nullptr);
    }
    for (auto* m : mods) { juce::ValueTree x ("MODULATOR"); x.setProperty ("type", m->type, nullptr); x.setProperty ("id", m->id, nullptr); paramsToTree (*m, x); m->saveExtra (x); t.appendChild (x, nullptr); }
    for (int s = 0; s < kNumHostSlots; ++s) if (hostSlots[s].node != 0) { juce::ValueTree x ("HOST"); x.setProperty ("slot", s, nullptr); x.setProperty ("node", hostSlots[s].node, nullptr); x.setProperty ("param", hostSlots[s].param, nullptr); t.appendChild (x, nullptr); }
    for (auto* c : conns) { juce::ValueTree x ("CONN"); x.setProperty ("src", c->source, nullptr); x.setProperty ("dst", c->target, nullptr); x.setProperty ("param", c->param, nullptr); x.setProperty ("amt", c->amount.load(), nullptr); t.appendChild (x, nullptr); }
    return t;
}

// The envelope knobs had other ranges in the first version: ms values and modulation amounts are preserved
static juce::ValueTree upgradeEnvelopes (const juce::ValueTree& in)
{
    struct Old { const char* id; double min, max; }; static const Old times[] { { "att", 0.5, 5000 }, { "hold", 0.5, 2000 }, { "dec", 1, 8000 }, { "rel", 1, 8000 } };
    auto isOld = [] (const juce::ValueTree& c) { return c.hasType ("MODULATOR") && c["type"].toString() == "env" && ! c.hasProperty ("p_sync"); };
    bool any = false; for (auto c : in) any = any || isOld (c); if (! any) return in;
    auto t = in.createCopy(); juce::Array<int> ids; const double span = std::log ((double) Envelope::maxMs / Envelope::minMs);
    for (auto c : t) if (isOld (c))
    {
        for (auto& o : times) { const juce::Identifier k ("p_" + juce::String (o.id)); if (c.hasProperty (k)) c.setProperty (k, Envelope::nearestNorm (0.001 * o.min * std::pow (o.max / o.min, (double) c[k]), false, 120), nullptr); }
        if (c.hasProperty ("p_trig")) c.setProperty ("p_trig", (float) juce::roundToInt ((double) c["p_trig"] * 2.0) / 3.0f, nullptr);
        c.setProperty ("p_sync", 0.0f, nullptr); ids.add ((int) c["id"]);
    }
    for (auto c : t) if (c.hasType ("CONN") && ids.contains ((int) c["dst"]))
        for (auto& o : times) if (c["param"].toString() == o.id) c.setProperty ("amt", (double) c["amt"] * std::log (o.max / o.min) / span, nullptr);
    return t;
}

// Version 3 made some effects' choice lists longer: choices stored as 0..1 and the modulation bound to them are converted to the new range
static juce::ValueTree upgradeModules (const juce::ValueTree& in)
{
    if ((int) in["version"] >= 3) return in; auto t = in.createCopy(); std::map<int, juce::String> types;
    for (auto lane : t) if (lane.hasType ("LANE")) for (auto m : lane)
    {
        const auto type = m["type"].toString(); types[(int) m["id"]] = type; auto scale = [&] (const char* k, double f) { if (m.hasProperty (k)) m.setProperty (k, (double) m[k] * f, nullptr); };
        if (type == "filter") scale ("p_type", 4.0 / 6.0); else if (type == "dist") { scale ("p_type", 6.0 / 8.0); if (! m.hasProperty ("p_os")) m.setProperty ("p_os", 1.0, nullptr); }
        else if (type == "delay" && m.hasProperty ("p_pp") && ! m.hasProperty ("p_mode")) m.setProperty ("p_mode", (double) m["p_pp"] >= 0.5 ? 0.5 : 0.0, nullptr);
    }
    for (auto c : t)
    {
        const bool conn = c.hasType ("CONN"); if (! conn && ! c.hasType ("HOST")) continue; const auto it = types.find ((int) c[conn ? "dst" : "node"]); if (it == types.end()) continue; const auto p = c["param"].toString(); double f = 1;
        if (it->second == "filter" && p == "type") f = 4.0 / 6.0; else if (it->second == "dist" && p == "type") f = 6.0 / 8.0; else if (it->second == "delay" && p == "pp") { f = 0.5; c.setProperty ("param", "mode", nullptr); }
        if (conn && f < 1) c.setProperty ("amt", (double) c["amt"] * f, nullptr);
    }
    return t;
}

// Version 4: the Drive > Quality list went from { 2x, 4x } to { 1x, 2x, 4x, Auto 2x, Auto 1x }. Old choices stay at a fixed 2x / 4x
static juce::ValueTree upgradeQuality (const juce::ValueTree& in)
{
    if ((int) in["version"] >= 4) return in; auto t = in.createCopy(); juce::Array<int> ids;
    for (auto lane : t) if (lane.hasType ("LANE")) for (auto m : lane) if (m["type"].toString() == "dist") { ids.add ((int) m["id"]); m.setProperty ("p_os", (double) m.getProperty ("p_os", 0.0) >= 0.5 ? 0.5 : 0.25, nullptr); }
    for (auto c : t) if (c.hasType ("CONN") && ids.contains ((int) c["dst"]) && c["param"].toString() == "os") c.setProperty ("amt", (double) c["amt"] * 0.25, nullptr);
    return t;
}

// Version 5 gave the Pitch Shifter its Poly engine and Multiband OTT smooth crossovers; version 6 gave OTT the clean upward follower; version 7 gave OTT its
// smooth gain and the dynamic bands of Pro EQ a new detector, Auto Release and a sidechain that is heard in full; version 8 gave thirteen effects a second engine (Fx27.h).
// Older modules lack the switch and open with the engine they were made with; newly added ones start with the new engine
static juce::ValueTree upgradeEngines (const juce::ValueTree& in)
{
    struct Engine { juce::String type, id; float old; };
    static const std::vector<Engine> engines = []
    {
        std::vector<Engine> e { { "pitch", "p_mode", 0 }, { "multi", "p_smooth", 0 }, { "multi", "p_linenv", 0 }, { "multi", "p_safe", 0 } };
        for (int b = 1; b <= 12; ++b) { const auto id = "p_b" + juce::String (b) + "_"; e.push_back ({ "proeq", id + "ra", 0 }); e.push_back ({ "proeq", id + "scm", 1 }); e.push_back ({ "proeq", id + "det", 0 }); }
        for (auto* type : { "dist", "limit", "reverb", "delay", "formant", "ladder", "chorus", "flanger", "phaser", "trans", "stutter", "revers", "tape" }) e.push_back ({ type, "p_v27", 0 });
        return e;
    }();
    auto t = in; bool copied = false;
    for (auto& e : engines) for (int l = 0; l < in.getNumChildren(); ++l) if (in.getChild (l).hasType ("LANE")) for (int i = 0; i < in.getChild (l).getNumChildren(); ++i)
    {
        const auto m = in.getChild (l).getChild (i); if (m["type"].toString() != e.type || m.hasProperty (e.id)) continue;
        if (! copied) { t = in.createCopy(); copied = true; } t.getChild (l).getChild (i).setProperty (e.id, e.old, nullptr);
    }
    return t;
}

// Before 2.3 modulators were computed in list order. If one is bound to a later one the old order is kept, so the sound stays the same bit for bit
static bool linksBackwards (const juce::ValueTree& t)
{
    std::map<int, int> place; for (auto c : t) if (c.hasType ("MODULATOR")) { const int i = (int) place.size(); place[(int) c["id"]] = i; }
    for (auto c : t) if (c.hasType ("CONN")) { const auto a = place.find ((int) c["src"]), b = place.find ((int) c["dst"]); if (a != place.end() && b != place.end() && a->second > b->second) return true; } return false;
}

// Before 2.2 the sidechain was not aligned to the latency inside the rack. So that an old project that listens to it (or may listen to it) stays the same, alignment opens switched off
static bool listensToSide (const juce::ValueTree& t)
{
    std::map<int, juce::String> watch;
    for (auto lane : t) if (lane.hasType ("LANE")) for (auto m : lane)
    {
        const auto type = m["type"].toString(); if (type == "vst3") return true; const juce::String p = type == "comp" || type == "gate" ? "sc" : type == "ring" ? "src" : ""; if (p.isEmpty()) continue;
        if ((double) m[juce::Identifier ("p_" + p)] > (type == "ring" ? 0.8 : 0.49)) return true; watch[(int) m["id"]] = p;
    }
    for (auto c : t) { const bool conn = c.hasType ("CONN"); if (! conn && ! c.hasType ("HOST")) continue; const auto it = watch.find ((int) c[conn ? "dst" : "node"]); if (it != watch.end() && it->second == c["param"].toString()) return true; } return false;
}

void Rack::fromTree (const juce::ValueTree& source) { if (! source.hasType ("RAF")) return; pending = nullptr; pendingSlot = -1; muteReq = false; replaceWith (source); }
void Rack::replaceWith (const juce::ValueTree& t) { auto p = prepareTree (t, true); commitTree (p); }      // if the output is faded down it stays down

void Rack::loadSmooth (const juce::ValueTree& source, std::function<void()> done)
{
    if (! source.hasType ("RAF")) return; if (pendingSlot >= 0) flushSwitch(); auto p = std::make_shared<Prepared> (prepareTree (source, false)); switchTo ([this, p, done] { commitTree (*p); commit(); if (done) done(); });
}

// If audio is running the output fades down first; of several quick picks only the last one is applied
void Rack::switchTo (std::function<void()> f)
{
    pendingSlot = -1; const auto now = juce::Time::getMillisecondCounter(), last = lastProcess.load(); if (last == 0 || now - last > 200) { pending = nullptr; muteReq = false; f(); return; }
    if (pending == nullptr) switchStart = now; pending = std::move (f); muteReq = true; startTimer (4);
}
void Rack::flushSwitch() { if (pending == nullptr) return; auto f = std::move (pending); pending = nullptr; pendingSlot = -1; startTimerHz (10); f(); muteReq = false; }

Rack::Prepared Rack::prepareTree (const juce::ValueTree& source, bool reuse)
{
    Prepared out; const auto t = upgradeEngines (upgradeQuality (upgradeModules (upgradeEnvelopes (source)))); out.tree = t; out.fresh = ! reuse;
    // Modules with the same id and type are reused: undo does not reload plugins from scratch
    std::map<int, Module::Ptr> oldM; if (reuse) for (auto* l : lanes) for (auto* m : l->modules) oldM[m->id] = m;
    if (reuse) for (auto* m : mods) out.mods[m->id] = m;

    auto& newLanes = out.lanes; newLanes.resize ((size_t) kNumLanes); auto& laneTrees = out.laneTrees; int& maxId = out.maxId; maxId = kFirstDynamicId - 1;
    for (auto c : t) if (c.hasType ("LANE") && (int) laneTrees.size() < kNumLanes)
    {
        auto& dst = newLanes[laneTrees.size()]; laneTrees.push_back (c);
        for (auto mt : c)
        {
            if (! mt.hasType ("MODULE")) continue; const int id = mt["id"]; maxId = juce::jmax (maxId, id); Module::Ptr m; auto it = oldM.find (id);
            if (it != oldM.end() && it->second->type == mt["type"].toString())
            {
                if (auto* h = dynamic_cast<HostedModule*> (it->second.get()))
                { if (h->inst != nullptr && h->desc.isDuplicateOf (HostedModule::descriptionFrom (mt))) { h->restoreFrom (mt); m = h; } }
                else { m = it->second; paramsFromTree (*m, mt); m->loadExtra (mt); }
                if (m != nullptr) { m->bypass = (bool) mt["bypass"]; m->collapsed = (bool) mt["collapsed"]; oldM.erase (it); }
            }
            if (m == nullptr && parking) m = unpark (mt, id); if (m == nullptr) m = moduleFromTree (mt, id); if (m != nullptr) dst.push_back (m);
        }
    }
    return out;
}

void Rack::commitTree (Prepared& in)
{
    const auto& t = in.tree; auto& newLanes = in.lanes; auto& laneTrees = in.laneTrees; auto& oldX = in.mods; int maxId = in.maxId;
    for (auto* l : lanes) for (auto* m : l->modules) if (auto* h = dynamic_cast<HostedModule*> (m)) { bool kept = false; for (auto& nl : newLanes) for (auto& x : nl) kept |= x.get() == m; if (! kept) h->closeWindow(); }
    if (parking) for (auto* l : lanes) for (auto* m : l->modules) { bool kept = false; for (auto& nl : newLanes) for (auto& x : nl) kept |= x.get() == m; if (! kept) parked[m->id] = m; }

    if (in.fresh) for (auto* l : lanes) l->snapParams = true; if (in.fresh) macros->snapParams = master->snapParams = split->snapParams = true;
    {
        const juce::ScopedLock ml (modelLock); presetName = t.getProperty ("name", "Init").toString();
        for (int i = 0; i < kNumMacros; ++i) macroNames[i] = t.getProperty ("macro" + juce::String (i + 1), "Macro " + juce::String (i + 1)).toString();
        paramsFromTree (*macros, t.getChildWithName ("MACROS")); paramsFromTree (*master, t.getChildWithName ("MASTER")); paramsFromTree (*split, t.getChildWithName ("SPLIT")); shownLanes = juce::jlimit (1, kNumLanes, (int) t.getProperty ("lanes", 3)); bands = bandMode ((int) t["bands"]); linSplit = (bool) t["linSplit"]; sideAlign = t.hasProperty ("sideAlign") ? (bool) t["sideAlign"] : ! listensToSide (t); modOrder = t.hasProperty ("modOrder") ? (bool) t["modOrder"] : ! linksBackwards (t);
        for (int i = 0; i < kNumLanes; ++i)
        {
            auto& l = lane (i); const auto lt = i < (int) laneTrees.size() ? laneTrees[(size_t) i] : juce::ValueTree ("LANE"); paramsFromTree (l, lt);
            l.on = (bool) lt.getProperty ("on", true); l.mute = (bool) lt.getProperty ("mute", false); l.solo = (bool) lt.getProperty ("solo", false); l.link = (bool) lt.getProperty ("link", false);
            l.modules.clear(); for (auto& m : newLanes[(size_t) i]) l.modules.add (m.get());
        }
        mods.clear(); conns.clear(); for (auto& h : hostSlots) { h.node = 0; h.param = {}; }
        for (auto c : t)
        {
            if (c.hasType ("MODULATOR") && mods.size() < kMaxMods)
            {
                const int id = c["id"]; maxId = juce::jmax (maxId, id); auto it = oldX.find (id); const bool kept = it != oldX.end() && it->second->type == c["type"].toString(); Modulator::Ptr m = kept ? it->second : createModulator (c["type"].toString()); if (m != nullptr && ! kept) m->prepare (sampleRate);
                if (m != nullptr) { m->id = id; paramsFromTree (*m, c); m->loadExtra (c); mods.add (m.get()); }
            }
            else if (c.hasType ("HOST") && juce::isPositiveAndBelow ((int) c["slot"], kNumHostSlots)) { auto& h = hostSlots[(int) c["slot"]]; h.node = c["node"]; h.param = c["param"].toString(); }
            else if (c.hasType ("CONN")) { Connection::Ptr x = new Connection(); x->source = c["src"]; x->target = c["dst"]; x->param = c["param"].toString(); x->amount = juce::jlimit (-1.0f, 1.0f, (float) c["amt"]); conns.add (x.get()); }
        }
        nextId = juce::jmax (nextId, maxId + 1);
    }
    changed();
}

void Rack::resetHistory() { undoStack.clear(); redoStack.clear(); lastState = toTree (true); }

void Rack::commit()
{
    if (restoring || pending != nullptr) return; for (int s = 0; s < kNumHostSlots; ++s) if (auto* n = hostSlots[s].node != 0 ? findNode (hostSlots[s].node) : nullptr; n != nullptr && slotTarget (s, *n) != hostSlots[s].bound.get()) { rebuild(); break; }
    if (configStale()) rebuild(); auto now = toTree (true); if (now.isEquivalentTo (lastState)) return;
    undoStack.push_back (lastState); if (undoStack.size() > 100) undoStack.erase (undoStack.begin()); redoStack.clear(); lastState = now; if (onEdited) onEdited(); sendChangeMessage();
}
void Rack::undo() { if (pendingSlot >= 0) flushSwitch(); if (undoStack.empty()) return; restoring = true; redoStack.push_back (lastState); lastState = undoStack.back(); undoStack.pop_back(); restoring = false; restoreStep (lastState); }
void Rack::redo() { if (pendingSlot >= 0) flushSwitch(); if (redoStack.empty()) return; restoring = true; undoStack.push_back (lastState); lastState = redoStack.back(); redoStack.pop_back(); restoring = false; restoreStep (lastState); }
// Undoing a patch change fades just like loading a patch
void Rack::restoreStep (const juce::ValueTree& t)
{
    auto go = [this, t] { restoring = true; replaceWith (t); restoring = false; if (onEdited) onEdited(); }; if (pending != nullptr || t["name"].toString() != presetName) switchTo (go); else go();
}

//============================================================================== A | B
static void eachModule (const juce::ValueTree& t, const std::function<void (const juce::ValueTree&, int)>& f) { for (auto l : t) if (l.hasType ("LANE")) for (auto m : l) if (m.hasType ("MODULE")) f (m, (int) m["id"]); }
static bool sameModule (Module& m, const juce::ValueTree& t)
{
    if (m.type != t["type"].toString()) return false; auto* h = dynamic_cast<HostedModule*> (&m); return h == nullptr || (h->inst != nullptr && h->desc.isDuplicateOf (HostedModule::descriptionFrom (t)));
}

// A module waiting on the closed side comes back silent and does not play its old tail
Module::Ptr Rack::unpark (const juce::ValueTree& t, int id)
{
    auto it = parked.find (id); if (it == parked.end()) return nullptr; auto m = it->second; if (! sameModule (*m, t)) return nullptr; parked.erase (it);
    if (auto* h = dynamic_cast<HostedModule*> (m.get())) { h->restoreFrom (t); h->inst->reset(); } else { paramsFromTree (*m, t); m->loadExtra (t); m->prepare (sampleRate, kMaxBlock); m->dropConfig(); }
    m->snapParams = true; m->declick.reset(); m->bypass = (bool) t["bypass"]; m->collapsed = (bool) t["collapsed"]; m->wetFade = m->bypass ? 0.0f : 1.0f; return m;
}
// Modules that exist on the other side but not here are prepared before the sound fades down
void Rack::preload (const juce::ValueTree& t)
{
    eachModule (t, [this] (const juce::ValueTree& mt, int id) { int l, p; if (findModule (id, l, p) && sameModule (*lane (l).modules.getObjectPointerUnchecked (p), mt)) return; if (auto it = parked.find (id); it != parked.end() && sameModule (*it->second, mt)) return; if (auto m = moduleFromTree (mt, id)) parked[id] = m; });
}
void Rack::prune()
{
    juce::Array<int> keep; eachModule (slots[1 - ab].state, [&] (const juce::ValueTree&, int id) { keep.add (id); }); for (auto it = parked.begin(); it != parked.end();) if (keep.contains (it->first)) ++it; else it = parked.erase (it);
}

void Rack::switchSlot (int s)
{
    s = s != 0 ? 1 : 0; if (pendingSlot >= 0) { if (s == ab) { pending = nullptr; pendingSlot = -1; muteReq = false; startTimerHz (10); sendChangeMessage(); } return; }
    if (s == ab) return; flushSwitch(); commit(); const auto before = toTree (false); const auto& to = slots[s].state;
    if (! to.isValid() || to.isEquivalentTo (before)) { applySlot (s, before); return; }      // both sides are the same: leave the sound alone
    preload (to); switchTo ([this, s, before] { applySlot (s, before); }); if (pending != nullptr) { pendingSlot = s; sendChangeMessage(); }
}
void Rack::applySlot (int s, const juce::ValueTree& before)
{
    auto &from = slots[ab], &to = slots[s]; from.state = before; from.undo = std::move (undoStack); from.redo = std::move (redoStack); ab = s; undoStack = std::move (to.undo); redoStack = std::move (to.redo); to.undo.clear(); to.redo.clear();
    if (to.state.isValid() && ! to.state.isEquivalentTo (before)) { restoring = parking = true; replaceWith (to.state); restoring = parking = false; }
    prune(); lastState = toTree (true); if (onEdited) onEdited(); sendChangeMessage();
}
void Rack::copySlot()
{
    flushSwitch(); commit(); auto& o = slots[1 - ab]; auto now = toTree (false); if (o.state.isValid() && ! o.state.isEquivalentTo (now)) { o.undo.push_back (o.state); o.redo.clear(); } o.state = now; prune(); if (onEdited) onEdited(); sendChangeMessage();
}
void Rack::slotsToTree (juce::ValueTree& t) const { const auto& o = slots[1 - ab].state; if (! o.isValid()) return; juce::ValueTree x ("AB"); x.setProperty ("active", ab, nullptr); x.appendChild (o.createCopy(), nullptr); t.appendChild (x, nullptr); }
void Rack::slotsFromTree (const juce::ValueTree& t)
{
    for (auto& s : slots) s = {}; ab = 0; const auto x = t.getChildWithName ("AB"); if (x.isValid()) { ab = (int) x["active"] != 0 ? 1 : 0; slots[1 - ab].state = x.getChildWithName ("RAF").createCopy(); } prune();
}

//============================================================================== audio
void Rack::setNonRealtime (bool b)
{
    nonRealtime = b;      // FL's wrapper calls this from the audio thread in every block: no lock, it is passed on to the plugins with process
}

void Rack::prepare (double sr)
{
    {
        const juce::ScopedLock ml (modelLock); sampleRate = sr; dcCoef = 1 - std::exp (-juce::MathConstants<float>::twoPi * 5.0f / (float) sr); clickDecay = std::exp (-1.0f / (0.0025f * (float) sr)); fadeStep = 1.0f / (0.008f * (float) sr); std::fill (histL.begin(), histL.end(), 0.0f); std::fill (histR.begin(), histR.end(), 0.0f); modeStep = 1.0f / (0.022f * (float) sr); cut = feed = 1; cutHold = 0; muted = false; modeFade = 1; modeHold = 0; modeOut = false; lastBands = 0; xover.reset(); shield.reset(); refShield.reset(); deltaFade = 0; match.prepare (sr); declick.reset(); bypassed = 0; bypassHold = 0; pastInput = nullptr; audioGraph = nullptr; toldGraph = nullptr; delays.clear(); linXover = nullptr; guard = nullptr; modeDrain = 0; guardSwap = false; juce::zeromem (noteHeld, sizeof (noteHeld)); mc = {}; juce::zeromem (lastMods, sizeof (lastMods));
        for (auto* l : lanes) { l->gl.reset(); l->gr.reset(); l->mx.reset(); l->shield.reset(); l->active = l->pass = l->open = 1; l->snapParams = true; for (auto* m : l->modules) { if (auto* h = dynamic_cast<HostedModule*> (m)) h->setNonRealtime (nonRealtime); m->prepare (sr, kMaxBlock); m->dropConfig(); m->rested = false; m->warm = 0; m->declick.reset(); m->snapParams = true; } }
        for (auto& m : parked) { m.second->prepare (sr, kMaxBlock); m.second->dropConfig(); }
        for (auto* m : mods) { m->prepare (sr); m->snapParams = true; }
        master->snapParams = macros->snapParams = split->snapParams = true;
    }
    rebuild();
}

bool Rack::apply (GraphNode& g, const float* src, int len)
{
    auto& n = *g.node; const bool snap = n.snapParams.exchange (false); const int np = n.params.size(); size_t c = 0; bool switched = false;
    for (int i = 0; i < np; ++i)
    {
        auto* p = n.params.getObjectPointerUnchecked (i); float t = p->base.load (std::memory_order_relaxed);
        for (; c < g.conns.size() && g.conns[c].param == i; ++c) t += g.conns[c].pitch ? pitched (g.conns[c], src) : g.conns[c].c->amount.load (std::memory_order_relaxed) * src[g.conns[c].src]; t = juce::jlimit (0.0f, 1.0f, t);
        if (p->def.isDiscrete()) { if (! snap && ! juce::exactlyEqual (p->def.toValue (t), p->def.toValue (p->eff))) switched = true; p->eff = t; }
        else if (snap) { p->sv.reset (sampleRate, 0.005); p->sv.setCurrentAndTargetValue (t); p->eff = t; }
        else { p->sv.setTargetValue (t); p->eff = p->sv.isSmoothing() ? p->sv.skip (len) : t; }
        p->live.store (p->eff, std::memory_order_relaxed);
    }
    return switched;
}

static float peakOf (const float* a, const float* b, int n) { float p = 0; for (int i = 0; i < n; ++i) p = juce::jmax (p, std::abs (a[i]), std::abs (b[i])); return p; }

// The new graph takes over; modules receive the settings objects built with it at the same moment
void Rack::take() { audioGraph = current; for (auto& gl : audioGraph->lanes) for (auto& gm : gl.modules) gm.m->adopt (gm.cfg.get()); }

// A host may announce a render only with its first block. A render has time: the full engines are built right here, on the render thread, so that
// not a single sample is rendered with the live ones. This is the only place where processing waits for a lock or allocates, and it never happens while playing.
// The host is told nothing from here: the new latency goes out with the next timer tick, on the message thread
void Rack::leaveLive()
{
    buildGraph (true); const juce::SpinLock::ScopedLockType sl (graphLock); if (current == nullptr) return;
    take(); modeLat = current->latency; modeFade = 1; modeHold = modeDrain = 0; modeOut = false; declick.armed = true;
    for (auto& gl : audioGraph->lanes) for (auto& gm : gl.modules) if (gm.m->swappedInLive() && ! gm.m->bypass) { gm.m->reset(); gm.m->wetFade = 1; gm.m->warm = 0; gm.m->rested = false; gm.m->snapParams = true; }
}

void Rack::process (float* l, float* r, int n, const float* sl, const float* sr, const juce::MidiBuffer& midi, const juce::AudioPlayHead::PositionInfo* pos, int hostOffset)
{
    if (nonRealtime && liveBuilt) leaveLive();
    for (int o = 0; o < n;)
    {
        {
            const juce::SpinLock::ScopedTryLockType tl (graphLock);
            if (tl.isLocked())
            {
                modeOut = false;
                if (audioGraph != current)
                {
                    // If the signal path changes, first fade from the old path to the clean sound, then back up once the new path has warmed up
                    if (audioGraph == nullptr) { take(); modeLat = current->latency; }
                    else if (audioGraph->layout == current->layout) { declick.armed = true; take(); }
                    else if (cut <= 0) { take(); modeFade = 1; modeHold = 0; }      // patch change: the output is already silent
                    else if (modeFade <= 0 && modeDrain <= 0) { take(); modeHold = current->latency + (int) (sampleRate * (bridge ? 0.003 : 0.010)); }
                    else { modeOut = true; guardSwap = audioGraph->guard != current->guard; }
                }
            }
        }
        if (audioGraph == nullptr) { lastProcess = juce::Time::getMillisecondCounter(); return; }
        if (const bool off = nonRealtime; toldGraph != audioGraph.get() || off != toldOffline) { toldGraph = audioGraph.get(); toldOffline = off; for (auto& gl : audioGraph->lanes) for (auto& gm : gl.modules) if (gm.hosted) gm.hosted->setNonRealtime (off); }
        const int k = juce::jmin (kMaxBlock, n - o, modeOut ? juce::jmax (1, modeFade > 0 ? (int) std::ceil (modeFade / modeStep) : modeDrain) : kMaxBlock); audioGraph->past->push (l + o, r + o, k); processSegment (*audioGraph, l + o, r + o, k, sl ? sl + o : nullptr, sr ? sr + o : nullptr, midi, pos, hostOffset + o); if (leaving || bypassed > 0) crossToClean (l + o, r + o, k); o += k;
    }
}

// The fade between the effects and the clean sound around the host's bypass. After a bypass the lines of the path still hold old sound: the clean sound carries on until they are filled, then the effects come in.
// Twice the latency, because a window (Poly Pitch, Spectral FX) looks as far back as it looks ahead and must not see the seam between old and new sound
void Rack::crossToClean (float* l, float* r, int n)
{
    const int back = audioGraph->fullLatency(); if (bypassHold < 0) bypassHold = 2 * back + (int) (sampleRate * 0.010); audioGraph->past->read (dryL.data(), dryR.data(), n, back); dsp::Shield::clean (dryL.data(), dryR.data(), n);
    for (int s = 0; s < n; ++s)
    {
        if (leaving) bypassed = juce::jmin (1.0f, bypassed + fadeStep); else if (bypassHold > 0) --bypassHold; else bypassed = juce::jmax (0.0f, bypassed - fadeStep);
        const float w = dsp::fade (bypassed); l[s] += (dryL[(size_t) s] - l[s]) * w; r[s] += (dryR[(size_t) s] - r[s]) * w;
    }
}

void Rack::processBypassed (float* l, float* r, int n, const float* sl, const float* sr, const juce::MidiBuffer& midi, const juce::AudioPlayHead::PositionInfo* pos, int hostOffset)
{
    if (bypassed < 1)
    {
        const int k = juce::jmin (n, juce::jmax (1, (int) std::ceil ((1 - bypassed) / fadeStep))); leaving = true; bypassHold = 0; process (l, r, k, sl, sr, midi, pos, hostOffset); leaving = false; l += k; r += k; n -= k;
        if (n <= 0 || audioGraph == nullptr) return; bypassed = 1;
    }
    if (nonRealtime && liveBuilt) leaveLive();
    {
        // Nobody hears the path, so a new graph can take over at once
        const juce::SpinLock::ScopedTryLockType tl (graphLock); if (tl.isLocked() && audioGraph != current) { take(); modeLat = current->latency; modeFade = 1; modeHold = modeDrain = 0; modeOut = false; declick.armed = true; }
    }
    if (audioGraph == nullptr) return; if (bypassHold >= 0) juce::zeromem (noteHeld, sizeof (noteHeld)); bypassHold = -1;      // notes released from now on are not seen
    const int back = audioGraph->fullLatency(); inPeak.store (juce::jmax (inPeak.load() * 0.9f, peakOf (l, r, n)));
    for (int o = 0; o < n;) { const int k = juce::jmin (kMaxBlock, n - o); auto& past = *audioGraph->past; past.push (l + o, r + o, k); past.read (l + o, r + o, k, back); dsp::Shield::clean (l + o, r + o, k); o += k; }
    outPeak.store (juce::jmax (outPeak.load() * 0.9f, peakOf (l, r, n)));
}

void Rack::processSegment (Graph& g, float* l, float* r, int n, const float* sl, const float* sr, const juce::MidiBuffer& midi, const juce::AudioPlayHead::PositionInfo* pos, int hostOffset)
{
    lastProcess.store (juce::Time::getMillisecondCounter(), std::memory_order_relaxed); ChunkInfo ci; ci.sampleRate = sampleRate; ci.sideL = sl; ci.sideR = sr; ci.position = pos; ci.offline = toldOffline;
    if (pos != nullptr) { if (auto b = pos->getBpm()) ci.bpm = *b > 1 ? *b : 120.0; ci.playing = pos->getIsPlaying(); }
    const double perSample = 1.0 / ci.samplesPerBeat(); const auto hostPpq = pos != nullptr && ci.playing ? pos->getPpqPosition() : juce::Optional<double>();
    if (hostPpq) freePpq = *hostPpq + hostOffset * perSample; ci.ppq = freePpq; if (! hostPpq) ci.playing = false;
    segMidi.clear(); segMidi.addEvents (midi, hostOffset, n, -hostOffset); ci.midi = &segMidi;
    for (auto& b : g.binds) { const float v = hostValue[b.slot].load (std::memory_order_relaxed); if (! juce::exactlyEqual (v, hostSeen[b.slot])) { hostSeen[b.slot] = v; drive (b, v); } }      // FL automation: applied to disabled and unconnected modules too
    if (dsp::Shield::clean (l, r, n)) ++repairs; for (int s = 0; s < n; ++s) { const auto h = (size_t) ((histPos + s) & (kHist - 1)); histL[h] = l[s]; histR[h] = r[s]; } inPeak.store (juce::jmax (inPeak.load() * 0.9f, peakOf (l, r, n)));

    // 1) Modulators: the whole block at a resolution of 32 samples
    const int chunks = (n + kChunk - 1) / kChunk; auto it = segMidi.cbegin();
    for (int k = 0; k < chunks; ++k)
    {
        const int o = k * kChunk, len = juce::jmin (kChunk, n - o); auto* mv = modVals[k]; std::copy (lastMods, lastMods + kSourceSlots, mv);
        mc.sampleRate = sampleRate; mc.bpm = ci.bpm; mc.playing = ci.playing; mc.ppq = freePpq + o * perSample; mc.n = len; mc.noteOn = false; mc.hasSide = sl != nullptr;
        mc.inPeak = peakOf (l + o, r + o, len); mc.sidePeak = sl ? peakOf (sl + o, sr + o, len) : 0; mc.inL = l + o; mc.inR = r + o; mc.sideL = sl ? sl + o : nullptr; mc.sideR = sr ? sr + o : nullptr;
        for (; it != segMidi.cend() && (*it).samplePosition < o + len; ++it)
        {
            const auto m = (*it).getMessage();
            if (m.isNoteOn()) { mc.noteOn = true; mc.note = (float) m.getNoteNumber(); mc.velocity = m.getFloatVelocity(); noteHeld[m.getNoteNumber()] = true; }
            else if (m.isNoteOff()) noteHeld[m.getNoteNumber()] = false; else if (m.isAllNotesOff() || m.isAllSoundOff()) juce::zeromem (noteHeld, sizeof (noteHeld));
            else if (m.isController() && m.getControllerNumber() == 1) mc.modWheel = m.getControllerValue() / 127.0f; else if (m.isPitchWheel()) mc.pitchBend = (m.getPitchWheelValue() - 8192) / 8192.0f;
        }
        mc.heldNotes = 0; for (bool h : noteHeld) mc.heldNotes += h ? 1 : 0;
        apply (g.macros, mv, len); for (int i = 0; i < kNumMacros; ++i) { mv[i] = g.macros.node->params.getObjectPointerUnchecked (i)->eff; macroOut[i].store (mv[i], std::memory_order_relaxed); }
        for (const int i : g.order)
        {
            auto& gm = g.mods[(size_t) i]; auto& m = *gm.m; float* const slot = mv + kNumMacros + i; const int seen = m.watch.load (std::memory_order_relaxed);
            if (! gm.used && seen <= 0) { *slot = 0; continue; } if (seen > 0) m.watch.fetch_sub (len, std::memory_order_relaxed);
            apply (gm, mv, len); const float x = m.tick (mc); const bool ok = finiteBits (x); m.out.store (ok ? x : 0.0f, std::memory_order_relaxed); *slot = ok && gm.used ? x : 0.0f; if (! ok) m.reset();
            if (m.tracksPitch()) { slot[kMaxSources] = m.note; slot[2 * kMaxSources] = m.gain; }
        }
        std::copy (mv, mv + kSourceSlots, lastMods);
    }

    // 2) Lanes: left to right; the linked ones in parallel
    // During a patch or A | B change the input fades together with the output, so that no step is written into the line of a Delay or Reverb shared by both sides and heard later as an echo
    const bool req = muteReq.load(); if (req || feed < 1) for (int s = 0; s < n; ++s) { feed = req ? juce::jmax (0.0f, feed - modeStep) : juce::jmin (1.0f, feed + modeStep); const float w = dsp::fade (feed); l[s] *= w; r[s] *= w; }
    wetAny = tailClean = false;
    std::copy (l, l + n, dryL.begin()); std::copy (r, r + n, dryR.begin()); if (g.masterDry) g.masterDry->d.process (dryL.data(), dryR.data(), n);
    bool anySolo = false; for (auto& gl : g.lanes) anySolo |= gl.lane->solo.load();
    auto act = [&] (GraphLane& gl) { return gl.lane->on && (! anySolo || gl.lane->solo); }; int first = 0;
    if (g.bands != lastBands) { xover.reset(); lastBands = g.bands; g.split.node->snapParams = true; }
    if (g.side != nullptr) g.side->push (sl, sr, n);
    if (g.bands == kMidSide) { bool rest = false; for (int k = kMidSide; k < kNumLanes; ++k) rest |= g.lanes[k].lane->solo.load(); processMidSide (g, l, r, n, g.lanes[0].lane->solo || g.lanes[1].lane->solo, ci); first = kMidSide; anySolo = rest; }
    else if (g.bands > 0)
    {
        // Multiband: bands run in parallel. A disabled band passes clean; solo applies among the bands only
        float *bl[4], *br[4]; for (int b = 0; b < 4; ++b) { bl[b] = bandBuf.data() + b * 2 * kMaxBlock; br[b] = bl[b] + kMaxBlock; }
        for (int k = 0; k < chunks; ++k)
        {
            const int o = k * kChunk, len = juce::jmin (kChunk, n - o); apply (g.split, modVals[k], len); float hz[3]; for (int x = 0; x < 3; ++x) hz[x] = g.split.node->v (x);
            for (int x = 1; x < g.bands - 1; ++x) hz[x] = juce::jmax (hz[x], hz[x - 1] * 1.25f);      // the frequencies cannot swap places
            float *ol[4], *orr[4]; for (int b = 0; b < 4; ++b) { ol[b] = bl[b] + o; orr[b] = br[b] + o; } if (g.lin != nullptr) g.lin->process (g.bands, hz, l + o, r + o, ol, orr, len); else xover.process (g.bands, hz, sampleRate, l + o, r + o, ol, orr, dryL.data() + o, dryR.data() + o, len);
        }
        bool soloBand = false, soloRest = false; for (int k = 0; k < kNumLanes; ++k) (k < g.bands ? soloBand : soloRest) |= g.lanes[k].lane->solo.load(); std::fill_n (l, n, 0.0f); std::fill_n (r, n, 0.0f);
        for (int k = 0; k < g.bands; ++k)
        {
            auto& gl = g.lanes[k]; const bool heard = ! soloBand || gl.lane->solo; processLane (g, gl, bl[k], br[k], n, heard, heard && gl.lane->on, ci); if (gl.align) gl.align->d.process (bl[k], br[k], n);
            for (int s = 0; s < n; ++s) { l[s] += bl[k][s]; r[s] += br[k][s]; }
        }
        first = g.bands; anySolo = soloRest; tailClean = false;
    }
    for (int i = first; i < kNumLanes;)
    {
        int e = i; while (g.lanes[e].link) ++e;
        if (e == i) processLane (g, g.lanes[i], l, r, n, true, act (g.lanes[i]), ci);
        else
        {
            bool any = false; for (int k = i; k <= e; ++k) any |= act (g.lanes[k]);
            std::copy (l, l + n, inL.begin()); std::copy (r, r + n, inR.begin()); std::fill_n (sumL.begin(), n, 0.0f); std::fill_n (sumR.begin(), n, 0.0f);
            for (int k = i; k <= e; ++k)
            {
                std::copy_n (inL.begin(), n, laneL.begin()); std::copy_n (inR.begin(), n, laneR.begin()); processLane (g, g.lanes[k], laneL.data(), laneR.data(), n, ! any && k == i, act (g.lanes[k]), ci);
                if (g.lanes[k].align) g.lanes[k].align->d.process (laneL.data(), laneR.data(), n); for (int s = 0; s < n; ++s) { sumL[(size_t) s] += laneL[(size_t) s]; sumR[(size_t) s] += laneR[(size_t) s]; }
            }
            std::copy_n (sumL.begin(), n, l); std::copy_n (sumR.begin(), n, r); tailClean = false;
        }
        i = e + 1;
    }

    if (g.pad) g.pad->d.process (l, r, n);

    // Path change. Without effects through the clean sound (inaudible). With effects through silence: clean sound in between would be a bright burst inside a filtered, dark chain
    if (modeOut || modeFade < 1)
    {
        auto raw = [&] (const std::vector<float>& h, int s, float w) { auto at = [&] (int lat) { return h[(size_t) ((histPos + s - juce::jmin (lat, kHist - kMaxBlock)) & (kHist - 1))]; }; const float x = at (modeLat); return modeLat == g.latency ? x : x + (at (g.latency) - x) * w; };
        if (modeOut && modeFade > 0) modeDrain = guardSwap && g.guard != nullptr ? g.guard->latency : 0;
        if (modeOut && modeFade >= 1) { bridge = ! wetAny && ! guardSwap; modeLat = g.latency; float a = 0, b = 1.0e-9f; for (int s = 0; s < n; ++s) { a += l[s] * l[s] + r[s] * r[s]; const float x = raw (histL, s, 1), y = raw (histR, s, 1); b += x * x + y * y; } modeGain = std::sqrt (a / b); modeGain = modeGain > 0.6f ? 1.0f : modeGain; }      // the clean sound must not flash up in a muted rack
        for (int s = 0; s < n; ++s)
        {
            if (modeOut) { if (modeFade <= 0) --modeDrain; else modeFade = juce::jmax (0.0f, modeFade - modeStep); } else if (modeHold > 0) --modeHold; else modeFade = juce::jmin (1.0f, modeFade + modeStep);
            const float w = dsp::fade (modeFade); const auto k = (size_t) s; const float x = raw (histL, s, w), y = raw (histR, s, w), bx = bridge ? x * modeGain : 0.0f, by = bridge ? y * modeGain : 0.0f;
            dryL[k] = x + (dryL[k] - x) * w; dryR[k] = y + (dryR[k] - y) * w; l[s] = bx + (l[s] - bx) * w; r[s] = by + (r[s] - by) * w;
        }
        if (modeFade >= 1) modeLat = g.latency;
    }
    histPos = (histPos + n) & (kHist - 1);

    // 3) Master dry/wet and output
    auto* mixP = g.master.node->params.getObjectPointerUnchecked (0); auto* outP = g.master.node->params.getObjectPointerUnchecked (1); float w0 = mixP->eff, g0 = dsp::db (outP->value());
    for (int k = 0; k < chunks; ++k)
    {
        const int o = k * kChunk, len = juce::jmin (kChunk, n - o); apply (g.master, modVals[k], len); const float w1 = mixP->eff, g1 = dsp::db (outP->value());
        for (int s = 0; s < len; ++s) { const float t = (float) (s + 1) / (float) len, w = w0 + (w1 - w0) * t, gg = g0 + (g1 - g0) * t; const size_t x = (size_t) (o + s); l[x] = (dryL[x] + (l[x] - dryL[x]) * w) * gg; r[x] = (dryR[x] + (r[x] - dryR[x]) * w) * gg; }
        w0 = w1; g0 = g1;
    }
    // Delta: the clean sound goes through the same DC filter as the output and the protection's own path. If nothing changes anything the difference is silence
    const bool diff = delta.load (std::memory_order_relaxed) || deltaFade > 0; if (diff) { std::copy_n (dryL.begin(), n, refL.begin()); std::copy_n (dryR.begin(), n, refR.begin()); if (deltaFade <= 0) { refShield = shield; for (auto& f : refDc) for (auto& x : f) x.reset(); if (g.guard != nullptr) g.guard->clearReference(); }
        int used = 0; for (int i = first; i < kNumLanes; ++i) if (auto& gl = g.lanes[i]; ! gl.link && (i == 0 || ! g.lanes[i - 1].link) && act (gl)) for (auto& gm : gl.modules) if (const float hz = gm.m->dcHz(); hz > 0 && ! gm.off() && used < 8) { auto& f = refDc[used++]; f[0].setHz (hz, sampleRate); f[1].setHz (hz, sampleRate); for (int s = 0; s < n; ++s) { refL[(size_t) s] = f[0].hp (refL[(size_t) s]); refR[(size_t) s] = f[1].hp (refR[(size_t) s]); } } }
    declick.process (l, r, n, clickDecay); if (shield.process (l, r, n, dcCoef, wetAny, ! tailClean, fadeStep)) ++repairs;
    if (g.guard != nullptr)
    {
        constexpr int part = 64; float before[kMaxBlock / part]; const bool watched = guardTap.wanted(); for (int o = 0; watched && o < n; o += part) before[o / part] = peakOf (l + o, r + o, juce::jmin (part, n - o));
        g.guard->process (l, r, n); for (int o = 0; watched && o < n; o += part) { const int len = juce::jmin (part, n - o); guardTap.add (before[o / part], peakOf (l + o, r + o, len), g.guard->cutNow, len, sampleRate); }
    }
    if (match.wanted()) match.add (dryL.data(), dryR.data(), l, r, n);
    if (diff)
    {
        refShield.process (refL.data(), refR.data(), n, dcCoef, wetAny, ! tailClean, fadeStep); if (g.guard != nullptr) g.guard->reference (refL.data(), refR.data(), n); const float step = delta.load (std::memory_order_relaxed) ? fadeStep : -fadeStep;
        for (int s = 0; s < n; ++s) { deltaFade = juce::jlimit (0.0f, 1.0f, deltaFade + step); const float w = dsp::fade (deltaFade); l[s] -= refL[(size_t) s] * w; r[s] -= refR[(size_t) s] * w; }
    }
    // Patch change: fade down -> the message thread swaps the rack -> the new path warms up -> fade up
    if (req || cut < 1)
    {
        if (! req && muted) { muted = false; cutHold = g.latency + (g.guard != nullptr ? g.guard->latency : 0) + (int) (sampleRate * 0.010); }
        for (int s = 0; s < n; ++s) { if (req) cut = juce::jmax (0.0f, cut - modeStep); else if (cutHold > 0) --cutHold; else cut = juce::jmin (1.0f, cut + modeStep); const float w = dsp::fade (cut); l[s] *= w; r[s] *= w; }
        if (req && cut <= 0) muted = true;
    }
    // Last stage: also with Protect off and with no effects at all. If a broken sample got here, the state of the master filters is spoiled as well
    if (const int bad = dsp::Fuse::process (l, r, n); bad > 0) { repairs += bad; shield.reset(); refShield.reset(); declick.reset(); }
    if (scope.wanted()) scope.add (l, r, n, freePpq - (g.latency + (g.guard != nullptr ? g.guard->latency : 0)) * perSample, perSample);
    outPeak.store (juce::jmax (outPeak.load() * 0.9f, peakOf (l, r, n))); freePpq += n * perSample;
}

// The lanes receive Mid = (L+R)/2 and Side = (L-R)/2 as the same signal on both channels and return a single channel: a stereo effect in Side does not leak into Mid, nor one in Mid into Side.
// The output is the clean sound plus only what the lanes changed. With empty lanes the difference is exactly 0 and the sound stays the same bit for bit
void Rack::processMidSide (Graph& g, float* l, float* r, int n, bool anySolo, const ChunkInfo& ci)
{
    float* b[2][2]; for (int k = 0; k < 2; ++k) for (int c = 0; c < 2; ++c) b[k][c] = bandBuf.data() + (k * 2 + c) * kMaxBlock;
    for (int s = 0; s < n; ++s) { b[0][0][s] = b[0][1][s] = 0.5f * (l[s] + r[s]); b[1][0][s] = b[1][1][s] = 0.5f * (l[s] - r[s]); }
    bool clean = true;      // if neither lane creates DC (e.g. Linear Phase) the 5 Hz filter in the master is not needed
    for (int k = 0; k < 2; ++k) { auto& gl = g.lanes[k]; const bool heard = ! anySolo || gl.lane->solo; tailClean = true; processLane (g, gl, b[k][0], b[k][1], n, heard, heard && gl.lane->on, ci); if (gl.align) gl.align->d.process (b[k][0], b[k][1], n); clean = clean && tailClean; } tailClean = clean;
    if (g.msDry) g.msDry->d.process (l, r, n);
    for (int s = 0; s < n; ++s) { const float m = 0.5f * (l[s] + r[s]), d = 0.5f * (l[s] - r[s]); l[s] += (b[0][0][s] - m) + (b[1][0][s] - d); r[s] += (b[0][1][s] - m) - (b[1][1][s] - d); }
}

void Rack::processLane (Graph& g, GraphLane& gl, float* l, float* r, int n, bool passWhenOff, bool active, ChunkInfo ci)
{
    auto& L = *gl.lane; const float target = active ? 1.0f : 0.0f, passT = passWhenOff ? 1.0f : 0.0f, openT = L.mute ? 0.0f : 1.0f;
    if (gl.modules.empty() && gl.conns.empty() && gl.dry == nullptr && active && L.active >= 1 && L.open >= 1 && ! L.mute && L.shield.guard <= 0 && L.shield.z[0] == 0 && L.shield.z[1] == 0)
    {
        // Empty lane: with neutral gain and pan leave the sound alone
        auto neutral = [&] (int i) { auto* p = L.params.getObjectPointerUnchecked (i); const float d = p->def.toNorm (p->def.def); return std::abs (p->base.load (std::memory_order_relaxed) - d) < 1.0e-6f && std::abs (p->eff - d) < 1.0e-5f; };
        if (neutral (Lane::gain) && neutral (Lane::pan) && ! L.snapParams && std::abs (L.gl.cur - 1) < 1.0e-5f && std::abs (L.gr.cur - 1) < 1.0e-5f) { L.pass = passT; apply (gl, modVals[0], n); L.peak.store (juce::jmax (L.peak.load() * 0.9f, peakOf (l, r, n))); return; }
    }
    std::copy (l, l + n, modL.begin()); std::copy (r, r + n, modR.begin()); if (gl.dry) gl.dry->d.process (modL.data(), modR.data(), n);
    auto step = [this] (float& v, float to) { if (! juce::exactlyEqual (v, to)) v = to > v ? juce::jmin (to, v + fadeStep) : juce::jmax (to, v - fadeStep); };
    if (L.active <= 0 && target <= 0)
    {
        // Disabled lane: the effects do not run at all and use no CPU
        for (int s = 0; s < n; ++s) { step (L.pass, passT); const float w = dsp::fade (L.pass); l[s] = modL[(size_t) s] * w; r[s] = modR[(size_t) s] * w; }
        for (auto& gm : gl.modules) if (gm.cfg != nullptr && ! gm.m->rested) { gm.m->reset(); gm.m->rested = true; }
        apply (gl, modVals[0], n); L.shield.reset(); L.peak.store (L.peak.load() * 0.9f); return;
    }
    for (auto& gm : gl.modules) processModule (g, gm, l, r, n, ci);
    if (gl.mono && ! gl.modules.empty()) for (int s = 0; s < n; ++s) l[s] = r[s] = 0.5f * (l[s] + r[s]);      // Pan comes after this, so Mid or Side can still be moved to one side on purpose

    // Right after the effects: DC and excess level do not reach Gain/Mix or the next lane
    // Leaves the sound alone in a lane without a running effect; skipped after a Limiter, because a DC blocker would push it over the ceiling (the Limiter cleans at its own input)
    Module* tail = nullptr; bool dc = false; for (auto& gm : gl.modules) if (! gm.off() && (gm.hosted == nullptr || gm.hosted->inst != nullptr)) { tail = gm.m; if (tail->dcFree()) dc = false; else if (tail->addsDc()) dc = true; }
    if (L.shield.process (l, r, n, dcCoef, tail != nullptr, dc, fadeStep)) { ++repairs; for (auto& gm : gl.modules) gm.m->reset(); }
    if (tail != nullptr && active) { wetAny = true; tailClean = ! dc; }
    float pk = 0;
    for (int k = 0, o = 0; o < n; ++k, o += kChunk)
    {
        const int len = juce::jmin (kChunk, n - o); apply (gl, modVals[k], len); const float gg = dsp::db (L.v (Lane::gain)), p = L.v (Lane::pan);
        L.gl.to (gg * juce::jmin (1.0f, 1 - p), len); L.gr.to (gg * juce::jmin (1.0f, 1 + p), len); L.mx.to (L.v (Lane::mix), len);
        for (int s = o; s < o + len; ++s)
        {
            const float w = L.mx.next(), dl = modL[(size_t) s], dr = modR[(size_t) s]; float a = (dl + (l[s] - dl) * w) * L.gl.next(), b = (dr + (r[s] - dr) * w) * L.gr.next();
            step (L.active, target); step (L.pass, passT); step (L.open, openT); const float on = dsp::fade (L.active), op = dsp::fade (L.open), off = (1 - on) * dsp::fade (L.pass);
            a = L.shield.limit (a, 0, dcCoef, dc) * op; b = L.shield.limit (b, 1, dcCoef, dc) * op; pk = juce::jmax (pk, std::abs (a), std::abs (b)); l[s] = a * on + dl * off; r[s] = b * on + dr * off;
        }
    }
    L.peak.store (juce::jmax (L.peak.load() * 0.9f, pk));
}

// A hosted plugin that is busy (its settings are loading) cannot play this part. The clean sound takes its place out of the line that runs beside every module with latency, so the time stays right; the two steps are smoothed.
// While the plugin plays, this only remembers the last two samples
void Rack::keepTime (GraphModule& gm, float* a, float* b, int n, bool aligned)
{
    auto& h = *gm.hosted; if (h.skipped && aligned) { std::copy_n (mDryL.begin(), n, a); std::copy_n (mDryR.begin(), n, b); }
    if (h.skipped != h.wasSkipped) { h.wasSkipped = h.skipped; h.declick.armed = true; } h.declick.process (a, b, n, clickDecay);
}

void Rack::processModule (Graph& g, GraphModule& gm, float* l, float* r, int n, ChunkInfo ci)
{
    if (ci.sideL != nullptr && gm.sideAt > 0) { g.side->read (sideL.data(), sideR.data(), n, gm.sideAt); ci.sideL = sideL.data(); ci.sideR = sideR.data(); }
    auto& m = *gm.m; const float target = gm.off() ? 0.0f : 1.0f; const double ppq0 = ci.ppq, perSample = 1.0 / ci.samplesPerBeat(); const float *sl = ci.sideL, *sr = ci.sideR;
    const int step = gm.hosted == nullptr ? kChunk : (gm.conns.empty() ? n : 512);
    for (int o = 0; o < n; o += step)
    {
        const int len = juce::jmin (step, n - o); float *a = l + o, *b = r + o; ci.offset = o; ci.ppq = ppq0 + o * perSample; ci.sideL = sl ? sl + o : nullptr; ci.sideR = sr ? sr + o : nullptr;
        if (m.wetFade <= 0 && target <= 0) { if (gm.dly) gm.dly->d.process (a, b, len); m.snapParams = true; m.rested = true; m.deltaFade = 0; continue; }      // bypass: only the latency is kept
        if (m.rested) { m.rested = false; if (gm.cfg != nullptr) { m.wetFade = 0; m.warm = m.warmUp(); } }      // the long FIR's line is empty: the clean sound carries on until it is filled
        const float* src = modVals[o / kChunk]; float mix0 = 1, mix1 = 1;
        if (gm.hosted != nullptr)
        {
            auto& h = *gm.hosted; h.sendOwed(); h.beginMod ((float) (len / sampleRate)); float mixT = h.mixIndex >= 0 ? h.params.getObjectPointerUnchecked (h.mixIndex)->base.load (std::memory_order_relaxed) : 1.0f;
            for (size_t i = 0; i < gm.conns.size();) { const int p = gm.conns[i].param; float x = h.params.getObjectPointerUnchecked (p)->base.load(); for (; i < gm.conns.size() && gm.conns[i].param == p; ++i) x += gm.conns[i].c->amount.load() * src[gm.conns[i].src]; if (p == h.mixIndex) mixT = juce::jlimit (0.0f, 1.0f, x); else h.modulate (p, juce::jlimit (0.0f, 1.0f, x)); }
            h.endMod(); mix0 = h.mixCur; mix1 = h.mixCur = std::abs (mixT - h.mixCur) < 1.0e-4f ? mixT : mixT + (h.mixCur - mixT) * std::exp (-(float) (len / sampleRate) / 0.01f); if (h.mixIndex >= 0) h.params.getObjectPointerUnchecked (h.mixIndex)->live.store (mix1, std::memory_order_relaxed);
        }
        else if (apply (gm, src, len)) m.declick.armed = true;

        const bool plain = m.wetFade >= 1 && target >= 1 && mix0 >= 1 && mix1 >= 1;
        const bool smooth = gm.hosted == nullptr; auto run = [&] { m.process (a, b, len, ci); if (! smooth) return; m.declick.process (a, b, len, clickDecay); if (! m.softCeiling()) return; if (! m.addsDc()) { dsp::Shield::balanced (a, len, m.ceilDc[0], dcCoef, dsp::Shield::ceiling4); dsp::Shield::balanced (b, len, m.ceilDc[1], dcCoef, dsp::Shield::ceiling4); return; } for (int s = 0; s < len; ++s) { a[s] = dsp::Shield::ceiling4 (a[s]); b[s] = dsp::Shield::ceiling4 (b[s]); } };
        const bool hear = target > 0 && m.delta.load (std::memory_order_relaxed), diff = hear || m.deltaFade > 0;
        if (plain && gm.dly == nullptr && ! diff) { run(); if (gm.hosted != nullptr) keepTime (gm, a, b, len, false); }
        else
        {
            std::copy (a, a + len, mDryL.begin()); std::copy (b, b + len, mDryR.begin()); if (gm.dly) gm.dly->d.process (mDryL.data(), mDryR.data(), len);
            if (diff) { if (m.deltaFade <= 0) m.clearReference(); std::copy_n (mDryL.begin(), len, refL.begin()); std::copy_n (mDryR.begin(), len, refR.begin()); m.reference (a, b, refL.data(), refR.data(), len, ci); }
            run(); if (gm.hosted != nullptr) keepTime (gm, a, b, len, true);
            if (! plain)
            {
                for (int s = 0; s < len; ++s) { if (m.warm > 0 && target > 0.5f) --m.warm; else m.wetFade = juce::jlimit (0.0f, 1.0f, m.wetFade + (target > 0.5f ? fadeStep : -fadeStep)); const float w = dsp::fade (m.wetFade) * (mix0 + (mix1 - mix0) * (float) (s + 1) / (float) len); a[s] = mDryL[(size_t) s] + (a[s] - mDryL[(size_t) s]) * w; b[s] = mDryR[(size_t) s] + (b[s] - mDryR[(size_t) s]) * w; }
                if (m.wetFade <= 0 && m.warm <= 0) { m.reset(); m.declick.reset(); }
            }
            if (diff) for (int s = 0; s < len; ++s) { m.deltaFade = juce::jlimit (0.0f, 1.0f, m.deltaFade + (hear ? fadeStep : -fadeStep)); const float w = dsp::fade (m.deltaFade); a[s] -= refL[(size_t) s] * w; b[s] -= refR[(size_t) s] * w; }
        }
        float sum = 0, top = 0; for (int s = 0; s < len; ++s) { const float x = std::abs (a[s]), y = std::abs (b[s]); sum += x + y; top = juce::jmax (top, x, y); }
        if (! finiteBits (sum)) { std::fill (a, a + len, 0.0f); std::fill (b, b + len, 0.0f); m.reset(); m.declick.reset(); ++repairs; } else if (top > rawPeak.load (std::memory_order_relaxed)) rawPeak.store (top, std::memory_order_relaxed);      // a broken signal must not poison the chain
    }
}
