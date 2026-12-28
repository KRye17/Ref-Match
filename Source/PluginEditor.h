#pragma once
#include "ui/Overlays.h"

/** The whole interface, laid out on a fixed 1344 x 756 canvas and scaled by the editor. */
class MixCheckView : public juce::Component, public juce::TooltipClient, private juce::Timer
{
public:
    explicit MixCheckView (MixCheckProcessor&);
    ~MixCheckView() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void showModule (int index);                 // -1 = main display, 0 clarity, 1 stereo, 2 dynamics
    void refresh() { timerCallback(); }
    juce::String getTooltip() override;

private:
    void timerCallback() override;
    void paintSpectrum (juce::Graphics&);
    void paintMatchButton (juce::Graphics&);
    void paintRecordButton (juce::Graphics&);
    void paintStrip (juce::Graphics&);
    void paintMeter (juce::Graphics&);
    void paintZones (juce::Graphics&);
    void updateBalance();
    double balance[mc::kZones] {};
    bool hasBalance = false;

    ui::Look look;
    ui::LogoButton logo;
    int theme = 0;
    MixCheckProcessor& proc;
    mc::ScopeData scope;
    std::shared_ptr<const Reference> ref;
    int module = -1;

    ui::IconButton load, savePreset, loadPreset, levelMatch, power, clean;
    ui::IconButton moduleOn[3];
    juce::TextButton mixButton { "MIX" }, refButton { "REF" };
    ui::TapKnob tone;
    mc::AnalysisResult mix;
    juce::Slider outGain;
    std::unique_ptr<ui::ModuleOverlay> overlays[3];
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltips { this, 500 };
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
    void showModule (int index) { view.showModule (index); }

private:
    MixCheckProcessor& proc;
    MixCheckView view;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixCheckEditor)
};
