#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include "Core/Library.h"

#include <atomic>
#include <functional>
#include <memory>

namespace Receipts
{
juce::File toFile (const std::string& utf8);
std::string toUtf8 (const juce::File& file);
receipts::fs::path toPath (const juce::File& file);

class JuceAudioDecoder final : public receipts::AudioDecoder
{
public:
    JuceAudioDecoder();
    std::optional<receipts::DecodedAudio> decode (const receipts::fs::path& file, double maxSeconds) override;

private:
    juce::AudioFormatManager formats;
};

class Store final : public juce::ChangeBroadcaster
{
public:
    Store();
    ~Store() override;

    static juce::File defaultDatabaseFile();
    juce::File getDatabaseFile() const { return databaseFile; }

    receipts::Library* library() noexcept { return lib.get(); }
    juce::String getOpenError() const { return openError; }

    using Job = std::function<void (receipts::Library&, receipts::AudioDecoder&, const std::atomic<bool>& cancel)>;
    void runInBackground (Job job);

    void scanLibrary();
    void cancelLibraryScan() { libraryCancel = true; }
    bool isScanningLibrary() const noexcept { return libraryScanning; }
    float getLibraryProgress() const noexcept { return libraryProgress; }
    juce::String getLibraryStatus() const { return libraryStatus; }

    void libraryChanged() { sendChangeMessage(); }
    bool isBusy() const noexcept { return pending.load() > 0; }

private:
    juce::File databaseFile;
    std::unique_ptr<receipts::Library> lib;
    juce::String openError;

    std::unique_ptr<receipts::Library> workerLib;
    std::unique_ptr<JuceAudioDecoder> workerDecoder;
    std::atomic<bool> shuttingDown { false };
    std::atomic<int> pending { 0 };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);

    std::atomic<bool> libraryScanning { false };
    std::atomic<bool> libraryCancel { false };
    std::atomic<float> libraryProgress { 0.0f };
    juce::String libraryStatus;

    juce::ThreadPool pool { juce::ThreadPoolOptions {}.withThreadName ("Receipts worker").withNumberOfThreads (1) };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Store)
};

class ProjectSession final : public juce::ChangeBroadcaster,
                             private juce::ChangeListener
{
public:
    ProjectSession();
    ~ProjectSession() override;

    Store& getStore() { return *store; }

    juce::String getProjectKey() const { return key; }
    bool hasProject() const { return key.isNotEmpty(); }
    juce::String getDisplayName() const;

    void setProject (const juce::File& projectFileOrFolder);
    void restoreProjectKey (const juce::String& savedKey);
    void addFiles (const juce::Array<juce::File>& files);
    void clearProject();
    void rescan();
    void cancelScan();

    bool isScanning() const noexcept { return scanning; }
    float getProgress() const noexcept { return progress->load(); }

    const receipts::Sheet& getSheet() const { return sheet; }
    juce::String getError() const { return error; }

    void setField (const receipts::SheetRow& row, receipts::Field field, const juce::String& value, bool wholePack);
    void setField (const std::vector<receipts::SheetRow>& rows, receipts::Field field, const juce::String& value, bool wholePack);
    void removeAddedFile (const receipts::SheetRow& row);
    std::vector<receipts::ProjectSummary> recentProjects();

    void reload();

    std::function<void (const juce::String&)> onProjectChanged;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void setKey (const juce::String& newKey);
    void finishScan (int scanGeneration, const juce::String& scanError);

    juce::SharedResourcePointer<Store> store;
    juce::String key;
    receipts::Sheet sheet;
    juce::String error;
    std::atomic<bool> scanning { false };
    std::shared_ptr<std::atomic<float>> progress = std::make_shared<std::atomic<float>> (0.0f);
    std::shared_ptr<std::atomic<bool>> cancel = std::make_shared<std::atomic<bool>> (false);
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    int generation = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ProjectSession)
};
}
