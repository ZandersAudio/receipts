#pragma once

#include "Text.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace receipts
{
// A sampled instrument is stored as one file per note (and often per velocity layer and
// round robin): "Piano C1.wav", "Piano C#1.wav" ... "Piano C8.wav". Listing each file on its
// own buries the sheet, so these helpers recognise such files and group them as one instrument.

struct NoteName
{
    int midi = 0;     // for ordering only (C-1 = 0, C4 = 60)
    std::string text; // as written, with the letter upper-cased: "C#3", "Bb-1"
};

// "C1", "c#3", "Bb-1", "F♯2" -> a note; anything else -> nullopt. Octaves -2 to 9.
std::optional<NoteName> parseNoteName (std::string_view token);

// What a file's name says about it as one zone of a sampled instrument.
struct Zone
{
    std::string instrument; // the name without the note, velocity, round-robin and dynamics tokens
    std::string key;        // files with the same key belong to the same instrument
    NoteName note;
};

// nullopt when the file name has no note in it.
std::optional<Zone> instrumentZone (const fs::path& file);

// One line of a list: a single file, or an instrument made of several.
struct ListEntry
{
    std::vector<size_t> members; // indices into the input; an instrument's are sorted by note
    std::string instrument;      // empty for a single file
    std::string key;
    std::string lowNote;
    std::string highNote;
    int noteCount = 0;

    bool isInstrument() const noexcept { return ! instrument.empty(); }
    std::string range() const;   // "C1–C8", or "C3" for one note
};

// Groups files that are zones of the same instrument (same folder, same name apart from the
// note, at least two different notes). Everything else stays a single entry. Entries keep the
// input's order: an instrument sits where its first file was.
std::vector<ListEntry> groupInstruments (const std::vector<fs::path>& files);
}
