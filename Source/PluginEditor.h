#pragma once
#include "PluginProcessor.h"
#include "Look.h"
#if JUCE_WEB_BROWSER
 #include <juce_gui_extra/juce_gui_extra.h>
#endif

class Canvas;
class FaceBEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, public juce::DragAndDropContainer
{
public:
    explicit FaceBEditor (FaceBProcessor&);
    ~FaceBEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;
    void showTab (int);          // 0 pads, 1 seq, 2 crate, 3 samplette
private:
    FaceBProcessor& proc; Look look; std::unique_ptr<Canvas> canvas; juce::TooltipWindow tips { this, 600 };
   #if JUCE_WEB_BROWSER
    std::unique_ptr<juce::WebBrowserComponent> web;
   #endif
    int tab = 0;
};
