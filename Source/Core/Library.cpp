#include "Library.h"

#include "Sha256.h"

#include <chrono>
#include <fstream>
#include <map>
#include <set>

namespace receipts
{
namespace
{
const char* columnFor (Field field)
{
    switch (field)
    {
        case Field::vendor:      return "vendor";
        case Field::licenceType: return "licence_type";
        case Field::licenceFile: return "licence_file";
        case Field::source:      return "source";
        case Field::notes:       return "notes";
        case Field::status:      return "status";
        case Field::name:        return "name";
    }
    return "notes";
}

int64_t nowSeconds()
{
    return (int64_t) std::chrono::duration_cast<std::chrono::seconds> (std::chrono::system_clock::now().time_since_epoch()).count();
}

int64_t modificationTime (const fs::path& p)
{
    std::error_code ec;
    const auto t = fs::last_write_time (p, ec);
    return ec ? 0 : (int64_t) t.time_since_epoch().count();
}

void bindField (Statement& st, int index, Field field, const std::string& value)
{
    if (field == Field::status)
    {
        const auto status = statusFromName (value);
        if (status)
            st.bind (index, (int64_t) *status);
        else
            st.bindNull (index);
        return;
    }
    const auto trimmed = trim (value);
    if (trimmed.empty())
        st.bindNull (index);
    else
        st.bind (index, trimmed);
}

std::string readTextFile (const fs::path& p, size_t limit)
{
    std::ifstream in (p, std::ios::binary);
    if (! in)
        return {};
    std::string text (limit, '\0');
    in.read (text.data(), (std::streamsize) limit);
    text.resize ((size_t) in.gcount());
    return text;
}

std::string stripTags (const std::string& html)
{
    std::string out;
    bool inTag = false;
    for (char c : html)
    {
        if (c == '<')
            inTag = true;
        else if (c == '>')
            inTag = false;
        else if (! inTag)
            out += c;
    }
    return out;
}

Status statusFromColumn (const Statement& st, int column)
{
    if (st.isNull (column))
        return Status::unknown;
    const auto v = st.getInt (column);
    return v >= 0 && v <= 3 ? (Status) v : Status::unknown;
}

constexpr const char* effectiveSampleColumns =
    "s.id, s.pack_id, s.path, p.name, s.hash, s.duration, s.active, s.title, s.artist, s.comment, s.copyright, "
    "COALESCE(s.vendor, p.vendor, NULLIF(s.artist, ''), ''), COALESCE(s.licence_type, p.licence_type, ''), "
    "COALESCE(s.licence_file, p.licence_file, ''), COALESCE(s.source, p.source, ''), COALESCE(s.notes, p.notes, ''), "
    "COALESCE(s.status, p.status) ";

SampleRecord sampleFromRow (const Statement& st)
{
    SampleRecord r;
    r.id = st.getInt (0);
    r.packId = st.getInt (1);
    r.path = st.getText (2);
    r.packName = st.getText (3);
    r.hash = st.getText (4);
    r.durationSeconds = st.getDouble (5);
    r.activeSeconds = (float) st.getDouble (6);
    r.metadata.title = st.getText (7);
    r.metadata.artist = st.getText (8);
    r.metadata.comment = st.getText (9);
    r.metadata.copyright = st.getText (10);
    r.info.vendor = st.getText (11);
    r.info.licenceType = st.getText (12);
    r.info.licenceFile = st.getText (13);
    r.info.source = st.getText (14);
    r.info.notes = st.getText (15);
    r.info.status = statusFromColumn (st, 16);
    return r;
}

struct FoundFile
{
    int64_t rootId = 0;
    fs::path path;
    std::string packFolder;
    std::string packName;
};
}

const char* statusName (Status s)
{
    switch (s)
    {
        case Status::royaltyFree:    return "royalty-free";
        case Status::cleared:        return "cleared";
        case Status::needsClearance: return "needs clearance";
        case Status::unknown:        return "unknown";
    }
    return "unknown";
}

std::optional<Status> statusFromName (const std::string& name)
{
    const auto n = toLower (trim (name));
    for (auto s : { Status::unknown, Status::royaltyFree, Status::cleared, Status::needsClearance })
        if (n == statusName (s))
            return s;
    return std::nullopt;
}

const char* matchName (MatchKind kind)
{
    switch (kind)
    {
        case MatchKind::hash:          return "hash";
        case MatchKind::fingerprint:   return "fingerprint";
        case MatchKind::unknownSource: return "unknown source";
    }
    return "unknown source";
}

std::string SheetSummary::text() const
{
    if (total == 0)
        return "no samples";
    std::string out;
    const auto add = [&out] (int n, const std::string& what)
    {
        if (n <= 0)
            return;
        if (! out.empty())
            out += ", ";
        out += std::to_string (n) + " " + what;
    };
    add (unknown, "unknown");
    add (needsClearance, needsClearance == 1 ? "needs clearance" : "need clearance");
    add (cleared, "cleared");
    add (royaltyFree, "royalty-free");
    return out;
}

std::string guessVendorFromFolder (const std::string& folderName)
{
    for (const char* sep : { " - ", " – ", " — ", " _ " })
    {
        const auto at = folderName.find (sep);
        if (at != std::string::npos && at > 0)
            return trim (folderName.substr (0, at));
    }
    return {};
}

std::optional<std::pair<std::string, Status>> guessLicenceFromText (const std::string& raw)
{
    const auto text = toLower (raw);
    if ((contains (text, "clearance") && (contains (text, "must") || contains (text, "require")))
        || contains (text, "not royalty-free") || contains (text, "not royalty free"))
        return std::make_pair (std::string ("Requires clearance"), Status::needsClearance);
    if (contains (text, "cc0") || contains (text, "public domain"))
        return std::make_pair (std::string ("Public domain (CC0)"), Status::royaltyFree);
    if (contains (text, "royalty-free") || contains (text, "royalty free") || contains (text, "100% royalty"))
        return std::make_pair (std::string ("Royalty-free"), Status::royaltyFree);
    if (contains (text, "creative commons"))
        return std::make_pair (std::string ("Creative Commons"), Status::unknown);
    return std::nullopt;
}

Library::Library (const fs::path& databaseFile) : db (databaseFile)
{
    createSchema();
}

void Library::createSchema()
{
    db.exec (R"sql(
CREATE TABLE IF NOT EXISTS meta (key TEXT PRIMARY KEY, value TEXT);
CREATE TABLE IF NOT EXISTS roots (id INTEGER PRIMARY KEY, path TEXT UNIQUE NOT NULL);
CREATE TABLE IF NOT EXISTS packs (
    id INTEGER PRIMARY KEY,
    root_id INTEGER NOT NULL REFERENCES roots(id) ON DELETE CASCADE,
    folder TEXT UNIQUE NOT NULL,
    name TEXT NOT NULL,
    vendor TEXT, licence_type TEXT, licence_file TEXT, source TEXT, notes TEXT, status INTEGER);
CREATE TABLE IF NOT EXISTS licence_files (
    id INTEGER PRIMARY KEY,
    pack_id INTEGER NOT NULL REFERENCES packs(id) ON DELETE CASCADE,
    path TEXT UNIQUE NOT NULL);
CREATE TABLE IF NOT EXISTS samples (
    id INTEGER PRIMARY KEY,
    pack_id INTEGER NOT NULL REFERENCES packs(id) ON DELETE CASCADE,
    path TEXT UNIQUE NOT NULL,
    size INTEGER, mtime INTEGER, hash TEXT, duration REAL, active REAL, fingerprint BLOB,
    title TEXT, artist TEXT, comment TEXT, copyright TEXT,
    vendor TEXT, licence_type TEXT, licence_file TEXT, source TEXT, notes TEXT, status INTEGER);
CREATE INDEX IF NOT EXISTS samples_hash ON samples(hash);
CREATE INDEX IF NOT EXISTS samples_active ON samples(active);
CREATE INDEX IF NOT EXISTS samples_pack ON samples(pack_id);
CREATE TABLE IF NOT EXISTS projects (
    id INTEGER PRIMARY KEY, key TEXT UNIQUE NOT NULL, path TEXT, name TEXT, daw TEXT, method TEXT,
    warnings TEXT, scanned_at INTEGER);
CREATE TABLE IF NOT EXISTS project_files (
    id INTEGER PRIMARY KEY,
    project_id INTEGER NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    ref TEXT NOT NULL, path TEXT, file_exists INTEGER, added INTEGER NOT NULL DEFAULT 0, seen INTEGER NOT NULL DEFAULT 1,
    hash TEXT, sample_id INTEGER REFERENCES samples(id) ON DELETE SET NULL, match INTEGER, distance REAL,
    vendor TEXT, licence_type TEXT, licence_file TEXT, source TEXT, notes TEXT, status INTEGER,
    UNIQUE (project_id, ref));
INSERT OR IGNORE INTO meta (key, value) VALUES ('schema', '1');
)sql");
}

std::vector<std::string> Library::roots()
{
    std::vector<std::string> out;
    auto st = db.prepare ("SELECT path FROM roots ORDER BY path");
    while (st.step())
        out.push_back (st.getText (0));
    return out;
}

bool Library::addRoot (const fs::path& folder)
{
    std::error_code ec;
    if (! fs::is_directory (folder, ec))
        return false;
    auto normal = fs::weakly_canonical (folder, ec);
    if (ec)
        normal = folder.lexically_normal();
    auto st = db.prepare ("INSERT OR IGNORE INTO roots (path) VALUES (?)");
    st.bind (1, pathToUtf8 (normal)).run();
    return true;
}

void Library::removeRoot (const std::string& folder)
{
    auto st = db.prepare ("DELETE FROM roots WHERE path = ?");
    st.bind (1, folder).run();
}

int64_t Library::ensurePack (int64_t rootId, const std::string& folder, const std::string& name)
{
    {
        auto find = db.prepare ("SELECT id FROM packs WHERE folder = ?");
        find.bind (1, folder);
        if (find.step())
        {
            const auto id = find.getInt (0);
            auto move = db.prepare ("UPDATE packs SET root_id = ? WHERE id = ?");
            move.bind (1, rootId).bind (2, id).run();
            return id;
        }
    }
    auto insert = db.prepare ("INSERT INTO packs (root_id, folder, name, vendor) VALUES (?, ?, ?, ?)");
    insert.bind (1, rootId).bind (2, folder).bind (3, name);
    const auto vendor = guessVendorFromFolder (name);
    if (vendor.empty())
        insert.bindNull (4);
    else
        insert.bind (4, vendor);
    insert.run();
    return db.lastInsertId();
}

void Library::applyLicenceGuess (int64_t packId, const fs::path& licenceFile)
{
    auto st = db.prepare ("SELECT licence_file, licence_type, status FROM packs WHERE id = ?");
    st.bind (1, packId);
    if (! st.step())
        return;
    const bool needFile = st.isNull (0);
    const bool needType = st.isNull (1) && st.isNull (2);

    if (needFile)
    {
        auto set = db.prepare ("UPDATE packs SET licence_file = ? WHERE id = ?");
        set.bind (1, pathToUtf8 (licenceFile)).bind (2, packId).run();
    }
    if (! needType)
        return;
    const auto ext = extensionLower (licenceFile);
    if (ext == "pdf")
        return;
    auto text = readTextFile (licenceFile, 256 * 1024);
    if (ext == "html" || ext == "htm")
        text = stripTags (text);
    if (const auto guess = guessLicenceFromText (text))
    {
        auto set = db.prepare ("UPDATE packs SET licence_type = ?, status = ? WHERE id = ?");
        set.bind (1, guess->first).bind (2, (int64_t) guess->second).bind (3, packId).run();
    }
}

ScanStats Library::scan (AudioDecoder& decoder, const ProgressCallback& progress, const std::atomic<bool>* cancel)
{
    ScanStats stats;
    std::vector<std::pair<int64_t, fs::path>> rootList;
    {
        auto st = db.prepare ("SELECT id, path FROM roots");
        while (st.step())
            rootList.emplace_back (st.getInt (0), pathFromUtf8 (st.getText (1)));
    }

    std::vector<FoundFile> audio;
    std::vector<FoundFile> licences;
    std::set<int64_t> reachableRoots;
    for (const auto& [rootId, root] : rootList)
    {
        std::error_code ec;
        if (! fs::is_directory (root, ec))
            continue;
        reachableRoots.insert (rootId);
        for (fs::recursive_directory_iterator it (root, fs::directory_options::skip_permission_denied, ec), end; it != end;
             it.increment (ec))
        {
            if (ec)
                break;
            if (cancel != nullptr && cancel->load())
            {
                stats.cancelled = true;
                return stats;
            }
            const auto& p = it->path();
            if (isHiddenName (p))
            {
                if (it->is_directory (ec))
                    it.disable_recursion_pending();
                continue;
            }
            if (! it->is_regular_file (ec))
                continue;
            const bool isAudio = isAudioFile (p);
            if (! isAudio && ! isLicenceFile (p))
                continue;

            const auto relative = p.lexically_relative (root);
            FoundFile f;
            f.rootId = rootId;
            f.path = p;
            if (std::distance (relative.begin(), relative.end()) >= 2)
            {
                f.packFolder = pathToUtf8 (root / *relative.begin());
                f.packName = relative.begin()->u8string();
            }
            else
            {
                f.packFolder = pathToUtf8 (root);
                f.packName = root.filename().u8string();
            }
            (isAudio ? audio : licences).push_back (std::move (f));
        }
    }

    std::sort (audio.begin(), audio.end(), [] (const auto& a, const auto& b) { return a.path < b.path; });
    std::sort (licences.begin(), licences.end(), [] (const auto& a, const auto& b)
    {
        const bool aLicence = contains (toLower (a.path.filename().u8string()), "licen");
        const bool bLicence = contains (toLower (b.path.filename().u8string()), "licen");
        if (aLicence != bLicence)
            return aLicence;
        return a.path < b.path;
    });
    stats.found = audio.size();

    struct Known
    {
        int64_t size;
        int64_t mtime;
    };
    std::map<std::string, Known> known;
    {
        auto st = db.prepare ("SELECT path, size, mtime FROM samples");
        while (st.step())
            known[st.getText (0)] = { st.getInt (1), st.getInt (2) };
    }

    std::map<std::string, int64_t> packIds;
    const auto packFor = [&] (const FoundFile& f)
    {
        const auto it = packIds.find (f.packFolder);
        if (it != packIds.end())
            return it->second;
        const auto id = ensurePack (f.rootId, f.packFolder, f.packName);
        packIds[f.packFolder] = id;
        return id;
    };

    auto upsert = db.prepare (R"sql(
INSERT INTO samples (pack_id, path, size, mtime, hash, duration, active, fingerprint, title, artist, comment, copyright)
VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
ON CONFLICT (path) DO UPDATE SET pack_id = excluded.pack_id, size = excluded.size, mtime = excluded.mtime,
    hash = excluded.hash, duration = excluded.duration, active = excluded.active, fingerprint = excluded.fingerprint,
    title = excluded.title, artist = excluded.artist, comment = excluded.comment, copyright = excluded.copyright)sql");
    auto repack = db.prepare ("UPDATE samples SET pack_id = ? WHERE path = ?");

    std::set<std::string> seen;
    auto transaction = std::make_unique<Database::Transaction> (db);
    size_t sinceCommit = 0;
    for (size_t i = 0; i < audio.size(); ++i)
    {
        if (cancel != nullptr && cancel->load())
        {
            stats.cancelled = true;
            break;
        }
        const auto& f = audio[i];
        const auto key = pathToUtf8 (f.path);
        seen.insert (key);
        if (progress)
            progress ({ i, audio.size(), key });

        const auto packId = packFor (f);
        std::error_code ec;
        const auto size = (int64_t) fs::file_size (f.path, ec);
        const auto mtime = modificationTime (f.path);
        const auto existing = known.find (key);
        if (existing != known.end() && existing->second.size == size && existing->second.mtime == mtime)
        {
            repack.bind (1, packId).bind (2, key).run();
            ++stats.unchanged;
            continue;
        }

        const auto hash = Sha256::ofFile (f.path);
        if (! hash)
        {
            ++stats.failed;
            continue;
        }
        const auto decoded = decoder.decode (f.path, analysisSeconds);
        upsert.bind (1, packId).bind (2, key).bind (3, size).bind (4, mtime).bind (5, *hash);
        if (decoded)
        {
            const auto fp = computeFingerprint (decoded->mono, decoded->sampleRate);
            upsert.bind (6, decoded->durationSeconds).bind (7, (double) fp.activeSeconds);
            if (fp.empty())
                upsert.bindNull (8);
            else
                upsert.bind (8, serialiseFingerprint (fp));
            const auto& m = decoded->metadata;
            upsert.bind (9, m.title).bind (10, m.artist).bind (11, m.comment).bind (12, m.copyright);
            ++stats.analysed;
        }
        else
        {
            upsert.bindNull (6).bindNull (7).bindNull (8).bindNull (9).bindNull (10).bindNull (11).bindNull (12);
            ++stats.failed;
        }
        upsert.run();

        if (++sinceCommit >= 64)
        {
            transaction->commit();
            transaction = std::make_unique<Database::Transaction> (db);
            sinceCommit = 0;
        }
    }

    if (! stats.cancelled)
    {
        std::set<std::string> seenLicences;
        auto addLicence = db.prepare ("INSERT INTO licence_files (pack_id, path) VALUES (?, ?) "
                                      "ON CONFLICT (path) DO UPDATE SET pack_id = excluded.pack_id");
        for (const auto& f : licences)
        {
            const auto packId = packFor (f);
            const auto key = pathToUtf8 (f.path);
            seenLicences.insert (key);
            addLicence.bind (1, packId).bind (2, key).run();
            applyLicenceGuess (packId, f.path);
            ++stats.licenceFiles;
        }

        std::vector<std::pair<int64_t, std::string>> stale;
        {
            auto st = db.prepare ("SELECT s.id, s.path, p.root_id FROM samples s JOIN packs p ON p.id = s.pack_id");
            while (st.step())
                if (reachableRoots.count (st.getInt (2)) > 0 && seen.count (st.getText (1)) == 0)
                    stale.emplace_back (st.getInt (0), st.getText (1));
        }
        auto drop = db.prepare ("DELETE FROM samples WHERE id = ?");
        for (const auto& s : stale)
        {
            drop.bind (1, s.first).run();
            ++stats.removed;
        }

        std::vector<int64_t> staleLicences;
        {
            auto st = db.prepare ("SELECT l.id, l.path, p.root_id FROM licence_files l JOIN packs p ON p.id = l.pack_id");
            while (st.step())
                if (reachableRoots.count (st.getInt (2)) > 0 && seenLicences.count (st.getText (1)) == 0)
                    staleLicences.push_back (st.getInt (0));
        }
        auto dropLicence = db.prepare ("DELETE FROM licence_files WHERE id = ?");
        for (auto id : staleLicences)
            dropLicence.bind (1, id).run();

        db.exec ("DELETE FROM packs WHERE id NOT IN (SELECT pack_id FROM samples) "
                 "AND id NOT IN (SELECT pack_id FROM licence_files)");
    }

    transaction->commit();
    if (progress)
        progress ({ audio.size(), audio.size(), {} });
    return stats;
}

std::vector<PackRecord> Library::packs()
{
    std::vector<PackRecord> out;
    auto st = db.prepare ("SELECT p.id, p.folder, p.name, COALESCE(p.vendor, ''), COALESCE(p.licence_type, ''), "
                          "COALESCE(p.licence_file, ''), COALESCE(p.source, ''), COALESCE(p.notes, ''), p.status, "
                          "(SELECT COUNT(*) FROM samples s WHERE s.pack_id = p.id) "
                          "FROM packs p ORDER BY p.name COLLATE NOCASE, p.folder");
    while (st.step())
    {
        PackRecord r;
        r.id = st.getInt (0);
        r.folder = st.getText (1);
        r.name = st.getText (2);
        r.info.vendor = st.getText (3);
        r.info.licenceType = st.getText (4);
        r.info.licenceFile = st.getText (5);
        r.info.source = st.getText (6);
        r.info.notes = st.getText (7);
        r.info.status = statusFromColumn (st, 8);
        r.sampleCount = (int) st.getInt (9);
        out.push_back (std::move (r));
    }
    auto lic = db.prepare ("SELECT pack_id, path FROM licence_files ORDER BY path");
    std::map<int64_t, std::vector<std::string>> files;
    while (lic.step())
        files[lic.getInt (0)].push_back (lic.getText (1));
    for (auto& r : out)
        r.licenceFiles = files[r.id];
    return out;
}

std::optional<PackRecord> Library::pack (int64_t id)
{
    for (auto& p : packs())
        if (p.id == id)
            return p;
    return std::nullopt;
}

std::vector<SampleRecord> Library::samplesInPack (int64_t packId)
{
    std::vector<SampleRecord> out;
    auto st = db.prepare (std::string ("SELECT ") + effectiveSampleColumns
                          + "FROM samples s JOIN packs p ON p.id = s.pack_id WHERE s.pack_id = ? ORDER BY s.path");
    st.bind (1, packId);
    while (st.step())
        out.push_back (sampleFromRow (st));
    return out;
}

std::optional<SampleRecord> Library::sample (int64_t id)
{
    auto st = db.prepare (std::string ("SELECT ") + effectiveSampleColumns
                          + "FROM samples s JOIN packs p ON p.id = s.pack_id WHERE s.id = ?");
    st.bind (1, id);
    if (st.step())
        return sampleFromRow (st);
    return std::nullopt;
}

std::vector<SampleRecord> Library::samplesWithHash (const std::string& hash)
{
    std::vector<SampleRecord> out;
    auto st = db.prepare (std::string ("SELECT ") + effectiveSampleColumns
                          + "FROM samples s JOIN packs p ON p.id = s.pack_id WHERE s.hash = ? ORDER BY s.id");
    st.bind (1, hash);
    while (st.step())
        out.push_back (sampleFromRow (st));
    return out;
}

size_t Library::sampleCount()
{
    auto st = db.prepare ("SELECT COUNT(*) FROM samples");
    return st.step() ? (size_t) st.getInt (0) : 0;
}

void Library::setPackField (int64_t packId, Field field, const std::string& value)
{
    Database::Transaction t (db);
    const std::string column = columnFor (field);
    if (field == Field::name)
    {
        if (trim (value).empty())
            return;
        auto st = db.prepare ("UPDATE packs SET name = ? WHERE id = ?");
        st.bind (1, trim (value)).bind (2, packId).run();
        t.commit();
        return;
    }
    auto st = db.prepare ("UPDATE packs SET " + column + " = ? WHERE id = ?");
    bindField (st, 1, field, value);
    st.bind (2, packId).run();
    auto clear = db.prepare ("UPDATE samples SET " + column + " = NULL WHERE pack_id = ?");
    clear.bind (1, packId).run();
    t.commit();
}

void Library::setSampleField (int64_t sampleId, Field field, const std::string& value)
{
    if (field == Field::name)
        return;
    auto st = db.prepare (std::string ("UPDATE samples SET ") + columnFor (field) + " = ? WHERE id = ?");
    bindField (st, 1, field, value);
    st.bind (2, sampleId).run();
}

void Library::setProjectFileField (int64_t projectFileId, Field field, const std::string& value)
{
    if (field == Field::name)
        return;
    auto st = db.prepare (std::string ("UPDATE project_files SET ") + columnFor (field) + " = ? WHERE id = ?");
    bindField (st, 1, field, value);
    st.bind (2, projectFileId).run();
}

Library::Match Library::matchFile (const fs::path& file, AudioDecoder& decoder)
{
    Match m;
    const auto hash = Sha256::ofFile (file);
    if (! hash)
        return m;
    m.hash = *hash;
    {
        auto st = db.prepare ("SELECT id FROM samples WHERE hash = ? ORDER BY id LIMIT 1");
        st.bind (1, *hash);
        if (st.step())
        {
            m.kind = MatchKind::hash;
            m.sampleId = st.getInt (0);
            return m;
        }
    }

    const auto decoded = decoder.decode (file, analysisSeconds);
    if (! decoded)
        return m;
    const auto fp = computeFingerprint (decoded->mono, decoded->sampleRate);
    if (fp.empty())
        return m;

    const FingerprintMatchRules rules;
    const double cap = Fingerprint::maxAnalysedSeconds - 0.5;
    auto st = db.prepare ("SELECT id, fingerprint FROM samples WHERE fingerprint IS NOT NULL AND "
                          "((active BETWEEN ? AND ?) OR (active >= ? AND ? >= ?)) ORDER BY id");
    const double a = fp.activeSeconds;
    st.bind (1, a * rules.minDurationRatio).bind (2, a / rules.minDurationRatio).bind (3, cap).bind (4, a).bind (5, cap);
    float best = rules.maxDistanceDb;
    while (st.step())
    {
        const auto blob = st.getBlob (1);
        const auto other = deserialiseFingerprint (blob.data(), blob.size());
        if (! other || ! durationsCompatible (fp.activeSeconds, other->activeSeconds, rules))
            continue;
        const float d = fingerprintDistance (fp, *other, rules);
        if (d <= best)
        {
            best = d;
            m.kind = MatchKind::fingerprint;
            m.sampleId = st.getInt (0);
            m.distanceDb = d;
        }
    }
    return m;
}

int64_t Library::ensureProject (const std::string& key)
{
    auto insert = db.prepare ("INSERT OR IGNORE INTO projects (key) VALUES (?)");
    insert.bind (1, key).run();
    auto find = db.prepare ("SELECT id FROM projects WHERE key = ?");
    find.bind (1, key);
    find.step();
    return find.getInt (0);
}

void Library::upsertProjectFile (int64_t projectId, const ProjectReference& ref, const Match& match, bool added)
{
    auto st = db.prepare (R"sql(
INSERT INTO project_files (project_id, ref, path, file_exists, added, seen, hash, sample_id, match, distance)
VALUES (?, ?, ?, ?, ?, 1, ?, ?, ?, ?)
ON CONFLICT (project_id, ref) DO UPDATE SET path = excluded.path, file_exists = excluded.file_exists,
    added = MAX(project_files.added, excluded.added), seen = 1, hash = excluded.hash,
    sample_id = excluded.sample_id, match = excluded.match, distance = excluded.distance)sql");
    st.bind (1, projectId).bind (2, ref.ref).bind (3, pathToUtf8 (ref.path)).bind (4, ref.exists ? 1 : 0).bind (5, added ? 1 : 0);
    if (match.hash.empty())
        st.bindNull (6);
    else
        st.bind (6, match.hash);
    if (match.sampleId > 0)
        st.bind (7, match.sampleId);
    else
        st.bindNull (7);
    st.bind (8, (int64_t) match.kind).bind (9, (double) match.distanceDb).run();
}

Sheet Library::scanAndMatchProject (const std::string& projectKey, const ProjectScan& scan, AudioDecoder& decoder,
                                    const ProgressCallback& progress, const std::atomic<bool>* cancel)
{
    const auto projectId = ensureProject (projectKey);
    const bool isFiles = scan.kind == ProjectKind::files && startsWith (projectKey, "files:");
    {
        std::string warnings;
        for (const auto& w : scan.warnings)
            warnings += (warnings.empty() ? "" : "\n") + w;
        auto st = db.prepare ("UPDATE projects SET path = ?, name = ?, daw = ?, method = ?, warnings = ?, scanned_at = ? WHERE id = ?");
        st.bind (1, isFiles ? std::string() : projectKey)
            .bind (2, isFiles ? std::string ("Dropped files") : projectDisplayName (pathFromUtf8 (projectKey)))
            .bind (3, projectKindName (scan.kind))
            .bind (4, scan.method)
            .bind (5, warnings)
            .bind (6, nowSeconds())
            .bind (7, projectId)
            .run();
    }

    std::vector<ProjectReference> added;
    {
        auto st = db.prepare ("SELECT ref, path FROM project_files WHERE project_id = ? AND added = 1");
        st.bind (1, projectId);
        while (st.step())
        {
            ProjectReference r;
            r.ref = st.getText (0);
            r.path = pathFromUtf8 (st.getText (1));
            std::error_code ec;
            r.exists = fs::is_regular_file (r.path, ec);
            added.push_back (r);
        }
    }

    {
        auto st = db.prepare ("UPDATE project_files SET seen = 0 WHERE project_id = ? AND added = 0");
        st.bind (1, projectId).run();
    }

    const size_t total = scan.references.size() + added.size();
    size_t done = 0;
    bool cancelled = false;
    const auto process = [&] (const ProjectReference& ref, bool isAdded)
    {
        if (cancel != nullptr && cancel->load())
        {
            cancelled = true;
            return;
        }
        if (progress)
            progress ({ done, total, pathToUtf8 (ref.path) });
        const auto match = ref.exists ? matchFile (ref.path, decoder) : Match {};
        upsertProjectFile (projectId, ref, match, isAdded);
        ++done;
    };
    for (const auto& ref : scan.references)
        process (ref, false);
    for (const auto& ref : added)
        process (ref, true);

    if (! cancelled)
    {
        auto st = db.prepare ("DELETE FROM project_files WHERE project_id = ? AND seen = 0 AND added = 0");
        st.bind (1, projectId).run();
    }
    if (progress)
        progress ({ total, total, {} });
    return sheet (projectKey).value_or (Sheet {});
}

void Library::addFilesToProject (const std::string& projectKey, const std::vector<fs::path>& files, AudioDecoder& decoder)
{
    const auto projectId = ensureProject (projectKey);
    const auto listed = scanFiles (files);
    for (const auto& ref : listed.references)
    {
        ProjectReference r = ref;
        r.ref = pathToUtf8 (ref.path);
        upsertProjectFile (projectId, r, r.exists ? matchFile (r.path, decoder) : Match {}, true);
    }
}

void Library::removeProjectFile (int64_t projectFileId)
{
    auto st = db.prepare ("DELETE FROM project_files WHERE id = ?");
    st.bind (1, projectFileId).run();
}

std::vector<ProjectSummary> Library::projects()
{
    std::vector<ProjectSummary> out;
    auto st = db.prepare ("SELECT key, COALESCE(name, ''), COALESCE(daw, ''), COALESCE(scanned_at, 0) FROM projects "
                          "ORDER BY scanned_at DESC, id DESC");
    while (st.step())
        out.push_back ({ st.getText (0), st.getText (1), st.getText (2), st.getInt (3) });
    return out;
}

void Library::forgetProject (const std::string& projectKey)
{
    auto st = db.prepare ("DELETE FROM projects WHERE key = ?");
    st.bind (1, projectKey).run();
}

std::optional<Sheet> Library::sheet (const std::string& projectKey)
{
    Sheet sheet;
    int64_t projectId = 0;
    {
        auto st = db.prepare ("SELECT id, COALESCE(path, ''), COALESCE(name, ''), COALESCE(daw, ''), COALESCE(method, ''), "
                              "COALESCE(warnings, ''), COALESCE(scanned_at, 0) FROM projects WHERE key = ?");
        st.bind (1, projectKey);
        if (! st.step())
            return std::nullopt;
        projectId = st.getInt (0);
        sheet.projectKey = projectKey;
        sheet.projectPath = st.getText (1);
        sheet.projectName = st.getText (2);
        sheet.daw = st.getText (3);
        sheet.method = st.getText (4);
        const auto warnings = st.getText (5);
        size_t start = 0;
        while (start < warnings.size())
        {
            auto end = warnings.find ('\n', start);
            if (end == std::string::npos)
                end = warnings.size();
            sheet.warnings.push_back (warnings.substr (start, end - start));
            start = end + 1;
        }
        sheet.scannedAt = st.getInt (6);
    }

    auto st = db.prepare (R"sql(
SELECT f.id, f.ref, COALESCE(f.path, ''), COALESCE(f.file_exists, 0), f.added, COALESCE(f.match, 2), COALESCE(f.distance, 0),
    s.id, COALESCE(s.pack_id, 0), COALESCE(p.name, ''),
    CASE WHEN s.id IS NULL THEN COALESCE(f.vendor, '') ELSE COALESCE(s.vendor, p.vendor, NULLIF(s.artist, ''), '') END,
    CASE WHEN s.id IS NULL THEN COALESCE(f.licence_type, '') ELSE COALESCE(s.licence_type, p.licence_type, '') END,
    CASE WHEN s.id IS NULL THEN COALESCE(f.licence_file, '') ELSE COALESCE(s.licence_file, p.licence_file, '') END,
    CASE WHEN s.id IS NULL THEN COALESCE(f.source, '') ELSE COALESCE(s.source, p.source, '') END,
    CASE WHEN s.id IS NULL THEN COALESCE(f.notes, '') ELSE COALESCE(s.notes, p.notes, '') END,
    CASE WHEN s.id IS NULL THEN f.status ELSE COALESCE(s.status, p.status) END
FROM project_files f
LEFT JOIN samples s ON s.id = f.sample_id
LEFT JOIN packs p ON p.id = s.pack_id
WHERE f.project_id = ?
ORDER BY f.added, f.id)sql");
    st.bind (1, projectId);
    while (st.step())
    {
        SheetRow r;
        r.projectFileId = st.getInt (0);
        r.ref = st.getText (1);
        r.path = st.getText (2);
        r.exists = st.getInt (3) != 0;
        r.added = st.getInt (4) != 0;
        const bool matched = ! st.isNull (7);
        const auto kind = st.getInt (5);
        r.match = matched && (kind == 0 || kind == 1) ? (MatchKind) kind : MatchKind::unknownSource;
        r.distanceDb = (float) st.getDouble (6);
        r.sampleId = matched ? st.getInt (7) : 0;
        r.packId = st.getInt (8);
        r.pack = st.getText (9);
        r.info.vendor = st.getText (10);
        r.info.licenceType = st.getText (11);
        r.info.licenceFile = st.getText (12);
        r.info.source = st.getText (13);
        r.info.notes = st.getText (14);
        r.info.status = statusFromColumn (st, 15);
        const auto shown = r.path.empty() ? pathFromStoredString (r.ref) : pathFromUtf8 (r.path);
        r.file = shown.filename().u8string();
        if (r.file.empty())
            r.file = r.ref;

        auto& s = sheet.summary;
        ++s.total;
        if (r.match == MatchKind::unknownSource)
            ++s.unknownSource;
        if (! r.exists)
            ++s.missing;
        switch (r.info.status)
        {
            case Status::royaltyFree:    ++s.royaltyFree; break;
            case Status::cleared:        ++s.cleared; break;
            case Status::needsClearance: ++s.needsClearance; break;
            case Status::unknown:        ++s.unknown; break;
        }
        sheet.rows.push_back (std::move (r));
    }
    return sheet;
}
}
