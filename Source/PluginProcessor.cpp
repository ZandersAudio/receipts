#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
constexpr const char* stateTag = "RECEIPTS";
constexpr const char* projectAttribute = "project";
}

ReceiptsAudioProcessor::ReceiptsAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      session (std::make_unique<Receipts::ProjectSession>())
{
    session->onProjectChanged = [this] (const juce::String& key)
    {
        const juce::ScopedLock lock (keyLock);
        savedKey = key;
    };
}

ReceiptsAudioProcessor::~ReceiptsAudioProcessor()
{
    *alive = false;
}

void ReceiptsAudioProcessor::prepareToPlay (double, int)
{
    setLatencySamples (0);
}

bool ReceiptsAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();
    if (out.isDisabled() || in != out)
        return false;
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

template <typename Sample>
void ReceiptsAudioProcessor::passThrough (juce::AudioBuffer<Sample>& buffer, int inputChannels) noexcept RECEIPTS_RT_NONBLOCKING
{
    for (int ch = inputChannels; ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());
}

void ReceiptsAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    passThrough (buffer, getTotalNumInputChannels());
}

void ReceiptsAudioProcessor::processBlock (juce::AudioBuffer<double>& buffer, juce::MidiBuffer&)
{
    passThrough (buffer, getTotalNumInputChannels());
}

juce::AudioProcessorEditor* ReceiptsAudioProcessor::createEditor()
{
    return new ReceiptsAudioProcessorEditor (*this);
}

juce::String ReceiptsAudioProcessor::getSavedProjectKey() const
{
    const juce::ScopedLock lock (keyLock);
    return savedKey;
}

void ReceiptsAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::XmlElement xml (stateTag);
    xml.setAttribute ("version", 1);
    xml.setAttribute (projectAttribute, getSavedProjectKey());
    copyXmlToBinary (xml, destData);
}

juce::String ReceiptsAudioProcessor::projectKeyFromState (const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
        return {};
    const auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (stateTag))
        return {};
    return xml->getStringAttribute (projectAttribute).substring (0, 4096);
}

void ReceiptsAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const auto key = projectKeyFromState (data, sizeInBytes);
    {
        const juce::ScopedLock lock (keyLock);
        savedKey = key;
    }
    auto apply = [this, a = alive, key]
    {
        if (*a)
            session->restoreProjectKey (key);
    };
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr
        && juce::MessageManager::getInstance()->isThisTheMessageThread())
        apply();
    else
        juce::MessageManager::callAsync (std::move (apply));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ReceiptsAudioProcessor();
}
