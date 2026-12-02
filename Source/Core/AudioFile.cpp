#include "AudioFile.h"

#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>

namespace receipts
{
namespace
{
struct Reader
{
    std::ifstream in;
    uint64_t size = 0;

    explicit Reader (const fs::path& file) : in (file, std::ios::binary)
    {
        if (in)
        {
            in.seekg (0, std::ios::end);
            size = (uint64_t) in.tellg();
            in.seekg (0);
        }
    }

    bool read (void* dest, size_t bytes)
    {
        in.read (static_cast<char*> (dest), (std::streamsize) bytes);
        return (size_t) in.gcount() == bytes;
    }

    bool seek (uint64_t pos)
    {
        if (pos > size)
            return false;
        in.clear();
        in.seekg ((std::streamoff) pos);
        return (bool) in;
    }

    std::string readString (uint64_t bytes)
    {
        std::string s ((size_t) std::min<uint64_t> (bytes, 1 << 20), '\0');
        read (s.data(), s.size());
        return s;
    }
};

uint32_t le32 (const uint8_t* p) { return (uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24); }
uint16_t le16 (const uint8_t* p) { return (uint16_t) (p[0] | (p[1] << 8)); }
uint32_t be32 (const uint8_t* p) { return ((uint32_t) p[0] << 24) | ((uint32_t) p[1] << 16) | ((uint32_t) p[2] << 8) | (uint32_t) p[3]; }
uint16_t be16 (const uint8_t* p) { return (uint16_t) ((p[0] << 8) | p[1]); }

double extended80 (const uint8_t* p)
{
    const int exponent = ((p[0] & 0x7F) << 8) | p[1];
    uint64_t mantissa = 0;
    for (int i = 0; i < 8; ++i)
        mantissa = (mantissa << 8) | p[2 + i];
    if (exponent == 0 && mantissa == 0)
        return 0.0;
    const double value = std::ldexp ((double) mantissa, exponent - 16383 - 63);
    return (p[0] & 0x80) ? -value : value;
}

enum class SampleFormat { pcmInt, pcmUnsigned8, float32, float64 };

float sampleAt (const uint8_t* p, int bits, SampleFormat format, bool bigEndian)
{
    if (format == SampleFormat::float32)
    {
        uint32_t u = bigEndian ? be32 (p) : le32 (p);
        float f;
        std::memcpy (&f, &u, 4);
        return std::isfinite (f) ? f : 0.0f;
    }
    if (format == SampleFormat::float64)
    {
        uint64_t u = 0;
        for (int i = 0; i < 8; ++i)
            u |= (uint64_t) p[bigEndian ? 7 - i : i] << (8 * i);
        double d;
        std::memcpy (&d, &u, 8);
        return std::isfinite (d) ? (float) d : 0.0f;
    }
    if (format == SampleFormat::pcmUnsigned8)
        return ((float) p[0] - 128.0f) / 128.0f;

    const int bytes = bits / 8;
    int64_t v = 0;
    for (int i = 0; i < bytes; ++i)
    {
        const uint8_t b = p[bigEndian ? i : bytes - 1 - i];
        v = (v << 8) | b;
    }
    const int shift = 64 - bits;
    v = (int64_t) ((uint64_t) v << shift) >> shift;
    return (float) ((double) v / (double) (1LL << (bits - 1)));
}

bool decodeFrames (Reader& r, uint64_t dataStart, uint64_t dataBytes, int channels, int bits, SampleFormat format,
                   bool bigEndian, double maxSeconds, DecodedAudio& out)
{
    const int bytesPerSample = format == SampleFormat::float64 ? 8 : format == SampleFormat::float32 ? 4 : bits / 8;
    if (channels <= 0 || bytesPerSample <= 0 || out.sampleRate <= 0.0)
        return false;
    const uint64_t frameBytes = (uint64_t) bytesPerSample * (uint64_t) channels;
    const uint64_t available = std::min<uint64_t> (dataBytes, r.size > dataStart ? r.size - dataStart : 0);
    const uint64_t totalFrames = available / frameBytes;
    out.durationSeconds = (double) totalFrames / out.sampleRate;

    uint64_t frames = totalFrames;
    if (maxSeconds > 0.0)
        frames = std::min<uint64_t> (frames, (uint64_t) std::ceil (maxSeconds * out.sampleRate));

    if (! r.seek (dataStart))
        return false;

    out.mono.assign ((size_t) frames, 0.0f);
    std::vector<uint8_t> chunk;
    const uint64_t framesPerChunk = 8192;
    for (uint64_t start = 0; start < frames; start += framesPerChunk)
    {
        const uint64_t n = std::min (framesPerChunk, frames - start);
        chunk.resize ((size_t) (n * frameBytes));
        if (! r.read (chunk.data(), chunk.size()))
            return false;
        for (uint64_t f = 0; f < n; ++f)
        {
            float sum = 0.0f;
            for (int c = 0; c < channels; ++c)
                sum += sampleAt (chunk.data() + f * frameBytes + (uint64_t) (c * bytesPerSample), bits, format, bigEndian);
            out.mono[(size_t) (start + f)] = sum / (float) channels;
        }
    }
    return true;
}

std::string cleanText (std::string s)
{
    const auto nul = s.find ('\0');
    if (nul != std::string::npos)
        s.resize (nul);
    bool ascii = true;
    for (unsigned char c : s)
        ascii = ascii && c < 0x80;
    if (! ascii)
    {
        bool validUtf8 = true;
        for (size_t i = 0; i < s.size() && validUtf8;)
        {
            const auto c = (unsigned char) s[i];
            size_t len = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 0;
            if (len == 0 || i + len > s.size())
                validUtf8 = false;
            for (size_t k = 1; k < len && validUtf8; ++k)
                validUtf8 = ((unsigned char) s[i + k] >> 6) == 0x2;
            i += len == 0 ? 1 : len;
        }
        if (! validUtf8)
            s = latin1ToUtf8 (s);
    }
    return trim (s);
}

std::optional<DecodedAudio> decodeWav (Reader& r, double maxSeconds)
{
    uint8_t header[12];
    if (! r.read (header, 12) || std::memcmp (header + 8, "WAVE", 4) != 0)
        return std::nullopt;

    DecodedAudio out;
    int channels = 0;
    int bits = 0;
    SampleFormat format = SampleFormat::pcmInt;
    uint64_t dataStart = 0;
    uint64_t dataBytes = 0;
    bool haveFormat = false;
    uint64_t rf64DataSize = 0;
    const bool rf64 = std::memcmp (header, "RF64", 4) == 0;

    uint64_t pos = 12;
    while (pos + 8 <= r.size)
    {
        uint8_t ch[8];
        if (! r.seek (pos) || ! r.read (ch, 8))
            break;
        uint64_t size = le32 (ch + 4);
        const uint64_t body = pos + 8;

        if (std::memcmp (ch, "ds64", 4) == 0 && size >= 16)
        {
            uint8_t ds[16];
            if (r.read (ds, 16))
                rf64DataSize = (uint64_t) le32 (ds + 8) | ((uint64_t) le32 (ds + 12) << 32);
        }
        else if (std::memcmp (ch, "fmt ", 4) == 0 && size >= 16)
        {
            std::vector<uint8_t> fmt ((size_t) std::min<uint64_t> (size, 64));
            if (! r.read (fmt.data(), fmt.size()))
                return std::nullopt;
            uint16_t tag = le16 (fmt.data());
            channels = le16 (fmt.data() + 2);
            out.sampleRate = (double) le32 (fmt.data() + 4);
            bits = le16 (fmt.data() + 14);
            if (tag == 0xFFFE && fmt.size() >= 26)
                tag = le16 (fmt.data() + 24);
            if (tag == 3)
                format = bits == 64 ? SampleFormat::float64 : SampleFormat::float32;
            else if (tag == 1)
                format = bits == 8 ? SampleFormat::pcmUnsigned8 : SampleFormat::pcmInt;
            else
                return std::nullopt;
            if (format == SampleFormat::pcmInt && (bits < 16 || bits > 32 || bits % 8 != 0))
                return std::nullopt;
            haveFormat = true;
        }
        else if (std::memcmp (ch, "data", 4) == 0)
        {
            dataStart = body;
            dataBytes = (rf64 && size == 0xFFFFFFFFu) ? rf64DataSize : size;
            if (dataBytes > r.size - body)
                dataBytes = r.size - body;
            size = dataBytes;
        }
        else if (std::memcmp (ch, "LIST", 4) == 0 && size >= 4)
        {
            uint8_t type[4];
            if (r.read (type, 4) && std::memcmp (type, "INFO", 4) == 0)
            {
                uint64_t sub = body + 4;
                while (sub + 8 <= body + size)
                {
                    uint8_t sh[8];
                    if (! r.seek (sub) || ! r.read (sh, 8))
                        break;
                    const uint64_t subSize = le32 (sh + 4);
                    const auto text = cleanText (r.readString (std::min<uint64_t> (subSize, body + size - sub - 8)));
                    if (std::memcmp (sh, "INAM", 4) == 0)
                        out.metadata.title = text;
                    else if (std::memcmp (sh, "IART", 4) == 0)
                        out.metadata.artist = text;
                    else if (std::memcmp (sh, "ICMT", 4) == 0)
                        out.metadata.comment = text;
                    else if (std::memcmp (sh, "ICOP", 4) == 0)
                        out.metadata.copyright = text;
                    else if (std::memcmp (sh, "ISFT", 4) == 0)
                        out.metadata.software = text;
                    sub += 8 + subSize + (subSize & 1);
                }
            }
        }
        else if (std::memcmp (ch, "bext", 4) == 0 && size >= 288)
        {
            const auto description = cleanText (r.readString (256));
            const auto originator = cleanText (r.readString (32));
            if (out.metadata.comment.empty())
                out.metadata.comment = description;
            if (out.metadata.artist.empty())
                out.metadata.artist = originator;
        }

        if (size > r.size)
            break;
        pos = body + size + (size & 1);
    }

    if (! haveFormat || dataStart == 0)
        return std::nullopt;
    out.channels = channels;
    out.bitsPerSample = bits;
    if (! decodeFrames (r, dataStart, dataBytes, channels, bits, format, false, maxSeconds, out))
        return std::nullopt;
    return out;
}

std::optional<DecodedAudio> decodeAiff (Reader& r, double maxSeconds)
{
    uint8_t header[12];
    if (! r.read (header, 12))
        return std::nullopt;
    const bool aifc = std::memcmp (header + 8, "AIFC", 4) == 0;
    if (! aifc && std::memcmp (header + 8, "AIFF", 4) != 0)
        return std::nullopt;

    DecodedAudio out;
    int channels = 0;
    int bits = 0;
    uint32_t frames = 0;
    SampleFormat format = SampleFormat::pcmInt;
    bool bigEndian = true;
    uint64_t dataStart = 0;
    uint64_t dataBytes = 0;
    bool haveFormat = false;

    uint64_t pos = 12;
    while (pos + 8 <= r.size)
    {
        uint8_t ch[8];
        if (! r.seek (pos) || ! r.read (ch, 8))
            break;
        const uint64_t size = be32 (ch + 4);
        const uint64_t body = pos + 8;

        if (std::memcmp (ch, "COMM", 4) == 0 && size >= 18)
        {
            uint8_t comm[22] {};
            if (! r.read (comm, std::min<size_t> (22, (size_t) size)))
                return std::nullopt;
            channels = be16 (comm);
            frames = be32 (comm + 2);
            bits = be16 (comm + 6);
            out.sampleRate = extended80 (comm + 8);
            if (aifc && size >= 22)
            {
                if (std::memcmp (comm + 18, "sowt", 4) == 0)
                    bigEndian = false;
                else if (std::memcmp (comm + 18, "fl32", 4) == 0 || std::memcmp (comm + 18, "FL32", 4) == 0)
                    format = SampleFormat::float32;
                else if (std::memcmp (comm + 18, "fl64", 4) == 0 || std::memcmp (comm + 18, "FL64", 4) == 0)
                    format = SampleFormat::float64;
                else if (std::memcmp (comm + 18, "NONE", 4) != 0 && std::memcmp (comm + 18, "twos", 4) != 0)
                    return std::nullopt;
            }
            if (format == SampleFormat::pcmInt)
            {
                bits = ((bits + 7) / 8) * 8;
                if (bits < 8 || bits > 32)
                    return std::nullopt;
            }
            haveFormat = true;
        }
        else if (std::memcmp (ch, "SSND", 4) == 0 && size >= 8)
        {
            uint8_t ss[8];
            if (! r.read (ss, 8))
                return std::nullopt;
            dataStart = body + 8 + be32 (ss);
            dataBytes = size - 8;
        }
        else if (std::memcmp (ch, "NAME", 4) == 0)
        {
            out.metadata.title = cleanText (r.readString (size));
        }
        else if (std::memcmp (ch, "AUTH", 4) == 0)
        {
            out.metadata.artist = cleanText (r.readString (size));
        }
        else if (std::memcmp (ch, "(c) ", 4) == 0)
        {
            out.metadata.copyright = cleanText (r.readString (size));
        }
        else if (std::memcmp (ch, "ANNO", 4) == 0 && out.metadata.comment.empty())
        {
            out.metadata.comment = cleanText (r.readString (size));
        }

        if (size > r.size)
            break;
        pos = body + size + (size & 1);
    }

    if (! haveFormat || dataStart == 0)
        return std::nullopt;
    out.channels = channels;
    out.bitsPerSample = bits;
    const int bytesPerSample = format == SampleFormat::float64 ? 8 : format == SampleFormat::float32 ? 4 : bits / 8;
    dataBytes = std::min<uint64_t> (dataBytes, (uint64_t) frames * (uint64_t) channels * (uint64_t) bytesPerSample);
    if (! decodeFrames (r, dataStart, dataBytes, channels, bits, format, bigEndian, maxSeconds, out))
        return std::nullopt;
    return out;
}

void put32 (std::vector<uint8_t>& v, uint32_t x)
{
    for (int i = 0; i < 4; ++i)
        v.push_back ((uint8_t) (x >> (8 * i)));
}

void put16 (std::vector<uint8_t>& v, uint16_t x)
{
    v.push_back ((uint8_t) x);
    v.push_back ((uint8_t) (x >> 8));
}

void putTag (std::vector<uint8_t>& v, const char* tag)
{
    v.insert (v.end(), tag, tag + 4);
}
}

std::optional<DecodedAudio> decodeWavOrAiff (const fs::path& file, double maxSeconds)
{
    Reader r (file);
    if (! r.in || r.size < 12)
        return std::nullopt;
    char magic[4];
    if (! r.read (magic, 4) || ! r.seek (0))
        return std::nullopt;
    if (std::memcmp (magic, "RIFF", 4) == 0 || std::memcmp (magic, "RF64", 4) == 0)
        return decodeWav (r, maxSeconds);
    if (std::memcmp (magic, "FORM", 4) == 0)
        return decodeAiff (r, maxSeconds);
    return std::nullopt;
}

std::vector<uint8_t> encodeWav (const std::vector<float>& interleaved, const PcmWriteSpec& spec, const AudioMetadata& metadata)
{
    const int bytesPerSample = spec.bitsPerSample / 8;
    std::vector<uint8_t> data;
    data.reserve (interleaved.size() * (size_t) bytesPerSample);
    for (float x : interleaved)
    {
        if (spec.floatingPoint)
        {
            uint32_t u;
            std::memcpy (&u, &x, 4);
            put32 (data, u);
            continue;
        }
        const double clipped = std::max (-1.0, std::min (1.0, (double) x));
        const double scale = (double) (1LL << (spec.bitsPerSample - 1));
        const auto v = (int64_t) std::llround (std::min (clipped * scale, scale - 1.0));
        for (int i = 0; i < bytesPerSample; ++i)
            data.push_back ((uint8_t) ((uint64_t) v >> (8 * i)));
    }

    std::vector<uint8_t> info;
    const auto addInfo = [&info] (const char* tag, const std::string& text)
    {
        if (text.empty())
            return;
        putTag (info, tag);
        const auto size = (uint32_t) text.size() + 1;
        put32 (info, size);
        info.insert (info.end(), text.begin(), text.end());
        info.push_back (0);
        if (size & 1)
            info.push_back (0);
    };
    addInfo ("INAM", metadata.title);
    addInfo ("IART", metadata.artist);
    addInfo ("ICMT", metadata.comment);
    addInfo ("ICOP", metadata.copyright);
    addInfo ("ISFT", metadata.software);

    std::vector<uint8_t> out;
    putTag (out, "RIFF");
    put32 (out, 0);
    putTag (out, "WAVE");
    putTag (out, "fmt ");
    put32 (out, 16);
    put16 (out, spec.floatingPoint ? 3 : 1);
    put16 (out, (uint16_t) spec.channels);
    put32 (out, (uint32_t) spec.sampleRate);
    put32 (out, (uint32_t) (spec.sampleRate * spec.channels * bytesPerSample));
    put16 (out, (uint16_t) (spec.channels * bytesPerSample));
    put16 (out, (uint16_t) spec.bitsPerSample);
    if (! info.empty())
    {
        putTag (out, "LIST");
        put32 (out, (uint32_t) info.size() + 4);
        putTag (out, "INFO");
        out.insert (out.end(), info.begin(), info.end());
    }
    putTag (out, "data");
    put32 (out, (uint32_t) data.size());
    out.insert (out.end(), data.begin(), data.end());
    if (data.size() & 1)
        out.push_back (0);
    const auto riffSize = (uint32_t) out.size() - 8;
    for (int i = 0; i < 4; ++i)
        out[(size_t) (4 + i)] = (uint8_t) (riffSize >> (8 * i));
    return out;
}
}
