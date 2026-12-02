#pragma once

#include "AudioFile.h"
#include "Database.h"
#include "Fingerprint.h"
#include "ProjectScan.h"

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace receipts
{
enum class Status
{
    unknown = 0,
    royaltyFree = 1,
    cleared = 2,
    needsClearance = 3
};

const char* statusName (Status);
std::optional<Status> statusFromName (const std::string&);

enum class Field
{
    vendor,
    licenceType,
    licenceFile,
    source,
    notes,
    status,
    name
};

enum class MatchKind
{
    hash,
    fingerprint,
    unknownSource
};

const char* matchName (MatchKind);

struct LicenceInfo
{
    std::string vendor;
    std::string licenceType;
    std::string licenceFile;
    std::string source;
    std::string notes;
    Status status = Status::unknown;
};

struct PackRecord
{
    int64_t id = 0;
    std::string folder;
    std::string name;
    LicenceInfo info;
    int sampleCount = 0;
    std::vector<std::string> licenceFiles;
};

struct SampleRecord
{
    int64_t id = 0;
    int64_t packId = 0;
    std::string path;
    std::string packName;
    std::string hash;
    double durationSeconds = 0.0;
    float activeSeconds = 0.0f;
    AudioMetadata metadata;
    LicenceInfo info;
};

struct ScanProgress
{
    size_t done = 0;
    size_t total = 0;
    std::string current;
};

struct ScanStats
{
    size_t found = 0;
    size_t analysed = 0;
    size_t unchanged = 0;
    size_t removed = 0;
    size_t failed = 0;
    size_t licenceFiles = 0;
    bool cancelled = false;
};

struct SheetRow
{
    int64_t projectFileId = 0;
    int64_t sampleId = 0;
    int64_t packId = 0;
    std::string ref;
    std::string file;
    std::string path;
    std::string pack;
    LicenceInfo info;
    MatchKind match = MatchKind::unknownSource;
    bool exists = true;
    bool added = false;
    float distanceDb = 0.0f;
};

struct SheetSummary
{
    int total = 0;
    int royaltyFree = 0;
    int cleared = 0;
    int needsClearance = 0;
    int unknown = 0;
    int unknownSource = 0;
    int missing = 0;

    std::string text() const;
};

struct Sheet
{
    std::string projectKey;
    std::string projectPath;
    std::string projectName;
    std::string daw;
    std::string method;
    std::vector<std::string> warnings;
    int64_t scannedAt = 0;
    std::vector<SheetRow> rows;
    SheetSummary summary;
};

struct ProjectSummary
{
    std::string key;
    std::string name;
    std::string daw;
    int64_t scannedAt = 0;
};

using ProgressCallback = std::function<void (const ScanProgress&)>;

class Library
{
public:
    explicit Library (const fs::path& databaseFile);

    std::vector<std::string> roots();
    bool addRoot (const fs::path& folder);
    void removeRoot (const std::string& folder);

    ScanStats scan (AudioDecoder& decoder, const ProgressCallback& progress = {}, const std::atomic<bool>* cancel = nullptr);

    std::vector<PackRecord> packs();
    std::optional<PackRecord> pack (int64_t id);
    std::vector<SampleRecord> samplesInPack (int64_t packId);
    std::optional<SampleRecord> sample (int64_t id);
    std::vector<SampleRecord> samplesWithHash (const std::string& hash);
    size_t sampleCount();

    void setPackField (int64_t packId, Field field, const std::string& value);
    void setSampleField (int64_t sampleId, Field field, const std::string& value);
    void setProjectFileField (int64_t projectFileId, Field field, const std::string& value);

    struct Match
    {
        MatchKind kind = MatchKind::unknownSource;
        int64_t sampleId = 0;
        float distanceDb = 0.0f;
        std::string hash;
    };

    Match matchFile (const fs::path& file, AudioDecoder& decoder);

    Sheet scanAndMatchProject (const std::string& projectKey, const ProjectScan& scan, AudioDecoder& decoder,
                               const ProgressCallback& progress = {}, const std::atomic<bool>* cancel = nullptr);
    void addFilesToProject (const std::string& projectKey, const std::vector<fs::path>& files, AudioDecoder& decoder);
    void removeProjectFile (int64_t projectFileId);
    std::optional<Sheet> sheet (const std::string& projectKey);
    std::vector<ProjectSummary> projects();
    void forgetProject (const std::string& projectKey);

    Database& database() { return db; }

    static constexpr double analysisSeconds = Fingerprint::maxAnalysedSeconds + 2.0;

private:
    void createSchema();
    int64_t ensurePack (int64_t rootId, const std::string& folder, const std::string& name);
    int64_t ensureProject (const std::string& key);
    void upsertProjectFile (int64_t projectId, const ProjectReference& ref, const Match& match, bool added);
    void applyLicenceGuess (int64_t packId, const fs::path& licenceFile);

    Database db;
};

std::string guessVendorFromFolder (const std::string& folderName);
std::optional<std::pair<std::string, Status>> guessLicenceFromText (const std::string& text);
}
