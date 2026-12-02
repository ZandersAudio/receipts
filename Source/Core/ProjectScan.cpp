#include "ProjectScan.h"

#include <miniz.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <fstream>
#include <set>

namespace receipts
{
namespace
{
std::vector<uint8_t> readAll (const fs::path& file)
{
    std::ifstream in (file, std::ios::binary);
    if (! in)
        return {};
    return std::vector<uint8_t> ((std::istreambuf_iterator<char> (in)), std::istreambuf_iterator<char>());
}

bool existsFile (const fs::path& p)
{
    std::error_code ec;
    return ! p.empty() && fs::is_regular_file (p, ec);
}

bool existsDir (const fs::path& p)
{
    std::error_code ec;
    return ! p.empty() && fs::is_directory (p, ec);
}

class ReferenceList
{
public:
    explicit ReferenceList (std::vector<ProjectReference>& r) : refs (r) {}

    void add (const std::string& ref, const fs::path& path, bool exists)
    {
        const auto key = exists ? pathToUtf8 (path.lexically_normal()) : "ref:" + ref;
        if (seen.insert (key).second)
            refs.push_back ({ ref, path, exists });
    }

private:
    std::vector<ProjectReference>& refs;
    std::set<std::string> seen;
};

void addAudioUnder (const fs::path& dir, const fs::path& relativeTo, ReferenceList& list)
{
    std::error_code ec;
    if (! existsDir (dir))
        return;
    std::vector<fs::path> found;
    for (fs::recursive_directory_iterator it (dir, fs::directory_options::skip_permission_denied, ec), end; it != end;
         it.increment (ec))
    {
        if (ec)
            break;
        if (isHiddenName (it->path()))
        {
            if (it->is_directory (ec))
                it.disable_recursion_pending();
            continue;
        }
        if (it->is_regular_file (ec) && isAudioFile (it->path()))
            found.push_back (it->path());
    }
    std::sort (found.begin(), found.end());
    for (const auto& p : found)
        list.add (p.lexically_relative (relativeTo).generic_u8string(), p, true);
}

std::string attributeValue (std::string_view element, std::string_view attribute)
{
    const std::string key = " " + std::string (attribute) + "=\"";
    const auto at = element.find (key);
    if (at == std::string_view::npos)
        return {};
    const auto start = at + key.size();
    const auto end = element.find ('"', start);
    if (end == std::string_view::npos)
        return {};
    return decodeXmlEntities (element.substr (start, end - start));
}

std::string valueOf (std::string_view block, std::string_view tag)
{
    const std::string open = "<" + std::string (tag) + " ";
    size_t at = 0;
    while ((at = block.find (open, at)) != std::string_view::npos)
    {
        const auto end = block.find ('>', at);
        if (end == std::string_view::npos)
            return {};
        const auto element = block.substr (at, end - at);
        if (contains (element, " Value=\""))
            return attributeValue (element, "Value");
        at = end;
    }
    return {};
}

std::vector<std::string> dirsIn (std::string_view block)
{
    std::vector<std::string> dirs;
    size_t at = 0;
    while ((at = block.find ("<RelativePathElement", at)) != std::string_view::npos)
    {
        const auto end = block.find ('>', at);
        if (end == std::string_view::npos)
            break;
        dirs.push_back (attributeValue (block.substr (at, end - at), "Dir"));
        at = end;
    }
    return dirs;
}

std::string_view section (std::string_view block, std::string_view tag)
{
    const std::string open = "<" + std::string (tag) + ">";
    const std::string close = "</" + std::string (tag) + ">";
    const auto a = block.find (open);
    if (a == std::string_view::npos)
        return {};
    const auto b = block.find (close, a);
    if (b == std::string_view::npos)
        return {};
    return block.substr (a + open.size(), b - a - open.size());
}

fs::path firstExisting (std::initializer_list<fs::path> candidates)
{
    for (const auto& c : candidates)
        if (existsFile (c))
            return c;
    return {};
}

std::string expandFlPlaceholders (std::string path, const ProjectParseOptions& options)
{
    const auto replace = [&path] (const std::string& token, const fs::path& with)
    {
        const auto lower = toLower (path);
        const auto at = lower.find (toLower (token));
        if (at != std::string::npos && ! with.empty())
        {
            auto rest = path.substr (at + token.size());
            while (! rest.empty() && (rest.front() == '\\' || rest.front() == '/'))
                rest.erase (0, 1);
            path = pathToUtf8 (with) + "/" + rest;
        }
    };
    replace ("%FLStudioUserData%", options.flUserData);
    replace ("%FLStudioFactoryData%", options.flFactoryData);
    return path;
}

std::string urlDecode (const std::string& s)
{
    std::string out;
    for (size_t i = 0; i < s.size(); ++i)
    {
        if (s[i] == '%' && i + 2 < s.size() && std::isxdigit ((unsigned char) s[i + 1]) && std::isxdigit ((unsigned char) s[i + 2]))
        {
            out += (char) std::strtol (s.substr (i + 1, 2).c_str(), nullptr, 16);
            i += 2;
        }
        else
        {
            out += s[i];
        }
    }
    return out;
}

bool startsWithDrive (const std::string& s, size_t at)
{
    return at + 2 < s.size() && std::isalpha ((unsigned char) s[at]) && s[at + 1] == ':' && (s[at + 2] == '\\' || s[at + 2] == '/')
           && (at == 0 || ! std::isalnum ((unsigned char) s[at - 1]));
}

void collectPathsFromString (const std::string& run, std::vector<std::string>& out)
{
    auto lower = toLower (run);
    static const std::array<const char*, 9> exts { ".wav", ".aiff", ".aif", ".aifc", ".flac", ".mp3", ".caf", ".m4a", ".ogg" };
    size_t searchFrom = 0;
    while (searchFrom < lower.size())
    {
        size_t bestAt = std::string::npos;
        size_t bestLen = 0;
        for (const char* e : exts)
        {
            const auto at = lower.find (e, searchFrom);
            if (at != std::string::npos && (at < bestAt || (at == bestAt && std::strlen (e) > bestLen)))
            {
                bestAt = at;
                bestLen = std::strlen (e);
            }
        }
        if (bestAt == std::string::npos)
            break;
        const auto end = bestAt + bestLen;
        if (end < lower.size() && std::isalnum ((unsigned char) lower[end]))
        {
            searchFrom = end;
            continue;
        }
        auto start = run.rfind ("file://", bestAt);
        std::string candidate;
        if (start != std::string::npos && start >= searchFrom)
        {
            candidate = urlDecode (run.substr (start + 7, end - start - 7));
            if (candidate.size() > 3 && candidate.front() == '/' && startsWithDrive (candidate, 1))
                candidate.erase (0, 1);
        }
        else
        {
            start = std::string::npos;
            for (size_t i = searchFrom; i < bestAt; ++i)
                if (run[i] == '/' || startsWithDrive (run, i))
                {
                    start = i;
                    break;
                }
            if (start == std::string::npos)
            {
                searchFrom = end;
                continue;
            }
            candidate = run.substr (start, end - start);
        }
        if (! candidate.empty() && (candidate.front() == '/' || startsWithDrive (candidate, 0)))
            out.push_back (candidate);
        searchFrom = end;
    }
}

fs::path homeFolder()
{
#if defined(_WIN32)
    const char* home = std::getenv ("USERPROFILE");
#else
    const char* home = std::getenv ("HOME");
#endif
    return home != nullptr ? pathFromUtf8 (home) : fs::path();
}
}

const char* projectKindName (ProjectKind kind)
{
    switch (kind)
    {
        case ProjectKind::ableton:  return "Ableton Live";
        case ProjectKind::flStudio: return "FL Studio";
        case ProjectKind::logic:    return "Logic Pro";
        case ProjectKind::proTools: return "Pro Tools";
        case ProjectKind::folder:   return "Folder";
        case ProjectKind::files:    return "Dropped files";
    }
    return "Folder";
}

ProjectParseOptions ProjectParseOptions::defaults()
{
    ProjectParseOptions o;
    const auto home = homeFolder();
    if (! home.empty())
        o.flUserData = home / "Documents" / "Image-Line" / "FL Studio";

    std::error_code ec;
#if defined(__APPLE__)
    const fs::path apps ("/Applications");
    if (existsDir (apps))
        for (const auto& entry : fs::directory_iterator (apps, ec))
        {
            const auto name = entry.path().filename().u8string();
            if (startsWith (name, "FL Studio") && endsWith (name, ".app"))
            {
                o.flFactoryData = entry.path() / "Contents" / "Resources" / "FL";
                break;
            }
        }
#elif defined(_WIN32)
    const fs::path vendor ("C:/Program Files/Image-Line");
    if (existsDir (vendor))
        for (const auto& entry : fs::directory_iterator (vendor, ec))
            if (startsWith (entry.path().filename().u8string(), "FL Studio"))
            {
                o.flFactoryData = entry.path();
                break;
            }
#endif
    return o;
}

ProjectKind detectProjectKind (const fs::path& project)
{
    const auto ext = extensionLower (project);
    if (ext == "als")
        return ProjectKind::ableton;
    if (ext == "flp")
        return ProjectKind::flStudio;
    if (ext == "logicx" || ext == "logic")
        return ProjectKind::logic;
    if (ext == "ptx" || ext == "ptf" || ext == "pts")
        return ProjectKind::proTools;
    return existsDir (project) ? ProjectKind::folder : ProjectKind::files;
}

bool isProjectFile (const fs::path& file)
{
    const auto kind = detectProjectKind (file);
    return kind != ProjectKind::folder && kind != ProjectKind::files;
}

fs::path projectFolder (const fs::path& project)
{
    const auto kind = detectProjectKind (project);
    if (kind == ProjectKind::folder || kind == ProjectKind::logic)
        return project;
    return project.parent_path();
}

std::string projectDisplayName (const fs::path& project)
{
    auto p = project;
    while (! p.empty() && p.filename().empty())
        p = p.parent_path();
    return detectProjectKind (p) == ProjectKind::folder ? p.filename().u8string() : p.stem().u8string();
}

std::string decodeXmlEntities (std::string_view text)
{
    std::string out;
    out.reserve (text.size());
    for (size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] != '&')
        {
            out += text[i];
            continue;
        }
        const auto semi = text.find (';', i);
        if (semi == std::string_view::npos || semi - i > 10)
        {
            out += text[i];
            continue;
        }
        const auto entity = text.substr (i + 1, semi - i - 1);
        uint32_t cp = 0;
        if (entity == "amp")
            cp = '&';
        else if (entity == "lt")
            cp = '<';
        else if (entity == "gt")
            cp = '>';
        else if (entity == "quot")
            cp = '"';
        else if (entity == "apos")
            cp = '\'';
        else if (! entity.empty() && entity[0] == '#')
            cp = (uint32_t) std::strtoul (std::string (entity.substr (entity.size() > 1 && (entity[1] == 'x' || entity[1] == 'X') ? 2 : 1)).c_str(),
                                          nullptr, entity.size() > 1 && (entity[1] == 'x' || entity[1] == 'X') ? 16 : 10);
        if (cp == 0)
        {
            out += text[i];
            continue;
        }
        if (cp < 0x80)
        {
            out += (char) cp;
        }
        else if (cp < 0x800)
        {
            out += (char) (0xC0 | (cp >> 6));
            out += (char) (0x80 | (cp & 0x3F));
        }
        else if (cp < 0x10000)
        {
            out += (char) (0xE0 | (cp >> 12));
            out += (char) (0x80 | ((cp >> 6) & 0x3F));
            out += (char) (0x80 | (cp & 0x3F));
        }
        else
        {
            out += (char) (0xF0 | (cp >> 18));
            out += (char) (0x80 | ((cp >> 12) & 0x3F));
            out += (char) (0x80 | ((cp >> 6) & 0x3F));
            out += (char) (0x80 | (cp & 0x3F));
        }
        i = semi;
    }
    return out;
}

std::optional<std::string> gunzip (const std::vector<uint8_t>& in)
{
    if (in.size() < 18 || in[0] != 0x1f || in[1] != 0x8b || in[2] != 8)
        return std::nullopt;
    const uint8_t flags = in[3];
    size_t pos = 10;
    if (flags & 4)
    {
        if (pos + 2 > in.size())
            return std::nullopt;
        pos += 2 + (size_t) (in[pos] | (in[pos + 1] << 8));
    }
    for (int bit : { 8, 16 })
        if (flags & bit)
        {
            while (pos < in.size() && in[pos] != 0)
                ++pos;
            ++pos;
        }
    if (flags & 2)
        pos += 2;
    if (pos >= in.size())
        return std::nullopt;

    size_t outSize = 0;
    void* out = tinfl_decompress_mem_to_heap (in.data() + pos, in.size() - pos, &outSize, 0);
    if (out == nullptr)
        return std::nullopt;
    std::string text (static_cast<const char*> (out), outSize);
    mz_free (out);
    return text;
}

ProjectScan parseAbletonXml (const std::string& xml, const fs::path& projectDir)
{
    ProjectScan scan;
    scan.kind = ProjectKind::ableton;
    scan.method = "Parsed the Live set";
    if (! contains (xml, "<Ableton"))
    {
        scan.error = "This isn't a Live set.";
        return scan;
    }

    ReferenceList list (scan.references);
    const std::string_view text (xml);
    size_t at = 0;
    while ((at = text.find ("<FileRef>", at)) != std::string_view::npos)
    {
        const auto end = text.find ("</FileRef>", at);
        if (end == std::string_view::npos)
            break;
        const auto block = text.substr (at, end - at);
        at = end;

        const auto absolute = valueOf (block, "Path");
        auto relative = valueOf (block, "RelativePath");
        auto name = valueOf (block, "Name");

        const auto relativeSection = section (block, "RelativePath");
        if (relative.empty() && ! relativeSection.empty())
        {
            for (const auto& d : dirsIn (relativeSection))
                relative += (d.empty() ? std::string ("..") : d) + "/";
            relative += name;
        }

        std::string hinted;
        const auto hint = section (section (block, "SearchHint"), "PathHint");
        if (! hint.empty() && ! name.empty())
        {
            for (const auto& d : dirsIn (hint))
                hinted += "/" + d;
            hinted += "/" + name;
        }

        const std::string fileName = ! name.empty() ? name
                                   : ! absolute.empty() ? fileNameUtf8 (pathFromStoredString (absolute))
                                                        : fileNameUtf8 (pathFromStoredString (relative));
        if (! isAudioFile (pathFromUtf8 (fileName)))
            continue;

        const fs::path absolutePath = absolute.empty() ? fs::path() : pathFromStoredString (absolute);
        const fs::path relativePath = relative.empty() ? fs::path() : projectDir / pathFromStoredString (relative);
        const fs::path hintedPath = hinted.empty() ? fs::path() : pathFromStoredString (hinted);

        const auto found = firstExisting ({ absolutePath, relativePath, hintedPath });
        const std::string ref = ! absolute.empty() ? absolute : ! relative.empty() ? relative : hinted;
        if (ref.empty())
            continue;
        if (! found.empty())
            list.add (ref, found, true);
        else
            list.add (ref, ! absolutePath.empty() ? absolutePath : ! relativePath.empty() ? relativePath : hintedPath, false);
    }
    return scan;
}

ProjectScan parseFlStudio (const std::vector<uint8_t>& bytes, const fs::path& projectDir, const ProjectParseOptions& options)
{
    ProjectScan scan;
    scan.kind = ProjectKind::flStudio;
    scan.method = "Parsed the FL Studio project";
    if (bytes.size() < 22 || std::memcmp (bytes.data(), "FLhd", 4) != 0)
    {
        scan.error = "This isn't an FL Studio project.";
        return scan;
    }
    const auto u32 = [&bytes] (size_t p)
    { return (uint32_t) bytes[p] | ((uint32_t) bytes[p + 1] << 8) | ((uint32_t) bytes[p + 2] << 16) | ((uint32_t) bytes[p + 3] << 24); };

    size_t pos = 8 + (size_t) u32 (4);
    if (pos + 8 > bytes.size() || std::memcmp (bytes.data() + pos, "FLdt", 4) != 0)
    {
        scan.error = "The FL Studio project has no data chunk.";
        return scan;
    }
    const size_t end = std::min (bytes.size(), pos + 8 + (size_t) u32 (pos + 4));
    pos += 8;

    bool unicode = true;
    ReferenceList list (scan.references);
    while (pos < end)
    {
        const uint8_t id = bytes[pos++];
        size_t size = 0;
        if (id < 64)
            size = 1;
        else if (id < 128)
            size = 2;
        else if (id < 192)
            size = 4;
        else
        {
            int shift = 0;
            while (pos < end)
            {
                const uint8_t b = bytes[pos++];
                size |= (size_t) (b & 0x7F) << shift;
                shift += 7;
                if ((b & 0x80) == 0 || shift > 28)
                    break;
            }
        }
        if (pos + size > end)
            break;
        const uint8_t* data = bytes.data() + pos;
        pos += size;

        if (id == 199)
        {
            const auto version = latin1ToUtf8 (std::string (reinterpret_cast<const char*> (data), size));
            unicode = std::atoi (version.c_str()) >= 12 || startsWith (version, "11.5");
        }
        else if (id == 196 && size > 0)
        {
            const bool looksUtf16 = size >= 2 && size % 2 == 0 && data[1] == 0;
            const auto stored = (unicode || looksUtf16) ? decodeUtf16Le (data, size)
                                                        : latin1ToUtf8 (std::string (reinterpret_cast<const char*> (data), size));
            if (stored.empty())
                continue;
            const auto expanded = expandFlPlaceholders (stored, options);
            const auto direct = pathFromStoredString (expanded);
            const auto relative = direct.is_relative() ? projectDir / direct : fs::path();
            const auto besideProject = projectDir / direct.filename();
            const auto found = firstExisting ({ direct.is_absolute() ? direct : fs::path(), relative, besideProject });
            if (! isAudioFile (direct))
                continue;
            list.add (stored, found.empty() ? direct : found, ! found.empty());
        }
    }
    return scan;
}

std::vector<std::string> findAudioPathsInBinary (const std::vector<uint8_t>& bytes)
{
    std::vector<std::string> found;
    std::string run;
    const auto flush = [&]
    {
        if (run.size() >= 6)
            collectPathsFromString (run, found);
        run.clear();
    };
    for (uint8_t b : bytes)
    {
        if (b >= 0x20 && b != 0x7F)
            run += (char) b;
        else
            flush();
    }
    flush();

    for (size_t phase = 0; phase < 2; ++phase)
    {
        std::string u;
        for (size_t i = phase; i + 1 < bytes.size(); i += 2)
        {
            const uint16_t c = (uint16_t) (bytes[i] | (bytes[i + 1] << 8));
            if (c >= 0x20 && c != 0x7F)
            {
                const uint8_t pair[2] = { bytes[i], bytes[i + 1] };
                u += decodeUtf16Le (pair, 2);
            }
            else
            {
                if (u.size() >= 6)
                    collectPathsFromString (u, found);
                u.clear();
            }
        }
        if (u.size() >= 6)
            collectPathsFromString (u, found);
    }
    return found;
}

ProjectScan scanProject (const fs::path& project, const ProjectParseOptions& options)
{
    const auto kind = detectProjectKind (project);
    ProjectScan scan;
    scan.kind = kind;

    if (kind == ProjectKind::ableton)
    {
        const auto bytes = readAll (project);
        if (bytes.empty())
        {
            scan.error = "Couldn't read the Live set.";
            return scan;
        }
        const auto xml = gunzip (bytes);
        if (xml)
            return parseAbletonXml (*xml, project.parent_path());
        if (bytes[0] == '<')
            return parseAbletonXml (std::string (bytes.begin(), bytes.end()), project.parent_path());
        scan.error = "Couldn't decompress the Live set.";
        return scan;
    }

    if (kind == ProjectKind::flStudio)
    {
        const auto bytes = readAll (project);
        if (bytes.empty())
        {
            scan.error = "Couldn't read the FL Studio project.";
            return scan;
        }
        return parseFlStudio (bytes, project.parent_path(), options);
    }

    ReferenceList list (scan.references);

    if (kind == ProjectKind::logic)
    {
        scan.method = "Logic Pro: the project's audio folders, plus file paths found in its project data";
        if (! existsDir (project))
        {
            scan.error = "Couldn't open the Logic project.";
            return scan;
        }
        const auto parent = project.parent_path();
        addAudioUnder (project / "Media", project, list);
        for (const char* sibling : { "Audio Files", "Samples", "Sampler Instruments" })
            addAudioUnder (parent / sibling, parent, list);

        std::error_code ec;
        const auto alternatives = project / "Alternatives";
        if (existsDir (alternatives))
            for (const auto& alt : fs::directory_iterator (alternatives, ec))
            {
                const auto data = alt.path() / "ProjectData";
                if (! existsFile (data))
                    continue;
                for (const auto& path : findAudioPathsInBinary (readAll (data)))
                {
                    const auto p = pathFromUtf8 (path);
                    if (existsFile (p))
                        list.add (path, p, true);
                }
            }
        scan.warnings.push_back ("Logic's project format is closed, so samples inside Sampler instruments may be missing "
                                 "unless the project was consolidated.");
        return scan;
    }

    if (kind == ProjectKind::proTools)
    {
        scan.method = "Pro Tools: the session's Audio Files folder";
        const auto folder = project.parent_path();
        if (! existsDir (folder / "Audio Files"))
            scan.warnings.push_back ("The session has no Audio Files folder next to it.");
        addAudioUnder (folder / "Audio Files", folder, list);
        scan.warnings.push_back ("Pro Tools sessions are encrypted, so Receipts lists the session's Audio Files folder, "
                                 "where Pro Tools copies imported audio by default.");
        return scan;
    }

    if (kind == ProjectKind::folder)
    {
        scan.method = "Every audio file in the folder";
        addAudioUnder (project, project, list);
        return scan;
    }

    return scanFiles ({ project });
}

ProjectScan scanFiles (const std::vector<fs::path>& files)
{
    ProjectScan scan;
    scan.kind = ProjectKind::files;
    scan.method = "Dropped files";
    ReferenceList list (scan.references);
    for (const auto& f : files)
    {
        if (existsDir (f))
            addAudioUnder (f, f.parent_path(), list);
        else if (isAudioFile (f))
            list.add (pathToUtf8 (f), f, existsFile (f));
    }
    return scan;
}
}
