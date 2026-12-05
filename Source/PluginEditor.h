#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "DetailPanel.h"
#include "Parts.h"
#include "PluginProcessor.h"
#include "Zanders/ZandersThemeSwitch.h"

#include <set>

class ReceiptsAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                           public juce::FileDragAndDropTarget,
                                           private juce::ChangeListener,
                                           private Zanders::ThemeManager::Listener,
                                           private juce::Timer
{
public:
    using ListWindow = Receipts::ListWindow;
    using StatusStrip = Receipts::StatusStrip;
    using ProjectWindow = Receipts::ProjectWindow;

    static constexpr int designWidth = 640;
    static constexpr int designHeight = 500;

    enum class Page
    {
        sheet,
        library
    };

    // One line of the sheet or of a pack's sample list: a single file, an instrument (several
    // files, one per note) or, while the instrument is open, one of its files.
    struct Line
    {
        std::vector<size_t> items; // indices into the sheet's rows or the pack's samples
        bool instrument = false;
        bool member = false;
        std::string key;
        juce::String name;
        juce::String range;
        int notes = 0;
    };

    explicit ReceiptsAudioProcessorEditor (ReceiptsAudioProcessor&);
    ~ReceiptsAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    void showPage (Page page);
    Page getPage() const noexcept { return page; }
    float getScale() const noexcept { return (float) getWidth() / (float) designWidth; }

    void openRow (int index);
    void openPack (int index);
    void toggleInstrument (std::string key); // by value: refresh() replaces the lines a caller's key may live in
    bool isInstrumentOpen (const std::string& key) const { return openInstruments.count (key) > 0; }
    const std::vector<Line>& getSheetLines() const { return sheetLines; }
    const std::vector<Line>& getSampleLines() const { return sampleLines; }
    void showPackSamples (int64_t packId);
    void showPackList();
    void addLibraryFolder (const juce::File& folder);
    bool exportSheet (const juce::File& destination, bool pdf);

    ListWindow& getSheetList() { return sheetList; }
    ListWindow& getRootsList() { return rootsList; }
    ListWindow& getPacksList() { return packsList; }
    StatusStrip& getStrip() { return strip; }
    ProjectWindow& getProjectWindow() { return projectWindow; }
    Receipts::Readout& getReadout() { return readout; }
    Receipts::DetailPanel* getDetailPanel() { return detail.get(); }
    juce::TextButton& getRescanKey() { return rescanKey; }
    juce::TextButton& getSheetKey() { return sheetKey; }
    juce::TextButton& getLibraryKey() { return libraryKey; }
    juce::TextButton& getScanKey() { return scanKey; }

    void refresh();

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void themeChanged() override;
    void timerCallback() override;

    void refreshSheet();
    void refreshLibrary();
    void updateReadout();
    void showProjectMenu();
    void chooseProject (bool folder);
    void chooseAudioFiles();
    void chooseExport (bool pdf);
    void chooseLibraryFolder();
    void openDetail (Receipts::DetailTarget target);
    void openSheetInstrument (const Line& line);
    void openPackInstrument (const Line& line);
    std::vector<Line> linesFor (const std::vector<receipts::fs::path>& files) const;
    void closeDetail();
    void layoutPage();

    ReceiptsAudioProcessor& owner;
    Receipts::ProjectSession& session;
    Receipts::Store& store;

    Zanders::LookAndFeel looks;
    Zanders::Draw::PlateCache plate;
    Zanders::ThemeSwitch themeSwitch;

    ProjectWindow projectWindow;
    juce::TextButton rescanKey { "RESCAN" };
    StatusStrip strip;
    juce::TextButton sheetKey { "SHEET" };
    juce::TextButton libraryKey { "LIBRARY" };
    juce::TextButton csvKey { "EXPORT CSV" };
    juce::TextButton pdfKey { "EXPORT PDF" };
    ListWindow sheetList;

    ListWindow rootsList;
    ListWindow packsList;
    juce::TextButton addRootKey { "ADD" };
    juce::TextButton removeRootKey { "REMOVE" };
    juce::TextButton scanKey { "SCAN" };
    juce::TextButton backKey { "PACKS" };
    juce::String packsLegend { "PACKS" };

    Receipts::Readout readout;
    juce::String notice;
    juce::uint32 noticeUntil = 0;

    std::unique_ptr<Receipts::DetailPanel> detail;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltips { this, 700 };

    Page page = Page::sheet;
    std::vector<receipts::PackRecord> packs;
    std::vector<receipts::SampleRecord> packSamples;
    std::vector<std::string> roots;
    int64_t openPackId = 0;
    std::vector<Line> sheetLines;
    std::vector<Line> sampleLines;
    std::set<std::string> openInstruments;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReceiptsAudioProcessorEditor)
};
