#include "PluginEditor.h"

namespace
{
const juce::Colour kBg      { 0xff14161b };
const juce::Colour kPanel   { 0xff1e222a };
const juce::Colour kAccent  { 0xff8b6cff };
const juce::Colour kText    { 0xffd9dce3 };
const juce::Colour kDim     { 0xff8a91a0 };
}

VocalForgeEditor::VocalForgeEditor (VocalForgeProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    // {param id, label}
    addSection ("PITCH", 0, { { "tune_on", "Tune" }, { "key", "Key" }, { "scale", "Scale" },
                              { "speed", "Retune Speed" }, { "amount", "Amount" }, { "humanize", "Humanize" } });
    addSection ("CLEAN", 0, { { "hpf", "Low Cut" }, { "ds_thresh", "De-ess Thr" }, { "ds_amount", "De-ess Max" } });
    addSection ("EQ", 0, { { "eq_lowmid", "Low-Mid" }, { "eq_pres", "Presence" }, { "eq_air", "Air" } });

    addSection ("COMPRESSOR", 1, { { "comp_thresh", "Threshold" }, { "comp_ratio", "Ratio" }, { "comp_attack", "Attack" },
                                   { "comp_release", "Release" }, { "comp_makeup", "Makeup" } });
    addSection ("SATURATION", 1, { { "sat_drive", "Drive" }, { "sat_mix", "Mix" } });
    addSection ("DOUBLER", 1, { { "dbl_mix", "Mix" }, { "dbl_depth", "Depth" } });
    addSection ("OUTPUT", 1, { { "out_gain", "Gain" } });

    addSection ("DELAY", 2, { { "dly_mix", "Mix" }, { "dly_div", "Time" }, { "dly_fb", "Feedback" }, { "dly_tone", "Tone" } });
    addSection ("REVERB", 2, { { "rev_mix", "Mix" }, { "rev_decay", "Decay" }, { "rev_damp", "Damp" }, { "rev_pre", "Pre-delay" } });

    setSize (1070, headerH + 3 * (titleH + cellH + 2 * pad) + 2 * gap + 2 * margin);
}

void VocalForgeEditor::addSection (const juce::String& title, int row,
                                   std::initializer_list<std::pair<const char*, const char*>> items)
{
    Section sec;
    sec.title = title;
    sec.row = row;

    for (auto& item : items)
    {
        Control c;
        c.id = item.first;
        auto* param = processor.apvts.getParameter (c.id);

        c.label = std::make_unique<juce::Label> ("", item.second);
        c.label->setJustificationType (juce::Justification::centred);
        c.label->setColour (juce::Label::textColourId, kDim);
        c.label->setFont (juce::FontOptions (12.5f));
        addAndMakeVisible (*c.label);

        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (param))
        {
            auto box = std::make_unique<juce::ComboBox>();
            box->addItemList (choice->choices, 1);
            box->setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff2a2f3a));
            box->setColour (juce::ComboBox::textColourId, kText);
            box->setColour (juce::ComboBox::outlineColourId, juce::Colour (0xff3a4050));
            c.comboAtt = std::make_unique<juce::ComboBoxParameterAttachment> (*choice, *box);
            c.comp = std::move (box);
        }
        else if (dynamic_cast<juce::AudioParameterBool*> (param) != nullptr)
        {
            auto btn = std::make_unique<juce::ToggleButton> ("ON");
            btn->setColour (juce::ToggleButton::textColourId, kText);
            btn->setColour (juce::ToggleButton::tickColourId, kAccent);
            c.buttonAtt = std::make_unique<juce::ButtonParameterAttachment> (*static_cast<juce::RangedAudioParameter*> (param), *btn);
            c.comp = std::move (btn);
        }
        else if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param))
        {
            auto s = std::make_unique<juce::Slider> (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
            s->setTextBoxStyle (juce::Slider::TextBoxBelow, false, cellW - 6, 18);
            s->setColour (juce::Slider::rotarySliderFillColourId, kAccent);
            s->setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (0xff343a47));
            s->setColour (juce::Slider::thumbColourId, kText);
            s->setColour (juce::Slider::textBoxTextColourId, kText);
            s->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            c.sliderAtt = std::make_unique<juce::SliderParameterAttachment> (*ranged, *s);
            c.comp = std::move (s);
        }
        addAndMakeVisible (*c.comp);
        sec.controls.push_back (std::move (c));
    }
    sections.push_back (std::move (sec));
}

void VocalForgeEditor::paint (juce::Graphics& g)
{
    g.fillAll (kBg);
    g.setColour (kText);
    g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    g.drawText ("VOCALFORGE", margin + 4, 8, 300, 30, juce::Justification::centredLeft);
    g.setColour (kDim);
    g.setFont (juce::FontOptions (12.5f));
    g.drawText ("pitch correction + vocal chain", margin + 170, 12, 300, 24, juce::Justification::centredLeft);

    for (auto& s : sections)
    {
        g.setColour (kPanel);
        g.fillRoundedRectangle (s.bounds.toFloat(), 8.0f);
        g.setColour (kAccent);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (s.title, s.bounds.getX() + pad, s.bounds.getY() + 4, s.bounds.getWidth() - 2 * pad, titleH - 4,
                    juce::Justification::centredLeft);
    }
}

void VocalForgeEditor::resized()
{
    const int rowH = titleH + cellH + 2 * pad;
    int x[3] = { margin, margin, margin };

    for (auto& s : sections)
    {
        const int w = (int) s.controls.size() * cellW + 2 * pad;
        s.bounds = { x[s.row], headerH + margin + s.row * (rowH + gap), w, rowH };
        x[s.row] += w + gap;

        int cx = s.bounds.getX() + pad;
        const int cy = s.bounds.getY() + titleH + pad;
        for (auto& c : s.controls)
        {
            c.label->setBounds (cx, cy, cellW, 16);
            auto area = juce::Rectangle<int> (cx, cy + 16, cellW, cellH - 16);
            if (dynamic_cast<juce::Slider*> (c.comp.get()) != nullptr)
                c.comp->setBounds (area);
            else if (dynamic_cast<juce::ComboBox*> (c.comp.get()) != nullptr)
                c.comp->setBounds (area.withSizeKeepingCentre (cellW - 8, 26));
            else
                c.comp->setBounds (area.withSizeKeepingCentre (cellW - 8, 28));
            cx += cellW;
        }
    }
    repaint();
}
