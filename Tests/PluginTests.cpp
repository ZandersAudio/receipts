#include <juce_audio_utils/juce_audio_utils.h>

#include "Core/Export.h"
#include "PluginEditor.h"
#include "PluginProcessor.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>

namespace
{
int failures = 0;

void check (bool condition, const std::string& message)
{
    std::printf ("  [%s] %s\n", condition ? "PASS" : "FAIL", message.c_str());
    if (! condition)
        ++failures;
}

void useDatabase (const juce::File& file)
{
#if JUCE_WINDOWS
    _putenv_s ("RECEIPTS_DATABASE", file.getFullPathName().toRawUTF8());
#else
    setenv ("RECEIPTS_DATABASE", file.getFullPathName().toRawUTF8(), 1);
#endif
}

juce::File fixtures()
{
    return juce::File (juce::String::fromUTF8 (RECEIPTS_FIXTURES));
}

juce::File demoProject()
{
    return fixtures().getChildFile ("projects").getChildFile ("Demo Song Project").getChildFile ("Demo Song.als");
}

void pumpMessages (int milliseconds)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil (milliseconds);
}

bool pumpUntil (const std::function<bool()>& done, int timeoutMs = 20000)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    while (juce::Time::getMillisecondCounter() < end)
    {
        if (done())
            return true;
        pumpMessages (20);
    }
    return done();
}

juce::Image render (juce::Component& c)
{
    juce::Image image (juce::Image::ARGB, c.getWidth(), c.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g (image);
    c.paintEntireComponent (g, true);
    return image;
}

void save (const juce::Image& image, const juce::String& name)
{
    const auto dir = juce::SystemStats::getEnvironmentVariable ("RECEIPTS_RENDER_DIR", {});
    if (dir.isEmpty())
        return;
    const auto file = juce::File (dir).getChildFile (name.replaceCharacter (' ', '-') + ".png");
    file.deleteFile();
    juce::FileOutputStream out (file);
    juce::PNGImageFormat().writeImageToStream (image, out);
}

bool hasDetail (const juce::Image& image)
{
    const auto reference = image.getPixelAt (0, 0);
    int differing = 0;
    for (int y = 0; y < image.getHeight(); y += 4)
        for (int x = 0; x < image.getWidth(); x += 4)
            if (image.getPixelAt (x, y) != reference)
                ++differing;
    return differing > 100;
}

float brightness (const juce::Image& image)
{
    double sum = 0.0;
    int n = 0;
    for (int y = 0; y < image.getHeight(); y += 8)
        for (int x = 0; x < image.getWidth(); x += 8, ++n)
            sum += image.getPixelAt (x, y).getPerceivedBrightness();
    return (float) (sum / juce::jmax (1, n));
}

const receipts::SheetRow* findRow (const receipts::Sheet& sheet, const std::string& file)
{
    for (const auto& row : sheet.rows)
        if (row.file == file)
            return &row;
    return nullptr;
}

int rowIndex (const receipts::Sheet& sheet, const std::string& file)
{
    for (size_t i = 0; i < sheet.rows.size(); ++i)
        if (sheet.rows[i].file == file)
            return (int) i;
    return -1;
}

bool idle (ReceiptsAudioProcessor& p)
{
    return ! p.getSession().isScanning() && ! p.getSession().getStore().isScanningLibrary() && ! p.getSession().getStore().isBusy();
}

template <typename Sample>
bool passesThroughExactly (ReceiptsAudioProcessor& p, int channels)
{
    juce::AudioBuffer<Sample> buffer (channels, 256);
    juce::AudioBuffer<Sample> input (channels, 256);
    juce::Random random { 7 };
    for (int ch = 0; ch < channels; ++ch)
        for (int n = 0; n < 256; ++n)
            input.setSample (ch, n, (Sample) (random.nextDouble() * 2.0 - 1.0));
    buffer.makeCopyOf (input, true);
    juce::MidiBuffer midi;
    p.processBlock (buffer, midi);
    for (int ch = 0; ch < channels; ++ch)
        for (int n = 0; n < 256; ++n)
            if (! juce::exactlyEqual (buffer.getSample (ch, n), input.getSample (ch, n)))
                return false;
    return true;
}

void testProcessor()
{
    std::printf ("Processor\n");
    ReceiptsAudioProcessor p;
    check (p.getName() == "ZandersReceipts", "it's called ZandersReceipts");
    check (! p.acceptsMidi() && ! p.producesMidi() && p.getTailLengthSeconds() == 0.0, "no MIDI and no tail");

    juce::AudioProcessor::BusesLayout stereo, mono, mixed, off;
    stereo.inputBuses.add (juce::AudioChannelSet::stereo());
    stereo.outputBuses.add (juce::AudioChannelSet::stereo());
    mono.inputBuses.add (juce::AudioChannelSet::mono());
    mono.outputBuses.add (juce::AudioChannelSet::mono());
    mixed.inputBuses.add (juce::AudioChannelSet::mono());
    mixed.outputBuses.add (juce::AudioChannelSet::stereo());
    off.inputBuses.add (juce::AudioChannelSet::disabled());
    off.outputBuses.add (juce::AudioChannelSet::disabled());
    check (p.checkBusesLayoutSupported (stereo) && p.checkBusesLayoutSupported (mono), "stereo and mono are supported");
    check (! p.checkBusesLayoutSupported (mixed) && ! p.checkBusesLayoutSupported (off), "mismatched or disabled layouts are refused");

    p.prepareToPlay (48000.0, 256);
    check (p.getLatencySamples() == 0, "no latency");
    check (passesThroughExactly<float> (p, 2), "float audio passes through bit for bit");
    check (p.supportsDoublePrecisionProcessing() && passesThroughExactly<double> (p, 2), "double audio passes through bit for bit");
    p.releaseResources();
}

void testState()
{
    std::printf ("State\n");
    juce::MemoryBlock empty;
    {
        ReceiptsAudioProcessor p;
        p.getStateInformation (empty);
        check (ReceiptsAudioProcessor::projectKeyFromState (empty.getData(), (int) empty.getSize()).isEmpty(),
               "a fresh instance saves no project");
    }

    const char garbage[] = "not a receipts state at all";
    check (ReceiptsAudioProcessor::projectKeyFromState (garbage, (int) sizeof (garbage)).isEmpty(), "garbage state is ignored");
    check (ReceiptsAudioProcessor::projectKeyFromState (nullptr, 0).isEmpty(), "empty state is ignored");

    juce::XmlElement other ("SOMETHING_ELSE");
    other.setAttribute ("project", "/nowhere.als");
    juce::MemoryBlock otherBlock;
    juce::AudioProcessor::copyXmlToBinary (other, otherBlock);
    check (ReceiptsAudioProcessor::projectKeyFromState (otherBlock.getData(), (int) otherBlock.getSize()).isEmpty(),
           "another plugin's state is ignored");

    juce::MemoryBlock saved;
    {
        ReceiptsAudioProcessor p;
        p.getSession().setProject (demoProject());
        pumpUntil ([&] { return idle (p); });
        p.getStateInformation (saved);
    }
    const auto key = ReceiptsAudioProcessor::projectKeyFromState (saved.getData(), (int) saved.getSize());
    check (key == demoProject().getFullPathName(), "the project path is saved in the plugin state");

    ReceiptsAudioProcessor restored;
    restored.setStateInformation (saved.getData(), (int) saved.getSize());
    pumpUntil ([&] { return restored.getSession().getProjectKey() == key && idle (restored); });
    check (restored.getSession().getProjectKey() == key, "a new instance reopens the same project");
    check (! restored.getSession().getSheet().rows.empty(), "and shows its sheet");

    restored.setStateInformation (garbage, (int) sizeof (garbage));
    pumpMessages (50);
    juce::MemoryBlock after;
    restored.getStateInformation (after);
    check (ReceiptsAudioProcessor::projectKeyFromState (after.getData(), (int) after.getSize()).isEmpty(),
           "loading garbage clears the project instead of crashing");
}

void testSheet (ReceiptsAudioProcessor& p)
{
    std::printf ("Library and sheet\n");
    auto& store = p.getSession().getStore();
    check (store.library() != nullptr, "the database opens");
    if (store.library() == nullptr)
        return;

    store.library()->addRoot (receipts::fs::u8path (fixtures().getChildFile ("library").getFullPathName().toStdString()));
    store.scanLibrary();
    check (pumpUntil ([&] { return idle (p); }), "the library scan finishes");
    check (store.library()->sampleCount() == 5, "it indexes all five fixture samples");

    p.getSession().setProject (demoProject());
    check (pumpUntil ([&] { return idle (p) && ! p.getSession().getSheet().rows.empty(); }), "the project scan finishes");
    const auto& sheet = p.getSession().getSheet();

    const auto* kick = findRow (sheet, "Kick 01.wav");
    const auto* snare = findRow (sheet, "Snare re-export.wav");
    const auto* vox = findRow (sheet, "Vox Take 1.wav");
    const auto* gone = findRow (sheet, "Gone & Lost.wav");
    check (kick != nullptr && kick->match == receipts::MatchKind::hash, "the copied kick matches by hash");
    check (kick != nullptr && kick->pack == "Acme Drums" && kick->info.status == receipts::Status::royaltyFree,
           "and picks up its pack's licence");
    check (snare != nullptr && snare->match == receipts::MatchKind::fingerprint, "the re-exported snare matches by sound");
    check (vox != nullptr && vox->match == receipts::MatchKind::unknownSource && vox->info.status == receipts::Status::unknown,
           "the recorded vocal is an unknown source");
    check (gone != nullptr && ! gone->exists, "the missing file is listed as missing");
    check (sheet.summary.total == (int) sheet.rows.size() && sheet.summary.unknown >= 2, "the summary counts the unknowns");
}

void testEditor (ReceiptsAudioProcessor& p)
{
    std::printf ("Editor\n");
    auto& theme = Zanders::ThemeManager::get();
    const auto savedMode = theme.getMode();
    std::unique_ptr<juce::AudioProcessorEditor> base (p.createEditorIfNeeded());
    auto* editor = dynamic_cast<ReceiptsAudioProcessorEditor*> (base.get());
    check (editor != nullptr, "the editor opens");
    if (editor == nullptr)
        return;

    check (editor->getWidth() == ReceiptsAudioProcessorEditor::designWidth
               && editor->getHeight() == ReceiptsAudioProcessorEditor::designHeight,
           "at its design size");
    check (editor->getPage() == ReceiptsAudioProcessorEditor::Page::sheet, "a plugin instance opens on the sheet");

    const auto& sheet = p.getSession().getSheet();
    check (editor->getSheetList().getNumRows() == (int) sheet.rows.size(), "the sheet list shows every row");
    check (editor->getProjectWindow().getText() == "Demo Song", "the project window names the song");
    check (editor->getReadout().getText().contains ("ABLETON"), "the readout names the DAW");

    float lightBrightness = 0.0f;
    float darkBrightness = 0.0f;
    for (auto mode : { Zanders::ThemeMode::light, Zanders::ThemeMode::dark })
    {
        theme.setMode (mode);
        pumpMessages (30);
        for (int scale : { 1, 2 })
        {
            editor->setSize (ReceiptsAudioProcessorEditor::designWidth * scale, ReceiptsAudioProcessorEditor::designHeight * scale);
            for (auto page : { ReceiptsAudioProcessorEditor::Page::sheet, ReceiptsAudioProcessorEditor::Page::library })
            {
                editor->showPage (page);
                pumpMessages (20);
                const auto image = render (*editor);
                const auto label = juce::String (mode == Zanders::ThemeMode::light ? "light" : "dark") + " "
                                   + juce::String (scale) + "x " + (page == ReceiptsAudioProcessorEditor::Page::sheet ? "sheet" : "library");
                save (image, label);
                check (hasDetail (image), ("renders the " + label).toStdString());
                if (scale == 1 && page == ReceiptsAudioProcessorEditor::Page::sheet)
                    (mode == Zanders::ThemeMode::light ? lightBrightness : darkBrightness) = brightness (image);
            }
        }
    }
    check (lightBrightness > darkBrightness + 0.1f, "light mode is lighter than dark mode");
    editor->setSize (ReceiptsAudioProcessorEditor::designWidth, ReceiptsAudioProcessorEditor::designHeight);
    pumpMessages (20);

    editor->showPage (ReceiptsAudioProcessorEditor::Page::sheet);
    const int voxIndex = rowIndex (sheet, "Vox Take 1.wav");
    editor->openRow (voxIndex);
    auto* detail = editor->getDetailPanel();
    check (detail != nullptr, "clicking a row opens its details");
    if (detail != nullptr)
    {
        const auto details = render (*editor);
        save (details, "details");
        check (hasDetail (details), "the details render");
        if (auto* vendor = detail->editorFor (receipts::Field::vendor))
            vendor->setText ("Session Singer", juce::dontSendNotification);
        if (auto* key = detail->statusKey (receipts::Status::cleared))
            key->triggerClick();
        pumpMessages (30);
        detail->close();
        check (pumpUntil ([&] { return editor->getDetailPanel() == nullptr; }), "DONE closes the details");
        check (pumpUntil ([&]
               {
                   const auto* row = findRow (p.getSession().getSheet(), "Vox Take 1.wav");
                   return row != nullptr && row->info.vendor == "Session Singer" && row->info.status == receipts::Status::cleared;
               }),
               "edits to an unknown file are kept on the sheet");
    }

    const int kickIndex = rowIndex (p.getSession().getSheet(), "Kick 01.wav");
    editor->openRow (kickIndex);
    detail = editor->getDetailPanel();
    if (detail != nullptr)
    {
        detail->getPackScopeKey().triggerClick();
        pumpMessages (30);
        check (detail->appliesToWholePack(), "WHOLE PACK applies an edit to the pack");
        if (auto* notes = detail->editorFor (receipts::Field::notes))
            notes->setText ("Bought 2026", juce::dontSendNotification);
        detail->close();
        pumpUntil ([&] { return editor->getDetailPanel() == nullptr; });
        check (pumpUntil ([&]
               {
                   const auto* row = findRow (p.getSession().getSheet(), "Kick 01.wav");
                   return row != nullptr && row->info.notes == "Bought 2026";
               }),
               "a pack edit shows on the sheet");
        auto* library = p.getSession().getStore().library();
        bool snareToo = false;
        for (const auto& pk : library->packs())
            if (pk.name == "Acme Drums")
                for (const auto& s : library->samplesInPack (pk.id))
                    if (receipts::fileNameUtf8 (receipts::pathFromUtf8 (s.path)) == "Snare 01.wav")
                        snareToo = s.info.notes == "Bought 2026";
        check (snareToo, "and reaches every sample in the pack");
    }

    editor->showPage (ReceiptsAudioProcessorEditor::Page::library);
    pumpMessages (20);
    check (editor->getRootsList().getNumRows() == 1, "the library page lists the folder");
    check (editor->getPacksList().getNumRows() == 3, "and its three packs");
    editor->openPack (0);
    detail = editor->getDetailPanel();
    check (detail != nullptr && detail->editorFor (receipts::Field::name) != nullptr, "a pack opens with its name field");
    save (render (*editor), "pack details");
    if (detail != nullptr)
    {
        detail->close();
        pumpUntil ([&] { return editor->getDetailPanel() == nullptr; });
    }
    editor->showPackSamples (p.getSession().getStore().library()->packs().front().id);
    pumpMessages (20);
    check (editor->getPacksList().getNumRows() >= 1, "a pack's samples can be listed");
    const auto samples = render (*editor);
    save (samples, "pack samples");
    check (hasDetail (samples), "the pack's samples render");
    editor->showPackList();
    check (editor->getPacksList().getNumRows() == 3, "PACKS goes back to the list");

    const auto dir = juce::File::createTempFile ("receipts-export");
    dir.createDirectory();
    const auto csv = dir.getChildFile ("sheet.csv");
    const auto pdf = dir.getChildFile ("sheet.pdf");
    check (editor->exportSheet (csv, false) && csv.loadFileAsString().contains ("Vox Take 1.wav"), "EXPORT CSV writes the sheet");
    check (csv.loadFileAsString().contains ("record-keeping tool, not legal clearance"), "with the disclaimer");
    check (editor->exportSheet (pdf, true) && pdf.loadFileAsString().startsWith ("%PDF-"), "EXPORT PDF writes a PDF");
    dir.deleteRecursively();

    juce::StringArray dropped;
    dropped.add (demoProject().getParentDirectory().getFullPathName());
    editor->showPage (ReceiptsAudioProcessorEditor::Page::sheet);
    check (editor->isInterestedInFileDrag (dropped), "it accepts dropped files");
    editor->filesDropped (dropped, 10, 10);
    check (pumpUntil ([&] { return idle (p) && p.getSession().getProjectKey() == dropped[0]; }), "dropping a folder makes it the project");
    check (p.getSession().getSheet().rows.size() == 3, "and lists the three audio files in it");

    theme.setMode (savedMode);
    base.reset();
    pumpMessages (20);
}

void writeTone (const juce::File& file, double hz)
{
    file.getParentDirectory().createDirectory();
    juce::AudioBuffer<float> buffer (1, 22050);
    for (int i = 0; i < buffer.getNumSamples(); ++i)
        buffer.setSample (0, i, 0.4f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / 44100.0));
    file.deleteFile();
    auto out = file.createOutputStream();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer (out != nullptr ? wav.createWriterFor (out.get(), 44100.0, 1, 16, {}, 0) : nullptr);
    if (writer != nullptr)
    {
        out.release(); // the writer owns the stream now
        writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    }
}

void testInstrument (ReceiptsAudioProcessor& p)
{
    std::printf ("Instruments\n");
    const auto song = juce::File::createTempFile ("receipts-instrument");
    const auto piano = song.getChildFile ("Grand Piano");
    writeTone (piano.getChildFile ("Grand Piano C1.wav"), 32.7);
    writeTone (piano.getChildFile ("Grand Piano E1 v1.wav"), 41.2);
    writeTone (piano.getChildFile ("Grand Piano E1 v2.wav"), 41.3);
    writeTone (piano.getChildFile ("Grand Piano G1.wav"), 49.0);
    writeTone (song.getChildFile ("Kick 01.wav"), 60.0);

    std::unique_ptr<juce::AudioProcessorEditor> base (p.createEditorIfNeeded());
    auto* editor = dynamic_cast<ReceiptsAudioProcessorEditor*> (base.get());
    if (editor == nullptr)
    {
        check (false, "the editor opens");
        return;
    }
    p.getSession().setProject (song);
    check (pumpUntil ([&] { return idle (p) && p.getSession().getSheet().rows.size() == 5; }), "the song's five files are on the sheet");
    pumpMessages (20);

    const auto& lines = editor->getSheetLines();
    check (editor->getSheetList().getNumRows() == 2 && lines.size() == 2, "the piano's four files are one line");
    const int pianoLine = ! lines.empty() && lines[0].instrument ? 0 : 1;
    if (lines.size() != 2 || ! lines[(size_t) pianoLine].instrument)
    {
        check (false, "the piano is an instrument line");
        song.deleteRecursively();
        return;
    }
    const auto line = lines[(size_t) pianoLine];
    check (line.name == "Grand Piano" && line.items.size() == 4 && line.notes == 3
               && line.range == juce::String (juce::CharPointer_UTF8 ("C1\xe2\x80\x93G1")),
           "named after the instrument, with its notes and range");
    check (editor->getSheetList().getRow (pianoLine).disclosure == Receipts::ListWindow::Disclosure::closed
               && editor->getSheetList().getRow (pianoLine).badge == line.range,
           "closed, with its range on the line");
    save (render (*editor), "instrument closed");

    editor->toggleInstrument (line.key);
    check (editor->getSheetList().getNumRows() == 6, "opening it lists its files under it");
    check (editor->getSheetList().getRow (pianoLine + 1).indented
               && editor->getSheetList().getRow (pianoLine + 1).cells[0] == "Grand Piano C1.wav",
           "indented, lowest note first");
    save (render (*editor), "instrument open");
    editor->toggleInstrument (line.key);
    check (editor->getSheetList().getNumRows() == 2, "and closing it folds them away");

    editor->openRow (pianoLine);
    auto* detail = editor->getDetailPanel();
    check (detail != nullptr, "clicking the instrument opens its details");
    if (detail != nullptr)
    {
        save (render (*editor), "instrument details");
        if (auto* key = detail->statusKey (receipts::Status::royaltyFree))
            key->onClick();
        if (auto* vendor = detail->editorFor (receipts::Field::vendor))
        {
            vendor->setText ("Felt Keys", false);
            detail->commitAll();
        }
        detail->close();
        pumpUntil ([&] { return editor->getDetailPanel() == nullptr; });
    }
    const auto edited = [&]
    {
        int pianoFiles = 0, kick = 0;
        for (const auto& row : p.getSession().getSheet().rows)
        {
            if (row.file.rfind ("Grand Piano", 0) == 0 && row.info.status == receipts::Status::royaltyFree && row.info.vendor == "Felt Keys")
                ++pianoFiles;
            if (row.file == "Kick 01.wav" && row.info.status == receipts::Status::unknown && row.info.vendor.empty())
                ++kick;
        }
        return pianoFiles == 4 && kick == 1;
    };
    check (pumpUntil (edited), "one edit reaches all four piano files and nothing else");

    for (const auto& row : p.getSession().getSheet().rows)
        if (row.file == "Grand Piano G1.wav")
            p.getSession().setField (row, receipts::Field::vendor, "Someone Else", false);
    pumpUntil ([&] { return editor->getSheetList().getRow (pianoLine).cells[2] == "MIXED"; });
    check (editor->getSheetList().getRow (pianoLine).cells[2] == "MIXED", "files that disagree show MIXED on the line");
    editor->openRow (pianoLine);
    detail = editor->getDetailPanel();
    if (auto* vendor = detail != nullptr ? detail->editorFor (receipts::Field::vendor) : nullptr)
        check (vendor->getText().isEmpty() && vendor->getTextToShowWhenEmpty() == "MIXED", "and in the details, without overwriting them");
    else
        check (false, "the instrument's details have a vendor field");
    if (detail != nullptr)
    {
        detail->close();
        pumpUntil ([&] { return editor->getDetailPanel() == nullptr; });
    }
    int stillMixed = 0;
    for (const auto& row : p.getSession().getSheet().rows)
        stillMixed += row.info.vendor == "Someone Else" ? 1 : 0;
    check (stillMixed == 1, "closing the details leaves a mixed field alone");

    p.getSession().clearProject();
    base.reset();
    pumpMessages (20);
    song.deleteRecursively();
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    const auto database = juce::File::createTempFile (".sqlite");
    useDatabase (database);

    testProcessor();
    testState();
    {
        ReceiptsAudioProcessor p;
        testSheet (p);
        testEditor (p);
        testInstrument (p);
        pumpUntil ([&] { return idle (p); });
    }
    pumpMessages (50);

    database.deleteFile();
    database.getSiblingFile (database.getFileName() + "-wal").deleteFile();
    database.getSiblingFile (database.getFileName() + "-shm").deleteFile();

    std::printf ("%s: %d failure(s)\n", failures == 0 ? "OK" : "FAILED", failures);
    return failures == 0 ? 0 : 1;
}
