#define ANKERL_NANOBENCH_IMPLEMENT
#include <nanobench.h>

#include <juce_audio_utils/juce_audio_utils.h>

#include "Core/AudioFile.h"
#include "Core/Fingerprint.h"
#include "Core/Sha256.h"
#include "PluginProcessor.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace
{
void useDatabase (const juce::File& file)
{
#if JUCE_WINDOWS
    _putenv_s ("RECEIPTS_DATABASE", file.getFullPathName().toRawUTF8());
#else
    setenv ("RECEIPTS_DATABASE", file.getFullPathName().toRawUTF8(), 1);
#endif
}
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;

    const auto database = juce::File::createTempFile (".sqlite");
    useDatabase (database);

    const double sr = 48000.0;
    const int bs = 512;
    ReceiptsAudioProcessor proc;
    proc.prepareToPlay (sr, bs);

    juce::AudioBuffer<float> buffer (2, bs);
    std::vector<float> sine ((size_t) bs);
    for (int n = 0; n < bs; ++n)
        sine[(size_t) n] = 0.25f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * n / sr);

    ankerl::nanobench::Bench bench;
    bench.title ("Receipts").warmup (20).minEpochIterations (200);
    bench.unit ("block").run ("processBlock", [&]
    {
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            buffer.copyFrom (ch, 0, sine.data(), bs);
        juce::MidiBuffer midi;
        proc.processBlock (buffer, midi);
        ankerl::nanobench::doNotOptimizeAway (buffer.getReadPointer (0)[0]);
    });
    const double blockNs = bench.results().back().median (ankerl::nanobench::Result::Measure::elapsed) * 1.0e9;
    const double loadPct = blockNs / ((double) bs / sr * 1.0e9) * 100.0;

    const auto loop = receipts::fs::u8path (RECEIPTS_FIXTURES "/library/Nova Sounds - Night Loops/Pad Loop 90.aif");
    receipts::WavAiffDecoder decoder;
    const auto decoded = decoder.decode (loop, 14.0);
    if (! decoded)
    {
        std::printf ("FAIL: could not decode the fixture loop\n");
        return 1;
    }

    receipts::Fingerprint print;
    ankerl::nanobench::Bench analysis;
    analysis.title ("Analysis").warmup (2).minEpochIterations (20);
    analysis.unit ("file").run ("fingerprint", [&]
    {
        print = receipts::computeFingerprint (decoded->mono, decoded->sampleRate);
        ankerl::nanobench::doNotOptimizeAway (print.cells.size());
    });
    const double fingerprintNs = analysis.results().back().median (ankerl::nanobench::Result::Measure::elapsed) * 1.0e9;

    analysis.minEpochIterations (200).unit ("pair").run ("compare", [&]
    {
        ankerl::nanobench::doNotOptimizeAway (receipts::fingerprintDistance (print, print));
    });
    const double compareNs = analysis.results().back().median (ankerl::nanobench::Result::Measure::elapsed) * 1.0e9;

    analysis.minEpochIterations (60).unit ("file").run ("hash", [&]
    {
        ankerl::nanobench::doNotOptimizeAway (receipts::Sha256::ofFile (loop).value_or (std::string()).size());
    });
    const double hashNs = analysis.results().back().median (ankerl::nanobench::Result::Measure::elapsed) * 1.0e9;

    // The audio load is processBlock divided by the block's length, so it isn't published as a
    // series of its own: the pass-through costs about 0.0004% of a block, which rounds to 0 and
    // makes any later reading look infinitely worse to the regression check. processBlock
    // tracks the same cost in full precision; the load is still printed below.
    juce::String json;
    json << "[\n"
         << "  { \"name\": \"processBlock\", \"unit\": \"ns/block\", \"value\": " << juce::String (blockNs, 3) << " },\n"
         << "  { \"name\": \"Fingerprint one loop\", \"unit\": \"us\", \"value\": " << juce::String (fingerprintNs / 1000.0, 3) << " },\n"
         << "  { \"name\": \"Compare two fingerprints\", \"unit\": \"ns\", \"value\": " << juce::String (compareNs, 3) << " },\n"
         << "  { \"name\": \"Hash one loop\", \"unit\": \"us\", \"value\": " << juce::String (hashNs / 1000.0, 3) << " }\n"
         << "]\n";
    const juce::String out = argc > 1 ? juce::String (argv[1]) : juce::String ("bench_result.json");
    juce::File::getCurrentWorkingDirectory().getChildFile (out).replaceWithText (json);
    std::printf ("processBlock=%.0f ns (%.5f%% load), fingerprint=%.0f us, compare=%.0f ns, hash=%.0f us\n", blockNs, loadPct,
                 fingerprintNs / 1000.0, compareNs, hashNs / 1000.0);
    database.deleteFile();
    return 0;
}
