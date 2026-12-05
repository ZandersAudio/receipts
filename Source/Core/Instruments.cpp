#include "Instruments.h"

#include <algorithm>
#include <map>
#include <set>
#include <unordered_map>

namespace receipts
{
namespace
{
constexpr std::string_view sharpSign = "\xe2\x99\xaf"; // U+266F
constexpr std::string_view flatSign = "\xe2\x99\xad";  // U+266D

bool isSeparator (char c)
{
    return c == ' ' || c == '_' || c == '-' || c == '.' || c == ',' || c == '(' || c == ')' || c == '[' || c == ']'
        || c == '{' || c == '}' || c == '+' || c == '&' || c == '\t';
}

bool isDigit (char c)
{
    return c >= '0' && c <= '9';
}

bool isLower (char c)
{
    return c >= 'a' && c <= 'z';
}

bool allDigits (std::string_view s)
{
    return ! s.empty() && std::all_of (s.begin(), s.end(), isDigit);
}

int semitoneOf (char letter)
{
    switch (letter)
    {
        case 'C': return 0;
        case 'D': return 2;
        case 'E': return 4;
        case 'F': return 5;
        case 'G': return 7;
        case 'A': return 9;
        case 'B': return 11;
        default:  return -1;
    }
}

// How long the note at the start of `s` is ("C#3v2" -> 3), or 0 when `s` doesn't start with one.
size_t notePrefixLength (std::string_view s)
{
    if (s.empty() || semitoneOf ((char) std::toupper ((unsigned char) s[0])) < 0)
        return 0;
    size_t i = 1;
    if (s.substr (i, sharpSign.size()) == sharpSign || s.substr (i, flatSign.size()) == flatSign)
        i += sharpSign.size();
    else if (i < s.size() && (s[i] == '#' || s[i] == 'b'))
        ++i;
    if (i < s.size() && s[i] == '-')
    {
        if (i + 1 < s.size() && (s[i + 1] == '1' || s[i + 1] == '2'))
            return i + 2 == s.size() || ! isDigit (s[i + 2]) ? i + 2 : 0;
        return 0;
    }
    if (i < s.size() && isDigit (s[i]) && (i + 1 == s.size() || ! isDigit (s[i + 1])))
        return i + 1;
    return 0;
}

// Velocity layers, round robins and dynamics: they tell zones of one instrument apart but are
// not part of its name. The short forms ("v2", "p", "f") are only taken as layers after the note,
// so a name such as "V8 Bass" keeps its "V8".
bool isLayerToken (const std::string& token, bool allowShortForms)
{
    const auto t = toLower (token);
    static const std::set<std::string> dynamics { "ppp", "pp", "mp", "mf", "ff", "fff" };
    if (dynamics.count (t) > 0 || (allowShortForms && (t == "p" || t == "f")))
        return true;
    for (const char* prefix : { "velocity", "velo", "vel", "roundrobin", "rrobin", "rr", "layer", "lyr", "dyn", "v" })
    {
        const std::string_view p (prefix);
        if (p.size() == 1 && ! allowShortForms)
            continue;
        if (startsWith (t, p))
        {
            const auto rest = std::string_view (t).substr (p.size());
            if (allDigits (rest) || (rest.empty() && p.size() > 1))
                return true;
        }
    }
    return false;
}

struct Token
{
    std::string text;
    char separatorBefore = ' ';
};

std::vector<Token> tokenise (std::string_view s)
{
    std::vector<Token> tokens;
    char separator = ' ';
    std::string current;
    for (char c : s)
    {
        if (isSeparator (c))
        {
            if (! current.empty())
                tokens.push_back ({ std::move (current), separator });
            current.clear();
            separator = c;
        }
        else
        {
            current += c;
        }
    }
    if (! current.empty())
        tokens.push_back ({ std::move (current), separator });

    // "C-1": the hyphen of a negative octave is not a separator.
    std::vector<Token> merged;
    for (size_t i = 0; i < tokens.size(); ++i)
    {
        auto& t = tokens[i];
        if (i + 1 < tokens.size() && tokens[i + 1].separatorBefore == '-' && (tokens[i + 1].text == "1" || tokens[i + 1].text == "2")
            && notePrefixLength (t.text + "-" + tokens[i + 1].text) == t.text.size() + 2)
        {
            merged.push_back ({ t.text + "-" + tokens[i + 1].text, t.separatorBefore });
            ++i;
            continue;
        }
        merged.push_back (std::move (t));
    }

    // Notes glued to a word or a layer: "PianoC3" -> "Piano" "C3", "C3v2" -> "C3" "v2".
    std::vector<Token> out;
    for (auto& t : merged)
    {
        const auto& s2 = t.text;
        const size_t n = notePrefixLength (s2);
        if (n > 0 && n < s2.size() && isLayerToken (s2.substr (n), true))
        {
            out.push_back ({ s2.substr (0, n), t.separatorBefore });
            out.push_back ({ s2.substr (n), ' ' });
            continue;
        }
        bool split = false;
        for (size_t at = 2; at < s2.size() && ! split; ++at)
        {
            if (! isLower (s2[at - 1]) || semitoneOf (s2[at]) < 0)
                continue;
            const size_t noteLength = notePrefixLength (std::string_view (s2).substr (at));
            if (noteLength == 0)
                continue;
            const auto layer = s2.substr (at + noteLength);
            if (layer.empty() || isLayerToken (layer, true))
            {
                out.push_back ({ s2.substr (0, at), t.separatorBefore });
                out.push_back ({ s2.substr (at, noteLength), ' ' });
                if (! layer.empty())
                    out.push_back ({ layer, ' ' });
                split = true;
            }
        }
        if (! split)
            out.push_back (std::move (t));
    }
    return out;
}

bool isLayerFolder (const fs::path& folder)
{
    const auto tokens = tokenise (fileNameUtf8 (folder));
    if (tokens.empty())
        return false;
    bool layer = false;
    for (const auto& t : tokens)
    {
        if (isLayerToken (t.text, true))
            layer = true;
        else if (! allDigits (t.text))
            return false;
    }
    return layer;
}
}

std::optional<NoteName> parseNoteName (std::string_view token)
{
    const size_t n = notePrefixLength (token);
    if (n == 0 || n != token.size())
        return std::nullopt;

    const char letter = (char) std::toupper ((unsigned char) token[0]);
    int semitone = semitoneOf (letter);
    std::string text (1, letter);
    size_t i = 1;
    if (token.substr (i, sharpSign.size()) == sharpSign)
    {
        ++semitone;
        text += '#';
        i += sharpSign.size();
    }
    else if (token.substr (i, flatSign.size()) == flatSign)
    {
        --semitone;
        text += 'b';
        i += flatSign.size();
    }
    else if (token[i] == '#' || token[i] == 'b')
    {
        semitone += token[i] == '#' ? 1 : -1;
        text += token[i];
        ++i;
    }
    const auto octaveText = std::string (token.substr (i));
    const int octave = std::stoi (octaveText);
    text += octaveText;
    return NoteName { (octave + 1) * 12 + semitone, text };
}

std::optional<Zone> instrumentZone (const fs::path& file)
{
    const auto stem = pathToUtf8 (file.stem());
    const auto tokens = tokenise (stem);

    std::optional<size_t> noteAt;
    std::optional<NoteName> note;
    for (size_t i = tokens.size(); i-- > 0;)
    {
        if (auto parsed = parseNoteName (tokens[i].text))
        {
            noteAt = i;
            note = std::move (parsed);
            break;
        }
    }
    if (! note)
        return std::nullopt;

    std::string name;
    for (size_t i = 0; i < tokens.size(); ++i)
    {
        const auto& t = tokens[i].text;
        if (i == *noteAt || isLayerToken (t, i > *noteAt) || (i > *noteAt && allDigits (t)))
            continue;
        name += (name.empty() ? "" : " ") + t;
    }

    auto folder = file.parent_path();
    while (! folder.empty() && folder.has_parent_path() && folder.parent_path() != folder && isLayerFolder (folder))
        folder = folder.parent_path();
    if (name.empty())
        name = folder.empty() ? std::string ("Instrument") : fileNameUtf8 (folder);
    if (name.empty())
        name = "Instrument";

    Zone zone;
    zone.instrument = name;
    zone.key = toLower (pathToUtf8 (folder)) + "\n" + toLower (name);
    zone.note = std::move (*note);
    return zone;
}

std::string ListEntry::range() const
{
    if (lowNote.empty() || lowNote == highNote)
        return lowNote;
    return lowNote + "\xe2\x80\x93" + highNote;
}

std::vector<ListEntry> groupInstruments (const std::vector<fs::path>& files)
{
    std::vector<std::optional<Zone>> zones;
    zones.reserve (files.size());
    std::unordered_map<std::string, std::vector<size_t>> buckets;
    for (size_t i = 0; i < files.size(); ++i)
    {
        zones.push_back (instrumentZone (files[i]));
        if (zones.back())
            buckets[zones.back()->key].push_back (i);
    }

    // Whether each bucket is an instrument (two or more notes), worked out once per bucket so a
    // large instrument costs one pass over its files, not one per file.
    std::unordered_map<std::string, bool> qualifies;
    for (const auto& [key, members] : buckets)
    {
        const int firstNote = zones[members.front()]->note.midi;
        qualifies[key] = std::any_of (members.begin(), members.end(), [&] (size_t i) { return zones[i]->note.midi != firstNote; });
    }

    std::vector<ListEntry> entries;
    std::set<std::string> emitted;
    for (size_t i = 0; i < files.size(); ++i)
    {
        const auto& zone = zones[i];
        if (zone)
        {
            if (qualifies[zone->key])
            {
                if (! emitted.insert (zone->key).second)
                    continue;
                const auto& members = buckets[zone->key];
                ListEntry entry;
                entry.instrument = zone->instrument;
                entry.key = zone->key;
                std::vector<std::pair<std::string, size_t>> byName;
                byName.reserve (members.size());
                for (auto m : members)
                    byName.emplace_back (toLower (fileNameUtf8 (files[m])), m);
                std::stable_sort (byName.begin(), byName.end(), [&] (const auto& a, const auto& b)
                {
                    if (zones[a.second]->note.midi != zones[b.second]->note.midi)
                        return zones[a.second]->note.midi < zones[b.second]->note.midi;
                    return a.first < b.first;
                });
                entry.members.reserve (byName.size());
                int lastNote = 0;
                for (const auto& [name, m] : byName)
                {
                    const int note = zones[m]->note.midi;
                    entry.noteCount += entry.members.empty() || note != lastNote ? 1 : 0;
                    lastNote = note;
                    entry.members.push_back (m);
                }
                entry.lowNote = zones[entry.members.front()]->note.text;
                entry.highNote = zones[entry.members.back()]->note.text;
                entries.push_back (std::move (entry));
                continue;
            }
        }
        ListEntry single;
        single.members = { i };
        entries.push_back (std::move (single));
    }
    return entries;
}
}
