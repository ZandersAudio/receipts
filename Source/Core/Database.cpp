#include "Database.h"

#include <sqlite3.h>

namespace receipts
{
namespace
{
[[noreturn]] void fail (sqlite3* db, const std::string& what)
{
    throw DatabaseError (what + ": " + (db != nullptr ? sqlite3_errmsg (db) : "no database"));
}
}

Statement::Statement (sqlite3* d, const std::string& sql) : db (d)
{
    if (sqlite3_prepare_v2 (db, sql.c_str(), (int) sql.size(), &stmt, nullptr) != SQLITE_OK)
        fail (db, "prepare");
}

Statement::~Statement()
{
    if (stmt != nullptr)
        sqlite3_finalize (stmt);
}

Statement::Statement (Statement&& other) noexcept : db (other.db), stmt (other.stmt)
{
    other.stmt = nullptr;
}

Statement& Statement::bind (int index, int64_t value)
{
    sqlite3_bind_int64 (stmt, index, value);
    return *this;
}

Statement& Statement::bind (int index, double value)
{
    sqlite3_bind_double (stmt, index, value);
    return *this;
}

Statement& Statement::bind (int index, const std::string& value)
{
    sqlite3_bind_text (stmt, index, value.c_str(), (int) value.size(), SQLITE_TRANSIENT);
    return *this;
}

Statement& Statement::bind (int index, const std::vector<uint8_t>& blob)
{
    sqlite3_bind_blob (stmt, index, blob.data(), (int) blob.size(), SQLITE_TRANSIENT);
    return *this;
}

Statement& Statement::bindNull (int index)
{
    sqlite3_bind_null (stmt, index);
    return *this;
}

Statement& Statement::bindOptional (int index, const std::optional<std::string>& value)
{
    return value ? bind (index, *value) : bindNull (index);
}

bool Statement::step()
{
    const int rc = sqlite3_step (stmt);
    if (rc == SQLITE_ROW)
        return true;
    if (rc == SQLITE_DONE)
        return false;
    fail (db, "step");
}

void Statement::run()
{
    while (step())
    {
    }
    reset();
}

void Statement::reset()
{
    sqlite3_reset (stmt);
    sqlite3_clear_bindings (stmt);
}

int64_t Statement::getInt (int column) const
{
    return sqlite3_column_int64 (stmt, column);
}

double Statement::getDouble (int column) const
{
    return sqlite3_column_double (stmt, column);
}

std::string Statement::getText (int column) const
{
    const auto* text = sqlite3_column_text (stmt, column);
    if (text == nullptr)
        return {};
    return std::string (reinterpret_cast<const char*> (text), (size_t) sqlite3_column_bytes (stmt, column));
}

std::vector<uint8_t> Statement::getBlob (int column) const
{
    const auto* data = static_cast<const uint8_t*> (sqlite3_column_blob (stmt, column));
    const int size = sqlite3_column_bytes (stmt, column);
    if (data == nullptr || size <= 0)
        return {};
    return std::vector<uint8_t> (data, data + size);
}

bool Statement::isNull (int column) const
{
    return sqlite3_column_type (stmt, column) == SQLITE_NULL;
}

Database::Database (const fs::path& file)
{
    std::error_code ec;
    if (file.has_parent_path())
        fs::create_directories (file.parent_path(), ec);
    if (sqlite3_open_v2 (pathToUtf8 (file).c_str(), &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
                         nullptr)
        != SQLITE_OK)
    {
        const std::string message = db != nullptr ? sqlite3_errmsg (db) : "out of memory";
        if (db != nullptr)
            sqlite3_close (db);
        db = nullptr;
        throw DatabaseError ("open " + pathToUtf8 (file) + ": " + message);
    }
    sqlite3_busy_timeout (db, 10000);
    exec ("PRAGMA journal_mode=WAL");
    exec ("PRAGMA foreign_keys=ON");
    exec ("PRAGMA synchronous=NORMAL");
}

Database::~Database()
{
    if (db != nullptr)
        sqlite3_close_v2 (db);
}

void Database::exec (const std::string& sql)
{
    char* error = nullptr;
    if (sqlite3_exec (db, sql.c_str(), nullptr, nullptr, &error) != SQLITE_OK)
    {
        std::string message = error != nullptr ? error : "unknown error";
        sqlite3_free (error);
        throw DatabaseError (message + " in: " + sql.substr (0, 80));
    }
}

Statement Database::prepare (const std::string& sql)
{
    return Statement (db, sql);
}

int64_t Database::lastInsertId() const
{
    return sqlite3_last_insert_rowid (db);
}

int Database::changes() const
{
    return sqlite3_changes (db);
}
}
