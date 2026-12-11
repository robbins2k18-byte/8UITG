#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"

class VocalForgeEditor : public juce::AudioProcessorEditor
{
public:
    explicit VocalForgeEditor (VocalForgeProcessor&);
    ~VocalForgeEditor() override = default;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Control
    {
        juce::String id;
        std::unique_ptr<juce::Component> comp;
        std::unique_ptr<juce::Label> label;
        std::unique_ptr<juce::SliderParameterAttachment> sliderAtt;
        std::unique_ptr<juce::ComboBoxParameterAttachment> comboAtt;
        std::unique_ptr<juce::ButtonParameterAttachment> buttonAtt;
    };
    struct Section
    {
        juce::String title;
        int row;
        std::vector<Control> controls;
        juce::Rectangle<int> bounds;
    };

    void addSection (const juce::String& title, int row,
                     std::initializer_list<std::pair<const char*, const char*>> items);

    VocalForgeProcessor& processor;
    std::vector<Section> sections;

    static constexpr int cellW = 82, cellH = 112, pad = 10, titleH = 24, gap = 10, margin = 14, headerH = 46;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalForgeEditor)
};
