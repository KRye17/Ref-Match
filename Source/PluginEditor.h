#pragma once
#include "PluginProcessor.h"
#include "core/Score.h"

/** The whole interface, laid out on a fixed 1344 x 756 canvas and scaled by the editor. */
class MixCheckView : public juce::Component, private juce::Timer
{
public:
    explicit MixCheckView (MixCheckProcessor&);
    ~MixCheckView() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;
    void showDetails (int topic) { details = topic; repaint(); }
    void refresh() { timerCallback(); }

private:
    struct Look : juce::LookAndFeel_V4
    {
        Look();
        void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
        void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
        void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
        void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    };

    void timerCallback() override;
    void paintSpectrum (juce::Graphics&);
    void paintDetails (juce::Graphics&);
    void setParam (const char*, float);
    void say (const juce::String&);
    bool flag (const char* id) const { return proc.params.getRawParameterValue (id)->load() > 0.5f; }

    Look look;
    MixCheckProcessor& proc;
    mc::AnalysisResult mix, out;
    std::shared_ptr<const Reference> ref;
    juce::String notice;
    int noticeTicks = 0, details = -1;

    juce::TextButton load { "Load Reference" }, mixButton { "MIX" }, refButton { "REF" }, power { "power" },
                     matchButton { "MATCH" }, remeasure { "Re-measure" },
                     savePresetButton { "Save Preset" }, loadPresetButton { "Load Preset" };
    juce::ToggleButton levelMatch { "Auto Level Match" }, matchOn { "Match on" }, loudest { "Loudest 30 s" };
    juce::Slider knobs[6], outGain;
    std::unique_ptr<juce::FileChooser> chooser;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> sliderLinks;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> buttonLinks;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixCheckView)
};

class MixCheckEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget
{
public:
    explicit MixCheckEditor (MixCheckProcessor&);
    void resized() override;
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray&, int, int) override;
    void refresh() { view.refresh(); }
    void showDetails (int topic) { view.showDetails (topic); }

private:
    MixCheckProcessor& proc;
    MixCheckView view;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixCheckEditor)
};
