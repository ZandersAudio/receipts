#pragma once

#include "Library.h"

#include <string>

namespace receipts
{
extern const char* const disclaimer;

std::string exportCsv (const Sheet& sheet, const std::string& generatedAt);
std::string exportPdf (const Sheet& sheet, const std::string& generatedAt);

std::string csvField (const std::string& value);
std::string statusLabel (Status);
std::string matchLabel (const SheetRow& row);
}
