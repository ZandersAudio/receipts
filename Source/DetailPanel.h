#pragma once

#include "Parts.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <vector>

namespace Receipts
{
struct DetailTarget
{
    juce::String title;
    std::vector<std::pair<juce::String, juce::String>> info;
    receipts::LicenceInfo values;
    juce::String name;
    bool isPack = false;
    bool canApplyToPack = false;
    juce::String packName;
    juce::String filePath;
    std::function<void (receipts::Field, const juce::String&, bool wholePack)> commit;
    std::function<void()> remove;
    std::function<void()> showSamples;

    // An instrument: several files edited together. Fields whose files disagree start empty and
    // show MIXED; they change only when you type in them.
    std::vector<receipts::Field> mixed;
    bool mixedStatus = false;
    juce::String itemScope { "THIS SAMPLE" };
    juce::String itemScopeTip { "Edits change this sample only" };
    juce::String showSamplesTip { "List this pack's samples" };

    bool isMixed (receipts::Field field) const { return std::find (mixed.begin(), mixed.end(), field) != mixed.end(); }
};

class DetailPanel final : public juce::Component
{
public:
    std::function<void()> onClose;

    explicit DetailPanel (DetailTarget detail) : target (std::move (detail))
    {
        setWantsKeyboardFocus (true);
        addField (receipts::Field::name, "NAME", target.name, target.isPack);
        addField (receipts::Field::vendor, "VENDOR", utf8 (target.values.vendor), true);
        addField (receipts::Field::licenceType, "LICENCE", utf8 (target.values.licenceType), true);
        addField (receipts::Field::licenceFile, "LICENCE FILE", utf8 (target.values.licenceFile), true);
        addField (receipts::Field::source, "WHERE FROM", utf8 (target.values.source), true);
        addField (receipts::Field::notes, "NOTES", utf8 (target.values.notes), true);

        for (auto status : { receipts::Status::royaltyFree, receipts::Status::cleared, receipts::Status::needsClearance,
                             receipts::Status::unknown })
        {
            auto key = std::make_unique<juce::TextButton> (statusLegend (status));
            Zanders::LookAndFeel::setCompactKey (*key);
            key->setTooltip (statusTooltip (status));
            key->setToggleState (! target.mixedStatus && status == target.values.status, juce::dontSendNotification);
            key->onClick = [this, status] { setStatus (status); };
            addAndMakeVisible (*key);
            statusKeys.push_back ({ status, std::move (key) });
        }

        if (target.canApplyToPack)
        {
            sampleScope.setButtonText (target.itemScope);
            packScope.setButtonText ("WHOLE PACK");
            sampleScope.setTooltip (target.itemScopeTip);
            packScope.setTooltip ("Edits change every sample in " + target.packName);
            for (auto* key : { &sampleScope, &packScope })
            {
                Zanders::LookAndFeel::setCompactKey (*key);
                addAndMakeVisible (*key);
            }
            sampleScope.onClick = [this] { setWholePack (false); };
            packScope.onClick = [this] { setWholePack (true); };
            setWholePack (false);
        }

        pickKey.setButtonText ("PICK");
        openKey.setButtonText ("OPEN");
        pickKey.setTooltip ("Choose the licence file");
        openKey.setTooltip ("Open the licence file");
        for (auto* key : { &pickKey, &openKey })
        {
            Zanders::LookAndFeel::setCompactKey (*key);
            Zanders::LookAndFeel::setLamp (*key, Zanders::LookAndFeel::Lamp::none);
            addAndMakeVisible (*key);
        }
        pickKey.onClick = [this] { pickLicenceFile(); };
        openKey.onClick = [this]
        {
            const juce::File f (fieldText (receipts::Field::licenceFile));
            if (f.existsAsFile())
                f.startAsProcess();
        };

        revealKey.setButtonText ("REVEAL");
        revealKey.setTooltip ("Show the file in the Finder or Explorer");
        revealKey.onClick = [this]
        {
            const juce::File f (target.filePath);
            if (f.exists())
                f.revealToUser();
        };
        extraKey.setButtonText (target.remove ? "REMOVE" : "SAMPLES");
        extraKey.setTooltip (target.remove ? "Take this dropped file off the sheet" : target.showSamplesTip);
        extraKey.onClick = [this]
        {
            commitAll();
            auto action = target.remove ? target.remove : target.showSamples;
            close();
            if (action)
                action();
        };
        doneKey.setButtonText ("DONE");
        doneKey.onClick = [this] { close(); };
        for (auto* key : { &revealKey, &extraKey, &doneKey })
        {
            Zanders::LookAndFeel::setLamp (*key, Zanders::LookAndFeel::Lamp::none);
            addAndMakeVisible (*key);
        }
        revealKey.setEnabled (juce::File (target.filePath).exists());
        extraKey.setVisible (target.remove != nullptr || target.showSamples != nullptr);
        openKey.setEnabled (juce::File (fieldText (receipts::Field::licenceFile)).existsAsFile());
    }

    ~DetailPanel() override = default;

    void setScale (float newScale)
    {
        scale = newScale;
        resized();
        repaint();
    }

    juce::Rectangle<float> plateBounds() const
    {
        const float s = scale;
        const float w = 440.0f * s;
        const float h = plateHeight() * s;
        return juce::Rectangle (w, h).withCentre (getLocalBounds().toFloat().getCentre()).withY (juce::jmax (8.0f * s, ((float) getHeight() - h) * 0.5f));
    }

    juce::TextEditor* editorFor (receipts::Field field)
    {
        for (auto& f : fields)
            if (f.field == field)
                return f.editor.get();
        return nullptr;
    }

    juce::TextButton* statusKey (receipts::Status status)
    {
        for (auto& k : statusKeys)
            if (k.status == status)
                return k.key.get();
        return nullptr;
    }

    juce::TextButton& getPackScopeKey() { return packScope; }
    juce::TextButton& getSampleScopeKey() { return sampleScope; }
    juce::TextButton& getExtraKey() { return extraKey; }
    bool appliesToWholePack() const noexcept { return wholePack; }

    void commitAll()
    {
        for (auto& f : fields)
            commitField (f);
    }

    void close()
    {
        commitAll();
        juce::Component::SafePointer<DetailPanel> safe (this);
        juce::MessageManager::callAsync ([safe]
        {
            if (safe != nullptr && safe->onClose)
                safe->onClose();
        });
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black.withAlpha (0.5f));
        const auto& t = Zanders::theme();
        const float s = scale;
        const auto plate = plateBounds();
        Zanders::Draw::shadow (g, Zanders::Draw::ShadowCache::Shape::roundedRectangle, plate, 6.0f * s,
                               juce::DropShadow (juce::Colours::black.withAlpha (0.6f), juce::roundToInt (24.0f * s), { 0, juce::roundToInt (8.0f * s) }));
        juce::ColourGradient fill = juce::ColourGradient::vertical (t.plate.top, plate.getY(), t.plate.bottom, plate.getBottom());
        fill.addColour (0.55, t.plate.mid);
        g.setGradientFill (fill);
        g.fillRoundedRectangle (plate, 6.0f * s);
        {
            const int line = juce::jmax (1, juce::roundToInt (s));
            juce::Image tile (juce::Image::ARGB, 8, 2 * line, true);
            {
                juce::Graphics tg (tile);
                tg.setColour (t.plate.brushLight);
                tg.fillRect (0, 0, 8, line);
                tg.setColour (t.plate.brushDark);
                tg.fillRect (0, line, 8, line);
            }
            g.setTiledImageFill (tile, 0, (int) plate.getY(), 1.0f);
            g.fillRoundedRectangle (plate, 6.0f * s);
        }
        g.setColour (t.plate.edge);
        g.drawRoundedRectangle (plate.reduced (Zanders::Draw::hairline (s) * 0.5f), 6.0f * s, Zanders::Draw::hairline (s));

        const auto inner = plate.reduced (14.0f * s, 0.0f);
        const auto titleFont = Zanders::Fonts::legend (12.0f * s, true, 0.16f);
        g.setFont (titleFont);
        Zanders::Draw::engravedText (g, Zanders::Fonts::fitted (titleFont, target.title.toUpperCase(), inner.getWidth() - 40.0f * s),
                                     { inner.getX() + 2.0f * s, plate.getY(), inner.getWidth() - 30.0f * s, 34.0f * s },
                                     juce::Justification::centredLeft, t.ink.regular, t, s);
        const auto cross = crossBounds();
        g.setColour (crossHover ? t.ink.strong : t.ink.regular);
        juce::Path x;
        x.startNewSubPath (cross.getX(), cross.getY());
        x.lineTo (cross.getRight(), cross.getBottom());
        x.startNewSubPath (cross.getRight(), cross.getY());
        x.lineTo (cross.getX(), cross.getBottom());
        g.strokePath (x, juce::PathStrokeType (1.6f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        Zanders::Draw::engravedLineH (g, inner.getX() - 2.0f * s, inner.getRight() + 2.0f * s, plate.getY() + 34.0f * s, t, s);

        float y = plate.getY() + 40.0f * s;
        const auto labelFont = Zanders::Fonts::legend (9.0f * s, true, 0.16f);
        const auto valueFont = Zanders::Fonts::readout (9.0f * s);
        for (const auto& [label, value] : target.info)
        {
            g.setFont (labelFont);
            Zanders::Draw::engravedText (g, label, { inner.getX(), y, 84.0f * s, 14.0f * s }, juce::Justification::centredLeft, t.ink.muted, t, s);
            g.setFont (valueFont);
            g.setColour (t.ink.muted);
            g.drawText (Zanders::Fonts::fitted (valueFont, value, inner.getWidth() - 88.0f * s),
                        juce::Rectangle (inner.getX() + 88.0f * s, y, inner.getWidth() - 88.0f * s, 14.0f * s),
                        juce::Justification::centredLeft, false);
            y += 14.0f * s;
        }

        const auto sectionFont = Zanders::Fonts::legend (10.0f * s, true, 0.16f);
        g.setFont (sectionFont);
        for (const auto& f : fields)
            if (f.editor->isVisible())
                Zanders::Draw::engravedText (g, f.label, f.labelBounds, juce::Justification::centredLeft, t.ink.regular, t, s);
        Zanders::Draw::engravedText (g, "STATUS", statusLabel, juce::Justification::centredLeft, t.ink.regular, t, s);
        if (target.canApplyToPack)
            Zanders::Draw::engravedText (g, "EDIT", scopeLabel, juce::Justification::centredLeft, t.ink.regular, t, s);
        Zanders::Draw::engravedLineH (g, inner.getX() - 2.0f * s, inner.getRight() + 2.0f * s, dividerY, t, s);
    }

    void resized() override
    {
        const float s = scale;
        const auto plate = plateBounds();
        const auto inner = plate.reduced (14.0f * s, 0.0f);
        float y = plate.getY() + 40.0f * s + (float) target.info.size() * 14.0f * s + 6.0f * s;
        const float labelW = 92.0f * s;
        const auto font = Zanders::Fonts::legend (12.0f * s, false, 0.02f);

        for (auto& f : fields)
        {
            if (! f.editor->isVisible())
                continue;
            const float h = (f.field == receipts::Field::notes ? 40.0f : 18.0f) * s;
            f.labelBounds = { inner.getX(), y, labelW, 18.0f * s };
            auto box = juce::Rectangle (inner.getX() + labelW, y, inner.getWidth() - labelW, h);
            if (f.field == receipts::Field::licenceFile)
            {
                openKey.setBounds (box.removeFromRight (44.0f * s).withHeight (14.0f * s).withY (y + 2.0f * s).toNearestInt());
                box.removeFromRight (4.0f * s);
                pickKey.setBounds (box.removeFromRight (44.0f * s).withHeight (14.0f * s).withY (y + 2.0f * s).toNearestInt());
                box.removeFromRight (6.0f * s);
            }
            f.editor->setBounds (box.toNearestInt());
            f.editor->setFont (font);
            f.editor->applyFontToAllText (font);
            f.editor->setIndents (juce::roundToInt (6.0f * s), juce::roundToInt (2.0f * s));
            y += h + 6.0f * s;
        }

        statusLabel = { inner.getX(), y, labelW, 14.0f * s };
        auto row = juce::Rectangle (inner.getX() + labelW, y, inner.getWidth() - labelW, 14.0f * s);
        const float keyW = (row.getWidth() - 3.0f * 5.0f * s) / 4.0f;
        for (auto& k : statusKeys)
        {
            k.key->setBounds (row.removeFromLeft (keyW).toNearestInt());
            row.removeFromLeft (5.0f * s);
        }
        y += 20.0f * s;

        if (target.canApplyToPack)
        {
            scopeLabel = { inner.getX(), y, labelW, 14.0f * s };
            auto scope = juce::Rectangle (inner.getX() + labelW, y, inner.getWidth() - labelW, 14.0f * s);
            const float w = (scope.getWidth() - 5.0f * s) / 2.0f;
            sampleScope.setBounds (scope.removeFromLeft (w).toNearestInt());
            scope.removeFromLeft (5.0f * s);
            packScope.setBounds (scope.toNearestInt());
            y += 20.0f * s;
        }

        dividerY = y + 2.0f * s;
        auto keys = juce::Rectangle (inner.getX(), dividerY + 10.0f * s, inner.getWidth(), 18.0f * s);
        const float w = (keys.getWidth() - 2.0f * 5.0f * s) / 3.0f;
        revealKey.setBounds (keys.removeFromLeft (w).toNearestInt());
        keys.removeFromLeft (5.0f * s);
        extraKey.setBounds (keys.removeFromLeft (w).toNearestInt());
        keys.removeFromLeft (5.0f * s);
        doneKey.setBounds (keys.toNearestInt());
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const bool over = crossBounds().expanded (6.0f * scale).contains (e.position);
        if (over != crossHover)
        {
            crossHover = over;
            repaint();
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (crossBounds().expanded (6.0f * scale).contains (e.position) || ! plateBounds().contains (e.position))
            close();
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey)
        {
            close();
            return true;
        }
        return false;
    }

private:
    struct FieldEditor
    {
        receipts::Field field;
        juce::String label;
        juce::String committed;
        std::unique_ptr<juce::TextEditor> editor;
        juce::Rectangle<float> labelBounds;
    };

    struct StatusKey
    {
        receipts::Status status;
        std::unique_ptr<juce::TextButton> key;
    };

    float plateHeight() const
    {
        float h = 40.0f + (float) target.info.size() * 14.0f + 6.0f;
        for (const auto& f : fields)
            if (f.editor->isVisible())
                h += (f.field == receipts::Field::notes ? 40.0f : 18.0f) + 6.0f;
        h += 20.0f + (target.canApplyToPack ? 20.0f : 0.0f);
        return h + 2.0f + 10.0f + 18.0f + 14.0f;
    }

    juce::Rectangle<float> crossBounds() const
    {
        const auto plate = plateBounds();
        return { plate.getRight() - 14.0f * scale - 10.0f * scale, plate.getY() + 12.0f * scale, 10.0f * scale, 10.0f * scale };
    }

    void addField (receipts::Field field, const juce::String& label, const juce::String& value, bool visible)
    {
        FieldEditor f { field, label, value, std::make_unique<juce::TextEditor> (label), {} };
        f.editor->setText (value, false);
        if (target.isMixed (field))
            f.editor->setTextToShowWhenEmpty ("MIXED", Zanders::theme().cut.idle);
        f.editor->setMultiLine (field == receipts::Field::notes, true);
        f.editor->setReturnKeyStartsNewLine (field == receipts::Field::notes);
        f.editor->setTitle (label);
        auto* editor = f.editor.get();
        editor->onReturnKey = [this, field] { commitField (field); };
        editor->onFocusLost = [this, field] { commitField (field); };
        editor->onEscapeKey = [this] { close(); };
        if (field == receipts::Field::licenceFile)
            editor->onTextChange = [this] { openKey.setEnabled (juce::File (fieldText (receipts::Field::licenceFile)).existsAsFile()); };
        addChildComponent (*editor);
        editor->setVisible (visible);
        fields.push_back (std::move (f));
    }

    juce::String fieldText (receipts::Field field)
    {
        auto* e = editorFor (field);
        return e != nullptr ? e->getText().trim() : juce::String();
    }

    void commitField (receipts::Field field)
    {
        for (auto& f : fields)
            if (f.field == field)
                commitField (f);
    }

    void commitField (FieldEditor& f)
    {
        if (! f.editor->isVisible())
            return;
        const auto text = f.editor->getText().trim();
        if (text == f.committed)
            return;
        f.committed = text;
        if (target.commit)
            target.commit (f.field, text, wholePack);
    }

    void setStatus (receipts::Status status)
    {
        for (auto& k : statusKeys)
            k.key->setToggleState (k.status == status, juce::dontSendNotification);
        if (target.commit)
            target.commit (receipts::Field::status, receipts::statusName (status), wholePack);
    }

    void setWholePack (bool pack)
    {
        wholePack = pack;
        sampleScope.setToggleState (! pack, juce::dontSendNotification);
        packScope.setToggleState (pack, juce::dontSendNotification);
    }

    void pickLicenceFile()
    {
        chooser = std::make_unique<juce::FileChooser> ("Choose the licence file", juce::File (target.filePath).getParentDirectory(),
                                                       "*.txt;*.pdf;*.html;*.htm;*.rtf;*.md");
        juce::Component::SafePointer<DetailPanel> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe] (const juce::FileChooser& fc)
                              {
                                  if (safe == nullptr || fc.getResult() == juce::File())
                                      return;
                                  if (auto* e = safe->editorFor (receipts::Field::licenceFile))
                                  {
                                      e->setText (fc.getResult().getFullPathName(), true);
                                      safe->commitField (receipts::Field::licenceFile);
                                  }
                              });
    }

    DetailTarget target;
    float scale = 1.0f;
    std::vector<FieldEditor> fields;
    std::vector<StatusKey> statusKeys;
    juce::TextButton sampleScope;
    juce::TextButton packScope;
    juce::TextButton pickKey;
    juce::TextButton openKey;
    juce::TextButton revealKey;
    juce::TextButton extraKey;
    juce::TextButton doneKey;
    juce::Rectangle<float> statusLabel;
    juce::Rectangle<float> scopeLabel;
    float dividerY = 0.0f;
    bool wholePack = false;
    bool crossHover = false;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DetailPanel)
};
}
