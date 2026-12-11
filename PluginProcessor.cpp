#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
const juce::StringArray kKeys   { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
const juce::StringArray kScales { "Chromatic", "Major", "Minor", "Major Pent", "Minor Pent" };
const juce::StringArray kDivs   { "1/16", "1/8 T", "1/8", "1/8 dot", "1/4", "1/4 dot", "1/2" };
const float kDivBeats[] = { 0.25f, 1.0f / 3.0f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f };
}

VocalForgeProcessor::VocalForgeProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout VocalForgeProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    auto addFloat = [&] (const char* id, const char* name, float lo, float hi, float def,
                         const juce::String& unit, int decimals, float skewCentre = 0.0f)
    {
        juce::NormalisableRange<float> range (lo, hi);
        if (skewCentre > 0.0f) range.setSkewForCentre (skewCentre);
        auto attrs = juce::AudioParameterFloatAttributes()
                         .withStringFromValueFunction ([unit, decimals] (float v, int) { return juce::String (v, decimals) + unit; })
                         .withValueFromStringFunction ([] (const juce::String& s) { return s.getFloatValue(); });
        layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name, range, def, attrs));
    };
    auto addChoice = [&] (const char* id, const char* name, const juce::StringArray& items, int def)
    {
        layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 1 }, name, items, def));
    };

    // Pitch
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "tune_on", 1 }, "Tune On", true));
    addChoice ("key", "Key", kKeys, 0);
    addChoice ("scale", "Scale", kScales, 0);
    addFloat ("speed",    "Retune Speed", 0.0f, 200.0f, 25.0f, " ms", 0, 40.0f);
    addFloat ("amount",   "Amount",       0.0f, 100.0f, 100.0f, " %", 0);
    addFloat ("humanize", "Humanize",     0.0f, 100.0f, 30.0f, " %", 0);
    // Clean
    addFloat ("hpf",       "Low Cut",    20.0f, 300.0f, 80.0f, " Hz", 0, 90.0f);
    addFloat ("ds_thresh", "De-ess Thr", -60.0f, 0.0f, -32.0f, " dB", 0);
    addFloat ("ds_amount", "De-ess Max", 0.0f, 15.0f, 6.0f, " dB", 1);
    // EQ
    addFloat ("eq_lowmid", "Low-Mid 300", -12.0f, 6.0f, -1.5f, " dB", 1);
    addFloat ("eq_pres",   "Presence",    -6.0f, 9.0f, 2.0f, " dB", 1);
    addFloat ("eq_air",    "Air",          0.0f, 10.0f, 3.0f, " dB", 1);
    // Compressor
    addFloat ("comp_thresh",  "Threshold", -40.0f, 0.0f, -18.0f, " dB", 1);
    addFloat ("comp_ratio",   "Ratio",       1.0f, 20.0f, 4.0f, ":1", 1, 4.0f);
    addFloat ("comp_attack",  "Attack",      0.1f, 50.0f, 6.0f, " ms", 1, 6.0f);
    addFloat ("comp_release", "Release",    20.0f, 500.0f, 120.0f, " ms", 0, 120.0f);
    addFloat ("comp_makeup",  "Makeup",      0.0f, 18.0f, 2.0f, " dB", 1);
    // Saturation
    addFloat ("sat_drive", "Drive", 0.0f, 24.0f, 6.0f, " dB", 1);
    addFloat ("sat_mix",   "Mix",   0.0f, 100.0f, 30.0f, " %", 0);
    // Doubler
    addFloat ("dbl_mix",   "Mix",   0.0f, 100.0f, 15.0f, " %", 0);
    addFloat ("dbl_depth", "Depth", 0.0f, 4.0f, 1.5f, " ms", 1);
    // Delay
    addFloat ("dly_mix", "Mix", 0.0f, 100.0f, 12.0f, " %", 0);
    addChoice ("dly_div", "Time", kDivs, 2);
    addFloat ("dly_fb",   "Feedback", 0.0f, 90.0f, 35.0f, " %", 0);
    addFloat ("dly_tone", "Tone", 1000.0f, 12000.0f, 5000.0f, " Hz", 0, 4000.0f);
    // Reverb
    addFloat ("rev_mix",   "Mix",   0.0f, 100.0f, 15.0f, " %", 0);
    addFloat ("rev_decay", "Decay", 0.3f, 6.0f, 1.6f, " s", 1, 1.5f);
    addFloat ("rev_damp",  "Damp",  0.0f, 100.0f, 50.0f, " %", 0);
    addFloat ("rev_pre",   "Pre-delay", 0.0f, 100.0f, 20.0f, " ms", 0);
    // Output
    addFloat ("out_gain", "Output", -12.0f, 12.0f, 0.0f, " dB", 1);

    return layout;
}

vf::Params VocalForgeProcessor::readParams() const
{
    vf::Params p;
    p.tuneOn   = get ("tune_on") > 0.5f;
    p.key      = (int) get ("key");
    p.scale    = (int) get ("scale");
    p.speedMs  = get ("speed");
    p.amount   = get ("amount") * 0.01f;
    p.humanize = get ("humanize") * 0.01f;
    p.hpfHz = get ("hpf");
    p.deessThreshDb = get ("ds_thresh");
    p.deessMaxRedDb = get ("ds_amount");
    p.eqLowMidDb = get ("eq_lowmid");
    p.eqPresenceDb = get ("eq_pres");
    p.eqAirDb = get ("eq_air");
    p.compThreshDb = get ("comp_thresh");
    p.compRatio = get ("comp_ratio");
    p.compAttackMs = get ("comp_attack");
    p.compReleaseMs = get ("comp_release");
    p.compMakeupDb = get ("comp_makeup");
    p.satDriveDb = get ("sat_drive");
    p.satMix = get ("sat_mix") * 0.01f;
    p.dblMix = get ("dbl_mix") * 0.01f;
    p.dblDepthMs = get ("dbl_depth");
    p.dlyMix = get ("dly_mix") * 0.01f;
    p.dlyBeats = kDivBeats[juce::jlimit (0, 6, (int) get ("dly_div"))];
    p.dlyFeedback = get ("dly_fb") * 0.01f;
    p.dlyToneHz = get ("dly_tone");
    p.revMix = get ("rev_mix") * 0.01f;
    p.revDecay = get ("rev_decay");
    p.revDamp = get ("rev_damp") * 0.01f;
    p.revPreMs = get ("rev_pre");
    p.outGainDb = get ("out_gain");
    return p;
}

void VocalForgeProcessor::prepareToPlay (double sampleRate, int)
{
    currentRate = sampleRate;
    chain.prepare (sampleRate);
    chain.setParams (readParams());
    chain.snap();
    setLatencySamples (chain.latencySamples());
}

bool VocalForgeProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainInputChannelSet()  == juce::AudioChannelSet::stereo();
}

void VocalForgeProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());
    if (buffer.getNumChannels() < 2) return;

    double bpm = 120.0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto b = pos->getBpm())
                bpm = *b;

    chain.setParams (readParams());
    chain.process (buffer.getWritePointer (0), buffer.getWritePointer (1), buffer.getNumSamples(), bpm);
}

juce::AudioProcessorEditor* VocalForgeProcessor::createEditor() { return new VocalForgeEditor (*this); }

void VocalForgeProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void VocalForgeProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new VocalForgeProcessor(); }
