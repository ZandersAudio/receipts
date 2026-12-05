#include "Store.h"

#include <set>

namespace Receipts
{
juce::File toFile (const std::string& utf8)
{
    return juce::File (juce::String::fromUTF8 (utf8.c_str()));
}

std::string toUtf8 (const juce::File& file)
{
    return file.getFullPathName().toStdString();
}

receipts::fs::path toPath (const juce::File& file)
{
    return receipts::pathFromUtf8 (toUtf8 (file));
}

JuceAudioDecoder::JuceAudioDecoder()
{
    formats.registerBasicFormats();
}

std::optional<receipts::DecodedAudio> JuceAudioDecoder::decode (const receipts::fs::path& file, double maxSeconds)
{
    const auto ext = receipts::extensionLower (file);
    if (ext == "wav" || ext == "wave" || ext == "bwf" || ext == "aif" || ext == "aiff" || ext == "aifc")
        if (auto decoded = receipts::decodeWavOrAiff (file, maxSeconds))
            return decoded;

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (toFile (receipts::pathToUtf8 (file))));
    if (reader == nullptr || reader->sampleRate <= 0.0 || reader->numChannels == 0)
        return std::nullopt;

    receipts::DecodedAudio out;
    out.sampleRate = reader->sampleRate;
    out.channels = (int) reader->numChannels;
    out.bitsPerSample = (int) reader->bitsPerSample;
    out.durationSeconds = (double) reader->lengthInSamples / reader->sampleRate;

    auto frames = reader->lengthInSamples;
    if (maxSeconds > 0.0)
        frames = juce::jmin (frames, (juce::int64) std::ceil (maxSeconds * reader->sampleRate));
    frames = juce::jmax ((juce::int64) 0, juce::jmin (frames, (juce::int64) std::numeric_limits<int>::max()));

    juce::AudioBuffer<float> buffer ((int) reader->numChannels, (int) frames);
    if (! reader->read (&buffer, 0, (int) frames, 0, true, true))
        return std::nullopt;
    out.mono.assign ((size_t) frames, 0.0f);
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        const auto* src = buffer.getReadPointer (ch);
        for (int i = 0; i < (int) frames; ++i)
            out.mono[(size_t) i] += src[i] / (float) buffer.getNumChannels();
    }

    const auto& meta = reader->metadataValues;
    const auto first = [&meta] (std::initializer_list<const char*> keys)
    {
        for (auto* k : keys)
            if (meta.containsKey (k))
                return meta[k].trim().toStdString();
        return std::string();
    };
    out.metadata.title = first ({ "title", "TITLE", "INAM" });
    out.metadata.artist = first ({ "artist", "ARTIST", "IART" });
    out.metadata.comment = first ({ "comments", "comment", "COMMENT", "ICMT" });
    out.metadata.copyright = first ({ "copyright", "COPYRIGHT", "ICOP" });
    return out;
}

Store::Store() : databaseFile (defaultDatabaseFile())
{
    try
    {
        lib = std::make_unique<receipts::Library> (toPath (databaseFile));
    }
    catch (const std::exception& e)
    {
        openError = juce::String::fromUTF8 (e.what());
    }
}

Store::~Store()
{
    shuttingDown = true;
    libraryCancel = true;
    *alive = false;
    pool.removeAllJobs (true, 30000);
    workerLib.reset();
}

juce::File Store::defaultDatabaseFile()
{
    const auto overridePath = juce::SystemStats::getEnvironmentVariable ("RECEIPTS_DATABASE", {});
    if (overridePath.isNotEmpty())
        return juce::File (overridePath);
#if JUCE_MAC
    const auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Application Support");
#else
    const auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
#endif
    return base.getChildFile ("Zanders").getChildFile ("Receipts").getChildFile ("receipts.sqlite");
}

void Store::runInBackground (Job job)
{
    if (shuttingDown || lib == nullptr)
        return;
    ++pending;
    pool.addJob ([this, work = std::move (job)]
    {
        if (! shuttingDown)
        {
            try
            {
                if (workerLib == nullptr)
                    workerLib = std::make_unique<receipts::Library> (toPath (databaseFile));
                if (workerDecoder == nullptr)
                    workerDecoder = std::make_unique<JuceAudioDecoder>();
                work (*workerLib, *workerDecoder, shuttingDown);
            }
            catch (const std::exception& e)
            {
                DBG ("Receipts job failed: " << e.what());
            }
        }
        --pending;
    });
}

void Store::scanLibrary()
{
    if (libraryScanning || lib == nullptr)
        return;
    libraryScanning = true;
    libraryCancel = false;
    libraryProgress = 0.0f;
    libraryStatus = "SCANNING";
    sendChangeMessage();

    runInBackground ([this, a = alive] (receipts::Library& library, receipts::AudioDecoder& decoder, const std::atomic<bool>&)
    {
        receipts::ScanStats stats;
        juce::String failure;
        try
        {
            stats = library.scan (decoder, [this] (const receipts::ScanProgress& p)
            { libraryProgress = p.total > 0 ? (float) p.done / (float) p.total : 0.0f; }, &libraryCancel);
        }
        catch (const std::exception& e)
        {
            failure = juce::String::fromUTF8 (e.what());
        }
        juce::MessageManager::callAsync ([this, a, stats, failure]
        {
            if (! *a)
                return;
            libraryScanning = false;
            libraryProgress = 1.0f;
            if (failure.isNotEmpty())
                libraryStatus = "SCAN FAILED: " + failure;
            else if (stats.cancelled)
                libraryStatus = "SCAN STOPPED";
            else
                libraryStatus = juce::String ((int) stats.found) + " SAMPLES  " + juce::String ((int) stats.analysed) + " NEW  "
                              + juce::String ((int) stats.removed) + " GONE"
                              + (stats.failed > 0 ? "  " + juce::String ((int) stats.failed) + " UNREADABLE" : juce::String());
            sendChangeMessage();
        });
    });
}

ProjectSession::ProjectSession()
{
    store->addChangeListener (this);
}

ProjectSession::~ProjectSession()
{
    *alive = false;
    *cancel = true;
    store->removeChangeListener (this);
}

juce::String ProjectSession::getDisplayName() const
{
    if (key.isEmpty())
        return {};
    if (key.startsWith ("files:"))
        return "Dropped files";
    if (! sheet.projectName.empty())
        return juce::String::fromUTF8 (sheet.projectName.c_str());
    return juce::String::fromUTF8 (receipts::projectDisplayName (receipts::pathFromUtf8 (key.toStdString())).c_str());
}

void ProjectSession::setKey (const juce::String& newKey)
{
    if (newKey == key)
        return;
    *cancel = true;
    cancel = std::make_shared<std::atomic<bool>> (false);
    ++generation;
    scanning = false;
    key = newKey;
    error.clear();
    sheet = {};
    if (onProjectChanged)
        onProjectChanged (key);
}

void ProjectSession::setProject (const juce::File& project)
{
    setKey (project.getFullPathName());
    reload();
    rescan();
}

void ProjectSession::restoreProjectKey (const juce::String& savedKey)
{
    if (savedKey == key)
        return;
    setKey (savedKey);
    reload();
    if (key.isNotEmpty() && sheet.scannedAt == 0 && sheet.rows.empty())
        rescan();
    else
        sendChangeMessage();
}

void ProjectSession::clearProject()
{
    setKey ({});
    sendChangeMessage();
}

void ProjectSession::addFiles (const juce::Array<juce::File>& files)
{
    if (files.isEmpty() || store->library() == nullptr)
        return;
    if (key.isEmpty())
        setKey ("files:" + juce::Uuid().toDashedString());

    std::vector<receipts::fs::path> paths;
    for (const auto& f : files)
        paths.push_back (toPath (f));

    const auto k = key.toStdString();
    const int gen = generation;
    scanning = true;
    sendChangeMessage();
    store->runInBackground ([this, a = alive, k, paths, gen] (receipts::Library& library, receipts::AudioDecoder& decoder,
                                                              const std::atomic<bool>&)
    {
        juce::String failure;
        try
        {
            library.addFilesToProject (k, paths, decoder);
        }
        catch (const std::exception& e)
        {
            failure = juce::String::fromUTF8 (e.what());
        }
        juce::MessageManager::callAsync ([this, a, gen, failure]
        {
            if (*a)
                finishScan (gen, failure);
        });
    });
}

void ProjectSession::rescan()
{
    if (key.isEmpty() || store->library() == nullptr)
        return;
    *cancel = true;
    cancel = std::make_shared<std::atomic<bool>> (false);
    const int gen = ++generation;
    scanning = true;
    progress->store (0.0f);
    error.clear();
    sendChangeMessage();

    const auto k = key.toStdString();
    store->runInBackground ([this, a = alive, c = cancel, p = progress, k, gen] (receipts::Library& library,
                                                                                receipts::AudioDecoder& decoder,
                                                                                const std::atomic<bool>&)
    {
        juce::String failure;
        try
        {
            receipts::ProjectScan scan;
            if (receipts::startsWith (k, "files:"))
            {
                scan.kind = receipts::ProjectKind::files;
                scan.method = "Dropped files";
            }
            else
            {
                const auto path = receipts::pathFromUtf8 (k);
                std::error_code ec;
                if (! receipts::fs::exists (path, ec))
                    scan.error = "Can't find the project. Choose it again, or drop it on Receipts.";
                else
                    scan = receipts::scanProject (path);
            }
            if (scan.ok())
                library.scanAndMatchProject (k, scan, decoder, [p] (const receipts::ScanProgress& sp)
                { p->store (sp.total > 0 ? (float) sp.done / (float) sp.total : 0.0f); }, c.get());
            else
                failure = juce::String::fromUTF8 (scan.error.c_str());
        }
        catch (const std::exception& e)
        {
            failure = juce::String::fromUTF8 (e.what());
        }
        juce::MessageManager::callAsync ([this, a, gen, failure]
        {
            if (*a)
                finishScan (gen, failure);
        });
    });
}

void ProjectSession::cancelScan()
{
    *cancel = true;
}

void ProjectSession::finishScan (int scanGeneration, const juce::String& scanError)
{
    if (scanGeneration != generation)
        return;
    scanning = false;
    error = scanError;
    progress->store (1.0f);
    reload();
    sendChangeMessage();
}

void ProjectSession::reload()
{
    auto* library = store->library();
    if (library == nullptr)
    {
        error = store->getOpenError();
        return;
    }
    if (key.isEmpty())
    {
        sheet = {};
        return;
    }
    try
    {
        sheet = library->sheet (key.toStdString()).value_or (receipts::Sheet {});
    }
    catch (const std::exception& e)
    {
        error = juce::String::fromUTF8 (e.what());
    }
}

void ProjectSession::setField (const receipts::SheetRow& row, receipts::Field field, const juce::String& value, bool wholePack)
{
    setField (std::vector<receipts::SheetRow> { row }, field, value, wholePack);
}

void ProjectSession::setField (const std::vector<receipts::SheetRow>& rows, receipts::Field field, const juce::String& value,
                               bool wholePack)
{
    auto* library = store->library();
    if (library == nullptr || rows.empty())
        return;
    try
    {
        const auto v = value.toStdString();
        std::set<int64_t> packsDone;
        std::vector<const receipts::SheetRow*> rest;
        for (const auto& row : rows)
        {
            if (row.sampleId > 0 && wholePack && row.packId > 0)
            {
                if (packsDone.insert (row.packId).second)
                    library->setPackField (row.packId, field, v);
            }
            else
            {
                rest.push_back (&row);
            }
        }
        if (! rest.empty())
        {
            receipts::Database::Transaction t (library->database());
            for (const auto* row : rest)
            {
                if (row->sampleId > 0)
                    library->setSampleField (row->sampleId, field, v);
                else
                    library->setProjectFileField (row->projectFileId, field, v);
            }
            t.commit();
        }
    }
    catch (const std::exception& e)
    {
        error = juce::String::fromUTF8 (e.what());
    }
    store->libraryChanged();
}

void ProjectSession::removeAddedFile (const receipts::SheetRow& row)
{
    auto* library = store->library();
    if (library == nullptr || ! row.added)
        return;
    library->removeProjectFile (row.projectFileId);
    reload();
    sendChangeMessage();
}

std::vector<receipts::ProjectSummary> ProjectSession::recentProjects()
{
    auto* library = store->library();
    if (library == nullptr)
        return {};
    try
    {
        return library->projects();
    }
    catch (const std::exception&)
    {
        return {};
    }
}

void ProjectSession::changeListenerCallback (juce::ChangeBroadcaster*)
{
    reload();
    sendChangeMessage();
}
}
