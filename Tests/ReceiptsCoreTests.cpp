#include "Core/AudioFile.h"
#include "Core/Export.h"
#include "Core/Fingerprint.h"
#include "Core/Instruments.h"
#include "Core/Library.h"
#include "Core/ProjectScan.h"
#include "Core/Sha256.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <random>
#include <string>
#include <vector>

using namespace receipts;

namespace
{
int failures = 0;

void check (bool condition, const std::string& message)
{
    std::printf ("  [%s] %s\n", condition ? "PASS" : "FAIL", message.c_str());
    if (! condition)
        ++failures;
}

fs::path fixtures()
{
    return pathFromUtf8 (RECEIPTS_FIXTURES);
}

fs::path freshTempDir (const std::string& name)
{
    static std::mt19937 rng ((unsigned) std::chrono::steady_clock::now().time_since_epoch().count());
    const auto dir = fs::temp_directory_path() / ("receipts-tests-" + name + "-" + std::to_string (rng()));
    fs::remove_all (dir);
    fs::create_directories (dir);
    return dir;
}

void writeBytes (const fs::path& file, const std::vector<uint8_t>& bytes)
{
    fs::create_directories (file.parent_path());
    std::ofstream out (file, std::ios::binary);
    out.write (reinterpret_cast<const char*> (bytes.data()), (std::streamsize) bytes.size());
}

Fingerprint fingerprintOf (const fs::path& file)
{
    const auto audio = decodeWavOrAiff (file, Library::analysisSeconds);
    return audio ? computeFingerprint (audio->mono, audio->sampleRate) : Fingerprint {};
}

const SheetRow* rowFor (const Sheet& sheet, const std::string& file)
{
    for (const auto& r : sheet.rows)
        if (r.file == file)
            return &r;
    return nullptr;
}

size_t countOf (const std::string& haystack, const std::string& needle)
{
    size_t n = 0;
    for (size_t at = haystack.find (needle); at != std::string::npos; at = haystack.find (needle, at + 1))
        ++n;
    return n;
}

void testSha256()
{
    std::printf ("SHA-256:\n");
    check (Sha256::ofString ("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "empty input");
    check (Sha256::ofString ("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "abc");
    check (Sha256::ofString (std::string (1000, 'a')) == "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3",
           "a thousand bytes over several blocks");
    const auto kick = fixtures() / "library" / "Acme Drums" / "Kick 01.wav";
    const auto copy = fixtures() / "projects" / "Demo Song Project" / "Samples" / "Imported" / "Kick 01.wav";
    check (Sha256::ofFile (kick) == Sha256::ofFile (copy), "a byte-for-byte copy has the same hash");
    check (! Sha256::ofFile (fixtures() / "nope.wav"), "a missing file has no hash");
}

void testAudioFiles()
{
    std::printf ("Audio files:\n");
    std::vector<float> stereo;
    for (int i = 0; i < 4410; ++i)
    {
        const float x = 0.5f * std::sin (2.0f * 3.14159265f * 440.0f * (float) i / 44100.0f);
        stereo.push_back (x);
        stereo.push_back (-x);
    }
    AudioMetadata meta;
    meta.title = "Tone";
    meta.artist = "Tester";
    for (int bits : { 16, 24, 32 })
    {
        PcmWriteSpec spec { 44100.0, 2, bits, false };
        const auto dir = freshTempDir ("wav");
        writeBytes (dir / "tone.wav", encodeWav (stereo, spec, meta));
        const auto decoded = decodeWavOrAiff (dir / "tone.wav", 0.0);
        check (decoded && decoded->channels == 2 && decoded->bitsPerSample == bits && decoded->mono.size() == 4410
                   && std::abs (decoded->durationSeconds - 0.1) < 1.0e-6,
               std::to_string (bits) + "-bit WAV decodes with its format and length");
        check (decoded && std::abs (decoded->mono[100]) < 1.0e-3f, "stereo is mixed to mono");
        check (decoded && decoded->metadata.title == "Tone" && decoded->metadata.artist == "Tester", "LIST INFO metadata is read");
        fs::remove_all (dir);
    }
    {
        PcmWriteSpec spec { 48000.0, 1, 32, true };
        std::vector<float> mono (480, 0.25f);
        const auto dir = freshTempDir ("float");
        writeBytes (dir / "f.wav", encodeWav (mono, spec));
        const auto decoded = decodeWavOrAiff (dir / "f.wav", 0.005);
        check (decoded && decoded->sampleRate == 48000.0 && decoded->mono.size() == 240 && std::abs (decoded->mono[10] - 0.25f) < 1.0e-6f,
               "float WAV decodes, and only up to the requested length");
        fs::remove_all (dir);
    }
    const auto aiff = decodeWavOrAiff (fixtures() / "library" / "Nova Sounds - Night Loops" / "Pad Loop 90.aif", 0.0);
    check (aiff && aiff->sampleRate == 44100.0 && aiff->bitsPerSample == 24 && std::abs (aiff->durationSeconds - 1.5) < 1.0e-3,
           "24-bit AIFF decodes with its rate and length");
    check (aiff && aiff->metadata.title == "Pad Loop 90", "AIFF NAME chunk is read");
    const auto kick = decodeWavOrAiff (fixtures() / "library" / "Acme Drums" / "Kick 01.wav", 0.0);
    check (kick && kick->metadata.artist == "Acme Audio" && kick->metadata.copyright == "(c) Acme Audio", "embedded artist and copyright");
    check (! decodeWavOrAiff (fixtures() / "library" / "Acme Drums" / "Licence.txt", 0.0), "a text file is not audio");
}

void testFingerprint()
{
    std::printf ("Fingerprint:\n");
    const auto lib = fixtures() / "library";
    const auto proj = fixtures() / "projects" / "Demo Song Project" / "Samples";
    const std::map<std::string, fs::path> files {
        { "kick", lib / "Acme Drums" / "Kick 01.wav" },
        { "snare", lib / "Acme Drums" / "Snare 01.wav" },
        { "hat", lib / "Acme Drums" / "Hats" / "Hat Closed.wav" },
        { "pad", lib / "Nova Sounds - Night Loops" / "Pad Loop 90.aif" },
        { "tom", lib / "Loose Hit.wav" },
        { "vox", proj / "Recorded" / "Vox Take 1.wav" },
    };
    std::map<std::string, Fingerprint> fps;
    for (const auto& [name, file] : files)
        fps[name] = fingerprintOf (file);
    check (! fps["hat"].empty() && fps["hat"].frames() >= 3, "a 150 ms hat still gets a fingerprint");

    const auto reexport = fingerprintOf (proj / "Processed" / "Consolidate" / "Snare re-export.wav");
    const float d = fingerprintDistance (fps["snare"], reexport);
    std::printf ("    snare vs its 48 kHz / 24-bit / -3 dB re-export: %.2f dB\n", (double) d);
    check (fingerprintsMatch (fps["snare"], reexport), "a resampled, quieter, re-padded copy matches");

    float closest = 1.0e9f;
    bool anyFalse = false;
    for (const auto& [a, fa] : fps)
        for (const auto& [b, fb] : fps)
            if (a < b)
            {
                const float dist = fingerprintDistance (fa, fb);
                closest = std::min (closest, dist);
                anyFalse = anyFalse || fingerprintsMatch (fa, fb);
            }
    for (const auto& [name, fp] : fps)
        if (name != "snare")
            anyFalse = anyFalse || fingerprintsMatch (fp, reexport);
    std::printf ("    closest pair of different sounds: %.2f dB\n", (double) closest);
    check (! anyFalse, "no two different sounds match");

    auto kickAudio = decodeWavOrAiff (files.at ("kick"), 0.0);
    for (auto& x : kickAudio->mono)
        x *= 0.25f;
    std::vector<float> padded (2205, 0.0f);
    padded.insert (padded.end(), kickAudio->mono.begin(), kickAudio->mono.end());
    padded.resize (padded.size() + 8000, 0.0f);
    check (fingerprintsMatch (fps["kick"], computeFingerprint (padded, 44100.0)), "gain and added silence don't change the match");

    std::vector<float> trimmed (kickAudio->mono.begin(), kickAudio->mono.begin() + (long) (kickAudio->mono.size() * 85 / 100));
    check (fingerprintsMatch (fps["kick"], computeFingerprint (trimmed, 44100.0)), "a copy with its tail trimmed still matches");

    std::vector<float> pitched;
    for (size_t i = 0; i * 5 / 4 < kickAudio->mono.size(); ++i)
        pitched.push_back (kickAudio->mono[i * 5 / 4]);
    check (! fingerprintsMatch (fps["kick"], computeFingerprint (pitched, 44100.0)), "a pitched-up kick is a different sound");

    const auto blob = serialiseFingerprint (fps["pad"]);
    const auto back = deserialiseFingerprint (blob.data(), blob.size());
    check (back && back->cells == fps["pad"].cells && back->activeSeconds == fps["pad"].activeSeconds, "fingerprints round-trip");
    check (! deserialiseFingerprint (blob.data(), 3), "a truncated blob is rejected");
    check (computeFingerprint (std::vector<float> (1000, 0.0f), 44100.0).empty(), "silence has no fingerprint");
}

void testTextHelpers()
{
    std::printf ("Packs and licences:\n");
    check (guessVendorFromFolder ("Nova Sounds - Night Loops") == "Nova Sounds", "vendor from \"Vendor - Pack\"");
    check (guessVendorFromFolder ("Acme Drums").empty(), "no vendor without a separator");
    check (isLicenceFile ("x/License.txt") && isLicenceFile ("x/EULA.html") && isLicenceFile ("x/Terms of Use.pdf"),
           "licence files are recognised by name and type");
    check (! isLicenceFile ("x/Readme.txt") && ! isLicenceFile ("x/licence.doc"), "other files are not");
    const auto rf = guessLicenceFromText ("All samples are royalty-free.");
    check (rf && rf->second == Status::royaltyFree, "royalty-free text");
    const auto nc = guessLicenceFromText ("Vocals must be cleared before release; clearance required.");
    check (nc && nc->second == Status::needsClearance, "clearance text");
    check (! guessLicenceFromText ("Thanks for buying!"), "no guess without words to go on");
    check (statusFromName ("Needs Clearance") == Status::needsClearance && ! statusFromName ("maybe"), "status names");
    check (decodeXmlEntities ("A &amp; B &#233; &#x41;") == "A & B \xC3\xA9 A", "XML entities");
}

void testInstruments()
{
    std::printf ("Instruments:\n");
    check (parseNoteName ("C1") && parseNoteName ("C1")->midi == 24 && parseNoteName ("C4")->midi == 60, "note names, C4 = 60");
    check (parseNoteName ("f#3") && parseNoteName ("f#3")->text == "F#3", "sharps, any case");
    check (parseNoteName ("Bb-1") && parseNoteName ("Bb-1")->midi == 10, "flats and negative octaves");
    check (parseNoteName ("G\xe2\x99\xaf" "2") && parseNoteName ("G\xe2\x99\xaf" "2")->text == "G#2", "the sharp sign");
    check (! parseNoteName ("H2") && ! parseNoteName ("C") && ! parseNoteName ("C10") && ! parseNoteName ("Cb")
               && ! parseNoteName ("Kick") && ! parseNoteName ("01"),
           "anything else is not a note");

    const auto zone = instrumentZone ("Lib/Grand Piano/Grand Piano C#3 v2 rr1.wav");
    check (zone && zone->instrument == "Grand Piano" && zone->note.text == "C#3", "the note, velocity and round robin leave the name");
    const auto dashed = instrumentZone ("Lib/Keys/Rhodes_A-1_mf_127.wav");
    check (dashed && dashed->instrument == "Rhodes" && dashed->note.text == "A-1", "underscores, a negative octave, dynamics, a velocity");
    const auto glued = instrumentZone ("Lib/Bass/SubBassE1v3.aif");
    check (glued && glued->instrument == "SubBass" && glued->note.text == "E1", "a note glued to the name and the layer");
    const auto bare = instrumentZone ("Lib/Celesta/C5.wav");
    check (bare && bare->instrument == "Celesta", "a file named only by its note takes its folder's name");
    const auto layered = instrumentZone ("Lib/Piano/pp/Piano C1.wav");
    check (layered && layered->instrument == "Piano"
               && layered->key == instrumentZone ("Lib/Piano/ff/Piano D1.wav")->key,
           "velocity-layer folders belong to the same instrument");
    check (instrumentZone ("Lib/V8 Bass C1.wav")->instrument == "V8 Bass", "a short token before the note stays in the name");
    check (! instrumentZone ("Lib/Acme/Kick 01.wav") && ! instrumentZone ("Lib/Acme/Snare.wav"), "names without a note are not zones");

    const std::vector<fs::path> files {
        "Lib/Acme/Kick 01.wav",       "Lib/Piano/Piano C2.wav", "Lib/Piano/Piano C1 v1.wav", "Lib/Piano/Piano C1 v2.wav",
        "Lib/Acme/Snare 01.wav",      "Lib/Piano/Piano G1.wav", "Lib/Bass/Bass A1.wav",      "Lib/Strings/Strings C3 Sus.wav",
        "Lib/Strings/Strings D3 Sus.wav", "Lib/Strings/Strings C3 Stacc.wav",
    };
    const auto entries = groupInstruments (files);
    check (entries.size() == 6, "ten files make six lines");
    check (! entries[0].isInstrument() && entries[0].members == std::vector<size_t> { 0 }, "a one-shot stays a single file, in place");
    const auto& piano = entries[1];
    check (piano.isInstrument() && piano.instrument == "Piano" && piano.members.size() == 4, "the piano is one instrument of four files");
    check (piano.members == std::vector<size_t> { 2, 3, 5, 1 }, "its files are sorted by note");
    check (piano.noteCount == 3 && piano.range() == "C1\xe2\x80\x93" "C2", "with its note count and range");
    check (! entries[3].isInstrument() && entries[3].members == std::vector<size_t> { 6 }, "a single note is not an instrument");
    check (entries[4].isInstrument() && entries[4].instrument == "Strings Sus" && entries[4].members.size() == 2,
           "articulations are separate instruments");
    check (! entries[5].isInstrument() && entries[5].members == std::vector<size_t> { 9 }, "and one with a single note stays a file");
    check (groupInstruments ({}).empty(), "nothing in, nothing out");

    std::vector<fs::path> big;
    const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    for (int i = 0; i < 20000; ++i)
        big.push_back ("Lib/Huge/Huge " + std::string (names[i % 12]) + std::to_string ((i / 12) % 8) + " rr" + std::to_string (i) + ".wav");
    const auto started = std::chrono::steady_clock::now();
    const auto huge = groupInstruments (big);
    const auto seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - started).count();
    std::printf ("    (20000 zones grouped in %.3f s)\n", seconds);
    check (huge.size() == 1 && huge[0].members.size() == 20000 && huge[0].noteCount == 96 && huge[0].range() == "C0\xe2\x80\x93" "B7",
           "a 20000-file instrument is one line with its 96 notes");
}

void testAbleton()
{
    std::printf ("Ableton Live sets:\n");
    const auto als = fixtures() / "projects" / "Demo Song Project" / "Demo Song.als";
    check (detectProjectKind (als) == ProjectKind::ableton && isProjectFile (als), "a .als is a Live set");
    const auto scan = scanProject (als);
    check (scan.ok() && scan.kind == ProjectKind::ableton, "the gzipped set parses");
    check (scan.references.size() == 4, "four audio files: duplicates merged, the device preset skipped");
    std::map<std::string, const ProjectReference*> byName;
    for (const auto& r : scan.references)
        byName[fileNameUtf8 (r.path)] = &r;
    check (byName.count ("Kick 01.wav") && byName["Kick 01.wav"]->exists, "Live 12 reference found through its relative path");
    check (byName.count ("Vox Take 1.wav") && byName["Vox Take 1.wav"]->exists, "Live 10 reference built from its path elements");
    check (byName.count ("Gone & Lost.wav") && ! byName["Gone & Lost.wav"]->exists, "a missing file is listed as missing");

    const auto bad = parseAbletonXml ("<html/>", {});
    check (! bad.ok(), "other XML is refused");
    check (! gunzip ({ 1, 2, 3 }), "garbage doesn't gunzip");
}

std::vector<uint8_t> makeFlp (const std::vector<std::string>& paths)
{
    std::vector<uint8_t> events;
    const auto text = [&events] (uint8_t id, const std::vector<uint8_t>& data)
    {
        events.push_back (id);
        size_t n = data.size();
        do
        {
            uint8_t b = n & 0x7F;
            n >>= 7;
            if (n)
                b |= 0x80;
            events.push_back (b);
        } while (n);
        events.insert (events.end(), data.begin(), data.end());
    };
    const std::string version = "21.2.3.4004";
    text (199, std::vector<uint8_t> (version.begin(), version.end()));
    events.push_back (66);
    events.push_back (140);
    events.push_back (0);
    for (const auto& p : paths)
    {
        events.push_back (64);
        events.push_back (0);
        events.push_back (0);
        std::vector<uint8_t> utf16;
        for (auto cp : utf8ToCodePoints (p))
        {
            utf16.push_back ((uint8_t) (cp & 0xFF));
            utf16.push_back ((uint8_t) (cp >> 8));
        }
        utf16.push_back (0);
        utf16.push_back (0);
        text (196, utf16);
        events.push_back (128 + 20);
        for (int i = 0; i < 4; ++i)
            events.push_back (0);
    }
    std::vector<uint8_t> out { 'F', 'L', 'h', 'd', 6, 0, 0, 0, 0, 0, 4, 0, 96, 0, 'F', 'L', 'd', 't' };
    for (int i = 0; i < 4; ++i)
        out.push_back ((uint8_t) (events.size() >> (8 * i)));
    out.insert (out.end(), events.begin(), events.end());
    return out;
}

void testFlStudio()
{
    std::printf ("FL Studio projects:\n");
    const auto dir = freshTempDir ("flp");
    const auto userData = dir / "FL User";
    fs::create_directories (userData / "Packs");
    fs::copy_file (fixtures() / "library" / "Loose Hit.wav", userData / "Packs" / "Loose Hit.wav");
    const auto vox = fixtures() / "projects" / "Demo Song Project" / "Samples" / "Recorded" / "Vox Take 1.wav";
    writeBytes (dir / "Beat.flp", makeFlp ({ pathToUtf8 (vox), "%FLStudioUserData%\\Packs\\Loose Hit.wav", "C:\\Gone\\missing.wav",
                                            "C:\\Plugins\\Synth.dll" }));
    ProjectParseOptions options;
    options.flUserData = userData;
    const auto scan = scanProject (dir / "Beat.flp", options);
    check (scan.ok() && scan.kind == ProjectKind::flStudio, "the project parses");
    check (scan.references.size() == 3, "three audio paths, the plug-in skipped");
    check (scan.references.size() == 3 && scan.references[0].exists && scan.references[0].path == vox, "an absolute sample path");
    check (scan.references.size() == 3 && scan.references[1].exists, "%FLStudioUserData% is resolved");
    check (scan.references.size() == 3 && ! scan.references[2].exists && scan.references[2].ref == "C:\\Gone\\missing.wav",
           "a missing file keeps the path FL stored");
    const auto bad = parseFlStudio ({ 'R', 'I', 'F', 'F' }, dir, options);
    check (! bad.ok(), "other files are refused");
    fs::remove_all (dir);
}

void testLogicAndProTools()
{
    std::printf ("Logic Pro and Pro Tools:\n");
    const auto dir = freshTempDir ("logic");
    const auto pkg = dir / "Song.logicx";
    fs::create_directories (pkg / "Media" / "Audio Files");
    fs::copy_file (fixtures() / "library" / "Acme Drums" / "Kick 01.wav", pkg / "Media" / "Audio Files" / "Kick 01.wav");
    const auto snare = fixtures() / "library" / "Acme Drums" / "Snare 01.wav";
    const auto pad = fixtures() / "library" / "Nova Sounds - Night Loops" / "Pad Loop 90.aif";
    std::vector<uint8_t> data { 0, 1, 2, 3 };
    const auto s1 = "file://" + pathToUtf8 (snare);
    std::string encoded;
    for (char c : s1)
        encoded += c == ' ' ? std::string ("%20") : std::string (1, c);
    data.insert (data.end(), encoded.begin(), encoded.end());
    data.push_back (0);
    for (auto cp : utf8ToCodePoints (pathToUtf8 (pad)))
    {
        data.push_back ((uint8_t) cp);
        data.push_back ((uint8_t) (cp >> 8));
    }
    data.push_back (0);
    data.push_back (0);
    const std::string ghost = "/nowhere/ghost.wav";
    data.insert (data.end(), ghost.begin(), ghost.end());
    writeBytes (pkg / "Alternatives" / "000" / "ProjectData", data);

    const auto found = findAudioPathsInBinary (data);
    check (found.size() == 3, "three paths found in the project data");
    const std::string windows = "xx C:\\Samples\\Kick 1.wav\x01" "file:///D:/Loops/Pad%20One.aif\x01" "ab:no.wav";
    const auto drives = findAudioPathsInBinary (std::vector<uint8_t> (windows.begin(), windows.end()));
    check (drives.size() == 2 && drives[0] == "C:\\Samples\\Kick 1.wav" && drives[1] == "D:/Loops/Pad One.aif",
           "Windows drive paths are found too");
    const auto scan = scanProject (pkg);
    check (scan.ok() && scan.kind == ProjectKind::logic, "the package is a Logic project");
    check (scan.references.size() == 3, "the copied audio, plus the two paths that exist");
    check (! scan.warnings.empty(), "the sheet says Logic's list is a best effort");

    const auto session = dir / "Session";
    fs::create_directories (session / "Audio Files");
    writeBytes (session / "Session.ptx", { 0x03, 0x30, 0x10 });
    fs::copy_file (snare, session / "Audio Files" / "Snare_01.wav");
    fs::copy_file (fixtures() / "library" / "Acme Drums" / "Licence.txt", session / "Audio Files" / "notes.txt");
    const auto pt = scanProject (session / "Session.ptx");
    check (pt.ok() && pt.kind == ProjectKind::proTools && pt.references.size() == 1 && pt.references[0].ref == "Audio Files/Snare_01.wav",
           "a Pro Tools session lists its Audio Files folder");

    const auto folder = scanProject (fixtures() / "library");
    check (folder.kind == ProjectKind::folder && folder.references.size() == 5, "a folder lists every audio file in it");
    const auto files = scanFiles ({ snare, fixtures() / "library" / "Acme Drums" / "Licence.txt" });
    check (files.references.size() == 1, "dropped files keep only audio");
    fs::remove_all (dir);
}

void testLibraryAndMatching()
{
    std::printf ("Library index and matching:\n");
    const auto dir = freshTempDir ("library");
    const auto lib = dir / "Samples";
    fs::copy (fixtures() / "library", lib, fs::copy_options::recursive);
    const auto dbFile = dir / "receipts.sqlite";

    WavAiffDecoder decoder;
    Sheet sheet;
    int64_t acmeId = 0;
    int64_t kickId = 0;
    const auto als = fixtures() / "projects" / "Demo Song Project" / "Demo Song.als";
    const auto key = pathToUtf8 (als);
    {
        Library library (dbFile);
        check (library.addRoot (lib) && ! library.addRoot (dir / "nope"), "a folder becomes a root; a missing one doesn't");
        check (library.roots().size() == 1, "one root");

        size_t lastTotal = 0;
        const auto stats = library.scan (decoder, [&] (const ScanProgress& p) { lastTotal = p.total; });
        check (stats.found == 5 && stats.analysed == 5 && stats.failed == 0 && lastTotal == 5, "the first scan analyses every file");
        check (stats.licenceFiles == 2, "both licence files are picked up");

        const auto packs = library.packs();
        check (packs.size() == 3, "three packs: two folders and the loose files at the root");
        std::map<std::string, PackRecord> byName;
        for (const auto& p : packs)
            byName[p.name] = p;
        const auto& acme = byName["Acme Drums"];
        acmeId = acme.id;
        check (acme.sampleCount == 3, "a pack holds everything under its folder, subfolders too");
        check (endsWith (acme.info.licenceFile, "Licence.txt") && acme.licenceFiles.size() == 1, "the pack links its licence file");
        check (acme.info.status == Status::royaltyFree && acme.info.licenceType == "Royalty-free", "the licence text sets the type and status");
        const auto& nova = byName["Nova Sounds - Night Loops"];
        check (nova.info.vendor == "Nova Sounds" && nova.info.status == Status::royaltyFree && endsWith (nova.info.licenceFile, "EULA.html"),
               "vendor from the folder name, licence from the HTML EULA");
        check (byName.count ("Samples") == 1 && byName["Samples"].sampleCount == 1, "loose files form a pack named after the root");

        for (const auto& s : library.samplesInPack (acmeId))
            if (endsWith (s.path, "Kick 01.wav"))
                kickId = s.id;
        const auto kick = library.sample (kickId);
        check (kick && kick->info.vendor == "Acme Audio" && kick->metadata.copyright == "(c) Acme Audio",
               "embedded metadata fills the vendor");

        const auto again = library.scan (decoder);
        check (again.analysed == 0 && again.unchanged == 5, "a rescan skips unchanged files");

        sheet = library.scanAndMatchProject (key, scanProject (als), decoder);
    }

    check (sheet.rows.size() == 4 && sheet.daw == "Ableton Live" && sheet.projectName == "Demo Song", "the sheet lists the set's four files");
    const auto* kick = rowFor (sheet, "Kick 01.wav");
    const auto* snare = rowFor (sheet, "Snare re-export.wav");
    const auto* vox = rowFor (sheet, "Vox Take 1.wav");
    const auto* gone = rowFor (sheet, "Gone & Lost.wav");
    check (kick && kick->match == MatchKind::hash && kick->pack == "Acme Drums" && kick->info.status == Status::royaltyFree,
           "the copied kick matches by hash and takes its pack's licence");
    check (snare && snare->match == MatchKind::fingerprint && snare->pack == "Acme Drums",
           "the renamed, resampled snare matches by fingerprint");
    check (vox && vox->match == MatchKind::unknownSource && vox->info.status == Status::unknown, "the vocal is flagged unknown source");
    check (gone && ! gone->exists && gone->match == MatchKind::unknownSource, "the missing file is listed and unknown");
    check (sheet.summary.total == 4 && sheet.summary.unknown == 2 && sheet.summary.royaltyFree == 2 && sheet.summary.unknownSource == 2,
           "summary counts");
    check (sheet.summary.text() == "2 unknown, 2 royalty-free", "summary text");

    {
        Library library (dbFile);
        const auto stored = library.sheet (key);
        check (stored && stored->rows.size() == 4, "the sheet is still there after reopening the database");

        library.setPackField (acmeId, Field::licenceType, "Acme EULA v2");
        library.setSampleField (kickId, Field::notes, "Layered under the 808");
        auto s = *library.sheet (key);
        check (rowFor (s, "Kick 01.wav")->info.licenceType == "Acme EULA v2" && rowFor (s, "Snare re-export.wav")->info.licenceType == "Acme EULA v2",
               "a pack edit applies to every sample in the pack");
        check (rowFor (s, "Kick 01.wav")->info.notes == "Layered under the 808" && rowFor (s, "Snare re-export.wav")->info.notes.empty(),
               "a sample edit stays with that sample");

        library.setSampleField (kickId, Field::status, "needs clearance");
        library.setPackField (acmeId, Field::status, "cleared");
        s = *library.sheet (key);
        check (rowFor (s, "Kick 01.wav")->info.status == Status::cleared, "a later pack edit replaces the sample's own value");
        check (library.pack (acmeId)->info.status == Status::cleared, "the pack keeps the value for new samples");

        library.setPackField (acmeId, Field::name, "Acme Drum Kit");
        check (library.pack (acmeId)->name == "Acme Drum Kit", "a pack can be renamed");

        const auto voxId = rowFor (s, "Vox Take 1.wav")->projectFileId;
        library.setProjectFileField (voxId, Field::source, "Recorded it myself");
        library.setProjectFileField (voxId, Field::status, "cleared");
        s = library.scanAndMatchProject (key, scanProject (als), decoder);
        const auto* voxRow = rowFor (s, "Vox Take 1.wav");
        check (voxRow && voxRow->info.source == "Recorded it myself" && voxRow->info.status == Status::cleared,
               "an unknown file's own fields survive a rescan");

        library.addFilesToProject (key, { lib / "Loose Hit.wav" }, decoder);
        s = *library.sheet (key);
        check (s.rows.size() == 5 && rowFor (s, "Loose Hit.wav") && rowFor (s, "Loose Hit.wav")->added
                   && rowFor (s, "Loose Hit.wav")->match == MatchKind::hash,
               "a dropped file joins the sheet and is matched");
        s = library.scanAndMatchProject (key, scanProject (als), decoder);
        check (s.rows.size() == 5, "dropped files stay through a rescan");
        library.removeProjectFile (rowFor (s, "Loose Hit.wav")->projectFileId);
        check (library.sheet (key)->rows.size() == 4, "and can be taken off again");

        std::vector<float> tone;
        for (int i = 0; i < 22050; ++i)
            tone.push_back (0.3f * std::sin (0.07f * (float) i));
        writeBytes (lib / "Acme Drums" / "Kick 01.wav", encodeWav (tone, { 44100.0, 1, 16, false }));
        fs::remove (lib / "Loose Hit.wav");
        const auto rescan = library.scan (decoder);
        check (rescan.analysed == 1 && rescan.unchanged == 3 && rescan.removed == 1, "changed files are re-analysed and deleted ones removed");
        check (library.packs().size() == 2, "an empty pack disappears");
        s = library.scanAndMatchProject (key, scanProject (als), decoder);
        check (rowFor (s, "Kick 01.wav")->match == MatchKind::unknownSource, "a sample that changed in the library no longer matches");

        library.removeRoot (library.roots().front());
        check (library.packs().empty() && library.sampleCount() == 0, "removing a root removes its packs and samples");
        s = *library.sheet (key);
        check (rowFor (s, "Snare re-export.wav")->match == MatchKind::unknownSource, "and the sheet stops claiming matches");
    }
    fs::remove_all (dir);
}

void testExports()
{
    std::printf ("Exports:\n");
    Sheet sheet;
    sheet.projectName = "Demo, \"Final\"";
    sheet.projectPath = "/Music/Demo.als";
    sheet.daw = "Ableton Live";
    for (int i = 0; i < 120; ++i)
    {
        SheetRow r;
        r.file = "Sample " + std::to_string (i) + ".wav";
        r.pack = "=SUM(A1)";
        r.info.notes = i == 3 ? std::string ("Line one\nline two, with a comma and a very long note that has to wrap across the "
                                             "notes column several times before it is cut off with an ellipsis at the end")
                              : std::string();
        r.info.licenceFile = "/Libraries/Acme/Licence (2024).txt";
        r.info.status = (Status) (i % 4);
        r.match = i % 3 == 0 ? MatchKind::hash : MatchKind::unknownSource;
        r.path = "/Music/Samples/" + r.file;
        sheet.rows.push_back (r);
        ++sheet.summary.total;
    }
    sheet.summary.unknown = 30;

    const auto csv = exportCsv (sheet, "2 December 2026");
    check (startsWith (csv, "File,Pack,Vendor,Licence type,Licence file,Where from,Notes,Status,Match,Path\r\n"), "CSV header");
    check (contains (csv, ",'=SUM(A1),"), "cells that look like formulas are defused");
    check (contains (csv, "\"Demo, \"\"Final\"\"\""), "quotes and commas are escaped");
    check (contains (csv, "\"Line one\nline two"), "multi-line notes stay in one cell");
    check (endsWith (csv, csvField (disclaimer) + "\r\n"), "the CSV ends with the record-keeping notice");

    const auto pdf = exportPdf (sheet, "2 December 2026");
    check (startsWith (pdf, "%PDF-1.4") && endsWith (pdf, "%%EOF\n"), "a PDF");
    const auto pages = countOf (pdf, "/Type /Page ");
    check (pages >= 3, "120 rows span several pages");
    check (countOf (pdf, "(Receipts is a record-keeping tool, not legal clearance.") == pages, "every page has the notice in its footer");
    check (countOf (pdf, "/Subtype /Link") == 120, "every licence file is a link");

    const auto startxref = pdf.rfind ("startxref\n");
    const auto xref = (size_t) std::stoul (pdf.substr (startxref + 10));
    bool offsetsOk = startsWith (pdf.substr (xref), "xref\n0 ");
    const auto count = (size_t) std::stoul (pdf.substr (xref + 7));
    for (size_t i = 1; i < count && offsetsOk; ++i)
    {
        const auto entry = pdf.substr (xref + 7 + std::to_string (count).size() + 1 + 20 * i, 10);
        const auto offset = (size_t) std::stoul (entry);
        offsetsOk = startsWith (pdf.substr (offset), std::to_string (i) + " 0 obj");
    }
    check (offsetsOk, "the cross-reference table points at every object");
    check (contains (pdf, "(Licence sheet: Demo, \"Final\")"), "the title is the song's name");

    Sheet empty;
    empty.projectName = "Nothing";
    check (contains (exportPdf (empty, "today"), "No samples found"), "an empty sheet still exports");
    check (csvField ("plain") == "plain" && csvField (" padded ") == "\" padded \"", "plain fields are left alone");
}
}

int main()
{
    std::printf ("Receipts core tests\n===================\n");
    testSha256();
    testAudioFiles();
    testFingerprint();
    testTextHelpers();
    testInstruments();
    testAbleton();
    testFlStudio();
    testLogicAndProTools();
    testLibraryAndMatching();
    testExports();
    std::printf ("\n%s: %d failure(s)\n", failures == 0 ? "OK" : "FAILED", failures);
    return failures == 0 ? 0 : 1;
}
