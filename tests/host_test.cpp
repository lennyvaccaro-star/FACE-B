// Runs the whole plugin without a DAW.
//   faceb_host_test <audio file> <out folder>     offline checks + screenshots
//   faceb_host_test --online                      digs real records on archive.org
#include "../Source/PluginEditor.h"
#include <iostream>
#include <thread>
#include <map>
#include <chrono>
using namespace juce;
static int fails = 0;
static void check (bool ok, const String& what) { std::cout << (ok ? "  ok    " : "  FAIL  ") << what << std::endl; if (! ok) ++fails; }
struct Head : AudioPlayHead { double bpm = 82.004, ppq = 0; bool play = true; Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setBpm (bpm); p.setPpqPosition (ppq); p.setIsPlaying (play); return p; } };
static void setP (FaceBProcessor& p, const char* id, float v) { auto* q = p.params.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); }
static void shot (FaceBProcessor& p, const File& f, int tab) { MessageManager::getInstance()->runDispatchLoopUntil (300); std::unique_ptr<AudioProcessorEditor> e (p.createEditor()); dynamic_cast<FaceBEditor*> (e.get())->showTab (tab); MessageManager::getInstance()->runDispatchLoopUntil (900); auto i = e->createComponentSnapshot (e->getLocalBounds(), true, 1.5f); f.deleteFile(); FileOutputStream o (f); PNGImageFormat().writeImageToStream (i, o); }
static AudioBuffer<float> run (FaceBProcessor& p, Head& h, double beats, std::vector<std::pair<double, MidiMessage>> ev, int block = 256)
{
    const double spb = 48000 * 60 / h.bpm; const int total = (int) (beats * spb); AudioBuffer<float> out (2, total); out.clear(); AudioBuffer<float> b (2, block);
    for (int s = 0; s < total; s += block) { MidiBuffer m; for (auto& e : ev) { const int at = (int) (e.first * spb); if (at >= s && at < s + block) m.addEvent (e.second, at - s); } if (h.play) h.ppq = s / spb; p.processBlock (b, m); for (int c = 0; c < 2; ++c) out.copyFrom (c, s, b, c, 0, jmin (block, total - s)); } return out;
}
static void save (const AudioBuffer<float>& b, const File& f) { f.deleteFile(); WavAudioFormat w; auto* o = f.createOutputStream().release(); std::unique_ptr<AudioFormatWriter> wr (w.createWriterFor (o, 48000, 2, 24, {}, 0)); wr->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()); }

static int online (const String& argv1)
{
    Digger d; const Digger::Stop never = [] { return false; }; FaceBProcessor p; Head h; p.setPlayHead (&h); p.prepareToPlay (48000, 256); int landed = 0, searches = 0;
    for (auto f : { DigFilter { 0, 1, 0, 0, 0, 0 }, DigFilter { 0, 3, 1, 0, 0, 0 }, DigFilter { 1, 0, 0, 0, 0, 0 }, DigFilter { 0, 2, 0, 0, 2010, 2014 }, DigFilter { 0, 5, 0, 1, 0, 0 }, DigFilter { 0, 9, 2, 0, 0, 0 }, DigFilter { 4, 7, 0, 1, 0, 0 }, DigFilter { 7, 4, 0, 1, 0, 0 } })
    {
        RecordInfo r; bool wide = false; const auto e = d.findNext (f, r, wide, never); std::cout << DigFilter::regions()[f.region] << " / " << DigFilter::styles()[f.style] << " / " << DigFilter::eras()[f.eraIndex()] << " -> " << (e.isEmpty() ? r.title + " | " + r.artist + " | " + r.year + " | " + r.licenceName() + (wide ? " (widened)" : "") : e) << "  [" << d.lastFound << " records]" << std::endl; if (e.isEmpty()) { ++searches; check (Digger::licenceAllowed (r.licenceUrl, f.licence), "licence fits the filter"); }
    }
    check (searches >= 7, "archive.org searches answer");
    // a beatmaker at 130 BPM who listens to each record for 8 seconds, in real time
    h.bpm = 130; h.play = true; std::atomic<bool> stop { false }; std::atomic<int> blocks { 0 }, late { 0 }; std::atomic<double> worst { 0 };
    std::cout << "catalogue: " << p.catalogueSize() << " records" << std::endl; std::thread audio ([&] { AudioBuffer<float> b (2, 256); MidiBuffer m; auto next = std::chrono::steady_clock::now(); long long n = 0; while (! stop) { h.ppq = (double) n * 256 / 48000 * 130 / 60 /* position only */; n++; const auto t0 = Time::getMillisecondCounterHiRes(); m.clear(); p.processBlock (b, m); const double d = Time::getMillisecondCounterHiRes() - t0; if (d > worst) worst = d; if (d > 5.33) ++late; ++blocks; next += std::chrono::microseconds (5333); std::this_thread::sleep_until (next); } });
    MessageManager::getInstance()->runDispatchLoopUntil (300); p.startDigging(); double total = 0, worstWait = 0, worstStretch = 1;
    for (int i = 0; i < 7; ++i)
    {
        static const double songs[] = { 130, 130, 130, 95, 95, 150, 72 }; h.bpm = songs[i]; if (i > 0 && songs[i] != songs[i - 1]) MessageManager::getInstance()->runDispatchLoopUntil (4000); const auto before = p.getInfo().key(); const auto t = Time::getMillisecondCounterHiRes(); p.nextRecord(); while (p.isBusy() && Time::getMillisecondCounterHiRes() - t < 90000) MessageManager::getInstance()->runDispatchLoopUntil (20);
        const double w = (Time::getMillisecondCounterHiRes() - t) / 1000; const auto n = p.getInfo(); if (n.key().isEmpty() || n.key() == before) { std::cout << "no record: " << p.getStatus() << std::endl; continue; } ++landed; total += w; worstWait = jmax (worstWait, i ? w : 0.0); auto r = p.getRecord(); const double st = faceb::stretchNeeded (r->grid.bpm, h.bpm); worstStretch = jmax (worstStretch, st);
        std::cout << "next " << i + 1 << " (song at " << h.bpm << "): " << w << " s | " << n.title << " | record " << r->grid.bpm << " bpm, stretch " << roundToInt ((st - 1) * 100) << " % | clip " << n.clipSize / 1000 << " kB | ready ahead " << p.recordsReady() << " | found " << p.stats.found << " no beat " << p.stats.beat << " wrong tempo " << p.stats.tempo << " no sleeve " << p.stats.sleeve << " network " << p.stats.net << " kept " << p.stats.kept << " | avg ms: search " << p.stats.msFind / jmax (1, (int) p.stats.found) << " download+listen " << p.stats.msPrepare / jmax (1, (int) p.stats.found) << " sleeve " << p.stats.msCover / jmax (1, p.stats.kept + p.stats.tempo) << std::endl;
        for (int z = 0; z < 240 && ! Digger::coverFile (n).existsAsFile(); ++z) MessageManager::getInstance()->runDispatchLoopUntil (50); check (Digger::coverFile (n).existsAsFile(), "its own sleeve is here"); if (argv1.isNotEmpty() && i < 3) shot (p, File (argv1).getChildFile ("online_" + String (i + 1) + ".png"), 0);
        p.padDown (i % 5); MessageManager::getInstance()->runDispatchLoopUntil (i < 4 ? 8000 : 2500); p.padUp (i % 5);
        if (argv1.isNotEmpty() && i < 3) { const auto wv = p.exportWav (0); if (wv.existsAsFile()) wv.copyFileTo (File (argv1).getChildFile ("pad_" + String (i + 1) + ".wav")); }
    }
    stop = true; audio.join(); std::cout << "audio: " << blocks << " blocks, " << late << " late, slowest " << worst << " ms (limit 5.33)" << std::endl;
    check (landed == 7, "seven records landed"); check (worstWait < 5, "after the first one, never long to wait (" + String (worstWait, 1) + " s)"); check (worstStretch < 1.21, "records suit the tempo of the song"); check (late <= blocks / 1000, "the audio keeps up while digging"); return fails;
}

// Listens once, gently, to many records (18 seconds each) so the plugin already knows their tempo.
static int harvest (const File& out, int minutes, int wanted)
{
    const auto t0 = Time::getMillisecondCounterHiRes(); const int styles = DigFilter::styles().size(), corners = styles + DigFilter::regions().size() - 1; std::map<String, Digger::Entry> all; CriticalSection cs; std::atomic<int> tried { 0 }, turn { 0 }; std::atomic<bool> full { false };
    OwnedArray<Digger> diggers; std::vector<int> have ((size_t) corners, 0); std::vector<std::atomic<bool>> dry ((size_t) corners); for (int i = 0; i < corners; ++i) diggers.add (new Digger());
    auto work = [&]
    {
        std::mt19937 g { std::random_device{}() }; const Digger::Stop stop = [&] { return full || Time::getMillisecondCounterHiRes() - t0 > minutes * 60000.0; };
        while (! stop())
        {
            const int c = turn++ % corners; if (dry[(size_t) c]) { bool any = false; for (auto& d : dry) any |= ! d; if (! any) break; continue; }
            DigFilter f; f.licence = 2; f.style = c < styles ? c : 0; f.region = c < styles ? 0 : c - styles + 1; RecordInfo r; bool wide = false; const auto e = diggers[c]->findNext (f, r, wide, stop); if (wide) { dry[(size_t) c] = true; continue; } if (e.isNotEmpty()) { Thread::sleep (2000); continue; }
            auto tag = [&] (Digger::Entry& x) { if (c < styles) x.styles |= 1 << c; else x.regions |= 1 << f.region; };
            { const ScopedLock sl (cs); if (auto it = all.find (r.id); it != all.end()) { tag (it->second); continue; } }
            if (r.clipSize <= 0) continue; ++tried; MemoryBlock b; if (diggers[c]->fetchPart (r, 0, r.clipSize * 18 / 46, b, stop).isNotEmpty()) continue; faceb::Stereo s; if (! decodeMp3Memory (b, s)) continue; const auto grid = faceb::findGrid (s); if (grid.confidence < 2.1f) continue;
            Digger::Entry n; n.info = r; n.bpm = grid.bpm; tag (n); const ScopedLock sl (cs); all[r.id] = n; ++have[(size_t) c]; if (all.size() % 250 == 0) std::cout << all.size() << " kept of " << tried << " heard, " << (int) ((Time::getMillisecondCounterHiRes() - t0) / 1000) << " s" << std::endl; if ((int) all.size() >= wanted) full = true;
        }
    };
    std::vector<std::thread> pool; for (int i = 0; i < 4; ++i) pool.emplace_back (work); for (auto& t : pool) t.join();
    Array<var> a; std::map<int, int> tempi; for (auto& [id, e] : all) { a.add (Digger::toJson (e)); ++tempi[(int) e.bpm / 8 * 8]; } String text ("["); for (int i = 0; i < a.size(); ++i) text << (i ? ",\n" : "\n") << JSON::toString (a[i], true); text << "\n]\n"; out.replaceWithText (text);
    for (int i = 0; i < corners; ++i) std::cout << (i < styles ? DigFilter::styles()[i] : DigFilter::regions()[i - styles + 1]) << ": " << have[(size_t) i] << std::endl; for (auto& [b, k] : tempi) std::cout << b << "-" << b + 8 << " bpm: " << k << std::endl; std::cout << a.size() << " records in the catalogue" << std::endl; return a.size() > 50 ? 0 : 1;
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui; if (argc > 4 && String (argv[1]) == "--harvest") return harvest (File::getCurrentWorkingDirectory().getChildFile (argv[2]), String (argv[3]).getIntValue(), String (argv[4]).getIntValue()); if (argc > 1 && String (argv[1]) == "--online") { if (argc > 2) File (argv[2]).createDirectory(); return online (argc > 2 ? String (argv[2]) : String()); }
    const File song (File::getCurrentWorkingDirectory().getChildFile (argv[1])), out (File::getCurrentWorkingDirectory().getChildFile (argv[2])); out.createDirectory();
    auto proc = std::make_unique<FaceBProcessor>(); auto& p = *proc; check (p.modelsOk(), "models found"); Head h; p.setPlayHead (&h); p.prepareToPlay (48000, 256); { AudioBuffer<float> b (2, 256); MidiBuffer m; p.processBlock (b, m); }
    shot (p, out.getChildFile ("ui_empty.png"), 0);
    const auto t0 = Time::getMillisecondCounterHiRes(); p.loadFile (song); check (p.waitUntilIdle (120000), "record analysed and cut"); std::cout << "  (" << (Time::getMillisecondCounterHiRes() - t0) / 1000 << " s)" << std::endl;
    auto rec = p.getRecord(); if (! rec) { std::cout << p.getStatus() << std::endl; return 1; }
    setP (p, "tone", 0); auto a = run (p, h, 16, { { 0, MidiMessage::noteOn (1, 60, 1.0f) }, { 8, MidiMessage::noteOff (1, 60) }, { 9, MidiMessage::noteOn (1, 65, 1.0f) }, { 15, MidiMessage::noteOff (1, 65) } }); save (a, out.getChildFile ("pads.wav"));
    const int spb = (int) (48000 * 60 / 82.004); check (a.getRMSLevel (0, 0, spb * 8) > 0.01f, "pad 1 plays"); check (a.getRMSLevel (0, (int) (8.3 * spb), spb / 2) < 1e-5f, "gate stops it"); check (a.getRMSLevel (0, 9 * spb, 4 * spb) > 0.001f, "pad 6 plays");
    // looping: second pass identical to the first
    const double hb = p.padHostBeats (2); auto l = run (p, h, hb * 2 + 0.5, { { 0, MidiMessage::noteOn (1, 62, 1.0f) } }); const int len = (int) std::lround (hb * 48000 * 60 / 82.004); float worst = 0; for (int i = 2000; i + len < l.getNumSamples() && i < len; ++i) worst = jmax (worst, std::abs (l.getSample (0, i) - l.getSample (0, i + len))); check (worst < 1e-4f, "loops exactly on the DAW grid (" + String (hb) + " beats, error " + String (worst) + ")"); run (p, h, 1, { { 0, MidiMessage::noteOff (1, 62) } });
    // a late note joins the beat
    auto late = run (p, h, 2, { { 0.06, MidiMessage::noteOn (1, 62, 1.0f) } }); run (p, h, 1, { { 0, MidiMessage::noteOff (1, 62) } }); float df = 0; for (int i = (int) (0.2 * spb); i < spb; ++i) df = jmax (df, std::abs (late.getSample (0, i) - l.getSample (0, i))); check (df < 0.02f, "late note lands on the beat (" + String (df) + ")");
    // mutes
    for (auto* s : { "voxMute", "drumsMute", "bassMute", "musicMute" }) setP (p, s, 1); auto mu = run (p, h, 2, { { 0, MidiMessage::noteOn (1, 60, 1.0f) }, { 1.5, MidiMessage::noteOff (1, 60) } }); check (mu.getMagnitude (0, spb) < 1e-6f, "all stems muted = silence"); setP (p, "bassSolo", 1); p.waitUntilIdle (5000); auto so = run (p, h, 2, { { 0, MidiMessage::noteOn (1, 60, 1.0f) }, { 1.5, MidiMessage::noteOff (1, 60) } }); check (so.getRMSLevel (0, 0, spb) > 1e-4f, "solo wins over mute"); for (auto* s : { "voxMute", "drumsMute", "bassMute", "musicMute", "bassSolo" }) setP (p, s, 0);
    // pitch, key, slowed, dust
    setP (p, "pitch", 3); setP (p, "key", 10); check (p.waitUntilIdle (60000), "re-cut after pitch and key change"); setP (p, "slowed", 1); setP (p, "dust", 0.6f); setP (p, "tone", -0.4f); p.waitUntilIdle (60000); auto fx = run (p, h, 8, { { 0, MidiMessage::noteOn (1, 61, 1.0f) }, { 7, MidiMessage::noteOff (1, 61) } }); save (fx, out.getChildFile ("slowed_dust.wav")); check (fx.getMagnitude (0, fx.getNumSamples()) < 1.5f && fx.getRMSLevel (0, 0, 4 * spb) > 0.005f, "slowed + dust sound sane (peak " + String (fx.getMagnitude (0, fx.getNumSamples())) + ")"); setP (p, "slowed", 0); setP (p, "dust", 0); setP (p, "tone", 0); setP (p, "pitch", 0); setP (p, "key", 0); p.waitUntilIdle (60000);
    // exports
    const auto w = p.exportWav (0), m = p.exportMidi (0); std::cout << "  " << w.getFileName() << " / " << m.getFileName() << std::endl; AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<AudioFormatReader> rd (fm.createReaderFor (w)); check (rd && std::abs ((double) rd->lengthInSamples - p.padHostBeats (0) * 48000 * 60 / 82.004) <= 1, "WAV is exactly the loop length"); MidiFile mf; FileInputStream ms (m); check (ms.openedOk() && mf.readFrom (ms) && mf.getNumTracks() > 0 && mf.getTrack (0)->getNumEvents() > 8, "MIDI has notes"); check (p.creditsText().contains (song.getFileNameWithoutExtension().replaceCharacter (0x5f, 0x20)), "credits name the record");
    // sequencer
    for (int i = 0; i < 16; ++i) p.sequence[(size_t) i] = i % 4 == 0 ? 1 + i / 4 : i == 15 ? 8 : 0; setP (p, "seq", 1); auto sq = run (p, h, 16, {}); save (sq, out.getChildFile ("sequence.wav")); check (sq.getRMSLevel (0, 0, 14 * spb) > 0.01f && sq.getMagnitude (0, (int) (15.3 * spb), spb / 2) < 1e-5f, "sequencer plays, stop step stops"); h.play = false; run (p, h, 1, {}); setP (p, "seq", 0);
    // session recall
    p.rechop (2); p.waitUntilIdle (60000); MemoryBlock st; p.getStateInformation (st); const auto chops = p.getChops(); { FaceBProcessor q; q.setPlayHead (&h); q.prepareToPlay (48000, 256); q.setStateInformation (st.getData(), (int) st.getSize()); check (q.waitUntilIdle (120000), "project reopens the record"); const auto c2 = q.getChops(); bool same = true; for (size_t i = 0; i < 7; ++i) same &= chops[i].startBeat == c2[i].startBeat && chops[i].beats == c2[i].beats; check (same, "with the same seven chops"); check (q.sequence[4] == 2, "and the same sequence"); }
    // parsing and licences
    check (Digger::licenceAllowed ("http://creativecommons.org/licenses/by/4.0/", 0) && ! Digger::licenceAllowed ("http://creativecommons.org/licenses/by-nc/3.0/", 0) && ! Digger::licenceAllowed ("http://creativecommons.org/licenses/by-sa/3.0/", 0) && ! Digger::licenceAllowed ("http://creativecommons.org/licenses/by-nc-nd/3.0/", 1) && Digger::licenceAllowed ("http://creativecommons.org/publicdomain/zero/1.0/", 0), "licence filter"); check (! Digger::licenceAllowed ("http://creativecommons.org/publicdomain/mark/1.0/", 0), "a public domain tag alone is not trusted");
    { RecordInfo r; r.id = "abc"; std::mt19937 g (1); check (Digger::pickTrack (JSON::parse (R"({"files":[{"name":"a b#1.mp3","format":"VBR MP3","length":"3:20","size":"5000000","title":"Song"},{"name":"x.mp3","format":"64Kbps MP3","length":"200","size":"1"},{"name":"a_spectrogram.png","format":"PNG","source":"original","size":"90000"},{"name":"back.jpg","format":"JPEG","source":"original","size":"90000"},{"name":"Front 1.jpg","format":"JPEG","source":"original","size":"90000"}]})"), r, g) && r.fileUrl == "https://archive.org/download/abc/a%20b%231.mp3", "track choice: " + r.fileUrl); check (r.coverUrl.endsWith ("/Front%201.jpg"), "picks the front sleeve: " + r.coverUrl); RecordInfo bare; bare.id = "x"; check (! Digger::pickTrack (JSON::parse (R"({"files":[{"name":"a.mp3","format":"VBR MP3","length":"200","size":"1"}]})"), bare, g), "records without a sleeve are skipped"); }
    {
        Array<var> list; for (int i = 0; i < 60; ++i) { Digger::Entry e; e.info.id = "rec" + String (i); e.info.title = "T"; e.info.licenceUrl = "http://creativecommons.org/licenses/by/3.0/"; e.info.fileUrl = "https://archive.org/download/" + e.info.id + "/a.mp3"; e.info.coverUrl = "https://archive.org/download/" + e.info.id + "/c.jpg"; e.info.fileSize = 4000000; e.info.seconds = 200; e.bpm = 64 + i; e.styles = 2; list.add (Digger::toJson (e)); }
        const auto f = out.getChildFile ("cat.json"); f.replaceWithText (JSON::toString (var (list), true)); Digger::dataFolder().getChildFile ("heard.txt").deleteFile(); Digger d; d.loadCatalogue (f); std::mt19937 g (3); bool ok = d.catalogueSize() == 60; for (double b : { 70.0, 95.0, 120.0, 140.0, 174.0 }) { RecordInfo r; ok &= d.fromCatalogue ({}, b, r, g) && faceb::stretchNeeded (64 + r.id.substring (3).getIntValue(), b) <= 1.101 && r.clipSize > 0 && r.fileUrl.endsWith ("/a.mp3"); } check (ok, "the catalogue answers with the right tempo for 70, 95, 120, 140 and 174 BPM");
    }
    // the way it looks, with a pad down
    h.play = true; p.padDown (0); run (p, h, 2.2, {}); p.rechop (6); p.waitUntilIdle (60000); for (int i = 0; i < 200 && ! p.midiReady (6); ++i) Thread::sleep (50); run (p, h, 1.3, {}); shot (p, out.getChildFile ("ui_pads.png"), 0); shot (p, out.getChildFile ("ui_seq.png"), 1); shot (p, out.getChildFile ("ui_crate.png"), 2);
    proc.reset(); std::cout << (fails ? "FAILED " : "ALL OK ") << fails << std::endl; return fails;
}
