#pragma once
#include "PluginProcessor.h"

class RackContent;

class RackMachineEditor : public juce::AudioProcessorEditor
{
public:
    explicit RackMachineEditor (RackMachineProcessor&);
    ~RackMachineEditor() override;
    void resized() override;
    void paint (juce::Graphics&) override;
private:
    std::unique_ptr<juce::LookAndFeel_V4> lnf;
    std::unique_ptr<RackContent> content;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RackMachineEditor)
};
