#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "Digger.h"
#include "Fx.h"

struct ModelStore { ModelStore(); faceb::Models models; bool ok = false; juce::File catalogue; };

struct PadSound : juce::ReferenceCountedObject { faceb::RenderedPad pad; using Ptr = juce::ReferenceCountedObjectPtr<PadSound>; };

class FaceBProcessor : public juce::AudioProcessor, public juce::ChangeBroadcaster, private juce::Timer
{
public:
    FaceBProcessor();
    ~FaceBProcessor() override;

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& l) const override { return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo(); }
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "FACE B"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    //== things the editor does (message thread)
    void nextRecord();
    void startDigging() { digging = true; wakeFetchers(); }   // fills the basket ahead of time
    int recordsReady() const;
    int catalogueSize() const { return digger.catalogueSize(); }
    void previousRecord();
    void loadFile (const juce::File&);
    void loadRecord (const RecordInfo&);
    void rechop (int pad);
    void scaleLength (int pad, double factor);
    void rechopAll();
    void setFilter (const DigFilter&);
    DigFilter getFilter() const { const juce::ScopedLock sl (lock); return filter; }
    void toggleKeep();
    bool isKept() const;
    juce::Array<juce::ValueTree> keptRecords() const;
    void removeKept (int index);
    juce::String creditsText() const;
    juce::File exportWav (int pad);
    juce::File exportMidi (int pad);
    bool midiReady (int pad) const;
    void padDown (int pad) { uiTrigger[(size_t) pad] = 1; }
    void padUp (int pad) { uiTrigger[(size_t) pad] = 2; }
    void stopAll() { panic = true; }

    //== things the editor shows
    std::shared_ptr<const faceb::Record> getRecord() const { const juce::ScopedLock sl (lock); return record; }
    std::array<faceb::Chop, faceb::numPads> getChops() const { const juce::ScopedLock sl (lock); return record ? record->chops : std::array<faceb::Chop, faceb::numPads> {}; }
    RecordInfo getInfo() const { const juce::ScopedLock sl (lock); return info; }
    std::vector<RecordInfo> sleevesBehind (int n) const { const juce::ScopedLock sl (lock); std::vector<RecordInfo> v; for (int i = historyPos - 1; i >= 0 && (int) v.size() < n; --i) v.push_back (history[(size_t) i]); return v; }
    juce::String getStatus() const { const juce::ScopedLock sl (lock); return status; }
    float getProgress() const { return progress; }
    bool isBusy() const { return busy; }
    bool canGoBack() const { const juce::ScopedLock sl (lock); return historyPos > 0; }
    double playBpm() const;               // tempo the pads run at
    double playSemitones() const;
    bool padPlaying (int p) const { return playPos[(size_t) p] >= 0; }
    float padPosition (int p) const { return playPos[(size_t) p]; }
    bool padReady (int p) const { const juce::SpinLock::ScopedLockType sl (soundLock); return sounds[(size_t) p] != nullptr; }
    double padHostBeats (int p) const { const juce::SpinLock::ScopedLockType sl (soundLock); return sounds[(size_t) p] ? sounds[(size_t) p]->pad.hostBeats : 0; }
    std::array<std::atomic<float>, 4> stemLevel {};
    std::atomic<int> selectedPad { 0 }, seqStep { -1 };
    std::array<std::atomic<int>, 16> sequence {};   // 0 hold, 1-7 pads, 8 stop
    std::atomic<bool> internalPlay { false };
    bool modelsOk() const { return store->ok; }
    juce::AudioProcessorValueTreeState params;
    juce::UndoManager undo;

    //== used by tests
    struct Stats { std::atomic<int> found { 0 }, beat { 0 }, tempo { 0 }, sleeve { 0 }, net { 0 }, kept { 0 }; std::atomic<int> msFind { 0 }, msPrepare { 0 }, msCover { 0 }; } stats;
    bool waitUntilIdle (int ms);
    void setRecordForTest (std::shared_ptr<faceb::Record>, const RecordInfo&);

private:
    struct DigThread : juce::Thread { FaceBProcessor& p; DigThread (FaceBProcessor& o) : Thread ("FACE B digging"), p (o) {} void run() override { p.digLoop(); } } digThread { *this };
    struct RenderThread : juce::Thread { FaceBProcessor& p; RenderThread (FaceBProcessor& o) : Thread ("FACE B cutting"), p (o) {} void run() override { p.renderLoop(); } } renderThread { *this };
    struct Ready { std::shared_ptr<faceb::Record> rec; RecordInfo info; DigFilter filter; bool widened = false, split = false; };
    struct Fetcher : juce::Thread { FaceBProcessor& p; Fetcher (FaceBProcessor& o) : Thread ("FACE B fetching"), p (o) {} void run() override { p.fetchLoop (*this); } };
    juce::OwnedArray<Fetcher> fetchers; void fetchLoop (juce::Thread&); void wakeFetchers() { for (auto* f : fetchers) f->notify(); }
    double targetBpm() const { return *pSync > 0.5f && hostBpm > 20 ? hostBpm.load() : 0.0; }
    void stashLeftovers(); std::unique_ptr<Ready> fromStash (const DigFilter&); juce::ValueTree stash { "STASH" };
    void digLoop();
    void renderLoop();
    void timerCallback() override;
    juce::String prepare (RecordInfo&, std::shared_ptr<faceb::Record>&, const Digger::Stop&, bool strict, std::mt19937&);   // sound + tempo
    bool split (RecordInfo&, faceb::Record&, const Digger::Stop&, bool background, std::mt19937&);                            // stems + key + chops
    void publish (std::shared_ptr<faceb::Record>, const RecordInfo&, bool addToHistory);
    void setStatus (const juce::String& s) { { const juce::ScopedLock sl (lock); status = s; } sendChangeMessage(); }
    void markDirty() { ++renderGeneration; renderThread.notify(); }
    faceb::RenderSettings renderSettings() const;
    std::array<bool, 4> audibleStems (int pad) const;
    void addCredit (const RecordInfo&);
    std::vector<faceb::MidiNote> midiFor (int pad);
    void storeChops();

    juce::SharedResourcePointer<ModelStore> store;
    mutable juce::CriticalSection lock;
    std::shared_ptr<faceb::Record> record; RecordInfo info; juce::String status; DigFilter filter;
    std::vector<RecordInfo> history; int historyPos = -1;
    std::vector<std::pair<juce::String, std::shared_ptr<faceb::Record>>> recent;
    juce::StringArray credits;
    Digger digger; std::mt19937 rng { std::random_device{}() };

    // dig thread orders
    enum class Order { none, next, load }; Order order = Order::none; RecordInfo toLoad; bool loadIsHistory = false; std::atomic<int> orderId { 0 };
    std::vector<std::unique_ptr<Ready>> basket, spare; juce::CriticalSection basketLock; juce::String fetchError; std::atomic<int> misses { 0 }; std::atomic<bool> digging { false }; juce::WaitableEvent landed;
    std::atomic<float> progress { 0 }; std::atomic<bool> busy { false };

    std::atomic<bool> resetMutes { false }; int lastMask = -1;
    // rendering
    std::atomic<int> renderGeneration { 0 }, renderedGeneration { -1 }; faceb::RenderSettings lastSettings, pending; int steady = 0;
    mutable juce::SpinLock soundLock; std::array<PadSound::Ptr, faceb::numPads> sounds; juce::ReferenceCountedArray<PadSound> graveyard;
    struct MidiCache { int gen = -1; int mask = -1; std::vector<faceb::MidiNote> notes; }; std::array<MidiCache, faceb::numPads> midiCache; mutable juce::CriticalSection midiLock;

    // audio thread
    struct Voice { PadSound::Ptr sound, old; double pos = 0, oldPos = 0; float oldGain = 0; bool on = false, held = false; float gain = 0; int wait = 0; std::array<float, 4> stemGain {}; };
    void startPad (int pad, int offset, double ppqAtOffset, bool playing, bool choke);
    void stopPad (int pad);
    void renderVoices (juce::AudioBuffer<float>&, int start, int n);
    std::array<Voice, faceb::numPads> voices; std::array<std::atomic<int>, faceb::numPads> uiTrigger {}; std::array<std::atomic<float>, faceb::numPads> playPos {};
    std::atomic<bool> panic { false }; std::atomic<double> hostBpm { 0 }; double sr = 44100, internalPpq = 0; long long lastStep = -1; std::atomic<double> outRate { 44100 };
    std::array<std::atomic<float>*, 4> mutes {}, solos {};
    std::atomic<float>*pPitch, *pTape, *pGate, *pLoop, *pTone, *pDust, *pSlow, *pKey, *pSync, *pBpm, *pGain, *pSeq, *pRate, *pSnap;
    FxChain fx; juce::SmoothedValue<float> gain;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FaceBProcessor)
};
