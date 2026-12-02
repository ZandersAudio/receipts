#pragma once

#include "Text.h"

#include <optional>
#include <string>
#include <vector>

namespace receipts
{
enum class ProjectKind
{
    ableton,
    flStudio,
    logic,
    proTools,
    folder,
    files
};

const char* projectKindName (ProjectKind);

struct ProjectReference
{
    std::string ref;
    fs::path path;
    bool exists = false;
};

struct ProjectScan
{
    ProjectKind kind = ProjectKind::folder;
    std::string method;
    std::vector<ProjectReference> references;
    std::vector<std::string> warnings;
    std::string error;

    bool ok() const { return error.empty(); }
};

struct ProjectParseOptions
{
    fs::path flUserData;
    fs::path flFactoryData;

    static ProjectParseOptions defaults();
};

ProjectKind detectProjectKind (const fs::path& project);
fs::path projectFolder (const fs::path& project);
std::string projectDisplayName (const fs::path& project);
bool isProjectFile (const fs::path& file);

ProjectScan scanProject (const fs::path& project, const ProjectParseOptions& options = ProjectParseOptions::defaults());
ProjectScan scanFiles (const std::vector<fs::path>& files);

std::optional<std::string> gunzip (const std::vector<uint8_t>& compressed);
std::string decodeXmlEntities (std::string_view text);
ProjectScan parseAbletonXml (const std::string& xml, const fs::path& projectDir);
ProjectScan parseFlStudio (const std::vector<uint8_t>& bytes, const fs::path& projectDir, const ProjectParseOptions& options);
std::vector<std::string> findAudioPathsInBinary (const std::vector<uint8_t>& bytes);
}
