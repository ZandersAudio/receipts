#include "Fingerprint.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstring>
#include <limits>

namespace receipts
{
namespace
{
constexpr double pi = 3.14159265358979323846;
constexpr double lowestHz = 40.0;
constexpr double highestHz = 8000.0;
constexpr float silenceDb = -50.0f;
constexpr uint8_t formatVersion = 1;

void fft (std::vector<std::complex<double>>& x)
{
    const size_t n = x.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap (x[i], x[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const double angle = -2.0 * pi / (double) len;
        const std::complex<double> step (std::cos (angle), std::sin (angle));
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w (1.0, 0.0);
            for (size_t k = 0; k < len / 2; ++k)
            {
                const auto u = x[i + k];
                const auto v = x[i + k + len / 2] * w;
                x[i + k] = u + v;
                x[i + k + len / 2] = u - v;
                w *= step;
            }
        }
    }
}

size_t nextPowerOfTwo (size_t n)
{
    size_t p = 1;
    while (p < n)
        p <<= 1;
    return p;
}

std::array<double, Fingerprint::bands + 1> bandEdges()
{
    std::array<double, Fingerprint::bands + 1> edges {};
    for (int i = 0; i <= Fingerprint::bands; ++i)
        edges[(size_t) i] = lowestHz * std::pow (highestHz / lowestHz, (double) i / Fingerprint::bands);
    return edges;
}
}

Fingerprint computeFingerprint (const std::vector<float>& mono, double sampleRate)
{
    Fingerprint result;
    if (mono.empty() || sampleRate <= 0.0)
        return result;

    float peak = 0.0f;
    for (float x : mono)
        peak = std::max (peak, std::abs (x));
    if (peak < 1.0e-6f)
        return result;

    const float threshold = peak * std::pow (10.0f, silenceDb / 20.0f);
    size_t start = 0;
    while (start < mono.size() && std::abs (mono[start]) < threshold)
        ++start;
    size_t end = mono.size();
    while (end > start && std::abs (mono[end - 1]) < threshold)
        --end;

    result.activeSeconds = (float) ((double) (end - start) / sampleRate);
    const size_t analysedEnd = std::min (end, start + (size_t) (Fingerprint::maxAnalysedSeconds * sampleRate));

    const auto frameLength = std::max<size_t> (16, (size_t) std::lround (Fingerprint::frameSeconds * sampleRate));
    const size_t fftSize = nextPowerOfTwo (frameLength);
    const double hop = Fingerprint::hopSeconds * sampleRate;
    const auto frameCount = std::max<size_t> (1, (size_t) std::ceil ((double) (analysedEnd - start) / hop));

    std::vector<double> window (frameLength);
    for (size_t i = 0; i < frameLength; ++i)
        window[i] = 0.5 - 0.5 * std::cos (2.0 * pi * (double) i / (double) (frameLength - 1));

    const auto edges = bandEdges();
    const double binHz = sampleRate / (double) fftSize;
    std::vector<std::complex<double>> buffer (fftSize);
    std::vector<double> power (fftSize / 2 + 1);
    std::vector<float> db (frameCount * Fingerprint::bands, -300.0f);

    for (size_t f = 0; f < frameCount; ++f)
    {
        const auto pos = start + (size_t) std::llround ((double) f * hop);
        std::fill (buffer.begin(), buffer.end(), std::complex<double> (0.0, 0.0));
        for (size_t i = 0; i < frameLength && pos + i < analysedEnd; ++i)
            buffer[i] = mono[pos + i] * window[i];
        fft (buffer);
        for (size_t k = 0; k < power.size(); ++k)
            power[k] = std::norm (buffer[k]);

        for (int b = 0; b < Fingerprint::bands; ++b)
        {
            const double lo = edges[(size_t) b];
            const double hi = std::min (edges[(size_t) b + 1], sampleRate * 0.5);
            if (hi <= lo)
                continue;
            const auto first = (size_t) std::max (0.0, std::floor (lo / binHz - 0.5));
            const auto last = std::min (power.size() - 1, (size_t) std::ceil (hi / binHz + 0.5));
            double energy = 0.0;
            for (size_t k = first; k <= last; ++k)
            {
                const double binLo = ((double) k - 0.5) * binHz;
                const double binHi = ((double) k + 0.5) * binHz;
                const double overlap = std::min (binHi, hi) - std::max (binLo, lo);
                if (overlap > 0.0)
                    energy += power[k] * overlap / binHz;
            }
            const double density = energy / (hi - lo);
            db[f * Fingerprint::bands + (size_t) b] = density > 0.0 ? (float) (10.0 * std::log10 (density)) : -300.0f;
        }
    }

    const float maxDb = *std::max_element (db.begin(), db.end());
    result.cells.resize (db.size());
    for (size_t i = 0; i < db.size(); ++i)
    {
        const float rel = std::clamp (db[i] - maxDb, Fingerprint::floorDb, 0.0f);
        result.cells[i] = (uint8_t) std::lround ((rel - Fingerprint::floorDb) * 2.0f);
    }
    return result;
}

std::vector<uint8_t> serialiseFingerprint (const Fingerprint& fp)
{
    std::vector<uint8_t> out;
    out.reserve (6 + fp.cells.size());
    out.push_back (formatVersion);
    out.push_back ((uint8_t) Fingerprint::bands);
    uint32_t bits;
    static_assert (sizeof (float) == 4, "32-bit floats");
    std::memcpy (&bits, &fp.activeSeconds, 4);
    for (int i = 0; i < 4; ++i)
        out.push_back ((uint8_t) (bits >> (8 * i)));
    out.insert (out.end(), fp.cells.begin(), fp.cells.end());
    return out;
}

std::optional<Fingerprint> deserialiseFingerprint (const uint8_t* data, size_t size)
{
    if (data == nullptr || size < 6 || data[0] != formatVersion || data[1] != Fingerprint::bands)
        return std::nullopt;
    if ((size - 6) % Fingerprint::bands != 0)
        return std::nullopt;
    Fingerprint fp;
    uint32_t bits = 0;
    for (int i = 0; i < 4; ++i)
        bits |= (uint32_t) data[2 + i] << (8 * i);
    std::memcpy (&fp.activeSeconds, &bits, 4);
    fp.cells.assign (data + 6, data + size);
    return fp;
}

bool durationsCompatible (float a, float b, const FingerprintMatchRules& rules)
{
    const auto cap = (float) Fingerprint::maxAnalysedSeconds - 0.5f;
    if (a >= cap && b >= cap)
        return true;
    if (a <= 0.0f || b <= 0.0f)
        return false;
    return std::min (a, b) / std::max (a, b) >= rules.minDurationRatio;
}

float fingerprintDistance (const Fingerprint& a, const Fingerprint& b, const FingerprintMatchRules& rules)
{
    constexpr float noMatch = std::numeric_limits<float>::infinity();
    if (a.empty() || b.empty())
        return noMatch;
    const int fa = a.frames();
    const int fb = b.frames();
    const int needed = std::max (1, (int) std::ceil (rules.minOverlap * (float) std::max (fa, fb)));

    float best = noMatch;
    for (int offset = -rules.maxOffsetFrames; offset <= rules.maxOffsetFrames; ++offset)
    {
        const int i0 = std::max (0, -offset);
        const int i1 = std::min (fa, fb - offset);
        if (i1 - i0 < needed)
            continue;
        double weighted = 0.0;
        double weights = 0.0;
        for (int i = i0; i < i1; ++i)
        {
            const uint8_t* ra = a.cells.data() + (size_t) i * Fingerprint::bands;
            const uint8_t* rb = b.cells.data() + (size_t) (i + offset) * Fingerprint::bands;
            for (int k = 0; k < Fingerprint::bands; ++k)
            {
                const double w = 1.0 + (double) std::max (ra[k], rb[k]);
                weighted += w * std::abs ((int) ra[k] - (int) rb[k]) * 0.5;
                weights += w;
            }
        }
        if (weights > 0.0)
            best = std::min (best, (float) (weighted / weights));
    }
    return best;
}

bool fingerprintsMatch (const Fingerprint& a, const Fingerprint& b, const FingerprintMatchRules& rules)
{
    return durationsCompatible (a.activeSeconds, b.activeSeconds, rules)
        && fingerprintDistance (a, b, rules) <= rules.maxDistanceDb;
}
}
