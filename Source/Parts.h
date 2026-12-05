#pragma once

#include "Zanders/ZandersDraw.h"
#include "Zanders/ZandersLookAndFeel.h"

#include "Core/Library.h"

#include <functional>
#include <vector>

namespace Receipts
{
inline juce::Colour statusColour (receipts::Status status, const Zanders::Theme& t)
{
    switch (status)
    {
        case receipts::Status::royaltyFree:    return t.led.green;
        case receipts::Status::cleared:        return t.led.blue;
        case receipts::Status::needsClearance: return t.led.amber;
        case receipts::Status::unknown:        return t.led.red;
    }
    return t.led.red;
}

inline juce::String statusLegend (receipts::Status status)
{
    switch (status)
    {
        case receipts::Status::royaltyFree:    return "FREE";
        case receipts::Status::cleared:        return "CLEARED";
        case receipts::Status::needsClearance: return "TO CLEAR";
        case receipts::Status::unknown:        return "UNKNOWN";
    }
    return "UNKNOWN";
}

inline juce::String statusTooltip (receipts::Status status)
{
    switch (status)
    {
        case receipts::Status::royaltyFree:    return "Royalty-free: the licence lets you release it without asking";
        case receipts::Status::cleared:        return "Cleared: you have permission for this use";
        case receipts::Status::needsClearance: return "Needs clearance: ask the rights holder before release";
        case receipts::Status::unknown:        return "Unknown: no licence recorded yet";
    }
    return {};
}

inline juce::String utf8 (const std::string& s)
{
    return juce::String::fromUTF8 (s.c_str(), (int) s.size());
}

class StatusStrip final : public juce::Component,
                          public juce::TooltipClient
{
public:
    void setSummary (const receipts::SheetSummary& newSummary)
    {
        summary = newSummary;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto& t = Zanders::theme();
        const float s = (float) getHeight() / 40.0f;
        const auto area = getLocalBounds().toFloat();
        Zanders::Draw::engravedLineH (g, area.getX(), area.getRight(), area.getY(), t, s);
        Zanders::Draw::engravedLineH (g, area.getX(), area.getRight(), area.getBottom() - 2.0f * Zanders::Draw::hairline (s), t, s);

        const auto cells = values();
        const float w = area.getWidth() / (float) cells.size();
        for (size_t i = 0; i < cells.size(); ++i)
        {
            const auto cell = juce::Rectangle (area.getX() + w * (float) i, area.getY(), w, area.getHeight());
            if (i > 0)
                Zanders::Draw::engravedLineV (g, cell.getX(), cell.getY() + 6.0f * s, cell.getBottom() - 6.0f * s, t, s);

            const auto& c = cells[i];
            const auto nameFont = Zanders::Fonts::legend (12.0f * s, true, 0.08f);
            const float nameW = Zanders::Fonts::width (nameFont, c.legend);
            const float groupW = 10.0f * s + 8.0f * s + nameW;
            const float x0 = cell.getCentreX() - groupW * 0.5f;
            const float level = c.count <= 0 || summary.total <= 0 ? 0.0f
                                                                   : juce::jmin (1.0f, 0.2f + 1.6f * (float) c.count / (float) summary.total);
            Zanders::Draw::led (g, { x0 + 5.0f * s, cell.getY() + 15.0f * s }, 10.0f * s, c.colour, level, t, s);
            g.setFont (nameFont);
            Zanders::Draw::engravedText (g, c.legend, { x0 + 18.0f * s, cell.getY() + 8.0f * s, nameW + 4.0f * s, 14.0f * s },
                                         juce::Justification::centredLeft, t.ink.regular, t, s);
            g.setFont (Zanders::Fonts::readout (9.0f * s));
            g.setColour (t.ink.muted);
            g.drawText (juce::String (c.count), juce::Rectangle (x0 + 18.0f * s, cell.getY() + 22.0f * s, nameW + 30.0f * s, 12.0f * s),
                        juce::Justification::centredLeft, false);
        }
    }

    juce::String getTooltip() override
    {
        const auto cells = values();
        const int i = juce::jlimit (0, (int) cells.size() - 1, getMouseXYRelative().x * (int) cells.size() / juce::jmax (1, getWidth()));
        return cells[(size_t) i].tip;
    }

private:
    struct Cell
    {
        juce::String legend;
        juce::Colour colour;
        int count;
        juce::String tip;
    };

    std::vector<Cell> values() const
    {
        const auto& t = Zanders::theme();
        using receipts::Status;
        return {
            { statusLegend (Status::royaltyFree), t.led.green, summary.royaltyFree, statusTooltip (Status::royaltyFree) },
            { statusLegend (Status::cleared), t.led.blue, summary.cleared, statusTooltip (Status::cleared) },
            { statusLegend (Status::needsClearance), t.led.amber, summary.needsClearance, statusTooltip (Status::needsClearance) },
            { statusLegend (Status::unknown), t.led.red, summary.unknown, statusTooltip (Status::unknown) },
            { "NO MATCH", t.led.red, summary.unknownSource, "Unknown source: not found in your sample library" },
        };
    }

    receipts::SheetSummary summary;
};

class ListWindow final : public juce::Component,
                         public juce::TooltipClient
{
public:
    struct Column
    {
        juce::String title;
        float width = 0.0f;
        bool mono = false;
    };

    enum class Disclosure
    {
        none,
        closed,
        open
    };

    struct Row
    {
        juce::Colour lamp;
        bool lampLit = true;
        juce::StringArray cells;
        juce::String tooltip;
        bool bold = false;
        Disclosure disclosure = Disclosure::none; // an instrument line that opens to list its files
        bool indented = false;                    // one of an open instrument's files
        juce::String badge;                       // right-aligned in the first column, e.g. "C1–C8"
    };

    std::function<void (int)> onClick;
    std::function<void (int)> onDoubleClick;
    std::function<void (int)> onToggle; // the disclosure triangle, or the left / right keys, of an instrument line

    ListWindow()
    {
        setWantsKeyboardFocus (true);
    }

    void setScale (float newScale)
    {
        scale = newScale;
        repaint();
    }

    void setColumns (std::vector<Column> newColumns)
    {
        columns = std::move (newColumns);
        repaint();
    }

    void setRows (std::vector<Row> newRows)
    {
        rows = std::move (newRows);
        if (selected >= (int) rows.size())
            selected = -1;
        firstRow = juce::jlimit (0, juce::jmax (0, (int) rows.size() - visibleRows()), firstRow);
        repaint();
    }

    void setEmptyText (const juce::String& text)
    {
        emptyText = text;
        repaint();
    }

    int getNumRows() const noexcept { return (int) rows.size(); }
    const Row& getRow (int i) const { return rows[(size_t) i]; }
    int getSelected() const noexcept { return selected; }
    void setSelected (int row)
    {
        selected = juce::jlimit (-1, (int) rows.size() - 1, row);
        if (selected >= 0)
        {
            if (selected < firstRow)
                firstRow = selected;
            else if (selected >= firstRow + visibleRows())
                firstRow = selected - visibleRows() + 1;
        }
        repaint();
    }

    int visibleRows() const
    {
        return juce::jmax (1, (int) ((listArea().getHeight()) / (rowHeight())));
    }

    int rowAt (juce::Point<float> p) const
    {
        const auto a = listArea();
        if (! a.contains (p))
            return -1;
        const int i = firstRow + (int) ((p.y - a.getY()) / rowHeight());
        return i < (int) rows.size() ? i : -1;
    }

    void paint (juce::Graphics& g) override
    {
        const auto& t = Zanders::theme();
        const float s = scale;
        const auto bounds = getLocalBounds().toFloat();
        Zanders::Draw::recess (g, bounds, 3.0f * s, t.cut.window, t, s);

        const auto header = headerArea();
        const auto columnBoxes = layoutColumns (header.getX(), header.getWidth());
        g.setFont (Zanders::Fonts::legend (9.0f * s, true, 0.14f));
        g.setColour (t.cut.idle.withAlpha (0.55f));
        for (size_t c = 0; c < columns.size(); ++c)
            g.drawText (columns[c].title, columnBoxes[c].withY (header.getY()).withHeight (header.getHeight()),
                        juce::Justification::centredLeft, false);
        g.setColour (juce::Colours::white.withAlpha (0.08f));
        g.fillRect (juce::Rectangle (header.getX(), header.getBottom() - 1.0f, header.getWidth(), Zanders::Draw::hairline (s) * 0.75f));

        const auto list = listArea();
        if (rows.empty())
        {
            g.setFont (Zanders::Fonts::legend (11.0f * s, true, 0.12f));
            g.setColour (t.cut.idle);
            g.drawText (emptyText, list, juce::Justification::centred, false);
            return;
        }

        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (list.toNearestInt());
        const float rh = rowHeight();
        const auto rowFont = Zanders::Fonts::legend (12.0f * s, false, 0.04f);
        const auto boldFont = Zanders::Fonts::legend (12.0f * s, true, 0.04f);
        const auto monoFont = Zanders::Fonts::readout (10.0f * s);
        for (int i = firstRow; i < (int) rows.size() && i < firstRow + visibleRows() + 1; ++i)
        {
            const auto& r = rows[(size_t) i];
            const auto box = juce::Rectangle (list.getX(), list.getY() + (float) (i - firstRow) * rh, list.getWidth(), rh);
            const bool hot = i == hover || i == selected;
            if (i == selected)
            {
                g.setColour (juce::Colours::white.withAlpha (0.10f));
                g.fillRoundedRectangle (box, 2.0f * s);
            }
            else if (i == hover)
            {
                g.setColour (juce::Colours::white.withAlpha (0.07f));
                g.fillRoundedRectangle (box, 2.0f * s);
            }

            const juce::Point lampCentre (box.getX() + 11.0f * s, box.getCentreY());
            if (r.lampLit)
                Zanders::Draw::statusLamp (g, lampCentre, 6.0f * s, r.lamp, s);
            else
            {
                g.setColour (t.key.lampOff);
                g.fillEllipse (juce::Rectangle (5.0f * s, 5.0f * s).withCentre (lampCentre));
            }

            const auto colour = hot || r.bold ? t.key.legend : t.cut.idle;
            for (size_t c = 0; c < columns.size() && (int) c < r.cells.size(); ++c)
            {
                const auto& font = columns[c].mono ? monoFont : (r.bold && c == 0 ? boldFont : rowFont);
                auto cell = columnBoxes[c].withY (box.getY()).withHeight (rh);
                if (c == 0)
                {
                    if (r.disclosure != Disclosure::none)
                        drawDisclosure (g, { cell.getX() + 4.0f * s, cell.getCentreY() }, r.disclosure == Disclosure::open, colour);
                    if (r.disclosure != Disclosure::none || r.indented)
                        cell.removeFromLeft (disclosureWidth());
                    if (r.badge.isNotEmpty())
                    {
                        g.setFont (monoFont);
                        g.setColour (t.cut.idle.withAlpha (hot ? 0.9f : 0.7f));
                        const float badgeW = juce::jmin (cell.getWidth() * 0.5f, Zanders::Fonts::width (monoFont, r.badge) + 8.0f * s);
                        g.drawText (r.badge, cell.removeFromRight (badgeW).withTrimmedRight (6.0f * s), juce::Justification::centredRight, false);
                    }
                }
                g.setFont (font);
                g.setColour (colour);
                g.drawText (Zanders::Fonts::fitted (font, r.cells[(int) c], cell.getWidth() - 6.0f * s), cell,
                            juce::Justification::centredLeft, false);
            }
        }

        if ((int) rows.size() > visibleRows())
        {
            const float frac = (float) visibleRows() / (float) rows.size();
            const float pos = (float) firstRow / (float) juce::jmax (1, (int) rows.size() - visibleRows());
            const float barH = juce::jmax (12.0f * s, list.getHeight() * frac);
            const auto bar = juce::Rectangle (list.getRight() - 2.5f * s, list.getY() + (list.getHeight() - barH) * pos, 2.5f * s, barH);
            g.setColour (t.cut.idle.withAlpha (0.35f));
            g.fillRoundedRectangle (bar, 1.25f * s);
        }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const int h = rowAt (e.position);
        if (h != hover)
        {
            hover = h;
            repaint();
        }
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        hover = -1;
        repaint();
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int i = rowAt (e.position);
        if (i < 0)
            return;
        setSelected (i);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        const int i = rowAt (e.position);
        if (i < 0 || i != selected || ! e.mouseWasClicked() || e.getNumberOfClicks() != 1)
            return;
        if (isOnDisclosure (i, e.position))
        {
            if (onToggle)
                onToggle (i);
        }
        else if (onClick)
        {
            onClick (i);
        }
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const int i = rowAt (e.position);
        if (i < 0 || isOnDisclosure (i, e.position))
            return;
        if (rows[(size_t) i].disclosure != Disclosure::none && onToggle)
            onToggle (i);
        else if (onDoubleClick)
            onDoubleClick (i);
    }

    // The disclosure triangle's hit area: the lamp and the triangle at the start of the line.
    bool isOnDisclosure (int i, juce::Point<float> p) const
    {
        if (i < 0 || i >= (int) rows.size() || rows[(size_t) i].disclosure == Disclosure::none || columns.empty())
            return false;
        const auto boxes = layoutColumns (headerArea().getX(), headerArea().getWidth());
        return p.x < boxes.front().getX() + disclosureWidth();
    }

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        wheelAccumulator -= wheel.deltaY * 8.0f;
        const int steps = (int) wheelAccumulator;
        if (steps != 0)
        {
            wheelAccumulator -= (float) steps;
            scrollBy (steps);
        }
    }

    void scrollBy (int steps)
    {
        firstRow = juce::jlimit (0, juce::jmax (0, (int) rows.size() - visibleRows()), firstRow + steps);
        repaint();
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::downKey)
        {
            setSelected (juce::jmin ((int) rows.size() - 1, selected + 1));
            return true;
        }
        if (key == juce::KeyPress::upKey)
        {
            setSelected (juce::jmax (0, selected - 1));
            return true;
        }
        if (key == juce::KeyPress::returnKey && selected >= 0 && onClick)
        {
            onClick (selected);
            return true;
        }
        if ((key == juce::KeyPress::rightKey || key == juce::KeyPress::leftKey) && selected >= 0 && onToggle)
        {
            const auto d = rows[(size_t) selected].disclosure;
            if ((d == Disclosure::closed && key == juce::KeyPress::rightKey) || (d == Disclosure::open && key == juce::KeyPress::leftKey))
                onToggle (selected);
            return d != Disclosure::none;
        }
        return false;
    }

    juce::String getTooltip() override
    {
        const int i = rowAt (getMouseXYRelative().toFloat());
        return i >= 0 ? rows[(size_t) i].tooltip : juce::String();
    }

private:
    float rowHeight() const { return 20.0f * scale; }
    float disclosureWidth() const { return 13.0f * scale; }

    void drawDisclosure (juce::Graphics& g, juce::Point<float> at, bool open, juce::Colour colour) const
    {
        const float s = scale;
        juce::Path p;
        if (open)
            p.addTriangle (at.x - 3.5f * s, at.y - 2.0f * s, at.x + 3.5f * s, at.y - 2.0f * s, at.x, at.y + 2.5f * s);
        else
            p.addTriangle (at.x - 2.0f * s, at.y - 3.5f * s, at.x - 2.0f * s, at.y + 3.5f * s, at.x + 2.5f * s, at.y);
        g.setColour (colour);
        g.fillPath (p);
    }

    juce::Rectangle<float> headerArea() const
    {
        return getLocalBounds().toFloat().reduced (3.0f * scale).withHeight (18.0f * scale);
    }

    juce::Rectangle<float> listArea() const
    {
        auto a = getLocalBounds().toFloat().reduced (3.0f * scale);
        a.removeFromTop (19.0f * scale);
        return a;
    }

    std::vector<juce::Rectangle<float>> layoutColumns (float x, float width) const
    {
        const float s = scale;
        float fixed = 22.0f * s + 6.0f * s;
        int flexible = 0;
        for (const auto& c : columns)
        {
            if (c.width > 0.0f)
                fixed += c.width * s;
            else
                ++flexible;
        }
        const float flexW = flexible > 0 ? juce::jmax (20.0f * s, (width - fixed) / (float) flexible) : 0.0f;
        std::vector<juce::Rectangle<float>> out;
        float cx = x + 22.0f * s;
        for (const auto& c : columns)
        {
            const float w = c.width > 0.0f ? c.width * s : flexW;
            out.emplace_back (cx, 0.0f, w, 0.0f);
            cx += w;
        }
        return out;
    }

    float scale = 1.0f;
    std::vector<Column> columns;
    std::vector<Row> rows;
    juce::String emptyText;
    int firstRow = 0;
    int hover = -1;
    int selected = -1;
    float wheelAccumulator = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ListWindow)
};

class ProjectWindow final : public juce::Component,
                            public juce::TooltipClient
{
public:
    std::function<void()> onClick;

    void setText (const juce::String& name, const juce::String& tip)
    {
        text = name;
        tooltip = tip;
        repaint();
    }

    juce::String getText() const { return text; }

    void paint (juce::Graphics& g) override
    {
        const auto& t = Zanders::theme();
        const auto r = getLocalBounds().toFloat();
        const float s = r.getHeight() / 18.0f;
        Zanders::Draw::recess (g, r, 3.0f * s, t.cut.window, t, s);
        if (isMouseOver())
        {
            g.setColour (juce::Colours::white.withAlpha (isMouseButtonDown() ? 0.08f : 0.05f));
            g.fillRoundedRectangle (r.reduced (Zanders::Draw::hairline (s)), 3.0f * s);
        }
        const auto font = Zanders::Fonts::legend (11.0f * s, true, 0.12f);
        g.setFont (font);
        g.setColour (text.isEmpty() ? t.cut.idle : t.key.legend);
        const auto shown = text.isEmpty() ? juce::String ("CHOOSE A PROJECT") : text.toUpperCase();
        g.drawText (Zanders::Fonts::fitted (font, shown, r.getWidth() - 16.0f * s), r, juce::Justification::centred, false);
    }

    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseDown (const juce::MouseEvent&) override { repaint(); }

    void mouseUp (const juce::MouseEvent& e) override
    {
        repaint();
        if (e.mouseWasClicked() && getLocalBounds().contains (e.getPosition()) && onClick)
            onClick();
    }

    juce::String getTooltip() override { return tooltip; }

private:
    juce::String text;
    juce::String tooltip;
};

class Readout final : public juce::Component,
                      public juce::TooltipClient
{
public:
    void setText (const juce::String& newText, const juce::String& tip, bool warning = false)
    {
        if (newText == text && tip == tooltip && warning == warn)
            return;
        text = newText;
        tooltip = tip;
        warn = warning;
        repaint();
    }

    juce::String getText() const { return text; }

    void paint (juce::Graphics& g) override
    {
        const auto& t = Zanders::theme();
        const float s = (float) getHeight() / 14.0f;
        const auto font = Zanders::Fonts::readout (10.0f * s);
        g.setFont (font);
        g.setColour (warn ? t.ink.warn : t.ink.muted);
        g.drawText (Zanders::Fonts::fitted (font, text, (float) getWidth()), getLocalBounds(), juce::Justification::centredLeft, false);
    }

    juce::String getTooltip() override { return tooltip; }

private:
    juce::String text;
    juce::String tooltip;
    bool warn = false;
};
}
