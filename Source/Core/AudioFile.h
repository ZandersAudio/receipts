#pragma once

#include "Text.h"

#include <optional>
#include <string>
#include <vector>

namespace receipts
{
struct AudioMetadata
{
    std::string title;
    std::string artist;
    std::string comment;
    std::string copyright;
    std::string software;

    bool empty() const { return title.empty() && artist.empty() && comment.empty() && copyright.empty() && software.empty(); }
};

struct DecodedAudio
{
    double sampleRate = 0.0;
    int channels = 0;
    int bitsPerSample = 0;
    double durationSeconds = 0.0;
    std::vector<float> mono;
    AudioMetadata metadata;
};

class AudioDecoder
{
public:
    virtual ~AudioDecoder() = default;
    virtual std::optional<DecodedAudio> decode (const fs::path& file, double maxSeconds) = 0;
};

std::optional<DecodedAudio> decodeWavOrAiff (const fs::path& file, double maxSeconds);

class WavAiffDecoder final : public AudioDecoder
{
public:
    std::optional<DecodedAudio> decode (const fs::path& file, double maxSeconds) override
    {
        return decodeWavOrAiff (file, maxSeconds);
    }
};

struct PcmWriteSpec
{
    double sampleRate = 44100.0;
    int channels = 1;
    int bitsPerSample = 16;
    bool floatingPoint = false;
};

std::vector<uint8_t> encodeWav (const std::vector<float>& interleaved, const PcmWriteSpec& spec, const AudioMetadata& metadata = {});
}
