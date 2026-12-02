#include "Export.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace receipts
{
const char* const disclaimer =
    "Receipts is a record-keeping tool, not legal clearance. This sheet lists what was entered and matched; "
    "check each licence yourself before you release.";

namespace
{
struct Column
{
    const char* title;
    float width;
};

constexpr std::array<Column, 9> pdfColumns { {
    { "File", 140.0f },
    { "Pack", 95.0f },
    { "Vendor", 80.0f },
    { "Licence type", 75.0f },
    { "Licence file", 95.0f },
    { "Where from", 75.0f },
    { "Notes", 105.0f },
    { "Status", 60.0f },
    { "Match", 45.0f },
} };

std::string cellText (const SheetRow& r, size_t column)
{
    switch (column)
    {
        case 0: return r.file;
        case 1: return r.pack;
        case 2: return r.info.vendor;
        case 3: return r.info.licenceType;
        case 4: return r.info.licenceFile.empty() ? std::string() : fileNameUtf8 (pathFromStoredString (r.info.licenceFile));
        case 5: return r.info.source;
        case 6: return r.info.notes;
        case 7: return statusLabel (r.info.status);
        case 8: return matchLabel (r);
        default: return {};
    }
}

std::string formatNumber (float v)
{
    char buffer[32];
    std::snprintf (buffer, sizeof (buffer), "%.2f", (double) v);
    std::string s (buffer);
    while (! s.empty() && s.back() == '0')
        s.pop_back();
    if (! s.empty() && s.back() == '.')
        s.pop_back();
    return s.empty() || s == "-0" ? "0" : s;
}

int winAnsi (uint32_t cp)
{
    if (cp < 0x80)
        return cp >= 0x20 ? (int) cp : ' ';
    if (cp >= 0xA0 && cp <= 0xFF)
        return (int) cp;
    switch (cp)
    {
        case 0x20AC: return 0x80;
        case 0x2026: return 0x85;
        case 0x2018: return 0x91;
        case 0x2019: return 0x92;
        case 0x201C: return 0x93;
        case 0x201D: return 0x94;
        case 0x2022: return 0x95;
        case 0x2013: return 0x96;
        case 0x2014: return 0x97;
        case 0x2122: return 0x99;
        default:     return '?';
    }
}

float glyphWidth (int c)
{
    static constexpr std::array<short, 95> ascii {
        278, 278, 355, 556, 556, 889, 667, 191, 333, 333, 389, 584, 278, 333, 278, 278, 556, 556, 556, 556, 556, 556, 556, 556,
        556, 556, 278, 278, 584, 584, 584, 556, 1015, 667, 667, 722, 722, 667, 611, 778, 722, 278, 500, 667, 556, 833, 722, 778,
        667, 778, 722, 667, 611, 722, 667, 944, 667, 667, 611, 278, 278, 278, 469, 556, 333, 556, 556, 500, 556, 556, 278, 556,
        556, 222, 222, 500, 222, 833, 556, 556, 556, 556, 333, 500, 278, 556, 500, 722, 500, 500, 500, 334, 260, 334, 584
    };
    if (c >= 32 && c <= 126)
        return ascii[(size_t) (c - 32)];
    if (c == 0x85 || c == 0x97)
        return 1000;
    if (c == 0x91 || c == 0x92)
        return 222;
    return 556;
}

std::vector<int> encode (const std::string& utf8)
{
    std::vector<int> out;
    for (auto cp : utf8ToCodePoints (utf8))
        out.push_back (winAnsi (cp));
    return out;
}

float textWidth (const std::vector<int>& codes, float size, bool bold)
{
    float w = 0.0f;
    for (int c : codes)
        w += glyphWidth (c);
    return w * size / 1000.0f * (bold ? 1.06f : 1.0f);
}

std::string pdfString (const std::vector<int>& codes)
{
    std::string s = "(";
    for (int c : codes)
    {
        if (c == '(' || c == ')' || c == '\\')
        {
            s += '\\';
            s += (char) c;
        }
        else if (c >= 32 && c < 127)
        {
            s += (char) c;
        }
        else
        {
            char octal[8];
            std::snprintf (octal, sizeof (octal), "\\%03o", c & 0xFF);
            s += octal;
        }
    }
    return s + ")";
}

std::vector<std::vector<int>> wrap (const std::string& text, float width, float size, int maxLines)
{
    std::vector<std::vector<int>> lines;
    const auto codes = encode (text);
    std::vector<int> line;
    std::vector<int> word;
    const auto fits = [&] (const std::vector<int>& l) { return textWidth (l, size, false) <= width; };

    const auto pushWord = [&]
    {
        if (word.empty())
            return;
        auto candidate = line;
        if (! candidate.empty())
            candidate.push_back (' ');
        candidate.insert (candidate.end(), word.begin(), word.end());
        if (fits (candidate))
        {
            line = candidate;
        }
        else
        {
            if (! line.empty())
                lines.push_back (line);
            line.clear();
            for (int c : word)
            {
                line.push_back (c);
                if (! fits (line))
                {
                    line.pop_back();
                    lines.push_back (line);
                    line = { c };
                }
            }
        }
        word.clear();
    };

    for (int c : codes)
    {
        if (c == ' ' || c == '\n' || c == '\t')
            pushWord();
        else
            word.push_back (c);
    }
    pushWord();
    if (! line.empty())
        lines.push_back (line);

    if ((int) lines.size() > maxLines)
    {
        lines.resize ((size_t) maxLines);
        auto& last = lines.back();
        const std::vector<int> ellipsis { 0x85 };
        while (! last.empty() && textWidth (last, size, false) + textWidth (ellipsis, size, false) > width)
            last.pop_back();
        last.push_back (0x85);
    }
    return lines;
}

struct Rgb
{
    float r, g, b;
};

Rgb hex (uint32_t v)
{
    return { (float) ((v >> 16) & 0xFF) / 255.0f, (float) ((v >> 8) & 0xFF) / 255.0f, (float) (v & 0xFF) / 255.0f };
}

std::string fillColour (Rgb c)
{
    return formatNumber (c.r) + " " + formatNumber (c.g) + " " + formatNumber (c.b) + " rg\n";
}

std::string strokeColour (Rgb c)
{
    return formatNumber (c.r) + " " + formatNumber (c.g) + " " + formatNumber (c.b) + " RG\n";
}

Rgb statusColour (Status s)
{
    switch (s)
    {
        case Status::royaltyFree:    return hex (0x39d353);
        case Status::cleared:        return hex (0x3fa9ff);
        case Status::needsClearance: return hex (0xffb020);
        case Status::unknown:        return hex (0xff4a3a);
    }
    return hex (0xff4a3a);
}

std::string fileUri (const std::string& path)
{
    std::string uri = "file://";
    auto p = path;
#if defined(_WIN32)
    std::replace (p.begin(), p.end(), '\\', '/');
    if (p.size() > 1 && p[1] == ':')
        uri += "/";
#endif
    static const char* digits = "0123456789ABCDEF";
    for (unsigned char c : p)
    {
        if (std::isalnum (c) || c == '/' || c == '-' || c == '_' || c == '.' || c == '~' || c == ':')
        {
            uri += (char) c;
        }
        else
        {
            uri += '%';
            uri += digits[c >> 4];
            uri += digits[c & 0xF];
        }
    }
    return uri;
}

class Page
{
public:
    std::string content;
    std::vector<std::string> links;

    void text (float x, float y, const std::vector<int>& codes, float size, bool bold, Rgb colour)
    {
        content += "BT\n" + fillColour (colour) + std::string (bold ? "/F2 " : "/F1 ") + formatNumber (size) + " Tf\n"
                 + formatNumber (x) + " " + formatNumber (y) + " Td\n" + pdfString (codes) + " Tj\nET\n";
    }

    void text (float x, float y, const std::string& utf8, float size, bool bold, Rgb colour)
    {
        text (x, y, encode (utf8), size, bold, colour);
    }

    void rect (float x, float y, float w, float h, Rgb colour)
    {
        content += fillColour (colour) + formatNumber (x) + " " + formatNumber (y) + " " + formatNumber (w) + " "
                 + formatNumber (h) + " re f\n";
    }

    void line (float x1, float y1, float x2, float y2, Rgb colour, float width)
    {
        content += strokeColour (colour) + formatNumber (width) + " w\n" + formatNumber (x1) + " " + formatNumber (y1) + " m "
                 + formatNumber (x2) + " " + formatNumber (y2) + " l S\n";
    }

    void dot (float cx, float cy, float r, Rgb colour)
    {
        const float k = 0.5523f * r;
        content += fillColour (colour);
        content += formatNumber (cx + r) + " " + formatNumber (cy) + " m\n";
        content += formatNumber (cx + r) + " " + formatNumber (cy + k) + " " + formatNumber (cx + k) + " " + formatNumber (cy + r) + " "
                 + formatNumber (cx) + " " + formatNumber (cy + r) + " c\n";
        content += formatNumber (cx - k) + " " + formatNumber (cy + r) + " " + formatNumber (cx - r) + " " + formatNumber (cy + k) + " "
                 + formatNumber (cx - r) + " " + formatNumber (cy) + " c\n";
        content += formatNumber (cx - r) + " " + formatNumber (cy - k) + " " + formatNumber (cx - k) + " " + formatNumber (cy - r) + " "
                 + formatNumber (cx) + " " + formatNumber (cy - r) + " c\n";
        content += formatNumber (cx + k) + " " + formatNumber (cy - r) + " " + formatNumber (cx + r) + " " + formatNumber (cy - k) + " "
                 + formatNumber (cx + r) + " " + formatNumber (cy) + " c f\n";
    }

    void link (float x, float y, float w, float h, const std::string& uri)
    {
        std::vector<int> codes;
        for (unsigned char c : uri)
            codes.push_back (c);
        links.push_back ("<< /Type /Annot /Subtype /Link /Rect [" + formatNumber (x) + " " + formatNumber (y) + " "
                         + formatNumber (x + w) + " " + formatNumber (y + h) + "] /Border [0 0 0] /A << /S /URI /URI "
                         + pdfString (codes) + " >> >>");
    }
};
}

std::string statusLabel (Status s)
{
    switch (s)
    {
        case Status::royaltyFree:    return "Royalty-free";
        case Status::cleared:        return "Cleared";
        case Status::needsClearance: return "Needs clearance";
        case Status::unknown:        return "Unknown";
    }
    return "Unknown";
}

std::string matchLabel (const SheetRow& row)
{
    if (! row.exists)
        return "Missing file";
    switch (row.match)
    {
        case MatchKind::hash:          return "Exact";
        case MatchKind::fingerprint:   return "Sound";
        case MatchKind::unknownSource: return "Unknown source";
    }
    return "Unknown source";
}

std::string csvField (const std::string& value)
{
    std::string v = value;
    if (! v.empty() && (v[0] == '=' || v[0] == '+' || v[0] == '@' || v[0] == '\t' || v[0] == '\r'))
        v = "'" + v;
    const bool quote = v.find_first_of (",\"\r\n") != std::string::npos || (! v.empty() && (v.front() == ' ' || v.back() == ' '));
    if (! quote)
        return v;
    std::string out = "\"";
    for (char c : v)
    {
        if (c == '"')
            out += "\"\"";
        else
            out += c;
    }
    return out + "\"";
}

std::string exportCsv (const Sheet& sheet, const std::string& generatedAt)
{
    std::ostringstream out;
    const auto row = [&out] (std::initializer_list<std::string> fields)
    {
        bool first = true;
        for (const auto& f : fields)
        {
            if (! first)
                out << ',';
            out << csvField (f);
            first = false;
        }
        out << "\r\n";
    };
    row ({ "File", "Pack", "Vendor", "Licence type", "Licence file", "Where from", "Notes", "Status", "Match", "Path" });
    for (const auto& r : sheet.rows)
        row ({ r.file, r.pack, r.info.vendor, r.info.licenceType, r.info.licenceFile, r.info.source, r.info.notes,
               statusLabel (r.info.status), matchLabel (r), r.path.empty() ? r.ref : r.path });
    out << "\r\n";
    row ({ "Song", sheet.projectName });
    if (! sheet.projectPath.empty())
        row ({ "Project", sheet.projectPath });
    row ({ "Generated", generatedAt });
    row ({ "Summary", std::to_string (sheet.summary.total) + " samples: " + sheet.summary.text() });
    row ({ disclaimer });
    return out.str();
}

std::string exportPdf (const Sheet& sheet, const std::string& generatedAt)
{
    const float pageW = 842.0f;
    const float pageH = 595.0f;
    const float margin = 36.0f;
    const float size = 7.5f;
    const float leading = 9.0f;
    const float pad = 3.0f;
    const float footerTop = 46.0f;

    const Rgb ink = hex (0x26292e);
    const Rgb muted = hex (0x3d4148);
    const Rgb strong = hex (0x1d1f23);
    const Rgb brand = hex (0x9e2a18);
    const Rgb plate = hex (0xdcdfe3);
    const Rgb stripe = hex (0xf1f2f4);
    const Rgb groove = hex (0xb4b8be);

    std::vector<Page> pages;
    float y = 0.0f;

    const auto header = [&] (Page& p)
    {
        float x = margin;
        p.text (x, pageH - margin - 14.0f, "ZANDERS", 15.0f, true, strong);
        x += textWidth (encode ("ZANDERS "), 15.0f, true);
        p.text (x, pageH - margin - 14.0f, "Receipts", 15.0f, true, brand);
        p.text (margin, pageH - margin - 32.0f, "Licence sheet: " + sheet.projectName, 11.0f, true, ink);
        std::string sub = sheet.daw.empty() ? std::string() : sheet.daw + " project";
        if (! sheet.projectPath.empty())
            sub += (sub.empty() ? "" : ": ") + sheet.projectPath;
        p.text (margin, pageH - margin - 45.0f, sub, 7.5f, false, muted);
        p.text (margin, pageH - margin - 56.0f,
                "Generated " + generatedAt + "   " + std::to_string (sheet.summary.total) + " samples: " + sheet.summary.text(),
                7.5f, false, muted);
        y = pageH - margin - 66.0f;

        p.rect (margin, y - 14.0f, pageW - 2.0f * margin, 14.0f, plate);
        float cx = margin;
        for (const auto& c : pdfColumns)
        {
            p.text (cx + pad, y - 10.0f, c.title, size, true, strong);
            cx += c.width;
        }
        y -= 14.0f;
        p.line (margin, y, pageW - margin, y, groove, 0.6f);
    };

    pages.emplace_back();
    header (pages.back());

    int index = 0;
    for (const auto& r : sheet.rows)
    {
        std::array<std::vector<std::vector<int>>, pdfColumns.size()> cells;
        size_t lines = 1;
        for (size_t c = 0; c < pdfColumns.size(); ++c)
        {
            const float room = pdfColumns[c].width - 2.0f * pad - (c == 7 ? 8.0f : 0.0f);
            cells[c] = wrap (cellText (r, c), room, size, 3);
            lines = std::max (lines, cells[c].size());
        }
        const float rowH = (float) lines * leading + 2.0f * pad;
        if (y - rowH < footerTop)
        {
            pages.emplace_back();
            header (pages.back());
        }
        auto& p = pages.back();
        if (index++ % 2 == 1)
            p.rect (margin, y - rowH, pageW - 2.0f * margin, rowH, stripe);

        float cx = margin;
        for (size_t c = 0; c < pdfColumns.size(); ++c)
        {
            float tx = cx + pad;
            if (c == 7)
            {
                p.dot (tx + 2.5f, y - pad - leading + 5.0f, 2.5f, statusColour (r.info.status));
                tx += 8.0f;
            }
            float ty = y - pad - leading + 2.0f;
            for (const auto& l : cells[c])
            {
                p.text (tx, ty, l, size, false, ink);
                ty -= leading;
            }
            if (c == 4 && ! r.info.licenceFile.empty())
                p.link (cx, y - rowH, pdfColumns[c].width, rowH, fileUri (r.info.licenceFile));
            cx += pdfColumns[c].width;
        }
        y -= rowH;
        p.line (margin, y, pageW - margin, y, groove, 0.3f);
    }

    if (sheet.rows.empty())
        pages.back().text (margin + pad, y - 14.0f, "No samples found in this project.", size, false, muted);

    for (size_t i = 0; i < pages.size(); ++i)
    {
        auto& p = pages[i];
        p.line (margin, 34.0f, pageW - margin, 34.0f, groove, 0.6f);
        const auto lines = wrap (disclaimer, pageW - 2.0f * margin - 70.0f, 7.0f, 2);
        float fy = 25.0f;
        for (const auto& l : lines)
        {
            p.text (margin, fy, l, 7.0f, false, muted);
            fy -= 8.5f;
        }
        const auto pageLabel = encode ("Page " + std::to_string (i + 1) + " of " + std::to_string (pages.size()));
        p.text (pageW - margin - textWidth (pageLabel, 7.0f, false), 25.0f, pageLabel, 7.0f, false, muted);
    }

    std::vector<std::string> objects;
    objects.push_back ("<< /Type /Catalog /Pages 2 0 R >>");
    objects.push_back ("");
    objects.push_back ("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>");
    objects.push_back ("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold /Encoding /WinAnsiEncoding >>");
    objects.push_back ("<< /Producer (ZandersReceipts) /Title " + pdfString (encode ("Licence sheet: " + sheet.projectName)) + " >>");
    const size_t infoId = objects.size();

    std::string kids;
    for (auto& p : pages)
    {
        objects.push_back ("<< /Length " + std::to_string (p.content.size()) + " >>\nstream\n" + p.content + "endstream");
        const size_t contentId = objects.size();
        std::string annots;
        for (auto& l : p.links)
        {
            objects.push_back (l);
            annots += std::to_string (objects.size()) + " 0 R ";
        }
        objects.push_back ("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " + formatNumber (pageW) + " " + formatNumber (pageH)
                           + "] /Resources << /Font << /F1 3 0 R /F2 4 0 R >> >> /Contents " + std::to_string (contentId) + " 0 R"
                           + (annots.empty() ? std::string() : " /Annots [" + annots + "]") + " >>");
        kids += std::to_string (objects.size()) + " 0 R ";
    }
    objects[1] = "<< /Type /Pages /Kids [" + kids + "] /Count " + std::to_string (pages.size()) + " >>";

    std::string pdf = "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n";
    std::vector<size_t> offsets;
    for (size_t i = 0; i < objects.size(); ++i)
    {
        offsets.push_back (pdf.size());
        pdf += std::to_string (i + 1) + " 0 obj\n" + objects[i] + "\nendobj\n";
    }
    const size_t xref = pdf.size();
    pdf += "xref\n0 " + std::to_string (objects.size() + 1) + "\n0000000000 65535 f \n";
    for (auto o : offsets)
    {
        char entry[24];
        std::snprintf (entry, sizeof (entry), "%010zu 00000 n \n", o);
        pdf += entry;
    }
    pdf += "trailer\n<< /Size " + std::to_string (objects.size() + 1) + " /Root 1 0 R /Info " + std::to_string (infoId)
         + " 0 R >>\nstartxref\n" + std::to_string (xref) + "\n%%EOF\n";
    return pdf;
}
}
