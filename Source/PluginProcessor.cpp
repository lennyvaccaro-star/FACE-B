#include "PluginProcessor.h"
#include "PluginEditor.h"
using namespace juce;
using namespace faceb;

ModelStore::ModelStore()
{
    const auto exe = File::getSpecialLocation (File::currentExecutableFile);
    Array<File> places { exe.getParentDirectory().getParentDirectory().getChildFile ("Resources/models.fbw"), exe.getSiblingFile ("models.fbw"), File (SystemStats::getEnvironmentVariable ("FACEB_MODELS", exe.getFullPathName())) };
    for (auto& f : places) if (f.existsAsFile() && f.getFileName().endsWith (".fbw") && models.load (f.getFullPathName().toStdString())) { ok = true; catalogue = f.getSiblingFile ("catalogue.json"); return; }
}

static File stashFile() { return Digger::dataFolder().getChildFile ("stash.xml"); }

static const StringArray& keyNames()
{
    static const StringArray k = [] { StringArray a { "Off" }; for (int m = 0; m < 2; ++m) for (int r = 0; r < 12; ++r) { KeyInfo i; i.root = r; i.minor = m == 1; a.add (i.name()); } return a; }(); return k;
}
static AudioProcessorValueTreeState::ParameterLayout layout()
{
    AudioProcessorValueTreeState::ParameterLayout l;
    auto flag = [&] (const char* id, const char* name, bool d) { l.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, d)); };
    auto num = [&] (const char* id, const char* name, float a, float b, float step, float d) { l.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, NormalisableRange<float> (a, b, step), d)); };
    num ("pitch", "Pitch", -12, 12, 1, 0); num ("tone", "Tone", -1, 1, 0.01f, 0); num ("dust", "Dust", 0, 1, 0.01f, 0); num ("gain", "Volume", -24, 6, 0.1f, 0); num ("bpm", "Free tempo", 0, 200, 0.1f, 0);
    flag ("tape", "Tape", false); flag ("gate", "Gate", true); flag ("loop", "Loop", true); flag ("slowed", "Slowed", false); flag ("sync", "Follow DAW tempo", true); flag ("snap", "Land on the beat", true); flag ("lock", "Keep mutes", false); flag ("seq", "Sequencer", false);
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "key", 1 }, "Key lock", keyNames(), 0)); l.add (std::make_unique<AudioParameterChoice> (ParameterID { "rate", 1 }, "Sequencer step", StringArray { "1/8", "1/4", "1/2", "1 bar" }, 1));
    static const char* ids[] = { "vox", "drums", "bass", "music" }; static const char* names[] = { "Vox", "Drums", "Bass", "Music" };
    for (int i = 0; i < 4; ++i) { l.add (std::make_unique<AudioParameterBool> (ParameterID { String (ids[i]) + "Mute", 1 }, String (names[i]) + " mute", false)); l.add (std::make_unique<AudioParameterBool> (ParameterID { String (ids[i]) + "Solo", 1 }, String (names[i]) + " solo", false)); }
    return l;
}

FaceBProcessor::FaceBProcessor() : AudioProcessor (BusesProperties().withOutput ("Output", AudioChannelSet::stereo(), true)), params (*this, nullptr, "PARAMS", layout())
{
    auto g = [this] (const String& id) { return params.getRawParameterValue (id); };
    pPitch = g ("pitch"); pTape = g ("tape"); pGate = g ("gate"); pLoop = g ("loop"); pTone = g ("tone"); pDust = g ("dust"); pSlow = g ("slowed"); pKey = g ("key"); pSync = g ("sync"); pBpm = g ("bpm"); pGain = g ("gain"); pSeq = g ("seq"); pRate = g ("rate"); pSnap = g ("snap");
    static const char* ids[] = { "vox", "drums", "bass", "music" }; for (size_t i = 0; i < 4; ++i) { mutes[i] = g (String (ids[i]) + "Mute"); solos[i] = g (String (ids[i]) + "Solo"); }
    for (auto& p : playPos) p = -1.0f;
    digger.loadCatalogue (store->catalogue);
    status = store->ok ? "Press Next record, or drop a sound here" : "models.fbw is missing: reinstall FACE B";
    if (auto x = parseXML (stashFile())) { auto q = ValueTree::fromXml (*x); if (q.hasType ("STASH")) stash = q; }
    digThread.startThread (Thread::Priority::low); renderThread.startThread (Thread::Priority::normal); for (int i = 0; i < 8; ++i) fetchers.add (new Fetcher (*this))->startThread (Thread::Priority::low); startTimerHz (12);
}
FaceBProcessor::~FaceBProcessor() { stopTimer(); ++orderId; for (auto* f : fetchers) { f->signalThreadShouldExit(); f->notify(); } landed.signal(); digThread.signalThreadShouldExit(); renderThread.signalThreadShouldExit(); digThread.notify(); renderThread.notify(); digThread.stopThread (20000); for (auto* f : fetchers) f->stopThread (20000); renderThread.stopThread (20000); stashLeftovers(); }

//==============================================================================
RenderSettings FaceBProcessor::renderSettings() const
{
    RenderSettings s; const ScopedLock sl (lock); if (! record) return s;
    const double host = hostBpm; const bool follow = *pSync > 0.5f && host > 20;
    s.bpm = follow ? host : *pBpm >= 50 ? (double) *pBpm : record->grid.bpm; s.sampleRate = outRate; s.tape = *pTape > 0.5f; s.semitones = *pPitch;
    if (const int k = (int) *pKey; k > 0) s.semitones += keyShift (record->key, (k - 1) % 12, k > 12) - record->key.cents / 100.0;
    if (*pSlow > 0.5f) { s.semitones -= 3; if (! follow) s.speed = 0.84; }
    return s;
}
double FaceBProcessor::playBpm() const { const auto s = renderSettings(); return s.bpm * s.speed; }
double FaceBProcessor::playSemitones() const { return renderSettings().semitones; }
std::array<bool, 4> FaceBProcessor::audibleStems (int pad) const
{
    std::array<bool, 4> a; bool any = false; for (auto* s : solos) any |= *s > 0.5f;
    int kind = 0; { const ScopedLock sl (lock); if (record) kind = record->chops[(size_t) pad].kind; }
    for (size_t i = 0; i < 4; ++i) a[i] = (any ? *solos[i] > 0.5f : *mutes[i] < 0.5f) && (kind != 1 || i == 1); return a;
}

void FaceBProcessor::timerCallback()
{
    if (resetMutes.exchange (false)) for (auto* n : { "vox", "drums", "bass", "music" }) for (auto* k : { "Mute", "Solo" }) if (auto* p = params.getParameter (String (n) + k)) if (p->getValue() > 0.5f) p->setValueNotifyingHost (0.0f);
    // a tempo that trembles in the 5th decimal, or a ramp in progress, must not re-cut the pads again and again
    const auto s = renderSettings(); const auto same = [] (const RenderSettings& a, const RenderSettings& b) { auto c = a; c.bpm = b.bpm; return c == b && std::abs (a.bpm - b.bpm) < 0.005; };
    if (same (s, lastSettings)) steady = 0; else if (! same (s, pending)) { pending = s; steady = 0; } else if (++steady >= 1 || lastSettings.bpm == s.bpm) { lastSettings = s; steady = 0; markDirty(); wakeFetchers(); }
    { const SpinLock::ScopedLockType sl (soundLock); for (int i = graveyard.size(); --i >= 0;) if (graveyard.getObjectPointerUnchecked (i)->getReferenceCount() <= 1) graveyard.remove (i); }
    int mask = 0; for (size_t i = 0; i < 4; ++i) mask |= (*mutes[i] > 0.5f ? 1 << i : 0) | (*solos[i] > 0.5f ? 16 << i : 0);
    if (mask != lastMask) { lastMask = mask; renderThread.notify(); }
}

void FaceBProcessor::renderLoop()
{
    auto& t = renderThread;
    while (! t.threadShouldExit())
    {
        const int gen = renderGeneration; std::shared_ptr<Record> r; { const ScopedLock sl (lock); r = record; }
        if (r && renderedGeneration != gen)
        {
            const auto s = renderSettings(); bool complete = true; const int first = selectedPad;
            for (int i = 0; i < numPads; ++i)
            {
                if (t.threadShouldExit() || renderGeneration != gen) { complete = false; break; }
                const int p = (first + i) % numPads; Chop c; { const ScopedLock sl (lock); c = r->chops[(size_t) p]; }
                PadSound::Ptr snd = new PadSound(); snd->pad = renderPad (*r, c, s);
                const SpinLock::ScopedLockType sl (soundLock); if (sounds[(size_t) p]) graveyard.add (sounds[(size_t) p].get()); sounds[(size_t) p] = snd;
            }
            if (complete) { renderedGeneration = gen; sendChangeMessage(); }
            continue;
        }
        bool worked = false;
        if (r && store->ok) for (int p = 0; p < numPads && ! worked; ++p) if (! midiReady (p)) { midiFor (p); worked = true; sendChangeMessage(); }
        if (! worked && renderGeneration == renderedGeneration) t.wait (400);
        else if (! r) t.wait (400);
    }
}

static int maskOf (const std::array<bool, 4>& a) { int m = 0; for (int i = 0; i < 4; ++i) m |= a[(size_t) i] ? 1 << i : 0; return m; }
bool FaceBProcessor::midiReady (int p) const { const int m = maskOf (audibleStems (p)); const ScopedLock sl (midiLock); return midiCache[(size_t) p].gen == renderGeneration && midiCache[(size_t) p].mask == m; }
std::vector<MidiNote> FaceBProcessor::midiFor (int p)
{
    const auto on = audibleStems (p); const int gen = renderGeneration;
    { const ScopedLock sl (midiLock); auto& c = midiCache[(size_t) p]; if (c.gen == gen && c.mask == maskOf (on)) return c.notes; }
    std::shared_ptr<Record> r; Chop c; { const ScopedLock sl (lock); r = record; if (r) c = r->chops[(size_t) p]; } if (! r || ! store->ok) return {};
    const auto s = renderSettings(); auto n = chopToMidi (store->models, *r, c, on, s.bpm, s.semitones);
    const ScopedLock sl (midiLock); midiCache[(size_t) p] = { gen, maskOf (on), n }; return n;
}

//==============================================================================
String FaceBProcessor::prepare (RecordInfo& i, std::shared_ptr<Record>& out, const Digger::Stop& stop, bool strict, std::mt19937& g)
{
    if (strict && ! i.isLocal() && ! Digger::clipFile (i).existsAsFile())
    {   // a first listen of 18 seconds is enough to turn most records down
        const int64 probe = i.clipSize * 18 / 46; MemoryBlock b; if (probe > 0)
        {
            if (auto e = digger.fetchPart (i, 0, probe, b, stop); e.isNotEmpty()) return e; Stereo s; if (! decodeMp3Memory (b, s)) return "unreadable"; const auto grid = findGrid (s); if (grid.confidence < 1.95f) return "no beat";
            if (const double bpm = targetBpm(); bpm > 0 && stretchNeeded (grid.bpm, bpm) > 1.25) return "wrong tempo";
            if (auto e = digger.fetchPart (i, probe, i.clipSize - probe, b, stop); e.isNotEmpty()) return e; Digger::storeClip (i, b);
        }
    }
    File f; if (auto e = digger.fetch (i, f, stop); e.isNotEmpty()) return e;
    if (i.isLocal()) Digger::saveEmbeddedCover (f, i); else if (! strict) digger.fetchCover (i, stop);
    Stereo track; String err; if (! decodeAudio (f, track, 420, err)) return err; if (stop()) return "stopped";
    constexpr double len = 36; if (i.excerptStart < 0) { i.excerptStart = pickExcerpt (track, len, g); if (i.clipSize > 0) i.excerptStart = jmax (0.4, i.excerptStart); } // the first frames of a cut MP3 are incomplete
    const size_t o = jmin ((size_t) (i.excerptStart * kRate), track[0].size() - (size_t) (4 * kRate)), n = jmin (track[0].size() - o, (size_t) (len * kRate));
    auto r = std::make_shared<Record>(); for (size_t c = 0; c < 2; ++c) r->mix[c].assign (track[c].begin() + (std::ptrdiff_t) o, track[c].begin() + (std::ptrdiff_t) (o + n)); track = {};
    r->grid = findGrid (r->mix); if (strict && r->grid.confidence < 1.95f) return "no beat"; if (r->grid.beats.size() < 7) return "This sound is too short"; out = r; return {}; // the sleeve comes after: no point fetching it for a record we will not keep
}

bool FaceBProcessor::split (RecordInfo& i, Record& r, const Digger::Stop& stop, bool background, std::mt19937& g)
{
    if (! store->models.separate (r.mix, r.stems, stop, [this, background] (float p) { if (! background) progress = 0.45f + 0.5f * p; }, true, background) || stop()) return false;
    findDownbeat (r.grid, r.stems); r.key = findKey (r.stems); chopRecord (r, g);
    if (i.hasChops) { bool ok = true; for (auto& c : i.chops) ok &= c.startBeat >= 0 && c.beats >= 0.5 && c.startBeat + c.beats < (double) r.grid.beats.size(); if (ok) r.chops = i.chops; }
    return true;
}

int FaceBProcessor::recordsReady() const { const ScopedLock sl (basketLock); int n = 0; for (auto& b : basket) n += b->split; return n; }

void FaceBProcessor::stashLeftovers()
{
    const ScopedLock sl (basketLock); ValueTree t ("STASH"); auto put = [&] (const Ready& r) { if (! Digger::coverFile (r.info).existsAsFile()) return; auto i = r.info.toTree(); i.removeAllChildren (nullptr); ValueTree e ("R"); e.setProperty ("bpm", r.rec->grid.bpm, nullptr).setProperty ("st", r.filter.style, nullptr).setProperty ("rg", r.filter.region, nullptr).setProperty ("fm", r.filter.fame, nullptr).setProperty ("li", r.filter.licence, nullptr).setProperty ("yf", r.filter.yearFrom, nullptr).setProperty ("yt", r.filter.yearTo, nullptr); e.appendChild (i, nullptr); t.appendChild (e, nullptr); };
    for (auto& r : basket) put (*r); for (auto& r : spare) put (*r); for (int i = 0; i < stash.getNumChildren() && t.getNumChildren() < 40; ++i) t.appendChild (stash.getChild (i).createCopy(), nullptr);
    if (t.getNumChildren() > 0) if (auto x = t.createXml()) x->writeTo (stashFile());
}
std::unique_ptr<FaceBProcessor::Ready> FaceBProcessor::fromStash (const DigFilter& f)
{
    const double bpm = targetBpm(); const ScopedLock sl (basketLock);
    for (int i = 0; i < stash.getNumChildren(); ++i)
    {
        auto e = stash.getChild (i); const DigFilter g { e["rg"], e["st"], e["fm"], e["li"], e["yf"], e["yt"] }; if (! (g == f) || (bpm > 0 && stretchNeeded (jmax (40.0, (double) e["bpm"]), bpm) > 1.1)) continue;
        auto r = std::make_unique<Ready>(); r->info = RecordInfo::fromTree (e.getChild (0)); r->filter = f; stash.removeChild (i, nullptr); return r;
    }
    return {};
}

// these run quietly: they bring records home and keep the ones that suit the song's tempo
void FaceBProcessor::fetchLoop (Thread& t)
{
    politeThread (true); std::mt19937 g { std::random_device{}() }; int failures = 0;
    while (! t.threadShouldExit())
    {
        const auto f = getFilter(); bool wanted = digging && store->ok;
        { const ScopedLock sl (basketLock); const double bpm = targetBpm(); auto suits = [&] (const Ready& b) { return b.filter == f && (bpm <= 0 || stretchNeeded (b.rec->grid.bpm, bpm) <= 1.12); };
          for (size_t i = basket.size(); i-- > 0;) if (! suits (*basket[i])) { spare.push_back (std::move (basket[i])); basket.erase (basket.begin() + (std::ptrdiff_t) i); } // the song changed tempo: make room
          for (size_t i = spare.size(); i-- > 0;) if (basket.size() < 6 && suits (*spare[i])) { basket.push_back (std::move (spare[i])); spare.erase (spare.begin() + (std::ptrdiff_t) i); }
          while (spare.size() > 6) spare.erase (spare.begin()); wanted &= basket.size() < 6; }
        if (! wanted) { t.wait (-1); continue; }
        const Digger::Stop stop = [&] { return t.threadShouldExit() || ! (getFilter() == f); };
        const auto t1 = Time::getMillisecondCounter(); auto p = fromStash (f); String e; if (! p) { p = std::make_unique<Ready>(); p->filter = f; if (! digger.fromCatalogue (f, targetBpm(), p->info, g)) e = digger.findNext (f, p->info, p->widened, stop); }
        if (e.isNotEmpty()) { if (e != "stopped") { { const ScopedLock sl (basketLock); fetchError = e; } landed.signal(); t.wait (jmin (30000, 1500 << jmin (4, failures++))); } continue; }
        const auto t2 = Time::getMillisecondCounter(); ++stats.found; stats.msFind += (int) (t2 - t1); e = prepare (p->info, p->rec, stop, true, g); if (stop()) continue; stats.msPrepare += (int) (Time::getMillisecondCounter() - t2); if (e == "no beat") ++stats.beat; else if (e == "wrong tempo") ++stats.tempo; else if (e.isNotEmpty()) ++stats.net; if (e.isNotEmpty()) { if (e.startsWith ("No conn") || e.startsWith ("archive.org")) { { const ScopedLock sl (basketLock); fetchError = e; } t.wait (1000); } continue; }
        failures = 0; const double bpm = targetBpm(), stretch = bpm > 0 ? stretchNeeded (p->rec->grid.bpm, bpm) : 1.0; const auto mine = p->info;
        { const ScopedLock sl (basketLock); fetchError = {}; if (stretch <= 1.12) { misses = 0; ++stats.kept; basket.push_back (std::move (p)); } else { ++misses; ++stats.tempo; spare.push_back (std::move (p)); if (spare.size() > 4) spare.erase (spare.begin()); } }
        landed.signal(); digThread.notify(); // the record can already play ; its sleeve follows
        const auto t3 = Time::getMillisecondCounter(); if (! digger.fetchCover (mine, [&t] { return t.threadShouldExit(); })) ++stats.sleeve; stats.msCover += (int) (Time::getMillisecondCounter() - t3); if (getInfo().key() == mine.key()) sendChangeMessage();
    }
}

void FaceBProcessor::storeChops() { if (record) { info.chops = record->chops; info.hasChops = true; if (historyPos >= 0 && historyPos < (int) history.size()) history[(size_t) historyPos] = info; } }

void FaceBProcessor::publish (std::shared_ptr<Record> r, const RecordInfo& i, bool add)
{
    {
        const ScopedLock sl (lock); if (add) storeChops();
        record = r; info = i; info.chops = r->chops; info.hasChops = true;
        if (add) { history.resize ((size_t) (historyPos + 1)); history.push_back (info); if (history.size() > 100) history.erase (history.begin()); historyPos = (int) history.size() - 1; }
        recent.erase (std::remove_if (recent.begin(), recent.end(), [&] (auto& q) { return q.first == i.key(); }), recent.end()); recent.push_back ({ i.key(), r }); if (recent.size() > 3) recent.erase (recent.begin());
        status = {};
    }
    if (*params.getRawParameterValue ("lock") < 0.5f && add) resetMutes = true; // done on the message thread
    markDirty(); sendChangeMessage();
}

void FaceBProcessor::digLoop()
{
    auto& t = digThread; std::mt19937 g { std::random_device{}() };
    // best match first: already split, then closest tempo
    auto take = [&] (const DigFilter& f, bool patient) -> std::unique_ptr<Ready>
    {
        const double bpm = targetBpm(); const ScopedLock sl (basketLock); auto stale = [&] (auto& b) { return ! (b->filter == f); }; basket.erase (std::remove_if (basket.begin(), basket.end(), stale), basket.end()); spare.erase (std::remove_if (spare.begin(), spare.end(), stale), spare.end());
        auto cost = [&] (const Ready& r) { return (bpm > 0 ? stretchNeeded (r.rec->grid.bpm, bpm) : 1.0); }; int best = -1; double c = 1e9;
        for (int i = 0; i < (int) basket.size(); ++i) { const double s = cost (*basket[(size_t) i]); const double q = s + (basket[(size_t) i]->split ? 0.0 : 0.15) + (Digger::coverFile (basket[(size_t) i]->info).existsAsFile() ? 0.0 : 0.2); // its sleeve should be there too
            if (s < 1.2 && q < c) { c = q; best = i; } }
        if (best >= 0) { auto r = std::move (basket[(size_t) best]); basket.erase (basket.begin() + best); return r; }
        if (! patient) { auto& from = ! spare.empty() ? spare : basket; for (int i = 0; i < (int) from.size(); ++i) if (const double s = cost (*from[(size_t) i]); s < c) { c = s; best = i; } if (best >= 0) { auto r = std::move (from[(size_t) best]); from.erase (from.begin() + best); return r; } }
        return {};
    };
    while (! t.threadShouldExit())
    {
        Order o; RecordInfo want; bool hist; DigFilter f; int id;
        { const ScopedLock sl (lock); o = order; order = Order::none; want = toLoad; hist = loadIsHistory; f = filter; id = orderId; }
        const Digger::Stop stop = [&t, this, id] { return t.threadShouldExit() || orderId != id; };
        if (o == Order::load)
        {
            politeThread (false); std::shared_ptr<Record> r; { const ScopedLock sl (lock); for (auto& q : recent) if (q.first == want.key() && want.hasChops) { r = q.second; r->chops = want.chops; } }
            if (r) { publish (r, want, ! hist); busy = false; continue; }
            busy = true; progress = 0.1f; setStatus ("Putting the record on"); auto e = prepare (want, r, stop, false, g); progress = 0.45f; if (e.isEmpty() && ! split (want, *r, stop, false, g)) e = "stopped";
            if (e.isEmpty()) publish (r, want, ! hist); else if (e != "stopped") setStatus (e);
            if (! stop()) busy = false; sendChangeMessage(); continue;
        }
        if (o == Order::next)
        {
            politeThread (false); busy = true; progress = 0.05f; digging = true; wakeFetchers(); const auto t0 = Time::getMillisecondCounterHiRes(); std::unique_ptr<Ready> r; String e; bool told = false;
            while (! stop())
            {
                const double waited = Time::getMillisecondCounterHiRes() - t0; if ((r = take (f, waited < 2500))) break; if (! told) { setStatus ("Digging through the crates"); told = true; }
                { const ScopedLock sl (basketLock); e = fetchError; } if ((e.isNotEmpty() && waited > 4000) || waited > 60000) break; progress = (float) (0.05 + 0.35 * (1 - std::exp (-waited / 4000))); landed.wait (200);
            }
            if (stop()) continue; wakeFetchers();
            if (! r) { setStatus (e.isNotEmpty() ? e : String ("Nothing worth chopping, try again")); busy = false; sendChangeMessage(); continue; }
            if (! r->split)
            {   // the pads play the whole record right away ; the stems slide in underneath a moment later
                auto quick = std::make_shared<Record>(); quick->mix = r->rec->mix; quick->grid = r->rec->grid; for (auto& st : quick->stems) for (auto& c : st) c.assign (quick->mix[0].size(), 0.0f); quick->stems[3] = quick->mix; findDownbeat (quick->grid, quick->stems); quick->key = findKey (quick->stems); chopRecord (*quick, g);
                publish (quick, r->info, true); setStatus ("Splitting the stems"); busy = false; r->split = split (r->info, *r->rec, stop, false, g); if (! r->split) continue;
                { const ScopedLock sl (lock); if (record != quick) continue; r->rec->grid = quick->grid; const auto drums = r->rec->chops[5]; r->rec->chops = quick->chops; if (r->rec->hasDrums) { r->rec->chops[5] = drums; } info.hasChops = true; }
                publish (r->rec, r->info, false); if (r->widened) setStatus ("Rare corner: search widened"); sendChangeMessage(); continue;
            }
            publish (r->rec, r->info, true); if (r->widened) setStatus ("Rare corner: search widened"); busy = false; sendChangeMessage(); continue;
        }
        // nobody is waiting: split a few records ahead, gently
        std::unique_ptr<Ready> r; const double bpm = targetBpm();
        { const ScopedLock sl (basketLock); int ready = 0; for (auto& b : basket) ready += b->split && b->filter == f; if (ready < 3) for (size_t i = 0; i < basket.size(); ++i) if (! basket[i]->split && basket[i]->filter == f && (bpm <= 0 || stretchNeeded (basket[i]->rec->grid.bpm, bpm) < 1.2)) { r = std::move (basket[i]); basket.erase (basket.begin() + (std::ptrdiff_t) i); break; } }
        if (! r) { t.wait (-1); continue; }
        politeThread (true); r->split = split (r->info, *r->rec, stop, true, g); { const ScopedLock sl (basketLock); basket.push_back (std::move (r)); } landed.signal();
    }
}

#define ORDER(what) { const ScopedLock sl (lock); ++orderId; what; } digThread.notify()
void FaceBProcessor::nextRecord() { if (! store->ok) return; bool fwd = false; RecordInfo r; { const ScopedLock sl (lock); if (historyPos + 1 < (int) history.size()) { storeChops(); ++historyPos; r = history[(size_t) historyPos]; fwd = true; } }
    busy = true; if (fwd) { ORDER (order = Order::load; toLoad = r; loadIsHistory = true); } else { ORDER (order = Order::next); } }
void FaceBProcessor::previousRecord() { RecordInfo r; { const ScopedLock sl (lock); if (historyPos <= 0) return; storeChops(); --historyPos; r = history[(size_t) historyPos]; } busy = true; ORDER (order = Order::load; toLoad = r; loadIsHistory = true); }
void FaceBProcessor::loadRecord (const RecordInfo& r) { if (! store->ok) return; busy = true; ORDER (order = Order::load; toLoad = r; loadIsHistory = false); }
void FaceBProcessor::loadFile (const File& f) { RecordInfo r; r.localPath = f.getFullPathName(); r.title = f.getFileNameWithoutExtension().replaceCharacter (0x5f, 0x20); loadRecord (r); }
void FaceBProcessor::setFilter (const DigFilter& f) { { const ScopedLock sl (lock); if (filter == f) return; filter = f; } misses = 0; digThread.notify(); wakeFetchers(); sendChangeMessage(); }

void FaceBProcessor::rechop (int p) { { const ScopedLock sl (lock); if (! record) return; faceb::rechop (*record, p, rng); } selectedPad = p; markDirty(); sendChangeMessage(); }
void FaceBProcessor::rechopAll() { { const ScopedLock sl (lock); if (! record) return; for (int p = 0; p < numPads; ++p) faceb::rechop (*record, p, rng); } markDirty(); sendChangeMessage(); }
void FaceBProcessor::scaleLength (int p, double k) { { const ScopedLock sl (lock); if (! record) return; auto& c = record->chops[(size_t) p]; const double b = c.beats * k; if (b < 0.5 || b > 32 || c.startBeat + c.startOffset + b >= (double) record->grid.beats.size() - 1) return; c.beats = b; } markDirty(); sendChangeMessage(); }

static File crateFile() { return Digger::dataFolder().getChildFile ("crate.xml"); }
static ValueTree crate() { if (auto x = parseXML (crateFile())) { auto t = ValueTree::fromXml (*x); if (t.hasType ("CRATE")) return t; } return ValueTree ("CRATE"); }
static String keyOf (const ValueTree& t) { return RecordInfo::fromTree (t).key(); }
Array<ValueTree> FaceBProcessor::keptRecords() const { Array<ValueTree> a; auto c = crate(); for (int i = c.getNumChildren(); --i >= 0;) a.add (c.getChild (i)); return a; }
bool FaceBProcessor::isKept() const { const auto k = getInfo().key(); if (k.isEmpty()) return false; auto c = crate(); for (auto t : c) if (keyOf (t) == k) return true; return false; }
void FaceBProcessor::toggleKeep()
{
    { const ScopedLock sl (lock); if (! record) return; storeChops(); } const auto i = getInfo(); auto c = crate(); bool removed = false;
    for (int n = c.getNumChildren(); --n >= 0;) if (keyOf (c.getChild (n)) == i.key()) { c.removeChild (n, nullptr); removed = true; }
    if (! removed) c.appendChild (i.toTree(), nullptr); if (auto x = c.createXml()) x->writeTo (crateFile()); sendChangeMessage();
}
void FaceBProcessor::removeKept (int index) { auto c = crate(); const int n = c.getNumChildren() - 1 - index; if (n >= 0) c.removeChild (n, nullptr); if (auto x = c.createXml()) x->writeTo (crateFile()); sendChangeMessage(); }
void FaceBProcessor::addCredit (const RecordInfo& i) { const ScopedLock sl (lock); credits.addIfNotAlreadyThere (i.credit()); }
String FaceBProcessor::creditsText() const { const ScopedLock sl (lock); auto c = credits; if (record) c.addIfNotAlreadyThere (info.credit()); String t; t << "Samples used (found with FACE B)" << newLine << newLine << c.joinIntoString (NewLine::getDefault()); return t; }

//==============================================================================
static File exportFolder() { auto f = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("FACE B/Samples"); f.createDirectory(); return f; }
static String baseName (const RecordInfo& i, int pad, double bpm, const KeyInfo& k, double semis)
{
    KeyInfo t = k; t.root = ((k.root + (int) std::lround (semis)) % 12 + 12) % 12; auto n = File::createLegalFileName (i.title.substring (0, 36)).trim(); if (n.isEmpty()) n = "record";
    return n + " pad" + String (pad + 1) + " " + (std::abs (bpm - std::round (bpm)) < 0.05 ? String (roundToInt (bpm)) : String (bpm, 1)) + "bpm " + String (t.name()).replace (" minor", "m").replace (" major", "").replace ("#", "s");
}
File FaceBProcessor::exportWav (int p)
{
    PadSound::Ptr s; { const SpinLock::ScopedLockType sl (soundLock); s = sounds[(size_t) p]; } if (! s) return {};
    const auto i = getInfo(); auto r = getRecord(); if (! r) return {}; const auto on = audibleStems (p); const auto& q = s->pad; const double rate = outRate;
    AudioBuffer<float> b (2, q.length * 2); b.clear(); for (int c = 0; c < 2; ++c) for (size_t k = 0; k < 4; ++k) if (on[k]) for (int rep = 0; rep < 2; ++rep) b.addFrom (c, rep * q.length, q.stems[k][(size_t) c].data(), q.length);
    auto chain = std::make_unique<FxChain>(); chain->prepare (rate); for (int o = 0; o < b.getNumSamples(); o += 512) chain->process (b, o, jmin (512, b.getNumSamples() - o), *pTone, *pDust, *pSlow > 0.5f, true);
    if (const float pk = b.getMagnitude (0, b.getNumSamples()); pk > 0.98f) b.applyGain (0.98f / pk); // never clip the file
    const auto f = exportFolder().getNonexistentChildFile (baseName (i, p, playBpm(), r->key, playSemitones()), ".wav", true); // second pass: reverb tails already wrap round the loop
    { WavAudioFormat w; std::unique_ptr<FileOutputStream> o (f.createOutputStream()); if (! o) return {}; std::unique_ptr<AudioFormatWriter> wr (w.createWriterFor (o.get(), rate, 2, 24, {}, 0)); if (! wr) return {}; o.release(); wr->writeFromAudioSampleBuffer (b, q.length, q.length); }
    addCredit (i); return f;
}
File FaceBProcessor::exportMidi (int p)
{
    const auto n = midiFor (p); if (n.empty()) return {}; const auto i = getInfo(); auto r = getRecord(); if (! r) return {};
    MidiMessageSequence a, d; a.addEvent (MidiMessage::tempoMetaEvent ((int) std::lround (60000000.0 / playBpm()))); bool hasD = false, hasN = false;
    for (auto& x : n) { auto& t = x.drum ? d : a; (x.drum ? hasD : hasN) = true; const int ch = x.drum ? 10 : 1; t.addEvent (MidiMessage::noteOn (ch, x.pitch, x.velocity), x.start * 960); t.addEvent (MidiMessage::noteOff (ch, x.pitch), (x.start + x.length) * 960 - 1); }
    a.updateMatchedPairs(); d.updateMatchedPairs(); MidiFile m; m.setTicksPerQuarterNote (960); m.addTrack (a); if (hasD) m.addTrack (d); ignoreUnused (hasN);
    const auto f = exportFolder().getNonexistentChildFile (baseName (i, p, playBpm(), r->key, playSemitones()), ".mid", true); FileOutputStream o (f); if (! o.openedOk() || ! m.writeTo (o)) return {}; addCredit (i); return f;
}

//==============================================================================
void FaceBProcessor::prepareToPlay (double rate, int) { sr = rate; outRate = rate; fx.prepare (rate); gain.reset (rate, 0.03); for (auto& v : voices) v = {}; lastStep = -1; internalPpq = 0; }

void FaceBProcessor::startPad (int p, int offset, double ppq, bool playing, bool choke)
{
    if (choke) for (int i = 0; i < numPads; ++i) if (i != p) stopPad (i);
    auto& v = voices[(size_t) p]; if (! v.sound) return; v.on = v.held = true; v.gain = 0; v.pos = 0; v.wait = offset;
    if (*pSnap > 0.5f && *pLoop > 0.5f && playing && hostBpm > 20)
    {
        const double g = 0.25, d = ppq - std::floor (ppq / g) * g, spb = sr * 60.0 / hostBpm; // join the beat: catch up if late, wait if early
        if (d > g * 0.6) v.wait = offset + (int) ((g - d) * spb); else if (d * spb > 1) v.pos = d * spb;
    }
}
void FaceBProcessor::stopPad (int p) { voices[(size_t) p].held = false; }

void FaceBProcessor::renderVoices (AudioBuffer<float>& b, int start, int n)
{
    if (n <= 0) return; const bool loop = *pLoop > 0.5f; const float att = 1.0f / (float) (sr * 0.002), rel = 1.0f / (float) (sr * 0.012);
    auto *L = b.getWritePointer (0, start), *R = b.getWritePointer (1, start); bool any = false; for (auto* s : solos) any |= *s > 0.5f; std::array<float, 4> target; for (size_t k = 0; k < 4; ++k) target[k] = (any ? *solos[k] > 0.5f : *mutes[k] < 0.5f) ? 1.0f : 0.0f;
    const float sg = 1.0f / (float) (sr * 0.006);
    for (auto& v : voices)
    {
        if (v.old) // the previous cut fades out under the new one
        {
            const auto& z = v.old->pad; for (int i = 0; i < n && v.oldGain > 0; ++i) { if (v.oldPos >= z.length) v.oldPos = 0; const auto x = (size_t) v.oldPos; for (size_t k = 0; k < 4; ++k) { L[i] += z.stems[k][0][x] * v.stemGain[k] * v.oldGain; R[i] += z.stems[k][1][x] * v.stemGain[k] * v.oldGain; } v.oldGain -= att * 0.5f; v.oldPos += 1; }
            if (v.oldGain <= 0) v.old = nullptr;
        }
        if (! v.on || ! v.sound) continue; const auto& q = v.sound->pad; const int len = q.length; if (len < 8) { v.on = false; continue; }
        if (v.gain == 0) v.stemGain = target; std::array<float, 4> lev {};
        for (int i = 0; i < n; ++i)
        {
            if (v.wait > 0) { --v.wait; if (! v.held) { v.on = false; break; } continue; }
            if (v.pos >= len) { if (loop) v.pos -= len; else { v.on = false; break; } if (v.pos >= len) v.pos = 0; }
            float end = 1; if (! loop) end = jmin (1.0f, (float) (len - v.pos) * rel);
            v.gain = v.held ? jmin (1.0f, v.gain + att) : v.gain - rel; if (v.gain <= 0) { v.gain = 0; v.on = false; break; }
            const auto x = (size_t) v.pos; float l = 0, r = 0;
            for (size_t k = 0; k < 4; ++k)
            {
                auto& g = v.stemGain[k]; g += jlimit (-sg, sg, target[k] - g); const float a = q.stems[k][0][x] * g, c = q.stems[k][1][x] * g; l += a; r += c; lev[k] = jmax (lev[k], std::abs (a), std::abs (c));
            }
            L[i] += l * v.gain * end; R[i] += r * v.gain * end; v.pos += 1;
        }
        for (size_t k = 0; k < 4; ++k) { float c = stemLevel[k]; if (lev[k] > c) stemLevel[k] = lev[k]; }
    }
}

void FaceBProcessor::processBlock (AudioBuffer<float>& b, MidiBuffer& midi)
{
    ScopedNoDenormals nd; b.clear(); const int n = b.getNumSamples(); if (n == 0) return;
    double ppq = 0; bool playing = false;
    if (auto* ph = getPlayHead()) if (auto p = ph->getPosition()) { if (auto t = p->getBpm()) hostBpm = *t; if (auto q = p->getPpqPosition()) ppq = *q; playing = p->getIsPlaying(); }
    if (isNonRealtime() && renderedGeneration < 0) for (int w = 0; w < 2000 && busy; ++w) Thread::sleep (10); // bounces wait for the record
    { const SpinLock::ScopedTryLockType sl (soundLock); if (sl.isLocked()) for (size_t p = 0; p < (size_t) numPads; ++p) if (voices[p].sound != sounds[p]) { auto& v = voices[p]; if (v.on && v.sound && v.sound->pad.length > 0 && sounds[p]) { v.old = v.sound; v.oldPos = v.pos; v.oldGain = v.gain; v.pos = std::floor (v.pos / v.sound->pad.length * sounds[p]->pad.length); v.gain = 0.0001f; } v.sound = sounds[p]; } }
    const double bpm = hostBpm > 20 ? (double) hostBpm : 90.0, spb = sr * 60 / bpm; const bool gate = *pGate > 0.5f, seq = *pSeq > 0.5f;
    if (panic.exchange (false)) { for (int p = 0; p < numPads; ++p) stopPad (p); internalPlay = false; }
    auto hit = [&] (int p, int at) { selectedPad = p; if (! gate && voices[(size_t) p].on && voices[(size_t) p].held && *pLoop > 0.5f) stopPad (p); else startPad (p, 0, ppq + at / spb, playing, ! gate); };
    auto up = [&] (int p) { if (gate) stopPad (p); };
    for (int p = 0; p < numPads; ++p) { const int u = uiTrigger[(size_t) p].exchange (0); if (u == 1) hit (p, 0); else if (u == 2) up (p); }
    // sequencer: follows the DAW, or its own clock
    const bool running = seq && (playing || internalPlay); const double tempo = playing ? bpm : jmax (30.0, (double) (hostBpm > 20 && *pSync > 0.5f ? (double) hostBpm : 0.0)); double spbSeq = sr * 60 / tempo;
    if (running && ! playing && ! (hostBpm > 20 && *pSync > 0.5f)) spbSeq = voices[0].sound ? voices[0].sound->pad.length / jmax (0.25, voices[0].sound->pad.hostBeats) : sr * 60 / 90;
    int pos = 0;
    if (running)
    {
        static const double rates[] = { 0.5, 1, 2, 4 }; const double step = rates[jlimit (0, 3, (int) *pRate)]; const double p0 = playing ? ppq : internalPpq;
        for (long long k = (long long) std::ceil (p0 / step - 1e-6);; ++k)
        {
            const int at = (int) std::lround ((k * step - p0) * spbSeq); if (at >= n) break; if (k == lastStep || k < 0 || at < 0) continue;
            renderVoices (b, pos, at - pos); pos = at; lastStep = k; const int s = (int) (k % 16); seqStep = s; const int c = sequence[(size_t) s]; // a hold keeps the last pad ringing
            if (c == 8) for (int q = 0; q < numPads; ++q) stopPad (q); else if (c > 0) { const int q = c - 1; for (int z = 0; z < numPads; ++z) if (z != q) stopPad (z); auto& v = voices[(size_t) q]; if (v.sound) { v.on = v.held = true; v.pos = 0; v.gain = 0; v.wait = 0; } }
        }
        if (! playing) internalPpq += n / spbSeq;
    }
    else { if (lastStep >= 0) { if (seq) for (int q = 0; q < numPads; ++q) stopPad (q); lastStep = -1; } internalPpq = 0; seqStep = -1; }
    for (const auto m : midi)
    {
        const auto msg = m.getMessage(); const int at = jlimit (pos, n, m.samplePosition); renderVoices (b, pos, at - pos); pos = at;
        if (msg.isNoteOn()) { const int p = msg.getNoteNumber() % 12; if (p < numPads) hit (p, at); }
        else if (msg.isNoteOff()) { const int p = msg.getNoteNumber() % 12; if (p < numPads) up (p); }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff()) for (int p = 0; p < numPads; ++p) stopPad (p);
    }
    renderVoices (b, pos, n - pos); midi.clear();
    bool sounding = false; for (int p = 0; p < numPads; ++p) { auto& v = voices[(size_t) p]; playPos[(size_t) p] = v.on && v.sound && v.held ? (float) (v.pos / jmax (1, v.sound->pad.length)) : -1.0f; sounding |= v.on; }
    fx.process (b, 0, n, *pTone, *pDust, *pSlow > 0.5f, sounding); gain.setTargetValue (Decibels::decibelsToGain ((float) *pGain)); gain.applyGain (b, n);
}

//==============================================================================
void FaceBProcessor::getStateInformation (MemoryBlock& m)
{
    ValueTree t ("FACEB"); t.appendChild (params.copyState(), nullptr);
    { const ScopedLock sl (lock); storeChops(); ValueTree f ("FILTER"); f.setProperty ("region", filter.region, nullptr).setProperty ("style", filter.style, nullptr).setProperty ("fame", filter.fame, nullptr).setProperty ("licence", filter.licence, nullptr).setProperty ("from", filter.yearFrom, nullptr).setProperty ("to", filter.yearTo, nullptr); t.appendChild (f, nullptr);
      if (record) t.appendChild (info.toTree(), nullptr); t.setProperty ("credits", credits.joinIntoString ("\x1f"), nullptr); }
    String s; for (auto& x : sequence) s << (int) x; t.setProperty ("seq", s, nullptr); t.setProperty ("pad", (int) selectedPad, nullptr);
    if (auto x = t.createXml()) copyXmlToBinary (*x, m);
}
void FaceBProcessor::setStateInformation (const void* d, int n)
{
    auto x = getXmlFromBinary (d, n); if (! x) return; auto t = ValueTree::fromXml (*x); if (! t.hasType ("FACEB")) return;
    if (auto p = t.getChildWithName (params.state.getType()); p.isValid()) params.replaceState (p.createCopy());
    const auto s = t["seq"].toString(); for (int i = 0; i < 16 && i < s.length(); ++i) sequence[(size_t) i] = jlimit (0, 8, s.substring (i, i + 1).getIntValue()); selectedPad = jlimit (0, numPads - 1, (int) t["pad"]);
    { const ScopedLock sl (lock); credits = StringArray::fromTokens (t["credits"].toString(), "\x1f", ""); credits.removeEmptyStrings(); if (auto f = t.getChildWithName ("FILTER"); f.isValid()) { filter.region = f["region"]; filter.style = f["style"]; filter.fame = f["fame"]; filter.licence = f["licence"]; filter.yearFrom = f["from"]; filter.yearTo = f["to"]; } }
    if (auto r = t.getChildWithName ("RECORD"); r.isValid()) loadRecord (RecordInfo::fromTree (r)); sendChangeMessage();
}

bool FaceBProcessor::waitUntilIdle (int ms)
{
    for (int t = 0; t < ms; t += 20) { const auto s = renderSettings(); if (! (s == lastSettings)) { lastSettings = s; markDirty(); } if (! busy && getRecord() && renderGeneration == renderedGeneration) return true; Thread::sleep (20); } return false;
}
void FaceBProcessor::setRecordForTest (std::shared_ptr<Record> r, const RecordInfo& i) { publish (r, i, true); }
AudioProcessorEditor* FaceBProcessor::createEditor() { return new FaceBEditor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new FaceBProcessor(); }
