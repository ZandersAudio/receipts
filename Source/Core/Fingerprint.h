#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace receipts
{
struct Fingerprint
{
    static constexpr int bands = 16;
    static constexpr double frameSeconds = 0.0464;
    static constexpr double hopSeconds = 0.0232;
    static constexpr double maxAnalysedSeconds = 12.0;
    static constexpr float floorDb = -60.0f;

    float activeSeconds = 0.0f;
    std::vector<uint8_t> cells;

    int frames() const { return (int) (cells.size() / (size_t) bands); }
    bool empty() const { return cells.empty(); }
    float cellDb (int frame, int band) const { return floorDb + 0.5f * (float) cells[(size_t) (frame * bands + band)]; }
};

struct FingerprintMatchRules
{
    float maxDistanceDb = 2.5f;
    float minDurationRatio = 0.75f;
    int maxOffsetFrames = 3;
    float minOverlap = 0.7f;
};

Fingerprint computeFingerprint (const std::vector<float>& mono, double sampleRate);

std::vector<uint8_t> serialiseFingerprint (const Fingerprint&);
std::optional<Fingerprint> deserialiseFingerprint (const uint8_t* data, size_t size);

float fingerprintDistance (const Fingerprint& a, const Fingerprint& b, const FingerprintMatchRules& rules = {});
bool durationsCompatible (float a, float b, const FingerprintMatchRules& rules = {});
bool fingerprintsMatch (const Fingerprint& a, const Fingerprint& b, const FingerprintMatchRules& rules = {});
}
