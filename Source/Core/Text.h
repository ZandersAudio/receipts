#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace receipts
{
namespace fs = std::filesystem;

inline std::string toLower (std::string s)
{
    std::transform (s.begin(), s.end(), s.begin(), [] (unsigned char c) { return (char) std::tolower (c); });
    return s;
}

inline bool contains (std::string_view haystack, std::string_view needle)
{
    return haystack.find (needle) != std::string_view::npos;
}

inline bool startsWith (std::string_view s, std::string_view prefix)
{
    return s.size() >= prefix.size() && s.substr (0, prefix.size()) == prefix;
}

inline bool endsWith (std::string_view s, std::string_view suffix)
{
    return s.size() >= suffix.size() && s.substr (s.size() - suffix.size()) == suffix;
}

inline std::string trim (std::string_view s)
{
    const auto isSpace = [] (char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\0'; };
    size_t a = 0;
    size_t b = s.size();
    while (a < b && isSpace (s[a]))
        ++a;
    while (b > a && isSpace (s[b - 1]))
        --b;
    return std::string (s.substr (a, b - a));
}

inline fs::path pathFromUtf8 (const std::string& s)
{
    return fs::u8path (s);
}

inline fs::path pathFromStoredString (std::string stored)
{
#if ! defined(_WIN32)
    if (stored.size() < 2 || stored[1] != ':')
        std::replace (stored.begin(), stored.end(), '\\', '/');
#endif
    return fs::u8path (stored);
}

inline std::string pathToUtf8 (const fs::path& p)
{
    return p.u8string();
}

inline std::string fileNameUtf8 (const fs::path& p)
{
    return p.filename().u8string();
}

inline std::string extensionLower (const fs::path& p)
{
    auto ext = toLower (p.extension().u8string());
    if (! ext.empty() && ext.front() == '.')
        ext.erase (0, 1);
    return ext;
}

inline bool isAudioExtension (const std::string& extLower)
{
    static const std::array<const char*, 12> known { "wav", "wave", "aif", "aiff", "aifc", "flac",
                                                     "mp3", "ogg", "m4a", "caf", "bwf", "w64" };
    return std::any_of (known.begin(), known.end(), [&] (const char* e) { return extLower == e; });
}

inline bool isAudioFile (const fs::path& p)
{
    return isAudioExtension (extensionLower (p));
}

inline bool isLicenceFile (const fs::path& p)
{
    const auto ext = extensionLower (p);
    if (ext != "txt" && ext != "pdf" && ext != "html" && ext != "htm")
        return false;
    const auto name = toLower (p.stem().u8string());
    static const std::array<const char*, 8> words { "licen", "eula", "terms", "agreement", "copyright", "royalty",
                                                    "rights", "usage" };
    return std::any_of (words.begin(), words.end(), [&] (const char* w) { return contains (name, w); });
}

inline bool isHiddenName (const fs::path& p)
{
    const auto name = p.filename().u8string();
    return ! name.empty() && name.front() == '.';
}

inline std::string decodeUtf16Le (const uint8_t* data, size_t size)
{
    std::string out;
    out.reserve (size / 2);
    for (size_t i = 0; i + 1 < size; i += 2)
    {
        uint32_t c = (uint32_t) data[i] | ((uint32_t) data[i + 1] << 8);
        if (c >= 0xD800 && c <= 0xDBFF && i + 3 < size)
        {
            const uint32_t lo = (uint32_t) data[i + 2] | ((uint32_t) data[i + 3] << 8);
            if (lo >= 0xDC00 && lo <= 0xDFFF)
            {
                c = 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00);
                i += 2;
            }
        }
        if (c == 0)
            break;
        if (c < 0x80)
        {
            out += (char) c;
        }
        else if (c < 0x800)
        {
            out += (char) (0xC0 | (c >> 6));
            out += (char) (0x80 | (c & 0x3F));
        }
        else if (c < 0x10000)
        {
            out += (char) (0xE0 | (c >> 12));
            out += (char) (0x80 | ((c >> 6) & 0x3F));
            out += (char) (0x80 | (c & 0x3F));
        }
        else
        {
            out += (char) (0xF0 | (c >> 18));
            out += (char) (0x80 | ((c >> 12) & 0x3F));
            out += (char) (0x80 | ((c >> 6) & 0x3F));
            out += (char) (0x80 | (c & 0x3F));
        }
    }
    return out;
}

inline std::string latin1ToUtf8 (std::string_view s)
{
    std::string out;
    for (const char ch : s)
    {
        const auto c = static_cast<unsigned char> (ch);
        if (c == 0)
            break;
        if (c < 0x80)
        {
            out += (char) c;
        }
        else
        {
            out += (char) (0xC0 | (c >> 6));
            out += (char) (0x80 | (c & 0x3F));
        }
    }
    return out;
}

inline std::vector<uint32_t> utf8ToCodePoints (std::string_view s)
{
    std::vector<uint32_t> out;
    for (size_t i = 0; i < s.size();)
    {
        const auto c = (unsigned char) s[i];
        uint32_t cp = 0xFFFD;
        size_t len = 1;
        if (c < 0x80)
        {
            cp = c;
        }
        else if ((c >> 5) == 0x6 && i + 1 < s.size())
        {
            cp = ((c & 0x1Fu) << 6) | ((unsigned char) s[i + 1] & 0x3Fu);
            len = 2;
        }
        else if ((c >> 4) == 0xE && i + 2 < s.size())
        {
            cp = ((c & 0x0Fu) << 12) | (((unsigned char) s[i + 1] & 0x3Fu) << 6) | ((unsigned char) s[i + 2] & 0x3Fu);
            len = 3;
        }
        else if ((c >> 3) == 0x1E && i + 3 < s.size())
        {
            cp = ((c & 0x07u) << 18) | (((unsigned char) s[i + 1] & 0x3Fu) << 12)
               | (((unsigned char) s[i + 2] & 0x3Fu) << 6) | ((unsigned char) s[i + 3] & 0x3Fu);
            len = 4;
        }
        out.push_back (cp);
        i += len;
    }
    return out;
}
}
