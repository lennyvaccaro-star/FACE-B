#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace col
{
    const juce::Colour ink { 0xff2a1810 }, cream { 0xfff6e9cb }, paper { 0xffd9d2c2 }, wood { 0xff6d4023 }, woodDark { 0xff613820 }, teak { 0xff8d5730 }, amber { 0xffe3a02c }, gold { 0xffe8c15c }, red { 0xffc8432a }, teal { 0xff23706b };
    const juce::Colour pad[7] = { juce::Colour (0xffc8432a), juce::Colour (0xffae6410), juce::Colour (0xff5f7230), juce::Colour (0xff23706b), juce::Colour (0xff7a3350), juce::Colour (0xff34557f), juce::Colour (0xff8c4a1c) };
    const juce::Colour groove[7] = { juce::Colour (0xfff0603f), juce::Colour (0xfff5ab38), juce::Colour (0xffa3bf4f), juce::Colour (0xff4fb5ac), juce::Colour (0xffcf6b91), juce::Colour (0xff6f9ddb), juce::Colour (0xffd8894a) };
    const juce::Colour stem[4] = { juce::Colour (0xffc8432a), juce::Colour (0xff34557f), juce::Colour (0xff5f7230), juce::Colour (0xff7a3350) };
}

struct Look : juce::LookAndFeel_V4
{
    Look();
    static juce::Font display (float h);
    static juce::Font text (float h, bool bold = false);
    static void wood (juce::Graphics&, juce::Rectangle<float>, juce::Colour a, juce::Colour b);
    static void panel (juce::Graphics&, juce::Rectangle<float>, juce::Colour fill, float radius = 10.0f, float line = 3.0f);
    static void cover (juce::Graphics&, juce::Rectangle<float>, juce::int64 seed);
    void drawPopupMenuBackground (juce::Graphics&, int, int) override;
    void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>&, bool, bool, bool, bool, bool, const juce::String&, const juce::String&, const juce::Drawable*, const juce::Colour*) override;
    juce::Font getPopupMenuFont() override { return text (17.0f); }
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    void drawTooltip (juce::Graphics&, const juce::String&, int, int) override;
    juce::Rectangle<int> getTooltipBounds (const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;
};
