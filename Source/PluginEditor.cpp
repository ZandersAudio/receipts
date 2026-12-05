#include "PluginEditor.h"

#include "Core/Export.h"
#include "Core/Instruments.h"

#include <map>

using receipts::Field;
using receipts::Status;
using Receipts::utf8;

namespace
{
constexpr float pad = 26.0f;
constexpr float stripY = 60.0f;
constexpr float keysY = 108.0f;
constexpr float slotY = 132.0f;
constexpr float slotBottom = 452.0f;
constexpr float readoutY = 464.0f;
constexpr float rootsWidth = 200.0f;
constexpr float columnGap = 16.0f;

juce::String matchLegend (const receipts::SheetRow& row)
{
    if (! row.exists)
        return "MISSING";
    switch (row.match)
    {
        case receipts::MatchKind::hash:          return "EXACT";
        case receipts::MatchKind::fingerprint:   return "SOUND";
        case receipts::MatchKind::unknownSource: return "NO MATCH";
    }
    return "NO MATCH";
}

juce::String matchDescription (const receipts::SheetRow& row)
{
    if (! row.exists)
        return "File missing: the project points at a file that isn't there";
    switch (row.match)
    {
        case receipts::MatchKind::hash:          return "Exact copy of a library sample (same content hash)";
        case receipts::MatchKind::fingerprint:   return "Same sound as a library sample (fingerprint, "
                                                      + juce::String (row.distanceDb, 1) + " dB apart)";
        case receipts::MatchKind::unknownSource: return "Unknown source: not found in your sample library";
    }
    return {};
}

juce::String dash (const std::string& s)
{
    return s.empty() ? juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x94")) : utf8 (s);
}

const juce::String mixedLegend ("MIXED");

// The value every item shares, or MIXED.
template <typename Get>
juce::String sameOrMixed (const std::vector<size_t>& items, Get get)
{
    if (items.empty())
        return {};
    const juce::String first = get (items.front());
    for (size_t k = 1; k < items.size(); ++k)
        if (get (items[k]) != first)
            return mixedLegend;
    return first;
}

int severity (Status status)
{
    switch (status)
    {
        case Status::royaltyFree:    return 0;
        case Status::cleared:        return 1;
        case Status::needsClearance: return 2;
        case Status::unknown:        return 3;
    }
    return 3;
}

// The lamp of an instrument is its most urgent file's: one unknown file makes the whole line red.
template <typename Get>
Status worstStatus (const std::vector<size_t>& items, Get get)
{
    Status worst = Status::royaltyFree;
    for (auto i : items)
        if (severity (get (i)) > severity (worst))
            worst = get (i);
    return worst;
}

struct SharedInfo
{
    receipts::LicenceInfo values;
    std::vector<Field> mixed;
    bool mixedStatus = false;
};

SharedInfo sharedInfo (const std::vector<receipts::LicenceInfo>& infos)
{
    SharedInfo out;
    if (infos.empty())
        return out;
    out.values = infos.front();
    const auto compare = [&] (Field field, std::string receipts::LicenceInfo::* member)
    {
        for (const auto& info : infos)
        {
            if (info.*member != out.values.*member)
            {
                out.mixed.push_back (field);
                out.values.*member = {};
                return;
            }
        }
    };
    compare (Field::vendor, &receipts::LicenceInfo::vendor);
    compare (Field::licenceType, &receipts::LicenceInfo::licenceType);
    compare (Field::licenceFile, &receipts::LicenceInfo::licenceFile);
    compare (Field::source, &receipts::LicenceInfo::source);
    compare (Field::notes, &receipts::LicenceInfo::notes);
    for (const auto& info : infos)
        out.mixedStatus = out.mixedStatus || info.status != out.values.status;
    return out;
}

juce::String instrumentSummary (const ReceiptsAudioProcessorEditor::Line& line)
{
    const int files = (int) line.items.size();
    return juce::String (files) + (files == 1 ? " file, " : " files, ") + juce::String (line.notes) + " notes, " + line.range;
}

juce::String instrumentTooltip (const ReceiptsAudioProcessorEditor::Line& line)
{
    return line.name + ": " + instrumentSummary (line)
         + "\nClick the triangle to list the files; click the line to edit them all at once.";
}

juce::String folderOf (const std::string& path)
{
    return path.empty() ? juce::String() : Receipts::toFile (path).getParentDirectory().getFullPathName();
}

juce::String scannedLabel (int64_t seconds)
{
    if (seconds <= 0)
        return {};
    return "SCANNED " + juce::Time (seconds * 1000).formatted ("%e %b %H:%M").trim().toUpperCase();
}
}

ReceiptsAudioProcessorEditor::ReceiptsAudioProcessorEditor (ReceiptsAudioProcessor& p)
    : AudioProcessorEditor (p),
      owner (p),
      session (p.getSession()),
      store (p.getSession().getStore())
{
    setLookAndFeel (&looks);
    setOpaque (true);

    projectWindow.onClick = [this] { showProjectMenu(); };
    rescanKey.setTooltip ("Read the project again and match every file against your library");
    rescanKey.onClick = [this]
    {
        if (session.isScanning())
            session.cancelScan();
        else if (session.hasProject())
            session.rescan();
        else
            chooseProject (false);
    };

    sheetKey.setTooltip ("This project's licence sheet");
    libraryKey.setTooltip ("Your sample library: folders, packs and their licences");
    csvKey.setTooltip ("Save the sheet as a spreadsheet (CSV)");
    pdfKey.setTooltip ("Save the sheet as a PDF");
    sheetKey.onClick = [this] { showPage (Page::sheet); };
    libraryKey.onClick = [this] { showPage (Page::library); };
    csvKey.onClick = [this] { chooseExport (false); };
    pdfKey.onClick = [this] { chooseExport (true); };

    addRootKey.setTooltip ("Add a sample library folder");
    removeRootKey.setTooltip ("Stop indexing the selected folder");
    scanKey.setTooltip ("Index new and changed files in every folder");
    backKey.setTooltip ("Back to the list of packs");
    addRootKey.onClick = [this] { chooseLibraryFolder(); };
    removeRootKey.onClick = [this]
    {
        const int i = rootsList.getSelected();
        auto* library = store.library();
        if (library == nullptr || i < 0 || i >= (int) roots.size())
            return;
        library->removeRoot (roots[(size_t) i]);
        store.libraryChanged();
    };
    scanKey.onClick = [this]
    {
        if (store.isScanningLibrary())
            store.cancelLibraryScan();
        else
            store.scanLibrary();
    };
    backKey.onClick = [this] { showPackList(); };

    for (auto* key : { &rescanKey, &csvKey, &pdfKey, &addRootKey, &removeRootKey, &backKey })
        Zanders::LookAndFeel::setLamp (*key, Zanders::LookAndFeel::Lamp::none);
    for (auto* key : { &addRootKey, &removeRootKey, &scanKey, &backKey })
        Zanders::LookAndFeel::setCompactKey (*key);

    sheetList.setColumns ({ { "FILE", 0.0f }, { "PACK", 112.0f }, { "VENDOR", 86.0f }, { "LICENCE", 86.0f },
                            { "STATUS", 66.0f }, { "MATCH", 62.0f } });
    sheetList.onClick = [this] (int i) { openRow (i); };
    sheetList.onToggle = [this] (int i)
    {
        if (i >= 0 && i < (int) sheetLines.size() && sheetLines[(size_t) i].instrument)
            toggleInstrument (sheetLines[(size_t) i].key);
    };
    rootsList.setColumns ({ { "FOLDER", 0.0f } });
    rootsList.setEmptyText ("ADD A FOLDER");
    packsList.onClick = [this] (int i) { openPack (i); };
    packsList.onDoubleClick = [this] (int i)
    {
        if (openPackId == 0 && i >= 0 && i < (int) packs.size())
            showPackSamples (packs[(size_t) i].id);
    };
    packsList.onToggle = [this] (int i)
    {
        if (openPackId != 0 && i >= 0 && i < (int) sampleLines.size() && sampleLines[(size_t) i].instrument)
            toggleInstrument (sampleLines[(size_t) i].key);
    };

    for (auto* c : std::initializer_list<juce::Component*> { &themeSwitch, &projectWindow, &rescanKey, &strip, &sheetKey,
                                                              &libraryKey, &csvKey, &pdfKey, &sheetList, &rootsList, &packsList,
                                                              &addRootKey, &removeRootKey, &scanKey, &backKey, &readout })
        addChildComponent (c);
    for (auto* c : std::initializer_list<juce::Component*> { &themeSwitch, &projectWindow, &rescanKey, &strip, &sheetKey,
                                                              &libraryKey, &csvKey, &pdfKey, &readout })
        c->setVisible (true);

    session.addChangeListener (this);
    store.addChangeListener (this);
    Zanders::ThemeManager::get().addListener (this);
    Zanders::ThemeManager::get().reloadSavedMode();

    setResizable (true, true);
    if (auto* constrainer = getConstrainer())
        constrainer->setFixedAspectRatio ((double) designWidth / (double) designHeight);
    setResizeLimits (designWidth, designHeight, designWidth * 2, designHeight * 2);
    setSize (designWidth, designHeight);

    page = owner.isStandalone() && ! session.hasProject() ? Page::library : Page::sheet;
    showPage (page);
}

ReceiptsAudioProcessorEditor::~ReceiptsAudioProcessorEditor()
{
    stopTimer();
    detail.reset();
    session.removeChangeListener (this);
    store.removeChangeListener (this);
    if (auto* manager = Zanders::ThemeManager::getInstanceWithoutCreating())
        manager->removeListener (this);
    setLookAndFeel (nullptr);
}

void ReceiptsAudioProcessorEditor::paint (juce::Graphics& g)
{
    const auto& t = Zanders::theme();
    const float s = getScale();
    g.fillAll (t.plate.mid);
    plate.draw (g, getLocalBounds(), t, s);

    const auto wordmark = Zanders::Fonts::legend (17.0f * s, true, 0.04f);
    g.setFont (wordmark);
    const float houseW = Zanders::Fonts::width (wordmark, "ZANDERS ");
    const juce::Rectangle header (pad * s, pad * s, 200.0f * s, 20.0f * s);
    Zanders::Draw::engravedText (g, "ZANDERS", header, juce::Justification::centredLeft, t.ink.strong, t, s);
    Zanders::Draw::engravedText (g, "Receipts", header.withTrimmedLeft (houseW), juce::Justification::centredLeft, t.ink.brand, t, s);

    if (page == Page::library)
    {
        const auto legend = Zanders::Fonts::legend (11.0f * s, true, 0.16f);
        g.setFont (legend);
        Zanders::Draw::engravedText (g, "FOLDERS", { pad * s, slotY * s, rootsWidth * s, 14.0f * s }, juce::Justification::centredLeft,
                                     t.ink.regular, t, s);
        const float x = (pad + rootsWidth + columnGap) * s;
        Zanders::Draw::engravedText (g, Zanders::Fonts::fitted (legend, packsLegend.toUpperCase(), 300.0f * s),
                                     { x, slotY * s, 300.0f * s, 14.0f * s }, juce::Justification::centredLeft, t.ink.regular, t, s);
    }

    Zanders::Draw::engravedLineH (g, pad * s, (float) getWidth() - pad * s, (readoutY - 6.0f) * s, t, s);
}

void ReceiptsAudioProcessorEditor::resized()
{
    const float s = getScale();
    looks.setUiScale (s);
    const auto r = [s] (float x, float y, float w, float h) { return juce::Rectangle (x * s, y * s, w * s, h * s).toNearestInt(); };
    const float right = (float) designWidth - pad;

    const auto wordmark = Zanders::Fonts::legend (17.0f, true, 0.04f);
    const float wordW = Zanders::Fonts::width (wordmark, "ZANDERS Receipts") + 4.0f;
    const float keyX = right - 70.0f;
    const float switchX = keyX - 8.0f - 41.0f;
    const float windowX = pad + wordW + 8.0f;
    rescanKey.setBounds (r (keyX, pad, 70.0f, 20.0f));
    themeSwitch.setBounds (r (switchX, pad + 2.0f, 41.0f, 16.0f));
    projectWindow.setBounds (r (windowX, pad + 1.0f, switchX - 8.0f - windowX, 18.0f));

    strip.setBounds (r (pad, stripY, right - pad, 40.0f));

    const float keyW = (right - pad - 3.0f * 8.0f) / 4.0f;
    float x = pad;
    for (auto* key : { &sheetKey, &libraryKey, &csvKey, &pdfKey })
    {
        key->setBounds (r (x, keysY, keyW, 18.0f));
        x += keyW + 8.0f;
    }

    sheetList.setBounds (r (pad, slotY, right - pad, slotBottom - slotY));
    sheetList.setScale (s);

    rootsList.setBounds (r (pad, slotY + 18.0f, rootsWidth, slotBottom - slotY - 18.0f - 24.0f));
    rootsList.setScale (s);
    const float smallW = (rootsWidth - 2.0f * 5.0f) / 3.0f;
    addRootKey.setBounds (r (pad, slotBottom - 16.0f, smallW, 16.0f));
    removeRootKey.setBounds (r (pad + smallW + 5.0f, slotBottom - 16.0f, smallW, 16.0f));
    scanKey.setBounds (r (pad + 2.0f * (smallW + 5.0f), slotBottom - 16.0f, smallW, 16.0f));

    const float packsX = pad + rootsWidth + columnGap;
    packsList.setBounds (r (packsX, slotY + 18.0f, right - packsX, slotBottom - slotY - 18.0f));
    packsList.setScale (s);
    backKey.setBounds (r (right - 64.0f, slotY - 1.0f, 64.0f, 15.0f));

    readout.setBounds (r (pad, readoutY, right - pad, 14.0f));

    if (detail != nullptr)
    {
        detail->setBounds (getLocalBounds());
        detail->setScale (s);
    }
}

void ReceiptsAudioProcessorEditor::showPage (Page newPage)
{
    page = newPage;
    layoutPage();
    refresh();
    repaint();
}

void ReceiptsAudioProcessorEditor::layoutPage()
{
    const bool sheetPage = page == Page::sheet;
    sheetKey.setToggleState (sheetPage, juce::dontSendNotification);
    libraryKey.setToggleState (! sheetPage, juce::dontSendNotification);
    sheetList.setVisible (sheetPage);
    for (auto* c : std::initializer_list<juce::Component*> { &rootsList, &packsList, &addRootKey, &removeRootKey, &scanKey })
        c->setVisible (! sheetPage);
    backKey.setVisible (! sheetPage && openPackId != 0);
}

void ReceiptsAudioProcessorEditor::refresh()
{
    refreshSheet();
    if (page == Page::library)
        refreshLibrary();
    layoutPage();
    updateReadout();
    if ((session.isScanning() || store.isScanningLibrary()) && ! isTimerRunning())
        startTimerHz (10);
}

void ReceiptsAudioProcessorEditor::refreshSheet()
{
    const auto& t = Zanders::theme();
    const auto& sheet = session.getSheet();
    std::vector<receipts::fs::path> files;
    files.reserve (sheet.rows.size());
    for (const auto& row : sheet.rows)
        files.push_back (row.path.empty() ? receipts::pathFromStoredString (row.ref) : receipts::pathFromUtf8 (row.path));
    sheetLines = linesFor (files);

    std::vector<ListWindow::Row> rows;
    for (const auto& line : sheetLines)
    {
        ListWindow::Row r;
        r.lampLit = true;
        if (line.instrument)
        {
            const auto& all = sheet.rows;
            const auto worst = worstStatus (line.items, [&] (size_t i) { return all[i].info.status; });
            r.lamp = Receipts::statusColour (worst, t);
            r.bold = true;
            r.disclosure = isInstrumentOpen (line.key) ? ListWindow::Disclosure::open : ListWindow::Disclosure::closed;
            r.badge = line.range;
            r.cells = { line.name,
                        sameOrMixed (line.items, [&] (size_t i) { return dash (all[i].pack); }),
                        sameOrMixed (line.items, [&] (size_t i) { return dash (all[i].info.vendor); }),
                        sameOrMixed (line.items, [&] (size_t i) { return dash (all[i].info.licenceType); }),
                        sameOrMixed (line.items, [&] (size_t i) { return Receipts::statusLegend (all[i].info.status); }),
                        sameOrMixed (line.items, [&] (size_t i) { return matchLegend (all[i]); }) };
            r.tooltip = instrumentTooltip (line);
        }
        else
        {
            const auto& row = sheet.rows[line.items.front()];
            r.lamp = Receipts::statusColour (row.info.status, t);
            r.indented = line.member;
            r.cells = { utf8 (row.file), dash (row.pack), dash (row.info.vendor), dash (row.info.licenceType),
                        Receipts::statusLegend (row.info.status), matchLegend (row) };
            r.tooltip = utf8 (row.path.empty() ? row.ref : row.path) + "\n" + matchDescription (row);
        }
        rows.push_back (std::move (r));
    }
    sheetList.setRows (std::move (rows));
    sheetList.setEmptyText (! session.hasProject() ? "DROP A PROJECT HERE OR CHOOSE ONE ABOVE"
                                                   : session.isScanning() ? "SCANNING" : "NO SAMPLES FOUND");
    strip.setSummary (sheet.summary);

    juce::String tip = "Click to choose a project, a folder or audio files.";
    if (session.hasProject() && ! session.getProjectKey().startsWith ("files:"))
        tip = session.getProjectKey() + "\n" + tip;
    projectWindow.setText (session.getDisplayName(), tip);

    rescanKey.setButtonText (session.isScanning() ? "STOP" : "RESCAN");
    csvKey.setEnabled (session.hasProject());
    pdfKey.setEnabled (session.hasProject());
}

void ReceiptsAudioProcessorEditor::refreshLibrary()
{
    auto* library = store.library();
    if (library == nullptr)
        return;
    const auto& t = Zanders::theme();
    try
    {
        roots = library->roots();
        std::vector<ListWindow::Row> rootRows;
        for (const auto& root : roots)
        {
            const auto folder = Receipts::toFile (root);
            ListWindow::Row r;
            r.lamp = folder.isDirectory() ? t.led.status : t.led.red;
            r.cells = { folder.getFileName() };
            r.tooltip = utf8 (root) + (folder.isDirectory() ? juce::String() : juce::String ("\nNot found: is the drive connected?"));
            rootRows.push_back (std::move (r));
        }
        rootsList.setRows (std::move (rootRows));

        packs = library->packs();
        std::vector<ListWindow::Row> rows;
        if (openPackId != 0)
        {
            packSamples = library->samplesInPack (openPackId);
            packsList.setColumns ({ { "FILE", 0.0f }, { "VENDOR", 90.0f }, { "LICENCE", 84.0f }, { "STATUS", 66.0f } });
            std::vector<receipts::fs::path> files;
            files.reserve (packSamples.size());
            for (const auto& sample : packSamples)
                files.push_back (receipts::pathFromUtf8 (sample.path));
            sampleLines = linesFor (files);
            for (const auto& line : sampleLines)
            {
                ListWindow::Row r;
                if (line.instrument)
                {
                    const auto& all = packSamples;
                    r.lamp = Receipts::statusColour (worstStatus (line.items, [&] (size_t i) { return all[i].info.status; }), t);
                    r.bold = true;
                    r.disclosure = isInstrumentOpen (line.key) ? ListWindow::Disclosure::open : ListWindow::Disclosure::closed;
                    r.badge = line.range;
                    r.cells = { line.name,
                                sameOrMixed (line.items, [&] (size_t i) { return dash (all[i].info.vendor); }),
                                sameOrMixed (line.items, [&] (size_t i) { return dash (all[i].info.licenceType); }),
                                sameOrMixed (line.items, [&] (size_t i) { return Receipts::statusLegend (all[i].info.status); }) };
                    r.tooltip = instrumentTooltip (line);
                }
                else
                {
                    const auto& sample = packSamples[line.items.front()];
                    r.lamp = Receipts::statusColour (sample.info.status, t);
                    r.indented = line.member;
                    r.cells = { Receipts::toFile (sample.path).getFileName(), dash (sample.info.vendor), dash (sample.info.licenceType),
                                Receipts::statusLegend (sample.info.status) };
                    r.tooltip = utf8 (sample.path);
                }
                rows.push_back (std::move (r));
            }
            packsList.setEmptyText ("NO SAMPLES");
            for (const auto& pk : packs)
                if (pk.id == openPackId)
                    packsLegend = "PACKS / " + utf8 (pk.name);
        }
        else
        {
            sampleLines.clear();
            packsList.setColumns ({ { "PACK", 0.0f }, { "VENDOR", 96.0f }, { "SAMPLES", 52.0f, true }, { "STATUS", 66.0f } });
            for (const auto& pk : packs)
            {
                ListWindow::Row r;
                r.lamp = Receipts::statusColour (pk.info.status, t);
                r.cells = { utf8 (pk.name), dash (pk.info.vendor), juce::String (pk.sampleCount), Receipts::statusLegend (pk.info.status) };
                r.tooltip = utf8 (pk.folder) + (pk.licenceFiles.empty() ? juce::String ("\nNo licence file found")
                                                                         : "\nLicence: " + utf8 (pk.info.licenceFile));
                rows.push_back (std::move (r));
            }
            packsList.setEmptyText (roots.empty() ? "ADD YOUR SAMPLE FOLDERS" : "SCAN TO FIND PACKS");
            packsLegend = "PACKS";
        }
        packsList.setRows (std::move (rows));
    }
    catch (const std::exception& e)
    {
        notice = "DATABASE: " + juce::String::fromUTF8 (e.what());
        noticeUntil = juce::Time::getMillisecondCounter() + 6000;
    }

    const bool scanning = store.isScanningLibrary();
    scanKey.setButtonText (scanning ? "STOP" : "SCAN");
    scanKey.setToggleState (scanning, juce::dontSendNotification);
    scanKey.setEnabled (! roots.empty() || scanning);
    removeRootKey.setEnabled (rootsList.getSelected() >= 0 || ! roots.empty());
    repaint (juce::Rectangle (0, juce::roundToInt (slotY * getScale()), getWidth(), juce::roundToInt (16.0f * getScale())));
}

void ReceiptsAudioProcessorEditor::updateReadout()
{
    const auto now = juce::Time::getMillisecondCounter();
    if (notice.isNotEmpty() && now < noticeUntil)
    {
        readout.setText (notice, notice);
        return;
    }
    if (store.library() == nullptr)
    {
        readout.setText ("CAN'T OPEN THE DATABASE", store.getOpenError(), true);
        return;
    }

    const juce::String recordNote = utf8 (receipts::disclaimer);
    if (page == Page::library)
    {
        if (store.isScanningLibrary())
        {
            readout.setText ("SCANNING LIBRARY  " + juce::String (juce::roundToInt (store.getLibraryProgress() * 100.0f)) + "%",
                             "Indexing new and changed files");
            return;
        }
        int samples = 0;
        for (const auto& pk : packs)
            samples += pk.sampleCount;
        auto text = juce::String ((int) packs.size()) + " PACKS  " + juce::String (samples) + " SAMPLES";
        if (store.getLibraryStatus().isNotEmpty())
            text += "  /  LAST SCAN: " + store.getLibraryStatus();
        readout.setText (text, "Library database: " + store.getDatabaseFile().getFullPathName() + "\nNothing is uploaded anywhere.");
        return;
    }

    if (session.isScanning())
    {
        readout.setText ("SCANNING  " + juce::String (juce::roundToInt (session.getProgress() * 100.0f)) + "%", "Matching every file");
        return;
    }
    if (session.getError().isNotEmpty())
    {
        readout.setText (session.getError().toUpperCase(), session.getError(), true);
        return;
    }
    const auto& sheet = session.getSheet();
    if (! session.hasProject())
    {
        readout.setText ("NO PROJECT", recordNote);
        return;
    }
    juce::String text = utf8 (sheet.daw).toUpperCase();
    text += (text.isEmpty() ? "" : "  /  ") + juce::String (sheet.summary.total) + " SAMPLES";
    if (sheet.summary.total > 0)
        text += "  /  " + utf8 (sheet.summary.text()).toUpperCase();
    const auto scanned = scannedLabel (sheet.scannedAt);
    if (scanned.isNotEmpty())
        text += "  /  " + scanned;
    juce::String tip = utf8 (sheet.method);
    for (const auto& w : sheet.warnings)
        tip += "\n" + utf8 (w);
    tip += (tip.isEmpty() ? "" : "\n\n") + recordNote;
    readout.setText (text, tip, ! sheet.warnings.empty());
}

void ReceiptsAudioProcessorEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refresh();
}

void ReceiptsAudioProcessorEditor::themeChanged()
{
    looks.applyTheme();
    sendLookAndFeelChange();
    refresh();
    repaint();
}

void ReceiptsAudioProcessorEditor::timerCallback()
{
    updateReadout();
    if (page == Page::library)
    {
        scanKey.setToggleState (store.isScanningLibrary(), juce::dontSendNotification);
    }
    if (! session.isScanning() && ! store.isScanningLibrary() && juce::Time::getMillisecondCounter() > noticeUntil)
        stopTimer();
}

void ReceiptsAudioProcessorEditor::openDetail (Receipts::DetailTarget target)
{
    detail = std::make_unique<Receipts::DetailPanel> (std::move (target));
    detail->onClose = [this] { closeDetail(); };
    addAndMakeVisible (*detail);
    detail->setBounds (getLocalBounds());
    detail->setScale (getScale());
    detail->grabKeyboardFocus();
}

void ReceiptsAudioProcessorEditor::closeDetail()
{
    detail.reset();
    refresh();
}

void ReceiptsAudioProcessorEditor::openRow (int index)
{
    if (index < 0 || index >= (int) sheetLines.size())
        return;
    const auto line = sheetLines[(size_t) index];
    if (line.instrument)
    {
        openSheetInstrument (line);
        return;
    }
    const auto& rows = session.getSheet().rows;
    if (line.items.front() >= rows.size())
        return;
    const auto row = rows[line.items.front()];

    Receipts::DetailTarget target;
    target.title = utf8 (row.file);
    target.info = { { "MATCH", matchDescription (row) },
                    { "PACK", dash (row.pack) },
                    { "FILE", utf8 (row.path.empty() ? row.ref : row.path) } };
    target.values = row.info;
    target.canApplyToPack = row.sampleId > 0 && row.packId > 0;
    target.packName = utf8 (row.pack);
    target.filePath = utf8 (row.path);
    target.commit = [this, row] (Field field, const juce::String& value, bool wholePack) { session.setField (row, field, value, wholePack); };
    if (row.added)
        target.remove = [this, row] { session.removeAddedFile (row); };
    openDetail (std::move (target));
}

void ReceiptsAudioProcessorEditor::openPack (int index)
{
    auto* library = store.library();
    if (library == nullptr)
        return;

    if (openPackId != 0)
    {
        if (index < 0 || index >= (int) sampleLines.size())
            return;
        const auto line = sampleLines[(size_t) index];
        if (line.instrument)
        {
            openPackInstrument (line);
            return;
        }
        if (line.items.front() >= packSamples.size())
            return;
        const auto sample = packSamples[line.items.front()];
        Receipts::DetailTarget target;
        target.title = Receipts::toFile (sample.path).getFileName();
        target.info = { { "PACK", utf8 (sample.packName) }, { "FILE", utf8 (sample.path) } };
        if (! sample.metadata.title.empty())
            target.info.push_back ({ "TITLE", utf8 (sample.metadata.title) });
        if (! sample.metadata.artist.empty())
            target.info.push_back ({ "ARTIST", utf8 (sample.metadata.artist) });
        if (! sample.metadata.copyright.empty())
            target.info.push_back ({ "COPYRIGHT", utf8 (sample.metadata.copyright) });
        target.values = sample.info;
        target.canApplyToPack = true;
        target.packName = utf8 (sample.packName);
        target.filePath = utf8 (sample.path);
        target.commit = [this, id = sample.id, pack = sample.packId] (Field field, const juce::String& value, bool wholePack)
        {
            if (auto* lib = store.library())
            {
                if (wholePack)
                    lib->setPackField (pack, field, value.toStdString());
                else
                    lib->setSampleField (id, field, value.toStdString());
                store.libraryChanged();
            }
        };
        openDetail (std::move (target));
        return;
    }

    if (index < 0 || index >= (int) packs.size())
        return;
    const auto pk = packs[(size_t) index];
    Receipts::DetailTarget target;
    target.title = utf8 (pk.name);
    target.isPack = true;
    target.name = utf8 (pk.name);
    target.info = { { "FOLDER", utf8 (pk.folder) }, { "SAMPLES", juce::String (pk.sampleCount) } };
    for (const auto& lic : pk.licenceFiles)
        target.info.push_back ({ "FOUND", Receipts::toFile (lic).getFileName() });
    target.values = pk.info;
    target.filePath = utf8 (pk.folder);
    target.commit = [this, id = pk.id] (Field field, const juce::String& value, bool)
    {
        if (auto* lib = store.library())
        {
            lib->setPackField (id, field, value.toStdString());
            store.libraryChanged();
        }
    };
    target.showSamples = [this, id = pk.id] { showPackSamples (id); };
    openDetail (std::move (target));
}

std::vector<ReceiptsAudioProcessorEditor::Line> ReceiptsAudioProcessorEditor::linesFor (const std::vector<receipts::fs::path>& files) const
{
    std::vector<Line> lines;
    for (const auto& entry : receipts::groupInstruments (files))
    {
        if (! entry.isInstrument())
        {
            Line single;
            single.items = entry.members;
            lines.push_back (std::move (single));
            continue;
        }
        Line instrument;
        instrument.items = entry.members;
        instrument.instrument = true;
        instrument.key = entry.key;
        instrument.name = utf8 (entry.instrument);
        instrument.range = utf8 (entry.range());
        instrument.notes = entry.noteCount;
        lines.push_back (instrument);
        if (isInstrumentOpen (entry.key))
        {
            for (auto member : entry.members)
            {
                Line file;
                file.items = { member };
                file.member = true;
                file.key = entry.key;
                lines.push_back (std::move (file));
            }
        }
    }
    return lines;
}

void ReceiptsAudioProcessorEditor::toggleInstrument (const std::string& key)
{
    if (! openInstruments.erase (key))
        openInstruments.insert (key);
    refresh();

    const bool samples = page == Page::library && openPackId != 0;
    auto& list = samples ? packsList : sheetList;
    const auto& lines = samples ? sampleLines : sheetLines;
    for (size_t i = 0; i < lines.size(); ++i)
    {
        if (lines[i].instrument && lines[i].key == key)
        {
            list.setSelected ((int) i);
            break;
        }
    }
}

void ReceiptsAudioProcessorEditor::openSheetInstrument (const Line& line)
{
    const auto& all = session.getSheet().rows;
    std::vector<receipts::SheetRow> rows;
    std::vector<receipts::LicenceInfo> infos;
    std::map<juce::String, int> matches;
    for (auto i : line.items)
    {
        if (i >= all.size())
            continue;
        rows.push_back (all[i]);
        infos.push_back (all[i].info);
        ++matches[matchLegend (all[i])];
    }
    if (rows.empty())
        return;

    juce::String matchText;
    for (const auto& [legend, count] : matches)
        matchText << (matchText.isEmpty() ? "" : ", ") << count << " " << legend;

    const auto shared = sharedInfo (infos);
    bool samePack = rows.front().packId > 0;
    for (const auto& row : rows)
        samePack = samePack && row.sampleId > 0 && row.packId == rows.front().packId;

    std::vector<size_t> indices (rows.size());
    for (size_t i = 0; i < rows.size(); ++i)
        indices[i] = i;

    Receipts::DetailTarget target;
    target.title = line.name;
    target.info = { { "SAMPLES", instrumentSummary (line) },
                    { "PACK", sameOrMixed (indices, [&] (size_t i) { return dash (rows[i].pack); }) },
                    { "MATCH", matchText },
                    { "FOLDER", folderOf (rows.front().path) } };
    target.values = shared.values;
    target.mixed = shared.mixed;
    target.mixedStatus = shared.mixedStatus;
    target.canApplyToPack = samePack;
    target.packName = utf8 (rows.front().pack);
    target.itemScope = "THIS INSTRUMENT";
    target.itemScopeTip = "Edits change every file of " + line.name;
    target.filePath = folderOf (rows.front().path);
    target.commit = [this, rows] (Field field, const juce::String& value, bool wholePack) { session.setField (rows, field, value, wholePack); };
    target.showSamples = [this, key = line.key]
    {
        if (! isInstrumentOpen (key))
            toggleInstrument (key);
    };
    target.showSamplesTip = "List this instrument's files";
    openDetail (std::move (target));
}

void ReceiptsAudioProcessorEditor::openPackInstrument (const Line& line)
{
    std::vector<receipts::SampleRecord> samples;
    std::vector<receipts::LicenceInfo> infos;
    for (auto i : line.items)
    {
        if (i >= packSamples.size())
            continue;
        samples.push_back (packSamples[i]);
        infos.push_back (packSamples[i].info);
    }
    if (samples.empty())
        return;

    const auto shared = sharedInfo (infos);
    Receipts::DetailTarget target;
    target.title = line.name;
    target.info = { { "SAMPLES", instrumentSummary (line) },
                    { "PACK", utf8 (samples.front().packName) },
                    { "FOLDER", folderOf (samples.front().path) } };
    target.values = shared.values;
    target.mixed = shared.mixed;
    target.mixedStatus = shared.mixedStatus;
    target.canApplyToPack = true;
    target.packName = utf8 (samples.front().packName);
    target.itemScope = "THIS INSTRUMENT";
    target.itemScopeTip = "Edits change every file of " + line.name;
    target.filePath = folderOf (samples.front().path);
    std::vector<int64_t> ids;
    for (const auto& sample : samples)
        ids.push_back (sample.id);
    target.commit = [this, ids, pack = samples.front().packId] (Field field, const juce::String& value, bool wholePack)
    {
        auto* lib = store.library();
        if (lib == nullptr)
            return;
        try
        {
            if (wholePack)
            {
                lib->setPackField (pack, field, value.toStdString());
            }
            else
            {
                receipts::Database::Transaction t (lib->database());
                for (auto id : ids)
                    lib->setSampleField (id, field, value.toStdString());
                t.commit();
            }
        }
        catch (const std::exception& e)
        {
            notice = "DATABASE: " + juce::String::fromUTF8 (e.what());
            noticeUntil = juce::Time::getMillisecondCounter() + 6000;
        }
        store.libraryChanged();
    };
    target.showSamples = [this, key = line.key]
    {
        if (! isInstrumentOpen (key))
            toggleInstrument (key);
    };
    target.showSamplesTip = "List this instrument's files";
    openDetail (std::move (target));
}

void ReceiptsAudioProcessorEditor::showPackSamples (int64_t packId)
{
    openPackId = packId;
    packsList.setSelected (-1);
    refresh();
}

void ReceiptsAudioProcessorEditor::showPackList()
{
    openPackId = 0;
    packsList.setSelected (-1);
    refresh();
}

void ReceiptsAudioProcessorEditor::addLibraryFolder (const juce::File& folder)
{
    auto* library = store.library();
    if (library == nullptr || ! folder.isDirectory())
        return;
    library->addRoot (Receipts::toPath (folder));
    store.libraryChanged();
    store.scanLibrary();
}

bool ReceiptsAudioProcessorEditor::exportSheet (const juce::File& destination, bool pdf)
{
    const auto& sheet = session.getSheet();
    const auto generated = juce::Time::getCurrentTime().formatted ("%e %B %Y, %H:%M").trim().toStdString();
    const auto content = pdf ? receipts::exportPdf (sheet, generated) : receipts::exportCsv (sheet, generated);
    const bool ok = destination.replaceWithData (content.data(), content.size());
    notice = ok ? "SAVED " + destination.getFileName().toUpperCase() : "COULDN'T SAVE " + destination.getFileName().toUpperCase();
    noticeUntil = juce::Time::getMillisecondCounter() + 4000;
    updateReadout();
    startTimerHz (4);
    return ok;
}

void ReceiptsAudioProcessorEditor::showProjectMenu()
{
    juce::PopupMenu menu;
    menu.addItem (1, "Choose a project file...");
    menu.addItem (2, "Choose a folder...");
    menu.addItem (3, "Add audio files...");
    const auto recent = session.recentProjects();
    int shown = 0;
    for (size_t i = 0; i < recent.size() && shown < 8; ++i)
    {
        const auto& p = recent[i];
        if (receipts::startsWith (p.key, "files:") || utf8 (p.key) == session.getProjectKey())
            continue;
        if (shown == 0)
        {
            menu.addSeparator();
            menu.addSectionHeader ("RECENT");
        }
        menu.addItem (100 + (int) i, utf8 (p.name.empty() ? p.key : p.name) + (p.daw.empty() ? "" : "  (" + utf8 (p.daw) + ")"));
        ++shown;
    }
    menu.addSeparator();
    menu.addItem (4, "Show the project", session.hasProject() && ! session.getProjectKey().startsWith ("files:"));
    menu.addItem (5, "Forget this project", session.hasProject());

    juce::Component::SafePointer<ReceiptsAudioProcessorEditor> safe (this);
    Zanders::LookAndFeel::showMenu (menu, projectWindow, [safe, recent] (int result)
    {
        if (safe == nullptr || result == 0)
            return;
        auto& self = *safe;
        if (result == 1)
            self.chooseProject (false);
        else if (result == 2)
            self.chooseProject (true);
        else if (result == 3)
            self.chooseAudioFiles();
        else if (result == 4)
            juce::File (self.session.getProjectKey()).revealToUser();
        else if (result == 5)
        {
            if (auto* lib = self.store.library())
                lib->forgetProject (self.session.getProjectKey().toStdString());
            self.session.clearProject();
        }
        else if (result >= 100 && result - 100 < (int) recent.size())
        {
            self.session.setProject (Receipts::toFile (recent[(size_t) (result - 100)].key));
            self.showPage (Page::sheet);
        }
    });
}

void ReceiptsAudioProcessorEditor::chooseProject (bool folder)
{
    const auto start = session.hasProject() && ! session.getProjectKey().startsWith ("files:")
                           ? juce::File (session.getProjectKey()).getParentDirectory()
                           : juce::File::getSpecialLocation (juce::File::userMusicDirectory);
    chooser = std::make_unique<juce::FileChooser> (folder ? "Choose the song's folder" : "Choose the song's project file", start,
                                                   folder ? juce::String() : juce::String ("*.als;*.flp;*.logicx;*.ptx;*.ptf;*.pts"));
    const int flags = juce::FileBrowserComponent::openMode
                    | (folder ? juce::FileBrowserComponent::canSelectDirectories : juce::FileBrowserComponent::canSelectFiles);
    juce::Component::SafePointer<ReceiptsAudioProcessorEditor> safe (this);
    chooser->launchAsync (flags, [safe] (const juce::FileChooser& fc)
    {
        if (safe == nullptr || fc.getResult() == juce::File())
            return;
        safe->session.setProject (fc.getResult());
        safe->showPage (Page::sheet);
    });
}

void ReceiptsAudioProcessorEditor::chooseAudioFiles()
{
    chooser = std::make_unique<juce::FileChooser> ("Add audio files to this sheet", juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.m4a;*.caf");
    juce::Component::SafePointer<ReceiptsAudioProcessorEditor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::canSelectMultipleItems,
                          [safe] (const juce::FileChooser& fc)
                          {
                              if (safe == nullptr || fc.getResults().isEmpty())
                                  return;
                              safe->session.addFiles (fc.getResults());
                              safe->showPage (Page::sheet);
                          });
}

void ReceiptsAudioProcessorEditor::chooseExport (bool pdf)
{
    if (! session.hasProject())
        return;
    auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    if (! session.getProjectKey().startsWith ("files:"))
    {
        const juce::File project (session.getProjectKey());
        folder = project.isDirectory() && project.getFileExtension().isEmpty() ? project : project.getParentDirectory();
    }
    const auto name = juce::File::createLegalFileName (session.getDisplayName() + " licence sheet") + (pdf ? ".pdf" : ".csv");
    chooser = std::make_unique<juce::FileChooser> (pdf ? "Save the licence sheet as a PDF" : "Save the licence sheet as CSV",
                                                   folder.getChildFile (name), pdf ? "*.pdf" : "*.csv");
    juce::Component::SafePointer<ReceiptsAudioProcessorEditor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe, pdf] (const juce::FileChooser& fc)
                          {
                              if (safe != nullptr && fc.getResult() != juce::File())
                                  safe->exportSheet (fc.getResult(), pdf);
                          });
}

void ReceiptsAudioProcessorEditor::chooseLibraryFolder()
{
    chooser = std::make_unique<juce::FileChooser> ("Add a sample library folder", juce::File::getSpecialLocation (juce::File::userMusicDirectory));
    juce::Component::SafePointer<ReceiptsAudioProcessorEditor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [safe] (const juce::FileChooser& fc)
                          {
                              if (safe != nullptr && fc.getResult().isDirectory())
                                  safe->addLibraryFolder (fc.getResult());
                          });
}

bool ReceiptsAudioProcessorEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    return ! files.isEmpty();
}

void ReceiptsAudioProcessorEditor::filesDropped (const juce::StringArray& paths, int, int)
{
    juce::Array<juce::File> files;
    for (const auto& p : paths)
        files.add (juce::File (p));

    if (page == Page::library)
    {
        for (const auto& f : files)
            if (f.isDirectory() && ! receipts::isProjectFile (Receipts::toPath (f)))
                addLibraryFolder (f);
        return;
    }

    if (files.size() == 1 && (receipts::isProjectFile (Receipts::toPath (files[0])) || files[0].isDirectory()))
    {
        session.setProject (files[0]);
        return;
    }
    session.addFiles (files);
}
