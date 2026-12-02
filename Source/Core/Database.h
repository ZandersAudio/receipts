#pragma once

#include "Text.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

struct sqlite3;
struct sqlite3_stmt;

namespace receipts
{
class DatabaseError : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

class Statement
{
public:
    Statement (sqlite3* db, const std::string& sql);
    ~Statement();
    Statement (Statement&&) noexcept;
    Statement& operator= (Statement&&) = delete;
    Statement (const Statement&) = delete;
    Statement& operator= (const Statement&) = delete;

    Statement& bind (int index, int64_t value);
    Statement& bind (int index, int value) { return bind (index, (int64_t) value); }
    Statement& bind (int index, double value);
    Statement& bind (int index, const std::string& value);
    Statement& bind (int index, const char* value) { return bind (index, std::string (value)); }
    Statement& bind (int index, const std::vector<uint8_t>& blob);
    Statement& bindNull (int index);
    Statement& bindOptional (int index, const std::optional<std::string>& value);

    bool step();
    void run();
    void reset();

    int64_t getInt (int column) const;
    double getDouble (int column) const;
    std::string getText (int column) const;
    std::vector<uint8_t> getBlob (int column) const;
    bool isNull (int column) const;

private:
    sqlite3* db = nullptr;
    sqlite3_stmt* stmt = nullptr;
};

class Database
{
public:
    explicit Database (const fs::path& file);
    ~Database();
    Database (const Database&) = delete;
    Database& operator= (const Database&) = delete;

    void exec (const std::string& sql);
    Statement prepare (const std::string& sql);
    int64_t lastInsertId() const;
    int changes() const;

    class Transaction
    {
    public:
        explicit Transaction (Database& d) : db (d) { db.exec ("BEGIN IMMEDIATE"); }
        ~Transaction()
        {
            if (! done)
            {
                try
                {
                    db.exec ("ROLLBACK");
                }
                catch (const DatabaseError&)
                {
                }
            }
        }
        void commit()
        {
            db.exec ("COMMIT");
            done = true;
        }
        Transaction (const Transaction&) = delete;
        Transaction& operator= (const Transaction&) = delete;

    private:
        Database& db;
        bool done = false;
    };

private:
    sqlite3* db = nullptr;
};
}
