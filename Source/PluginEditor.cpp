#include "PluginEditor.h"
using namespace juce;

//==============================================================================
struct Btn : Button
{
    Btn (const String& t, const String& tip = {}) : Button (t), label (t) { setTooltip (tip); setMouseCursor (MouseCursor::PointingHandCursor); setWantsKeyboardFocus (false); setMouseClickGrabsKeyboardFocus (false); }
    void paintButton (Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat(); const bool on = getToggleState(); Colour f = on ? onFill : fill; if (! isEnabled()) f = f.interpolatedWith (col::paper, 0.6f); if (over) f = f.brighter (0.08f); if (down) f = f.darker (0.15f);
        Look::panel (g, r, f, radius, line); const bool light = f.getPerceivedBrightness() > 0.62f; g.setColour ((light ? col::ink : Colours::white).withMultipliedAlpha (isEnabled() ? 1.0f : 0.55f)); g.setFont (displayFont ? Look::display (size) : Look::text (size, true));
        if (progress > 0) { g.saveState(); g.reduceClipRegion (r.reduced (line).toNearestInt()); g.setColour (col::red.withAlpha (0.45f)); g.fillRect (r.withWidth (r.getWidth() * progress)); g.restoreState(); g.setColour (col::ink); }
        g.drawFittedText (label, getLocalBounds().reduced (5, 0), Justification::centred, 2, 0.8f);
    }
    void set (const String& t) { if (t != label) { label = t; repaint(); } }
    String label; Colour fill = col::cream, onFill = col::teal; float radius = 4, line = 2, size = 16, progress = 0; bool displayFont = false;
};
struct Arrow : Btn { Arrow (const String& tip) : Btn ("", tip) {} void paintButton (Graphics& g, bool o, bool d) override { Btn::paintButton (g, o, d); Path p; auto c = getLocalBounds().toFloat().getCentre(); p.addTriangle (c.x + 8, c.y - 11, c.x + 8, c.y + 11, c.x - 9, c.y); g.setColour (col::ink.withAlpha (isEnabled() ? 1.0f : 0.4f)); g.fillPath (p); } };
struct Dice : Button
{
    Dice() : Button ("dice") { setTooltip ("Cut this pad somewhere else"); setMouseCursor (MouseCursor::PointingHandCursor); }
    void paintButton (Graphics& g, bool over, bool) override { auto r = getLocalBounds().toFloat().withSizeKeepingCentre (17, 17); g.setColour (Colours::white.withAlpha (over ? 1.0f : 0.88f)); g.drawRoundedRectangle (r, 3.5f, 1.8f); for (float k : { -4.2f, 0.0f, 4.2f }) g.fillEllipse (Rectangle<float> (3.2f, 3.2f).withCentre (r.getCentre().translated (k, k))); }
};
static void menuFor (Btn& b, const StringArray& items, int current, std::function<void (int)> pick)
{
    PopupMenu m; for (int i = 0; i < items.size(); ++i) m.addItem (i + 1, items[i], true, i == current); m.setLookAndFeel (&b.getLookAndFeel());
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (b).withStandardItemHeight (28), [pick] (int r) { if (r > 0) pick (r - 1); });
}

//==============================================================================
struct Knob : Component, SettableTooltipClient
{
    Knob (FaceBProcessor& p, const String& id, const String& n, const String& tip, std::function<String (double)> f) : name (n), fmt (std::move (f))
    {
        s.setSliderStyle (Slider::RotaryHorizontalVerticalDrag); s.setTextBoxStyle (Slider::NoTextBox, true, 0, 0); s.setTooltip (tip); s.setRotaryParameters (-2.4f, 2.4f, true); addAndMakeVisible (s); at = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (p.params, id, s);
        if (auto* q = p.params.getParameter (id)) s.setDoubleClickReturnValue (true, q->convertFrom0to1 (q->getDefaultValue())); s.onValueChange = [this] { repaint(); };
    }
    void resized() override { s.setBounds (getLocalBounds().removeFromTop (getHeight() - 36)); }
    void paint (Graphics& g) override { auto r = getLocalBounds().removeFromBottom (36); g.setColour (col::ink); g.setFont (Look::text (15, true)); g.drawText (name, r.removeFromTop (18), Justification::centred); g.setFont (Look::text (15)); g.drawFittedText (fmt (s.getValue()), r, Justification::centred, 1, 0.75f); }
    String name; std::function<String (double)> fmt; Slider s; std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment> at;
};

//==============================================================================
struct DragButton : Btn // click: make the file and show it ; drag: drop it in the DAW
{
    DragButton (const String& t, const String& tip, std::function<File()> f) : Btn (t, tip), make (std::move (f)) { size = 14; setMouseCursor (MouseCursor::DraggingHandCursor); }
    void mouseDrag (const MouseEvent& e) override { if (dragging || e.getDistanceFromDragStart() < 6) return; dragging = true; const auto f = make(); if (f.existsAsFile()) DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this); }
    void mouseUp (const MouseEvent& e) override { if (! dragging && contains (e.getPosition()) && isEnabled()) { const auto f = make(); if (f.existsAsFile()) f.revealToUser(); } dragging = false; Btn::mouseUp (e); }
    std::function<File()> make; bool dragging = false;
};

struct PadCard : Component, SettableTooltipClient
{
    PadCard (FaceBProcessor& p, int i) : proc (p), index (i), wav ("WAV", "Drag it into your DAW. A click saves it in Documents/FACE B", [this] { return proc.exportWav (index); }), midi ("MIDI", "The notes of this pad. Drag it into your DAW", [this] { return proc.exportMidi (index); })
    {
        addAndMakeVisible (dice); addAndMakeVisible (wav); addAndMakeVisible (midi); dice.onClick = [this] { proc.rechop (index); }; setMouseCursor (MouseCursor::PointingHandCursor);
        static const char* keys[] = { "C", "C#", "D", "D#", "E", "F", "F#" }; setTooltip (String ("Play with ") + keys[i] + ", any octave");
    }
    void resized() override { dice.setBounds (getWidth() - 28, 1, 26, 26); auto r = getLocalBounds().reduced (8).removeFromBottom (26); wav.setBounds (r.removeFromLeft ((r.getWidth() - 6) / 2)); r.removeFromLeft (6); midi.setBounds (r); }
    void refresh()
    {
        auto rec = proc.getRecord(); const auto c = proc.getChops()[(size_t) index]; ready = rec && proc.padReady (index); wav.setEnabled (ready); midi.setEnabled (ready && proc.midiReady (index));
        peaks.clear(); if (rec && c.beats > 0)
        {
            const auto& b = rec->grid.beats; auto at = [&] (double q) { const int k = jlimit (0, (int) b.size() - 2, (int) q); return b[(size_t) k] + (q - k) * (b[(size_t) k + 1] - b[(size_t) k]); }; const double a = at (c.startBeat + c.startOffset), e = at (c.startBeat + c.startOffset + c.beats); float mx = 1e-4f;
            for (int i = 0; i < 34; ++i) { float v = 0; for (size_t s = (size_t) (a + (e - a) * i / 34), z = (size_t) (a + (e - a) * (i + 1) / 34); s < z && s < rec->mix[0].size(); s += 7) v = jmax (v, std::abs (c.kind == 1 ? rec->stems[1][0][s] : rec->mix[0][s])); peaks.push_back (v); mx = jmax (mx, v); } for (auto& v : peaks) v /= mx; if (c.reverse) std::reverse (peaks.begin(), peaks.end());
            const double hb = c.beats * faceb::beatFactor (rec->grid.bpm, proc.playBpm()); length = hb >= 4 ? (std::fmod (hb, 4.0) == 0 ? String (roundToInt (hb / 4)) : String (hb / 4, 1)) + (hb > 4 ? " bars" : " bar") : hb == 1 ? "1 beat" : (std::fmod (hb, 1.0) == 0 ? String (roundToInt (hb)) : String (hb, 1)) + " beats";
            tag = c.kind == 1 ? "DRUMS" : c.kind == 2 ? (c.reverse ? "WILD REV" : "WILD") : c.vox ? "VOX" : "";
        }
        else { length = {}; tag = {}; } repaint();
    }
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat(); const bool sel = proc.selectedPad == index, on = proc.padPlaying (index); Look::panel (g, r, on ? Colour (0xffffe3a0) : col::cream, 6, 2);
        { Graphics::ScopedSaveState s (g); Path p; p.addRoundedRectangle (2.0f, 2.0f, r.getWidth() - 4, 25.0f, 4, 4, true, true, false, false); g.setColour (col::pad[index]); g.fillPath (p); }
        g.setColour (Colours::white); g.setFont (Look::display (17)); g.drawText (String (index + 1), 8, 2, 16, 25, Justification::centredLeft); g.setFont (Look::text (15, true)); g.drawText (length, 25, 2, 52, 25, Justification::centredLeft); g.drawText (tag, 66, 2, getWidth() - 98, 25, Justification::centredRight);
        auto w = Rectangle<float> (9, 33, r.getWidth() - 18, r.getHeight() - 33 - 40); const float pos = proc.padPosition (index);
        if (peaks.empty()) { g.setColour (col::ink.withAlpha (0.25f)); g.fillRect (w.withSizeKeepingCentre (w.getWidth(), 2)); }
        for (size_t i = 0; i < peaks.size(); ++i) { const float x = w.getX() + (float) i * w.getWidth() / (float) peaks.size(), h = jmax (3.0f, peaks[i] * w.getHeight()); const bool past = on && (float) i / (float) peaks.size() <= pos; g.setColour (past ? col::ink : col::pad[index].withAlpha (ready ? 1.0f : 0.4f)); g.fillRect (x, w.getCentreY() - h / 2, 2.4f, h); }
        if (sel) { g.setColour (col::gold); g.drawRoundedRectangle (r.reduced (1), 6, 2.5f); }
    }
    void mouseDown (const MouseEvent&) override { proc.padDown (index); } void mouseUp (const MouseEvent&) override { proc.padUp (index); }
    FaceBProcessor& proc; int index; Dice dice; DragButton wav, midi; std::vector<float> peaks; String length, tag; bool ready = false;
};

//==============================================================================
static Image sleeveImage (const RecordInfo& r) // the real sleeve ; a drawn one only when the sound has none
{
    const auto f = Digger::coverFile (r); if (f.existsAsFile()) if (auto i = ImageCache::getFromFile (f); i.isValid()) return i;
    const auto k = r.key().hashCode64(); if (auto i = ImageCache::getFromHashCode (k); i.isValid()) return i;
    Image i (Image::RGB, 640, 640, true); { Graphics g (i); Look::cover (g, { 0, 0, 640, 640 }, k); } ImageCache::addImageToCache (i, k); return i;
}

struct Bin : Component, SettableTooltipClient // the sleeves standing in the crate
{
    explicit Bin (FaceBProcessor& p) : proc (p) { setTooltip ("Open this record's page"); }
    void refresh()
    {
        const auto i = proc.getInfo(); const bool has = proc.getRecord() != nullptr; behind.clear(); for (auto& r : proc.sleevesBehind (2)) behind.push_back (sleeveImage (r));
        if (! has) { front = {}; key = {}; } else { const auto k = i.key(); if (k != key) { old = front; key = k; slide = 0; } front = sleeveImage (i); } page = i.pageUrl; setMouseCursor (page.isNotEmpty() && has ? MouseCursor::PointingHandCursor : MouseCursor::NormalCursor); repaint();
    }
    void tick() { if (slide < 1) { slide = jmin (1.0f, slide + 0.075f); if (slide >= 1) old = {}; repaint(); } }
    static void card (Graphics& g, Rectangle<float> r, const Image& i, float dim)
    {
        g.setColour (Colours::black.withAlpha (0.28f)); g.fillRect (r.translated (4, 4)); g.setImageResamplingQuality (Graphics::highResamplingQuality);
        g.setOpacity (1.0f); if (i.isValid()) g.drawImage (i, r); else { g.setColour (Colour (0xffc99b62)); g.fillRect (r); } if (dim > 0) { g.setColour (col::ink.withAlpha (dim)); g.fillRect (r); }
        g.setColour (Colours::white.withAlpha (0.10f * (1 - dim))); g.fillRect (r.withWidth (3)); g.setColour (col::ink); g.drawRect (r, 2.5f);
    }
    void paint (Graphics& g) override
    {
        const float w = (float) getWidth(), s = w - 56; auto base = Rectangle<float> (28, 34, s, s);
                for (int k = 2; k > 0; --k) card (g, base.reduced ((float) k * 9, 0).translated (0, (float) -k * 13), (int) behind.size() >= k ? behind[(size_t) k - 1] : Image(), 0.22f * (float) k);
        const float e = 1 - std::pow (1 - slide, 3.0f);
        if (front.isValid()) { if (slide < 1 && old.isValid()) card (g, base, old, 0.15f * e); card (g, base.translated (0, (1 - e) * s), front, 0); }
        else { card (g, base, {}, 0); g.setColour (col::ink); g.setFont (Look::display (34)); g.drawText ("Dig in", base.withTrimmedBottom (40), Justification::centred); g.setFont (Look::text (18)); g.drawText ("The sleeve of each record lands here", base.withTrimmedTop (50), Justification::centred); }
    }
    void mouseUp (const MouseEvent& e) override { if (page.isNotEmpty() && e.mouseWasClicked()) URL (page).launchInDefaultBrowser(); }
    FaceBProcessor& proc; Image front, old; std::vector<Image> behind; String key, page; float slide = 1;
};

struct Strip : Component // the whole excerpt, with the pads pinned on it
{
    explicit Strip (FaceBProcessor& p) : proc (p) {}
    void paint (Graphics& g) override
    {
        Look::panel (g, getLocalBounds().toFloat(), col::cream); auto r = getLocalBounds().toFloat().reduced (14, 10); auto rec = proc.getRecord(); if (! rec) { g.setColour (col::ink); g.setFont (Look::text (17)); g.drawText ("Drop any sound here to chop it", getLocalBounds(), Justification::centred); return; }
        const int n = 200; for (int i = 0; i < n; ++i) { float v = 0; for (int k = 0; k < 3; ++k) v = jmax (v, rec->overview[(size_t) (i * 3 + k)]); const float h = jmax (2.0f, v * (r.getHeight() - 14)); g.setColour (col::teak); g.fillRect (r.getX() + (float) i * r.getWidth() / n, r.getCentreY() + 7 - h / 2, 1.7f, h); }
        const auto c = proc.getChops(); const auto& b = rec->grid.beats; const double len = (double) rec->mix[0].size(); auto at = [&] (double q) { const int k = jlimit (0, (int) b.size() - 2, (int) q); return r.getX() + r.getWidth() * (float) ((b[(size_t) k] + (q - k) * (b[(size_t) k + 1] - b[(size_t) k])) / len); };
        for (int i = 0; i < faceb::numPads; ++i) { const double s = c[(size_t) i].startBeat + c[(size_t) i].startOffset; const float x = at (s); if (proc.padPlaying (i)) { const float e = at (s + c[(size_t) i].beats); g.setColour (col::pad[i].withAlpha (0.25f)); g.fillRect (x, r.getY() + 14, e - x, r.getHeight() - 14); g.setColour (col::ink); const float q = c[(size_t) i].reverse ? 1 - proc.padPosition (i) : proc.padPosition (i); g.fillRect (x + (e - x) * q, r.getY() + 10, 2.0f, r.getHeight() - 8); } }
        float lastX[2] = { -100, -100 }; std::array<int, 7> ord { 0, 1, 2, 3, 4, 5, 6 }; std::sort (ord.begin(), ord.end(), [&] (int p, int q) { return c[(size_t) p].startBeat + c[(size_t) p].startOffset < c[(size_t) q].startBeat + c[(size_t) q].startOffset; });
        for (int i : ord) { float x = at (c[(size_t) i].startBeat + c[(size_t) i].startOffset); x = jmax (x, lastX[0] + 18); lastX[0] = x; const auto e = Rectangle<float> (17, 17).withCentre ({ x + 2, r.getY() + 3 }); g.setColour (col::pad[i]); g.fillEllipse (e); g.setColour (Colours::white); g.setFont (Look::text (14, true)); g.drawText (String (i + 1), e, Justification::centred); }
    }
    FaceBProcessor& proc;
};

struct Meter : Component
{
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat(); Look::panel (g, r, Colour (0xfff3d999), 4, 2); g.reduceClipRegion (getLocalBounds().reduced (2)); const Point<float> c { r.getCentreX(), r.getBottom() + 34 }; const float R = r.getHeight() + 18;
        Path a, b; a.addCentredArc (c.x, c.y, R, R, 0, -0.72f, 0.40f, true); b.addCentredArc (c.x, c.y, R, R, 0, 0.40f, 0.72f, true); g.setColour (col::ink); g.strokePath (a, PathStrokeType (2)); g.setColour (col::red); g.strokePath (b, PathStrokeType (5));
        g.setColour (col::ink); for (float t = -0.7f; t < 0.75f; t += 0.2f) g.drawLine (Line<float> (c.getPointOnCircumference (R + 1, t), c.getPointOnCircumference (R + 6, t)), 1.3f); g.drawLine (Line<float> (c, c.getPointOnCircumference (R + 4, -0.72f + 1.44f * jlimit (0.0f, 1.0f, v))), 2.2f);
    }
    float v = 0;
};

//==============================================================================
struct SeqView : Component
{
    explicit SeqView (FaceBProcessor& p) : proc (p), play ("PLAY", "Plays without the DAW. When the DAW runs, the sequencer follows it"), clear ("CLEAR"), rate ("1/4", "How long one step lasts"), dice ("SURPRISE", "Writes a pattern for you"), onOff ("SEQ ON", "The sequencer plays the pads for you")
    {
        for (auto* b : { &onOff, &play, &rate, &dice, &clear }) addAndMakeVisible (b); onAt = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (p.params, "seq", onOff); onOff.setClickingTogglesState (true);
        play.onClick = [this] { proc.internalPlay = ! proc.internalPlay; if (proc.internalPlay) if (auto* q = proc.params.getParameter ("seq")) q->setValueNotifyingHost (1.0f); }; clear.onClick = [this] { for (auto& s : proc.sequence) s = 0; repaint(); };
        rate.onClick = [this] { menuFor (rate, { "1/8", "1/4", "1/2", "1 bar" }, (int) *proc.params.getRawParameterValue ("rate"), [this] (int i) { if (auto* q = proc.params.getParameter ("rate")) q->setValueNotifyingHost (q->convertTo0to1 ((float) i)); }); };
        dice.onClick = [this] { Random r; const int a = 1 + r.nextInt (5), b = 1 + r.nextInt (5), c = r.nextBool() ? 7 : 1 + r.nextInt (5); const int t[4][8] = { { a, 0, b, 0, a, 0, c, b }, { a, 0, 0, b, 0, 0, c, 0 }, { a, a, 0, b, a, 0, b, c }, { a, 0, b, b, 0, a, c, 0 } }; const int k = r.nextInt (4); for (int i = 0; i < 16; ++i) proc.sequence[(size_t) i] = i == 15 ? 6 : t[k][i % 8]; repaint(); };
    }
    Rectangle<int> grid() const { return getLocalBounds().reduced (14).withTrimmedTop (46).withTrimmedLeft (62); }
    void resized() override { auto r = getLocalBounds().reduced (14).removeFromTop (34); onOff.setBounds (r.removeFromLeft (84)); r.removeFromLeft (8); play.setBounds (r.removeFromLeft (74)); r.removeFromLeft (8); rate.setBounds (r.removeFromLeft (110)); clear.setBounds (r.removeFromRight (74)); r.removeFromRight (8); dice.setBounds (r.removeFromRight (96)); }
    void paint (Graphics& g) override
    {
        Look::panel (g, getLocalBounds().toFloat(), col::paper); const auto r = grid().toFloat(); const float w = r.getWidth() / 16, h = r.getHeight() / 8; const int now = proc.seqStep;
        for (int y = 0; y < 8; ++y) { g.setColour (col::ink); g.setFont (Look::text (15, true)); g.drawText (y == 7 ? String ("Stop") : "Pad " + String (y + 1), Rectangle<float> (14, r.getY() + (float) y * h, 56, h), Justification::centredLeft);
            for (int x = 0; x < 16; ++x) { auto c = Rectangle<float> (r.getX() + (float) x * w, r.getY() + (float) y * h, w, h).reduced (2); const bool on = proc.sequence[(size_t) x] == y + 1; g.setColour (on ? (y == 7 ? col::ink : col::pad[y]) : x / 4 % 2 ? Colour (0xffe9dcbe) : col::cream); g.fillRoundedRectangle (c, 4); g.setColour (x == now ? col::red : col::ink.withAlpha (0.45f)); g.drawRoundedRectangle (c, 4, x == now ? 2.5f : 1.0f); } }
    }
    void edit (Point<int> p, bool down) { const auto r = grid(); if (! r.contains (p)) return; const int x = jlimit (0, 15, (p.x - r.getX()) * 16 / r.getWidth()), y = jlimit (0, 7, (p.y - r.getY()) * 8 / r.getHeight()) + 1; auto& s = proc.sequence[(size_t) x]; if (down) erase = s == y; if (erase) { if (s == y) s = 0; } else s = y; repaint(); }
    void mouseDown (const MouseEvent& e) override { edit (e.getPosition(), true); } void mouseDrag (const MouseEvent& e) override { edit (e.getPosition(), false); }
    void tick() { play.set (proc.internalPlay ? "STOP" : "PLAY"); rate.set (StringArray { "Step 1/8", "Step 1/4", "Step 1/2", "Step 1 bar" }[(int) *proc.params.getRawParameterValue ("rate")]); if (last != proc.seqStep) { last = proc.seqStep; repaint(); } }
    FaceBProcessor& proc; Btn play, clear, rate, dice, onOff; std::unique_ptr<AudioProcessorValueTreeState::ButtonAttachment> onAt; bool erase = false; int last = -1;
};

struct CrateView : Component, ListBoxModel
{
    explicit CrateView (FaceBProcessor& p) : proc (p), remove ("REMOVE", "Takes the selected record out of your crate"), open ("PLAY THIS RECORD") { list.setModel (this); list.setRowHeight (54); list.setColour (ListBox::backgroundColourId, Colours::transparentBlack); addAndMakeVisible (list); addAndMakeVisible (remove); addAndMakeVisible (open); remove.onClick = [this] { if (list.getSelectedRow() >= 0) { proc.removeKept (list.getSelectedRow()); refresh(); } }; open.onClick = [this] { load (list.getSelectedRow()); }; open.fill = col::amber; }
    void refresh() { items = proc.keptRecords(); list.updateContent(); list.repaint(); repaint(); }
    void load (int r) { if (isPositiveAndBelow (r, items.size())) proc.loadRecord (RecordInfo::fromTree (items[r])); }
    int getNumRows() override { return items.size(); }
    void paintListBoxItem (int r, Graphics& g, int w, int h, bool sel) override { if (r >= items.size()) return; const auto i = RecordInfo::fromTree (items[r]); if (sel) { g.setColour (col::amber); g.fillRoundedRectangle (0, 1, (float) w, (float) h - 2, 4); } g.setImageResamplingQuality (Graphics::highResamplingQuality); g.setOpacity (1.0f); g.drawImage (sleeveImage (i), { 6, 5, 44, 44 }); g.setColour (col::ink); g.drawRect (6, 5, 44, 44, 2); g.setColour (col::ink); g.setFont (Look::text (18, true)); g.drawText (i.title, 62, 6, w - 180, 22, Justification::centredLeft); g.setFont (Look::text (15)); g.drawText (i.artist + (i.year.isEmpty() ? "" : ", " + i.year), 62, 27, w - 180, 20, Justification::centredLeft); g.drawText (i.licenceName(), w - 120, 0, 110, h, Justification::centredRight); }
    void listBoxItemDoubleClicked (int r, const MouseEvent&) override { load (r); }
    void resized() override { auto r = getLocalBounds().reduced (14); auto b = r.removeFromBottom (36); r.removeFromBottom (8); list.setBounds (r); remove.setBounds (b.removeFromLeft (100)); open.setBounds (b.removeFromRight (190)); }
    void paint (Graphics& g) override { Look::panel (g, getLocalBounds().toFloat(), col::paper); if (items.isEmpty()) { g.setColour (col::ink); g.setFont (Look::text (19)); g.drawText ("Your crate is empty. Press Keep on a record you love.", getLocalBounds().withTrimmedBottom (50), Justification::centred); } }
    FaceBProcessor& proc; ListBox list; Btn remove, open; Array<ValueTree> items;
};

//==============================================================================
struct BpmBox : Component, SettableTooltipClient
{
    explicit BpmBox (FaceBProcessor& p) : proc (p) { setTooltip ("Tempo. With Sync on it follows your DAW, with Sync off drag it, double-click for the record's own tempo"); }
    void paint (Graphics& g) override { const bool sync = *proc.params.getRawParameterValue ("sync") > 0.5f; auto r = getLocalBounds(); g.setColour (col::ink); g.setFont (Look::display (40)); g.drawFittedText (proc.getRecord() ? String (roundToInt (proc.playBpm())) : String ("--"), r.removeFromTop (54), Justification::centredBottom, 1); auto rec = proc.getRecord(); g.setFont (Look::text (15, true)); g.drawText ("BPM", r.removeFromTop (18), Justification::centred); g.setFont (Look::text (14)); g.drawFittedText (rec ? "record " + String (rec->grid.bpm, 1) : sync ? "follows DAW" : "", r.removeFromTop (18), Justification::centred, 1); }
    void mouseDown (const MouseEvent&) override { from = proc.playBpm(); } void mouseDrag (const MouseEvent& e) override { if (*proc.params.getRawParameterValue ("sync") < 0.5f) set (jlimit (50.0, 200.0, std::round (from - e.getDistanceFromDragStartY() * 0.25))); } void mouseDoubleClick (const MouseEvent&) override { set (0); }
    void set (double v) { if (auto* p = proc.params.getParameter ("bpm")) p->setValueNotifyingHost (p->convertTo0to1 ((float) v)); } FaceBProcessor& proc; double from = 90;
};

class Canvas : public Component, private Timer, private ChangeListener
{
public:
    static constexpr int W = 1080, H = 740;
    Canvas (FaceBProcessor& p, std::function<void (int)> onTab) : proc (p), tabChosen (std::move (onTab)), bin (p), strip (p), seq (p), crate (p), bpm (p),
        pitch (p, "pitch", "Pitch", "Semitones, up or down", [] (double v) { return (v > 0 ? "+" : "") + String (roundToInt (v)) + " st"; }), key (p, "key", "Key", "Moves every record to the key of your song", [this] (double v) { auto r = proc.getRecord(); return v < 0.5 ? (r ? String (r->key.name()).replace (" minor", "m").replace (" major", "") + " (as is)" : String ("as is")) : proc.params.getParameter ("key")->getText (proc.params.getParameter ("key")->convertTo0to1 ((float) v), 20); }),
        tone (p, "tone", "Tone", "Dark to bright", [] (double v) { return std::abs (v) < 0.02 ? String ("flat") : v < 0 ? "dark " + String (roundToInt (-v * 100)) : "bright " + String (roundToInt (v * 100)); }), dust (p, "dust", "Dust", "Crackle, hiss and warped-record drift", [] (double v) { return v < 0.005 ? String ("clean") : String (roundToInt (v * 100)) + "%"; }), volume (p, "gain", "Volume", "Output level", [] (double v) { return String (v, 1) + " dB"; })
    {
        setSize (W, H); for (auto* c : std::initializer_list<Component*> { &bin, &strip, &seq, &crate, &bpm, &pitch, &key, &tone, &dust, &volume }) addAndMakeVisible (c);
        for (int i = 0; i < faceb::numPads; ++i) addAndMakeVisible (pads.add (new PadCard (p, i)));
        auto filterBtn = [&] (Btn& b, const StringArray& items, std::function<int()> cur, std::function<void (DigFilter&, int)> set) { addAndMakeVisible (b); b.size = 17; b.onClick = [this, &b, items, cur, set] { menuFor (b, items, cur(), [this, set] (int i) { auto f = proc.getFilter(); set (f, i); proc.setFilter (f); }); }; };
        filterBtn (region, DigFilter::regions(), [this] { return proc.getFilter().region; }, [] (DigFilter& f, int i) { f.region = i; }); filterBtn (era, DigFilter::eras(), [this] { return proc.getFilter().eraIndex(); }, [] (DigFilter& f, int i) { DigFilter::eraRange (i, f.yearFrom, f.yearTo); });
        filterBtn (fame, DigFilter::fames(), [this] { return proc.getFilter().fame; }, [] (DigFilter& f, int i) { f.fame = i; }); filterBtn (licence, DigFilter::licences(), [this] { return proc.getFilter().licence; }, [] (DigFilter& f, int i) { f.licence = i; }); filterBtn (moreStyles, DigFilter::styles(), [this] { return proc.getFilter().style; }, [] (DigFilter& f, int i) { f.style = i; });
        licence.setTooltip ("OK to sell: CC0 and CC BY only, published by the artists or their netlabel. Always check the record's page before a release");
        static const char* tn[] = { "PADS", "SEQ", "CRATE", "SAMPLETTE" }; for (int i = 0; i < 4; ++i) { auto* b = tabs.add (new Btn (tn[i])); b->onFill = col::red; b->radius = 2; b->onClick = [this, i] { tabChosen (i); }; addAndMakeVisible (b); }
        auto toggle = [&] (Btn& b, const char* id) { addAndMakeVisible (b); b.setClickingTogglesState (true); b.size = 15; attachments.add (new AudioProcessorValueTreeState::ButtonAttachment (p.params, id, b)); }; toggle (loop, "loop"); toggle (gate, "gate"); toggle (tape, "tape"); toggle (slowed, "slowed"); toggle (sync, "sync"); toggle (snap, "snap"); toggle (lock, "lock"); slowed.onFill = Colour (0xff7a3350); lock.size = 14;
        static const char* sid[] = { "vox", "drums", "bass", "music" }; for (int i = 0; i < 4; ++i) { addAndMakeVisible (meters.add (new Meter())); auto* b = stems.add (new Btn (String (sid[i]).toUpperCase(), "Click to mute")); b->fill = col::stem[i]; b->onFill = Colour (0xffb5aa95); b->size = 17; toggle (*b, (String (sid[i]) + "Mute").toRawUTF8()); b->size = 17; auto* s = solos.add (new Btn ("S", "Solo")); s->onFill = col::amber; toggle (*s, (String (sid[i]) + "Solo").toRawUTF8()); }
        for (auto* b : std::initializer_list<Btn*> { &half, &twice, &all, &back, &next, &keep, &credits }) addAndMakeVisible (b); half.displayFont = twice.displayFont = next.displayFont = true; half.size = twice.size = 21; all.size = 16; next.size = 31; next.fill = col::amber; next.radius = back.radius = 6; next.line = back.line = 3; keep.fill = col::amber; keep.onFill = col::red;
        half.onClick = [this] { proc.scaleLength (proc.selectedPad, 0.5); }; twice.onClick = [this] { proc.scaleLength (proc.selectedPad, 2); }; all.onClick = [this] { proc.rechopAll(); }; back.onClick = [this] { proc.previousRecord(); }; next.onClick = [this] { proc.nextRecord(); }; keep.onClick = [this] { proc.toggleKeep(); crate.refresh(); };
        credits.onClick = [this] { SystemClipboard::copyTextToClipboard (proc.creditsText()); auto f = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("FACE B/Credits.txt"); f.create(); f.replaceWithText (proc.creditsText()); credits.set ("COPIED"); creditsFlash = 48; };
        static const int quick[] = { 4, 3, 2, 1 }; for (int i : quick) { auto* t = dividers.add (new Divider (DigFilter::styles()[i].toUpperCase(), i, col::stem[0])); t->colour = i == 4 ? col::teal : i == 3 ? Colour (0xff34557f) : i == 2 ? Colour (0xff5f7230) : col::red; t->onClick = [this, i] { auto f = proc.getFilter(); f.style = f.style == i ? 0 : i; proc.setFilter (f); }; addAndMakeVisible (t); }
        layoutAll(); setTab (0); proc.addChangeListener (this); refresh(); startTimerHz (30);
    }
    ~Canvas() override { proc.removeChangeListener (this); }
    void setTab (int t) { tab = t; for (int i = 0; i < 4; ++i) tabs[i]->setToggleState (i == t, dontSendNotification); for (auto* p : pads) p->setVisible (t == 0 || t == 3); for (auto* c : std::initializer_list<Component*> { &half, &twice, &all, &strip }) c->setVisible (t == 0 || t == 3); seq.setVisible (t == 1); crate.setVisible (t == 2); if (t == 2) crate.refresh(); }
    void paint (Graphics& g) override
    {
        if (back1.isNull()) drawBackground(); g.drawImage (back1, getLocalBounds().toFloat());
        const auto i = proc.getInfo(); const bool has = proc.getRecord() != nullptr; const auto st = proc.getStatus(); g.setColour (col::ink); g.setFont (Look::text (25, true)); g.drawFittedText (has ? i.title : String ("Nothing in your hands yet"), 48, 474, 280, 30, Justification::centredLeft, 1, 0.75f); g.setFont (Look::text (18)); g.drawFittedText (has ? i.artist + (i.year.isEmpty() ? "" : (i.artist.isEmpty() ? "" : ", ") + i.year) : String(), 48, 504, 280, 22, Justification::centredLeft, 1, 0.8f);
        g.setColour (st.isEmpty() ? col::ink : Colour (0xff9c2f1b)); g.setFont (Look::text (17, st.isNotEmpty())); g.drawFittedText (st.isNotEmpty() ? st : has ? i.licenceName() + ", " + i.licenceAdvice() : String(), 48, 530, 280, 36, Justification::centredLeft, 2, 0.85f);
    }
private:
    struct Divider : Button { Divider (const String& n, int s, Colour c) : Button (n), style (s), colour (c) { setTooltip ("Dig in " + n.toLowerCase()); setMouseCursor (MouseCursor::PointingHandCursor); } void paintButton (Graphics& g, bool over, bool) override { const float y = getToggleState() ? 0.0f : 11.0f; Path p; p.addRoundedRectangle (1.0f, y + 1, (float) getWidth() - 2, 60.0f, 8, 8, true, true, false, false); g.setColour (over ? colour.brighter (0.1f) : colour); g.fillPath (p); g.setColour (col::ink); g.strokePath (p, PathStrokeType (2)); g.setColour (Colours::white); g.setFont (Look::text (16, true)); g.drawText (getName(), 0, (int) y, getWidth(), 32, Justification::centred); } int style; Colour colour; };
    void drawBackground()
    {
        back1 = Image (Image::RGB, W * 2, H * 2, true); Graphics g (back1); g.addTransform (AffineTransform::scale (2)); Look::wood (g, { 0, 0, (float) W, (float) H }, col::wood, col::woodDark); g.setColour (col::ink); g.fillRect (0, 0, W, 74); const Colour s[] = { col::red, Colour (0xffd98a1f), col::gold }; for (int i = 0; i < 3; ++i) { g.setColour (s[i]); g.fillRect (0, 74 + i * 11, W, 11); }
        g.setColour (col::gold); g.setFont (Look::display (40)); g.drawText ("Face B", 24, 12, 150, 50, Justification::centredLeft);
        Look::panel (g, { 456, 122, 600, 114 }, col::paper); Look::panel (g, { 24, 602, 1032, 120 }, col::paper);
g.setColour (Colour (0xff3a2012)); g.fillRect (24, 162, 416, 300); // inside of the crate
        for (float px : { 24.0f, 414.0f }) { Look::wood (g, { px, 162, 26, 300 }, col::teak, Colour (0xff7d4a27)); g.setColour (col::ink); g.drawRect (px, 162.0f, 26.0f, 300.0f, 3.0f); }
        Look::wood (g, { 24, 452, 416, 138 }, col::teak, Colour (0xff7d4a27)); g.setColour (col::ink); g.drawRect (24, 452, 416, 138, 3); for (int nx : { 31, 427 }) for (int ny : { 459, 576 }) g.fillEllipse ((float) nx, (float) ny, 6, 6); Look::panel (g, { 40, 466, 384, 110 }, col::cream, 2, 2);
    }
    void layoutAll()
    {
        int x = 186; auto put = [&] (Btn& b, int w) { b.setBounds (x, 19, w, 36); x += w + 8; }; put (region, 112); put (era, 98); put (fame, 124); put (licence, 138); x = 1056; for (int i = 3; i >= 0; --i) { const int w = i == 3 ? 100 : i == 2 ? 68 : 56; x -= w; tabs[i]->setBounds (x, 19, w, 36); x -= 6; }
        bin.setBounds (64, 152, 336, 300); for (int i = 0; i < 4; ++i) dividers[i]->setBounds (30 + i * 76, 118, 72, 44); moreStyles.setBounds (338, 124, 98, 32); moreStyles.size = 15; keep.setBounds (336, 474, 80, 44); credits.setBounds (336, 524, 80, 44); credits.size = 15;
        bpm.setBounds (466, 128, 98, 102); Component* k[] = { &pitch, &key, &tone, &dust }; for (int i = 0; i < 4; ++i) k[i]->setBounds (566 + i * 72, 130, 70, 96); Btn* t[] = { &loop, &gate, &tape, &sync, &snap, &slowed }; for (int i = 0; i < 6; ++i) t[i]->setBounds (860 + (i % 3) * 62, 141 + (i / 3) * 40, 58, 34); slowed.size = 14;
        for (int i = 0; i < faceb::numPads; ++i) pads[i]->setBounds (456 + (i % 4) * 152, 248 + (i / 4) * 134, 144, 126); half.setBounds (912, 382, 144, 38); twice.setBounds (912, 425, 144, 38); all.setBounds (912, 468, 144, 40); strip.setBounds (456, 520, 600, 70); seq.setBounds (456, 248, 600, 342); crate.setBounds (456, 248, 600, 342);
        for (int i = 0; i < 4; ++i) { const int sx = 40 + i * 156; meters[i]->setBounds (sx, 613, 146, 58); stems[i]->setBounds (sx, 677, 108, 34); solos[i]->setBounds (sx + 112, 677, 34, 34); } volume.setBounds (666, 610, 76, 70); lock.setBounds (666, 683, 76, 28); back.setBounds (754, 613, 50, 98); next.setBounds (812, 613, 230, 98);
    }
    void changeListenerCallback (ChangeBroadcaster*) override { refresh(); }
    void refresh()
    {
        const auto f = proc.getFilter(); region.set (DigFilter::regions()[f.region]); era.set (DigFilter::eras()[f.eraIndex()]); fame.set (DigFilter::fames()[f.fame]); licence.set (DigFilter::licences()[f.licence]); moreStyles.set ("MORE"); bool quick = false; for (auto* d : dividers) { d->setToggleState (d->style == f.style, dontSendNotification); quick |= d->style == f.style; } if (! quick) moreStyles.set (DigFilter::styles()[f.style]); moreStyles.fill = quick ? col::cream : col::amber;
        for (auto* p : pads) p->refresh(); bin.refresh(); const bool has = proc.getRecord() != nullptr; for (auto* b : std::initializer_list<Btn*> { &half, &twice, &all, &keep, &credits }) b->setEnabled (has); const bool kept = has && proc.isKept(); keep.set (kept ? "KEPT" : "KEEP"); keep.setToggleState (kept, dontSendNotification); back.setEnabled (proc.canGoBack()); key.repaint(); bpm.repaint(); repaint();
    }
    void timerCallback() override
    {
        bin.tick(); if (creditsFlash > 0 && --creditsFlash == 0) credits.set ("CREDITS"); bool any = false; for (int i = 0; i < faceb::numPads; ++i) { const bool on = proc.padPlaying (i); any |= on; if (on || was[(size_t) i]) pads[i]->repaint(); was[(size_t) i] = on; } if (any || wasAny) strip.repaint(); wasAny = any;
        if (sel != proc.selectedPad) { sel = proc.selectedPad; for (auto* p : pads) p->repaint(); }
        for (int i = 0; i < 4; ++i) { const float l = proc.stemLevel[(size_t) i].exchange (0.0f), db = Decibels::gainToDecibels (l, -60.0f), t = jlimit (0.0f, 1.0f, (db + 42) / 42); auto* m = meters[i]; const float v = m->v + (t - m->v) * (t > m->v ? 0.45f : 0.14f); if (std::abs (v - m->v) > 0.002f) { m->v = v; m->repaint(); } }
        const bool busy = proc.isBusy(); next.set (busy ? "Digging..." : "Next record"); const float p = busy ? proc.getProgress() : 0.0f; if (p != next.progress) { next.progress = p; next.repaint(); } if (seq.isVisible()) seq.tick(); if (++slow % 8 == 0) { const double b = proc.playBpm(); if (b != lastBpm) { lastBpm = b; refresh(); } for (int i = 0; i < faceb::numPads; ++i) pads[i]->midi.setEnabled (pads[i]->ready && proc.midiReady (i)); loop.set (loop.getToggleState() ? "LOOP" : "TRIG"); }
    }
    FaceBProcessor& proc; std::function<void (int)> tabChosen; Bin bin; Strip strip; SeqView seq; CrateView crate; BpmBox bpm; Knob pitch, key, tone, dust, volume; OwnedArray<PadCard> pads; OwnedArray<Btn> tabs, stems, solos; OwnedArray<Meter> meters; OwnedArray<Divider> dividers;
    Btn region { "Anywhere", "Where to dig" }, era { "Any year", "When it was recorded" }, fame { "Hits & obscure", "How many people already found it" }, licence { "OK to sell" }, moreStyles { "MORE", "More styles" };
    Btn loop { "LOOP", "Loop: the pad repeats. Trig: it plays once" }, gate { "GATE", "On: plays while held. Off: press to start, press to stop" }, tape { "TAPE", "Tempo changes also change the pitch, like a record slowed by hand" }, sync { "SYNC", "Follow the tempo of your DAW" }, snap { "SNAP", "Pads land on the beat even if you are a bit late" }, slowed { "SLOWED", "Three semitones down, hazy and full of reverb" }, lock { "KEEP MUTES", "Keep mutes and solos when the record changes" };
    Btn half { String (CharPointer_UTF8 ("\xc2\xbd length")), "Cuts the selected pad in half" }, twice { String (CharPointer_UTF8 ("2\xc3\x97 length")), "Doubles the selected pad" }, all { "NEW CHOPS", "Cuts all the pads again in the same record" }, next { "Next record" }, keep { "KEEP", "Puts this record in your crate" }, credits { "CREDITS", "Copies the credits of every record you used, and saves them in Documents/FACE B" }; Arrow back { "Previous record" };
    OwnedArray<AudioProcessorValueTreeState::ButtonAttachment> attachments; Image back1; int tab = 0, slow = 0, sel = -1, creditsFlash = 0; double lastBpm = 0; std::array<bool, 7> was {}; bool wasAny = false;
};

//==============================================================================
FaceBEditor::FaceBEditor (FaceBProcessor& p) : AudioProcessorEditor (p), proc (p)
{
    setLookAndFeel (&look); canvas = std::make_unique<Canvas> (p, [this] (int t) { showTab (t); }); addAndMakeVisible (*canvas); setResizable (true, true); getConstrainer()->setFixedAspectRatio ((double) Canvas::W / Canvas::H); setResizeLimits (756, 518, 2160, 1480); setSize (Canvas::W, Canvas::H); p.startDigging();
}
FaceBEditor::~FaceBEditor() { canvas.reset(); setLookAndFeel (nullptr); }
void FaceBEditor::paint (Graphics& g) { g.fillAll (col::woodDark); }
void FaceBEditor::resized()
{
    const float s = (float) getWidth() / Canvas::W; canvas->setTransform (AffineTransform::scale (s)); canvas->setTopLeftPosition (0, 0);
   #if JUCE_WEB_BROWSER
    if (web) web->setBounds (Rectangle<float> (24 * s, 118 * s, 1032 * s, 604 * s).toNearestInt());
   #endif
}
void FaceBEditor::showTab (int t)
{
    tab = t; canvas->setTab (t);
   #if JUCE_WEB_BROWSER
    if (t == 3 && ! web) // Samplette plays YouTube's own player ; the plugin never touches that audio
    {
       #if JUCE_WINDOWS
        web = std::make_unique<WebBrowserComponent> (WebBrowserComponent::Options {}.withBackend (WebBrowserComponent::Options::Backend::webview2).withWinWebView2Options (WebBrowserComponent::Options::WinWebView2 {}.withUserDataFolder (Digger::dataFolder().getChildFile ("web"))));
       #else
        web = std::make_unique<WebBrowserComponent>();
       #endif
        addAndMakeVisible (*web); web->goToURL ("https://samplette.io"); resized();
    }
    if (t != 3) web.reset();
   #else
    if (t == 3) URL ("https://samplette.io").launchInDefaultBrowser();
   #endif
}
bool FaceBEditor::isInterestedInFileDrag (const StringArray& f) { for (auto& x : f) if (File (x).hasFileExtension ("mp3;wav;aif;aiff;flac;ogg;m4a;aac;wma")) return true; return false; }
void FaceBEditor::filesDropped (const StringArray& f, int, int) { for (auto& x : f) if (File (x).hasFileExtension ("mp3;wav;aif;aiff;flac;ogg;m4a;aac;wma")) { proc.loadFile (File (x)); break; } }
