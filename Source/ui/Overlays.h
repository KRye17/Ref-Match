#pragma once
#include "Widgets.h"

namespace ui
{
/** A module window laid over the main display. Showing or hiding it never touches the audio. */
class ModuleOverlay : public juce::Component
{
public:
    ModuleOverlay (MixCheckProcessor&, const juce::String& title, const juce::String& chip, const char* bypassId);
    std::function<void()> onClose;
    void paint (juce::Graphics&) override;
    void resized() override;
    virtual void update (const mc::ScopeData&, const std::shared_ptr<const Reference>&);

protected:
    void attach (juce::Slider&, const juce::String& id);
    MixCheckProcessor& proc;
    mc::ScopeData scope;
    std::shared_ptr<const Reference> ref;

private:
    juce::String title, chip;
    IconButton close { Icon::close, "Close" }, bypass;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassLink;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> links;
};

class ClarityOverlay : public ModuleOverlay
{
public:
    explicit ClarityOverlay (MixCheckProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    juce::Point<float> node (int) const;
    int nodeAt (juce::Point<float>) const;
    juce::Slider sens[mc::kDynBands];
    IconButton detect { Icon::wand, th ("Auto-detect muddy and harsh spots (play the song first)") };
    int dragging = -1;
};

class StereoOverlay : public ModuleOverlay
{
public:
    explicit StereoOverlay (MixCheckProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    juce::Slider width;
    IconButton monoBass { Icon::level, th ("Make everything under 150 Hz mono") };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> monoLink;
};

class DynamicsOverlay : public ModuleOverlay
{
public:
    explicit DynamicsOverlay (MixCheckProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    juce::Slider glue, punch;
};
}
