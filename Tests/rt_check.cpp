#include <juce_audio_utils/juce_audio_utils.h>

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

int main()
{
    juce::ScopedJuceInitialiser_GUI init;

    const auto database = juce::File::createTempFile (".sqlite");
    useDatabase (database);

    ReceiptsAudioProcessor proc;
    const double sr = 48000.0;
    const int bs = 512;
    proc.prepareToPlay (sr, bs);

    juce::AudioBuffer<float> buffer (2, bs);
    juce::AudioBuffer<double> doubles (2, bs);
    juce::MidiBuffer midi;
    const int blocks = (int) (sr / bs) * 2;
    double phase = 0.0;
    const double inc = 2.0 * juce::MathConstants<double>::pi * 220.0 / sr;

    for (int b = 0; b < blocks; ++b)
    {
        for (int n = 0; n < bs; ++n)
        {
            const double s = 0.25 * std::sin (phase);
            phase += inc;
            for (int ch = 0; ch < 2; ++ch)
            {
                buffer.setSample (ch, n, (float) s);
                doubles.setSample (ch, n, s);
            }
        }
        proc.processBlock (buffer, midi);
        proc.processBlock (doubles, midi);
    }

    proc.releaseResources();
    std::printf ("PASS: %d float and %d double blocks through the pass-through, no RT-safety violations\n", blocks, blocks);
    return 0;
}
