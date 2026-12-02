#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "Store.h"

#ifndef RECEIPTS_RT_NONBLOCKING
#define RECEIPTS_RT_NONBLOCKING
#endif

class ReceiptsAudioProcessor final : public juce::AudioProcessor
{
public:
    ReceiptsAudioProcessor();
    ~ReceiptsAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    Receipts::ProjectSession& getSession() { return *session; }
    juce::String getSavedProjectKey() const;
    bool isStandalone() const noexcept { return wrapperType == wrapperType_Standalone; }

    static juce::String projectKeyFromState (const void* data, int sizeInBytes);

private:
    template <typename Sample>
    static void passThrough (juce::AudioBuffer<Sample>& buffer, int inputChannels) noexcept RECEIPTS_RT_NONBLOCKING;

    std::unique_ptr<Receipts::ProjectSession> session;
    juce::CriticalSection keyLock;
    juce::String savedKey;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReceiptsAudioProcessor)
};
