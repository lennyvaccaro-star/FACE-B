#include "Look.h"
#include "BinaryData.h"
using namespace juce;

static Typeface::Ptr face (int i)
{
    static const Typeface::Ptr f[] = { Typeface::createSystemTypefaceFor (BinaryData::ShrikhandRegular_ttf, BinaryData::ShrikhandRegular_ttfSize), Typeface::createSystemTypefaceFor (BinaryData::BarlowCondensedSemiBold_ttf, BinaryData::BarlowCondensedSemiBold_ttfSize), Typeface::createSystemTypefaceFor (BinaryData::BarlowCondensedBold_ttf, BinaryData::BarlowCondensedBold_ttfSize) };
    return f[i];
}
Font Look::display (float h) { return Font (FontOptions (face (0)).withHeight (h)); }
Font Look::text (float h, bool b) { return Font (FontOptions (face (b ? 2 : 1)).withHeight (h)); }
Look::Look() { setColour (PopupMenu::textColourId, col::ink); setColour (PopupMenu::backgroundColourId, col::cream); }

void Look::wood (Graphics& g, Rectangle<float> r, Colour a, Colour b)
{
    Graphics::ScopedSaveState s (g); g.reduceClipRegion (r.getSmallestIntegerContainer()); g.setColour (a); g.fillRect (r); g.setColour (b); Random rn (11);
    for (float y = r.getY() - 40; y < r.getBottom() + 30; y += 9 + rn.nextFloat() * 9)
    {
        Path p; p.startNewSubPath (r.getX(), y); const float w = 1.2f + rn.nextFloat() * 1.6f, ph = rn.nextFloat() * 6, am = 2 + rn.nextFloat() * 4;
        for (float x = 0; x <= r.getWidth(); x += 24) p.lineTo (r.getX() + x, y + std::sin (x * 0.006f + ph) * am + x * 0.018f);
        g.strokePath (p, PathStrokeType (w));
    }
}
void Look::panel (Graphics& g, Rectangle<float> r, Colour c, float rad, float line) { g.setColour (col::ink); g.fillRoundedRectangle (r, rad); g.setColour (c); g.fillRoundedRectangle (r.reduced (line), jmax (0.0f, rad - line)); }

void Look::cover (Graphics& g, Rectangle<float> r, int64 seed)
{
    Graphics::ScopedSaveState s (g); g.reduceClipRegion (r.getSmallestIntegerContainer()); Random n (seed);
    std::array<Colour, 6> c { col::amber, col::red, col::cream, col::teal, Colour (0xff7a3350), Colour (0xff34557f) }; const int o = n.nextInt (6);
    auto q = [&] (int i) { return c[(size_t) ((o + i) % 6)]; }; g.setColour (q (0)); g.fillRect (r); const float w = r.getWidth(), x = r.getX(), y = r.getY(); const int kind = n.nextInt (5);
    if (kind == 0) { const float cx = x + w * (0.25f + n.nextFloat() * 0.5f); for (int i = 0; i < 5; ++i) { const float a = w * (0.42f - i * 0.08f); g.setColour (i % 2 ? q (0) : q (1 + i / 2)); g.fillRoundedRectangle (cx - a, y + w * 0.35f + i * w * 0.08f, a * 2, w * 1.5f, a); } g.setColour (q (3)); g.fillEllipse (cx + w * 0.16f, y + w * 0.08f, w * 0.26f, w * 0.26f); }
    else if (kind == 1) { const Point<float> m { x + w * 0.5f, y + w * (0.5f + n.nextFloat() * 0.4f) }; for (int i = 0; i < 24; i += 2) { Path p; p.addPieSegment (m.x - w * 1.5f, m.y - w * 1.5f, w * 3, w * 3, i * MathConstants<float>::pi / 12, (i + 1) * MathConstants<float>::pi / 12, 0); g.setColour (q (1 + (i / 2) % 2)); g.fillPath (p); } g.setColour (q (3)); g.fillEllipse (Rectangle<float> (w * 0.44f, w * 0.44f).withCentre (m)); g.setColour (q (4)); g.fillEllipse (Rectangle<float> (w * 0.24f, w * 0.24f).withCentre (m)); }
    else if (kind == 2) { const int k = 3 + n.nextInt (2); const float d = w / k; for (int i = 0; i < k * k; ++i) { const Rectangle<float> e (x + (i % k) * d, y + (i / k) * d, d, d); g.setColour (q (1 + n.nextInt (4))); if (n.nextBool()) g.fillEllipse (e.reduced (d * 0.08f)); else { Path p; p.addPieSegment (e.expanded (d * 0.5f).translated (d * 0.5f, d * 0.5f), -MathConstants<float>::halfPi, 0, 0); g.fillPath (p); } } }
    else if (kind == 3) { for (int i = 0; i < 5; ++i) { Path p; const float yy = y + w * (0.22f + i * 0.17f); p.startNewSubPath (x - 4, yy); for (float t = 0; t <= 1.05f; t += 0.05f) p.lineTo (x + t * w, yy + std::sin (t * 7 + i * 0.5f) * w * 0.07f); p.lineTo (x + w * 1.1f, y + w * 1.1f); p.lineTo (x - 4, y + w * 1.1f); p.closeSubPath(); g.setColour (q (1 + i % 5)); g.fillPath (p); } }
    else { const Point<float> m { x + w * (0.3f + 0.4f * n.nextFloat()), y + w * (0.3f + 0.4f * n.nextFloat()) }; for (int i = 0; i < 7; ++i) { g.setColour (i % 2 ? q (0) : q (1 + i / 2)); g.fillEllipse (Rectangle<float> (1, 1).withCentre (m).expanded (w * (0.62f - i * 0.09f))); } }
    g.setColour (col::ink); g.drawRect (r, 2.0f);
}
void Look::drawPopupMenuBackground (Graphics& g, int w, int h) { g.fillAll (col::cream); g.setColour (col::ink); g.drawRect (0, 0, w, h, 2); }
void Look::drawPopupMenuItem (Graphics& g, const Rectangle<int>& a, bool sep, bool, bool hi, bool tick, bool, const String& t, const String&, const Drawable*, const Colour*)
{
    if (sep) { g.setColour (col::ink.withAlpha (0.3f)); g.fillRect (a.reduced (8, a.getHeight() / 2)); return; }
    if (hi) { g.setColour (col::amber); g.fillRect (a.reduced (2, 0)); } g.setColour (col::ink); g.setFont (text (17.0f, tick)); g.drawText (t, a.reduced (14, 0), Justification::centredLeft);
    if (tick) g.fillEllipse (Rectangle<float> (8, 8).withCentre ({ (float) a.getRight() - 14, (float) a.getCentreY() }));
}
void Look::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider& s)
{
    auto r = Rectangle<float> ((float) x, (float) y, (float) w, (float) h); const float d = jmin (r.getWidth(), r.getHeight()) - 2; r = r.withSizeKeepingCentre (d, d); const auto m = r.getCentre(); const float a = a0 + pos * (a1 - a0);
    g.setColour (col::ink); g.fillEllipse (r); Path t; const bool bi = s.getMinimum() < 0; const float z = bi ? a0 + (a1 - a0) * 0.5f : a0; t.addCentredArc (m.x, m.y, d * 0.5f - 3, d * 0.5f - 3, 0, jmin (z, a), jmax (z, a), true); g.setColour (col::amber); g.strokePath (t, PathStrokeType (3.5f));
    g.setColour (Colour (0xffb9b0a0)); g.fillEllipse (r.reduced (d * 0.15f)); g.setColour (col::red); g.drawLine (Line<float> (m.getPointOnCircumference (d * 0.1f, a), m.getPointOnCircumference (d * 0.34f, a)), 4.0f);
}
Rectangle<int> Look::getTooltipBounds (const String& t, Point<int> p, Rectangle<int> area) { const int w = jmin (320, (int) GlyphArrangement::getStringWidth (text (16), t) + 24), lines = 1 + (int) (GlyphArrangement::getStringWidth (text (16), t) / 296); return Rectangle<int> (p.x + 10, p.y + 18, w, 12 + lines * 18).constrainedWithin (area); }
void Look::drawTooltip (Graphics& g, const String& t, int w, int h) { g.fillAll (col::ink); g.setColour (col::cream); g.setFont (text (16)); g.drawFittedText (t, Rectangle<int> (w, h).reduced (10, 4), Justification::centredLeft, 4); }
