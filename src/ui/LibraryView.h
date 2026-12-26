// The live Librarian page: toolbar, folder tree and patch list drawn over the mockup artwork (assets/ui/lib.png).
// Every rectangle comes from the mockup (tools/export_mockup.py writes them into assets/ui/lib.json), so the real window
// and the mockup stay the same page. File work is in src/Library.h (tested without JUCE).
// The synth side is in src/Device.h. A click on Bank A to D shows what is in the synth and saves nothing. Storing to the synth always
// asks first, saves the patches it is about to replace in the Backups folder, and reads every patch back.
#pragma once
#if JUCE_LINUX
#include "../Studio87Data.h"
#endif
#include <functional>
#include <map>
#include <memory>
#include <vector>
#include <juce_gui_basics/juce_gui_basics.h>
#include "../Library.h"
#include "../Device.h"
#include "DialogLook.h"
#include <array>

namespace unova
{
inline juce::String jstr(const std::string& s) { return juce::String::fromUTF8(s.c_str()); }
inline juce::File toFile(const lib::fs::path& p) { return juce::File(juce::String(juce::CharPointer_UTF8(p.u8string().c_str()))); }
inline lib::fs::path toPath(const juce::File& f) { return lib::fs::u8path(f.getFullPathName().toRawUTF8()); }

inline juce::File defaultLibraryRoot()
{
#if JUCE_LINUX
    if (const auto d = s87::productDir("UltraNova Controller"); !d.empty()) return toFile(d).getChildFile("library");   // one folder for every DAW, also Flatpak ones
    juce::File base = juce::SystemStats::getEnvironmentVariable("XDG_DATA_HOME", {}).isNotEmpty() ? juce::File(juce::SystemStats::getEnvironmentVariable("XDG_DATA_HOME", {}))
                                                                                                   : juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(".local/share");
#elif JUCE_MAC
    const juce::File lib = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory), base = lib.getChildFile("Application Support");
    const juce::File was = lib.getChildFile("Studio 87/UltraNova Controller"), now = base.getChildFile("Studio 87/UltraNova Controller");   // up to v0.8.0 the folder was one level too high
    if (was.isDirectory() && !now.exists()) { now.getParentDirectory().createDirectory(); was.moveFileTo(now); }
#else
    juce::File base = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
#endif
    return base.getChildFile("Studio 87").getChildFile("UltraNova Controller").getChildFile("library");
}

// The sound the synth is playing now, as far as we know.
struct Here { juce::String name; bool located = false; dev::Raw raw; std::array<int, 8> tweak { -1, -1, -1, -1, -1, -1, -1, -1 }; };

// The four banks of the synth as they were last read. Kept on disk (next to the library), so the names are there the next time.
struct SynthBanks
{
    std::array<lib::Bank, 4> bank; std::array<bool, 4> known {}; bool loaded = false;
    static lib::fs::path file(int b) { return toPath(defaultLibraryRoot().getSiblingFile("synth-banks")) / (std::string("Bank ") + char('A' + b) + ".syx"); }
    void load() { if (loaded) return; loaded = true; std::error_code ec; for (int b = 0; b < 4; ++b) if (lib::fs::exists(file(b), ec)) { auto l = lib::readBank(file(b)); if (l.ok && l.bank.size() == lib::kMaxBank) { bank[(size_t) b] = l.bank; known[(size_t) b] = true; } } }
    void save(int b) { std::error_code ec; lib::fs::create_directories(file(b).parent_path(), ec); lib::writeBank(file(b), bank[(size_t) b]); }
    const dev::Raw* at(int b, int s) const { return b >= 0 && b < 4 && s >= 0 && known[(size_t) b] && s < (int) bank[(size_t) b].size() ? &bank[(size_t) b][(size_t) s].raw : nullptr; }
    void put(int b, int s, const dev::Raw& r) { if (auto* k = at(b, s); k && dev::soundDiff(*k, r) != 0) { bank[(size_t) b][(size_t) s].raw = dev::forFile(r); save(b); } }
    juce::String when(int b) const { return toFile(file(b)).getLastModificationTime().formatted("%Y-%m-%d %H:%M"); }
};

class LibraryView : public juce::Component, public juce::TooltipClient, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    using Rect = juce::Rectangle<float>;
    dev::Port* port = nullptr; SynthBanks* synth = nullptr; std::function<juce::uint32()> blocksRun;
    std::function<bool()> linkBusy; bool busy() const { return reader.state == dev::Reader::State::Busy || writer.busy(); } bool storing() const { return writer.busy(); } void say(const juce::String& t) { status(t); } void grabNow() { startRead(false, 0); }
    std::function<void(const dev::Raw&, bool fromSynth)> onSound;   // the sound the synth plays now: read from it, or sent to its temporary memory
    std::function<void(int, int)> onLoad;                          // play this stored patch (bank, slot)
    Here* here = nullptr;
    std::function<void(const juce::File&)> onRootChanged;   // the plugin keeps the chosen folder in its saved state

    LibraryView(const std::map<juce::String, Rect>& geometry, const juce::File& root, std::function<juce::Font(float)> fontMaker)
        : g(geometry), font(std::move(fontMaker)), root(toPath(root))
    {
        setWantsKeyboardFocus(true);
        addAndMakeVisible(search);
        search.setTextToShowWhenEmpty("Type here to search", juce::Colour(0xff6C7385));
        search.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff0B0E16)); search.setColour(juce::TextEditor::outlineColourId, juce::Colour(0xff444444));
        search.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colour(0xff6F80AC)); search.setColour(juce::TextEditor::textColourId, juce::Colour(0xffDDDDEE));
        search.setFont(font(12.0f)); search.setMultiLine(false); search.setReturnKeyStartsNewLine(false);
        search.onTextChange = [this] { rebuildView(); repaint(); };
        if (auto r = at("search"); !r.isEmpty()) search.setBounds(r.toNearestInt());
        reload(); status("Click a bank to see it. Double-click a patch to play it on the synth. Right-click for everything else. Drop .syx files on the list.");
    }

    bool hitTest(int x, int y) override
    {
        const juce::Point<float> p((float) x, (float) y);
        for (auto* k : { "prev", "next", "grab", "reset", "newfolder", "newbank", "undo", "redo", "import", "export", "search", "tree", "table" }) if (at(k).contains(p)) return true;
        return false;
    }

    // ----- drawing -----
    void paint(juce::Graphics& gr) override
    {
        drawButton(gr, "prev", juce::String::fromUTF8("\xE2\x88\x92 Previous"), true, false); drawButton(gr, "next", "+ Next", true, false);
        drawButton(gr, "grab", juce::String::fromUTF8("\xE2\x96\xB6 Grab"), port != nullptr && !busy(), true); drawButton(gr, "reset", "To synth...", port != nullptr && !busy() && !editor.bank.empty() && deviceBank < 0, false);
        drawButton(gr, "newfolder", "New folder", true, false); drawButton(gr, "newbank", "New bank", true, false);
        drawButton(gr, "undo", "Undo", editor.hist.canUndo(), false); drawButton(gr, "redo", "Redo", editor.hist.canRedo(), false);
        drawButton(gr, "import", "Import", true, false); drawButton(gr, "export", "Export", !editor.bank.empty(), false);
        if (status_.isNotEmpty())   // message line under the tree and the list
        {
            const Rect r(at("tree").getX(), at("tree").getBottom() + 6.0f, at("table").getRight() - at("tree").getX(), 20.0f);
            gr.setColour(juce::Colour(0xffFFD100)); gr.setFont(font(12.0f)); gr.drawText(status_, r, juce::Justification::centredLeft, true);
        }
        paintTree(gr); paintTable(gr);
        if (dropHint) { gr.setColour(juce::Colour(0x556F80AC)); gr.fillRoundedRectangle(at("table"), 4.0f); gr.setColour(juce::Colours::white); gr.setFont(font(15.0f)); gr.drawText("Drop .syx files to import", at("table"), juce::Justification::centred); }
    }

    // ----- mouse and keys -----
    void mouseMove(const juce::MouseEvent& e) override { hover = e.position; repaint(); }
    void mouseExit(const juce::MouseEvent&) override { hover = { -1, -1 }; repaint(); }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        const int step = w.deltaY > 0 ? -3 : 3;
        if (at("tree").contains(e.position)) treeTop = juce::jlimit(0, juce::jmax(0, (int) items.size() - treeRows()), treeTop + step);
        else if (at("table").contains(e.position)) rowTop = juce::jlimit(0, juce::jmax(0, (int) view.size() - tableRows()), rowTop + step);
        repaint();
    }
    void mouseDown(const juce::MouseEvent& e) override
    {
        grabKeyboardFocus(); const auto p = e.position; const bool right = e.mods.isPopupMenu();
        if (!right) { for (auto* k : { "prev", "next", "grab", "reset", "newfolder", "newbank", "undo", "redo", "import", "export" }) if (at(k).contains(p)) { toolbar(k); return; } }
        if (at("tree").contains(p)) { const int i = treeItemAt(p); if (i >= 0) { if (!(right && items[(size_t) i].k == Item::Device)) selectItem(i); if (right) treeMenu(i); } else if (right) treeMenu(-1); return; }
        if (at("table").contains(p))
        {
            const int v = viewRowAt(p);
            if (v >= 0) { selRow = v; if (!right && p.x >= colX(4) && starTarget(v)) { toggleStar(v); } }
            if (right) tableMenu(v); repaint();
        }
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override { if (at("table").contains(e.position)) { const int v = viewRowAt(e.position); if (v >= 0 && e.position.x < colX(4)) loadRow(v); } }
    bool keyPressed(const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::upKey) { moveSelection(-1); loadSoon(); return true; }
        if (k == juce::KeyPress::downKey) { moveSelection(1); loadSoon(); return true; }
        if (k == juce::KeyPress::returnKey) { if (selRow >= 0) loadRow(selRow); return true; }
        if (k == juce::KeyPress::F2Key) { if (selRow >= 0) renameRow(selRow); return true; }
        if (k == juce::KeyPress::deleteKey) { if (selRow >= 0) removeRow(selRow); return true; }
        if (k == juce::KeyPress('z', juce::ModifierKeys::commandModifier, 0)) { doUndo(); return true; }
        if (k == juce::KeyPress('y', juce::ModifierKeys::commandModifier, 0) || k == juce::KeyPress('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0)) { doRedo(); return true; }
        return false;
    }
    juce::String getTooltip() override
    {
        const auto p = hover;
        if (at("grab").contains(p)) return "Reads the sound you are playing now from the UltraNova, moves the controls to match and keeps a copy under Grabbed Patches. Only reads: nothing in the synth changes.";
        if (at("reset").contains(p)) return "Stores the selected patch, or the whole open bank, in the UltraNova. It asks first and backs up what it replaces.";
        if (at("import").contains(p)) return "Brings a .syx file in: as a new bank, into the open bank, or straight into a bank of the UltraNova.";
        if (at("export").contains(p)) return "Saves the selected patch or the whole bank as a .syx file.";
        if (at("prev").contains(p) || at("next").contains(p)) return "Plays the previous or next patch of the list on the synth (ArrowUp and ArrowDown work too).";
        if (at("newfolder").contains(p)) return "Makes a folder inside the selected folder of your library.";
        if (at("newbank").contains(p)) return "Makes an empty bank (a .syx file of up to 128 patches) in the selected folder.";
        if (at("undo").contains(p) || at("redo").contains(p)) return "Undo and Redo for edits of the open bank (Ctrl+Z, Ctrl+Y). Every change is saved to the file at once.";
        if (at("search").contains(p)) return "Filters the open bank by name, category or genre.";
        if (at("tree").contains(p)) { const int i = treeItemAt(p); if (i >= 0 && items[(size_t) i].k == Item::Device) return "Click to see the 128 patches in this bank of the UltraNova. The first time they are read from the synth; after that they are there at once. No copy is made in your library. Right-click for read again, save, export and import."; if (i >= 0 && items[(size_t) i].k == Item::Header && items[(size_t) i].root) return jstr(root.u8string()) + "  (right-click: choose folder, backup, restore)"; }
        if (at("table").contains(p)) { const int v = viewRowAt(p); if (v >= 0 && p.x >= colX(4)) return "Click to mark or unmark as a favourite."; if (v >= 0) return "Double-click to play it on the synth. F2 renames. Right-click for category, genre, move, delete and export."; }
        return {};
    }

    // ----- files dropped from the desktop -----
    bool isInterestedInFileDrag(const juce::StringArray& files) override { for (auto& f : files) if (f.endsWithIgnoreCase(".syx")) return true; return false; }
    void fileDragEnter(const juce::StringArray&, int, int) override { dropHint = true; repaint(); }
    void fileDragExit(const juce::StringArray&) override { dropHint = false; repaint(); }
    void filesDropped(const juce::StringArray& files, int x, int y) override
    {
        dropHint = false; const bool overTable = at("table").contains(juce::Point<float>((float) x, (float) y)), onTable = overTable && !openFile.empty();
        if (overTable && deviceBank >= 0) { for (auto& f : files) if (f.endsWithIgnoreCase(".syx")) { fileToSynth(juce::File(f), deviceBank); break; } return; }
        for (auto& f : files) if (f.endsWithIgnoreCase(".syx")) importFile(juce::File(f), onTable);
        repaint();
    }

    // ----- used by the buttons in the menu -----
    void showWhere()   // the playing patch changed: follow it in the open bank
    {
        if (deviceBank >= 0 && here && here->located && port && port->bank() == deviceBank) for (int v = 0; v < (int) view.size(); ++v) if (view[(size_t) v] == port->program()) { selRow = v; if (v < rowTop || v >= rowTop + tableRows()) rowTop = juce::jlimit(0, juce::jmax(0, (int) view.size() - tableRows()), v - tableRows() / 2); }
        if (deviceBank >= 0 && synth && synth->known[(size_t) deviceBank]) editor.bank = synth->bank[(size_t) deviceBank]; repaint();
    }
    int shownPatches() const { return (int) view.size(); } int shownBank() const { return deviceBank; } void openSynthBank(int b) { showSynthBank(b, false); }
    void readBanks(std::vector<int> list) { if (list.empty() || busy()) return; queue.assign(list.begin() + 1, list.end()); if (synth) synth->known[(size_t) list.front()] = false; showSynthBank(list.front(), false); }
    void saveCurrent(int b, int slot) { if (port == nullptr || busy()) return; saveBank = juce::jlimit(0, 3, b); saveSlot = juce::jlimit(0, 127, slot); saving = true; startRead(false, 0); status("Reading the sound from the UltraNova..."); }
private:
    void saveDialog(const lib::Raw& raw)
    {
        auto* w = new juce::AlertWindow("Save this sound in the UltraNova", "The patch that is there now is saved first in the Backups folder on your computer.\nOn the synth, GLOBAL page 1, Protect must be Off.", juce::MessageBoxIconType::NoIcon, this); w->setLookAndFeel(&*dlook);
        w->addTextEditor("name", jstr(lib::nameOf(raw)), "Name (up to 16 characters)"); w->addComboBox("bank", { "Bank A", "Bank B", "Bank C", "Bank D" }, "Bank"); w->addComboBox("slot", {}, "Replaces");
        auto* bank = w->getComboBoxComponent("bank"); auto* slot = w->getComboBoxComponent("slot"); bank->setSelectedItemIndex(saveBank, juce::dontSendNotification);
        const auto fill = [bank, slot, s = synth](int keep) { slot->clear(juce::dontSendNotification); for (int i = 0; i < 128; ++i) { auto* k = s ? s->at(bank->getSelectedItemIndex(), i) : nullptr; slot->addItem(juce::String(i).paddedLeft('0', 3) + (k ? "  " + jstr(lib::nameOf(*k)) : juce::String()), i + 1); } slot->setSelectedId(keep + 1, juce::dontSendNotification); };
        fill(saveSlot); bank->onChange = [fill, slot] { fill(juce::jmax(0, slot->getSelectedId() - 1)); };
        w->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey)); w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        w->enterModalState(true, juce::ModalCallbackFunction::create([w, raw, keep = dlook, safe = juce::Component::SafePointer<LibraryView>(this)](int r)
        {
            const auto name = w->getTextEditorContents("name").toStdString(); const int b = w->getComboBoxComponent("bank")->getSelectedItemIndex(), s = w->getComboBoxComponent("slot")->getSelectedId() - 1; w->setLookAndFeel(nullptr);
            if (safe == nullptr) return; if (r != 1) { safe->status("Not saved."); return; } safe->saved = true; safe->beginStore({ lib::withName(raw, name) }, b, s);
        }), true);
    }
    struct Item { enum K { Header, Folder, Bank, Device } k = Header; int node = -1; juce::String text; int indent = 0; bool root = false; int deviceBank = 0; };

    Rect at(const char* k) const { auto it = g.find(k); return it == g.end() ? Rect() : it->second; }
    float rowH() const { return at("row").getHeight() > 4 ? at("row").getHeight() : 23.0f; }
    float treeRowH() const { return at("treeRow").getHeight() > 4 ? at("treeRow").getHeight() : 21.0f; }
    int tableRows() const { return juce::jmax(1, (int) ((at("table").getBottom() - at("row").getY() - 2.0f) / rowH())); }
    int treeRows() const { return juce::jmax(1, (int) ((at("tree").getBottom() - at("treeRow").getY() - 2.0f) / treeRowH())); }
    // column x positions, from the mockup grid: 44px, 1fr, 110px, 110px, 28px with 8px gaps inside 8px padding
    float colX(int c) const
    {
        const float x0 = at("table").getX() + 9.0f, inner = at("table").getWidth() - 18.0f, nameW = inner - 44 - 110 - 110 - 28 - 32;
        const float xs[5] = { x0, x0 + 52, x0 + 52 + nameW + 8, x0 + 52 + nameW + 8 + 118, x0 + 52 + nameW + 8 + 236 };
        return xs[juce::jlimit(0, 4, c)];
    }
    float colW(int c) const { const float inner = at("table").getWidth() - 18.0f, nameW = inner - 44 - 110 - 110 - 28 - 32; const float w[5] = { 44, nameW, 110, 110, 28 }; return w[juce::jlimit(0, 4, c)]; }

    void drawButton(juce::Graphics& gr, const char* k, const juce::String& text, bool enabled, bool green)
    {
        const auto r = at(k); if (r.isEmpty()) return; const bool over = enabled && r.contains(hover);
        juce::ColourGradient grad = green ? juce::ColourGradient(juce::Colour(0xff3FA45E), r.getX(), r.getY(), juce::Colour(0xff22663A), r.getX(), r.getBottom(), false)
                                          : juce::ColourGradient(juce::Colour(over ? 0xff20242C : 0xff15171C), r.getX(), r.getY(), juce::Colour(over ? 0xff20242C : 0xff15171C), r.getX(), r.getBottom(), false);
        gr.setGradientFill(grad); gr.fillRoundedRectangle(r, 4.0f); gr.setColour(juce::Colour(0xff444444)); gr.drawRoundedRectangle(r.reduced(0.5f), 4.0f, 1.0f);
        gr.setColour(juce::Colour(0xffEEEEEE).withAlpha(enabled ? 1.0f : 0.38f)); gr.setFont(font(11.0f)); gr.drawText(text, r, juce::Justification::centred, false);
    }
    static void folderIcon(juce::Graphics& gr, float x, float y, juce::Colour c) { gr.setColour(c); gr.fillRoundedRectangle(x, y + 2, 11, 8, 1.5f); gr.fillRoundedRectangle(x, y, 5, 4, 1.0f); }
    static void bankIcon(juce::Graphics& gr, float x, float y, juce::Colour c) { gr.setColour(c); for (int i = 0; i < 3; ++i) gr.fillRect(x, y + 1.0f + 3.0f * (float) i, 11.0f, 2.0f); }

    void paintTree(juce::Graphics& gr)
    {
        const auto t = at("tree"); if (t.isEmpty()) return; gr.saveState(); gr.reduceClipRegion(t.reduced(1).toNearestInt());
        float y = at("treeRow").getY(); const float h = treeRowH();
        for (int i = treeTop; i < (int) items.size() && y < t.getBottom(); ++i, y += h)
        {
            const auto& it = items[(size_t) i]; const Rect row(t.getX() + 5, y, t.getWidth() - 10, h);
            if (i == selItem) { gr.setColour(juce::Colour(0xff2E4D80)); gr.fillRect(row); }
            else if (it.k != Item::Header && row.contains(hover)) { gr.setColour(juce::Colour(0xff161B2A)); gr.fillRect(row); }
            const bool head = it.k == Item::Header, dim = it.k == Item::Device && port == nullptr;
            const auto col = head ? juce::Colours::white : dim ? juce::Colour(0xff6C7385) : juce::Colour(0xffAEB5C2);
            const float x = row.getX() + 6.0f + (float) it.indent;
            if (it.k == Item::Folder) folderIcon(gr, x, y + 5, col.withAlpha(0.8f)); else if (it.k == Item::Bank) bankIcon(gr, x, y + 5, col.withAlpha(0.8f));
            gr.setColour(col); gr.setFont(font(12.0f));
            gr.drawText(it.text, juce::Rectangle<float>(x + (it.k == Item::Folder || it.k == Item::Bank ? 16.0f : 0.0f), y, row.getRight() - x - 18.0f, h), juce::Justification::centredLeft, true);
        }
        gr.restoreState();
    }

    void paintTable(juce::Graphics& gr)
    {
        const auto t = at("table"); if (t.isEmpty()) return; gr.saveState(); gr.reduceClipRegion(t.reduced(1).toNearestInt());
        if ((openFile.empty() && deviceBank < 0) || editor.bank.empty() || view.empty())
        {
            gr.setColour(juce::Colour(0xff8C93A3)); gr.setFont(font(13.0f));
            const juce::String msg = deviceBank >= 0 && editor.bank.empty() ? (reader.state == dev::Reader::State::Failed ? juce::String("Could not read this bank. Click it to try again.") : "Reading bank " + letter(deviceBank) + " from the UltraNova...") : openFile.empty() && deviceBank < 0 ? "Pick a bank on the left, or drop .syx files here to import them."
                                   : editor.bank.empty() ? "This bank is empty. Drop .syx files here, or right-click to import."
                                                         : "No patch matches the search.";
            gr.drawFittedText(msg, t.reduced(40).toNearestInt(), juce::Justification::centred, 3);
            gr.restoreState(); return;
        }
        float y = at("row").getY(); const float h = rowH();
        for (int v = rowTop; v < (int) view.size() && y < t.getBottom(); ++v, y += h)
        {
            const size_t bi = (size_t) view[(size_t) v]; const auto& e = editor.bank[bi]; const Rect row(t.getX() + 1, y, t.getWidth() - 2, h);
            gr.setColour(v == selRow ? juce::Colour(0xff2E4D80) : juce::Colour((v & 1) ? 0xff0E1220 : 0xff121729)); gr.fillRect(row);
            gr.setColour(juce::Colour(0xff1E2333)); gr.fillRect(row.getX(), row.getBottom() - 1.0f, row.getWidth(), 1.0f);
            gr.setFont(font(12.0f));
            gr.setColour(juce::Colour(0xff8C93A3)); gr.drawText(juce::String((int) bi).paddedLeft('0', 3), Rect(colX(0), y, colW(0), h), juce::Justification::centredLeft, false);
            if (deviceBank >= 0 && here && here->located && port && port->bank() == deviceBank && port->program() == (int) bi) { juce::Path t; t.addTriangle(colX(1) - 17, y + h * 0.5f - 5, colX(1) - 17, y + h * 0.5f + 5, colX(1) - 9, y + h * 0.5f); gr.setColour(juce::Colour(0xff02EBBA)); gr.fillPath(t); }   // the patch that plays now
            gr.setColour(juce::Colour(0xffE8EAF0)); gr.drawText(jstr(lib::nameOf(e.raw)), Rect(colX(1), y, colW(1), h), juce::Justification::centredLeft, true);
            gr.setColour(juce::Colour(0xffAEB5C2));
            gr.drawText(jstr(e.meta.category), Rect(colX(2), y, colW(2), h), juce::Justification::centredLeft, true);
            gr.drawText(jstr(e.meta.genre), Rect(colX(3), y, colW(3), h), juce::Justification::centredLeft, true);
            juce::Path star; star.addStar({ colX(4) + 8.0f, y + h * 0.5f }, 5, 3.2f, 7.0f);
            if (e.meta.star) { gr.setColour(juce::Colour(0xffF2D36E)); gr.fillPath(star); } else { gr.setColour(juce::Colour(0xff3A4156)); gr.strokePath(star, juce::PathStrokeType(1.0f)); }
        }
        gr.restoreState();
    }

    // ----- model -----
    void status(const juce::String& s) { status_ = s; repaint(); }

    void reload()
    {
        std::error_code ec; lib::fs::create_directories(root / "My Patches", ec); lib::fs::create_directories(root / "Grabbed Patches", ec);
        nodes.clear(); lib::scan(root, 0, nodes);
        items.clear(); Item d; d.k = Item::Header; d.text = "On my UltraNova"; items.push_back(d);
        int nb = 0; for (const char* b : { "Bank A", "Bank B", "Bank C", "Bank D" }) { Item it; it.k = Item::Device; it.text = b; it.indent = 12; it.deviceBank = nb++; items.push_back(it); }
        const int home = (int) items.size(); Item h; h.k = Item::Header; h.text = "On my computer"; h.root = true; items.push_back(h);
        for (size_t i = 0; i < nodes.size(); ++i) { Item it; it.k = nodes[i].isBank ? Item::Bank : Item::Folder; it.node = (int) i; it.text = jstr(nodes[i].name); it.indent = 12 + 14 * nodes[i].depth; items.push_back(it); }
        // keep the selection on the same path when the tree is rebuilt
        selItem = -1; if (!selPath.empty()) for (size_t i = 0; i < items.size(); ++i) if (items[i].node >= 0 && nodes[(size_t) items[i].node].path == selPath) selItem = (int) i;
        if (deviceBank >= 0) for (size_t i = 0; i < items.size(); ++i) if (items[i].k == Item::Device && items[i].deviceBank == deviceBank) selItem = (int) i;
        if (selItem < 0 && selPath.empty()) selItem = home;
        if (selItem < 0) { selPath.clear(); selItem = home; openFile.clear(); editor = {}; rebuildView(); }
        treeTop = juce::jlimit(0, juce::jmax(0, (int) items.size() - treeRows()), treeTop);
        repaint();
    }
    int treeItemAt(juce::Point<float> p) const
    {
        const float y0 = at("treeRow").getY(); if (p.y < y0) return -1; const int i = treeTop + (int) ((p.y - y0) / treeRowH()); return i >= 0 && i < (int) items.size() ? i : -1;
    }
    int viewRowAt(juce::Point<float> p) const
    {
        const float y0 = at("row").getY(); if (p.y < y0) return -1; const int v = rowTop + (int) ((p.y - y0) / rowH()); return v >= 0 && v < (int) view.size() ? v : -1;
    }
    bool starTarget(int v) const { return v >= 0 && v < (int) view.size(); }

    void selectItem(int i)
    {
        const auto& it = items[(size_t) i]; if (it.k == Item::Header && !it.root) return;   // the "On my UltraNova" title is not a place
        if (it.k == Item::Device) { showSynthBank(it.deviceBank, false); return; }
        deviceBank = -1; selItem = i; selPath.clear(); openFile.clear(); editor = {}; selRow = -1; rowTop = 0;
        if (it.node >= 0) { selPath = nodes[(size_t) it.node].path; if (nodes[(size_t) it.node].isBank) openBank(selPath); }
        rebuildView(); repaint();
    }
    void openBank(const lib::fs::path& f)
    {
        auto l = lib::readBank(f);
        if (!l.ok) { status("Could not read " + jstr(f.filename().u8string())); return; }
        openFile = f; editor = {}; editor.bank = l.bank; selRow = l.bank.empty() ? -1 : 0;
        juce::String s = jstr(f.stem().u8string()) + ": " + juce::String((int) l.bank.size()) + " patches";
        if (l.info.rejected > 0) s += ", " + juce::String(l.info.rejected) + " skipped" + (l.info.reasons.empty() ? juce::String() : " (" + jstr(l.info.reasons.front()) + ")");
        status(s);
    }
    void rebuildView()
    {
        view.clear(); const auto q = search.getText().toLowerCase().trim();
        for (size_t i = 0; i < editor.bank.size(); ++i)
        {
            const auto& e = editor.bank[i];
            if (q.isNotEmpty() && !(jstr(lib::nameOf(e.raw)).toLowerCase().contains(q) || jstr(e.meta.category).toLowerCase().contains(q) || jstr(e.meta.genre).toLowerCase().contains(q))) continue;
            view.push_back((int) i);
        }
        if (selRow >= (int) view.size()) selRow = (int) view.size() - 1;
        rowTop = juce::jlimit(0, juce::jmax(0, (int) view.size() - tableRows()), rowTop);
    }
    void edited(const juce::String& msg)
    {
        if (!openFile.empty() && !lib::writeBank(openFile, editor.bank)) { status("Could not save " + jstr(openFile.filename().u8string()) + ". Is the folder writable?"); }
        else status(msg);
        rebuildView(); repaint();
    }
    int bankIndex(int v) const { return v >= 0 && v < (int) view.size() ? view[(size_t) v] : -1; }
    void moveSelection(int d)
    {
        if (view.empty()) return; const int base = selRow < 0 ? (d > 0 ? -1 : (int) view.size()) : selRow; selRow = juce::jlimit(0, (int) view.size() - 1, base + d);
        if (selRow < rowTop) rowTop = selRow; if (selRow >= rowTop + tableRows()) rowTop = selRow - tableRows() + 1; repaint();
    }
    void toggleStar(int v)
    {
        if (readOnly()) return;
        const int bi = bankIndex(v); if (bi < 0) return; auto m = editor.bank[(size_t) bi].meta; m.star = !m.star;
        if (editor.setMeta((size_t) bi, m)) edited(m.star ? "Marked as a favourite" : "Favourite removed");
    }
    void renameRow(int v)
    {
        if (readOnly()) return;
        const int bi = bankIndex(v); if (bi < 0) return; auto safe = juce::Component::SafePointer<LibraryView>(this);
        prompt("Rename patch", "Up to 16 characters (letters, digits and symbols; no accents).", jstr(lib::nameOf(editor.bank[(size_t) bi].raw)), [safe, bi](const juce::String& s)
        { if (safe && bi < (int) safe->editor.bank.size() && safe->editor.rename((size_t) bi, s.toStdString())) safe->edited("Renamed"); });
    }
    void removeRow(int v)
    {
        if (readOnly()) return;
        const int bi = bankIndex(v); if (bi < 0) return; if (editor.remove((size_t) bi)) { edited("Patch removed from the bank (Undo brings it back)"); selRow = juce::jmin(selRow, (int) view.size() - 1); }
    }
    void setMetaField(int v, bool category, const juce::String& val)
    {
        if (readOnly()) return;
        const int bi = bankIndex(v); if (bi < 0) return; auto m = editor.bank[(size_t) bi].meta; (category ? m.category : m.genre) = val.toStdString();
        if (editor.setMeta((size_t) bi, m)) edited(category ? "Category set" : "Genre set");
    }
    bool readOnly() { if (deviceBank < 0) return false; status("This is the live view of the synth. Save the bank to your computer to edit it (right-click the bank)."); return true; }
    void doUndo() { if (editor.undo()) edited("Undone"); }
    void doRedo() { if (editor.redo()) edited("Redone"); }

    // ----- playing a patch of the list -----
    void loadRow(int v)
    {
        const int bi = bankIndex(v); if (bi < 0 || port == nullptr) return; if (busy()) { status("Still busy with the UltraNova. Wait for it to finish."); return; }
        if (deviceBank >= 0) { if (onLoad) onLoad(deviceBank, bi); status("Playing " + letter(deviceBank) + " " + juce::String(bi).paddedLeft('0', 3) + " \"" + jstr(lib::nameOf(editor.bank[(size_t) bi].raw)) + "\" on the UltraNova."); return; }
        audition(v);
    }
    void loadSoon() { const int n = ++loadCount; juce::Timer::callAfterDelay(180, [safe = juce::Component::SafePointer<LibraryView>(this), n] { if (safe && safe->loadCount == n) safe->loadRow(safe->selRow); }); }   // holding an arrow key loads only the last one
    void toolbar(const juce::String& k)
    {
        if (k == "prev") { moveSelection(-1); loadSoon(); } else if (k == "next") { moveSelection(1); loadSoon(); }
        else if (k == "newfolder") newFolder(); else if (k == "newbank") newBank();
        else if (k == "undo") doUndo(); else if (k == "redo") doRedo();
        else if (k == "grab") startRead(false, 0);
        else if (k == "reset") toSynthMenu(); else if (k == "import") importMenu(); else if (k == "export") exportMenu();
    }

    // ----- the synth -----
    static long long nowMs() { return (long long) juce::Time::getMillisecondCounterHiRes(); }
    void startRead(bool whole, int bank)
    {
        if (port == nullptr) return;
        if (busy()) { status("Still busy with the UltraNova. Wait for it to finish."); return; }
        if (linkBusy && linkBusy()) { juce::Timer::callAfterDelay(200, [safe = juce::Component::SafePointer<LibraryView>(this), whole, bank] { if (safe) safe->startRead(whole, bank); }); return; }
        blocksAtStart = blocksRun ? blocksRun() : 0;
        if (whole) reader.startBank(bank, nowMs(), *port); else reader.startCurrent(nowMs(), *port);
        status(whole ? "Reading bank " + juce::String::charToString((juce::juce_wchar) ('A' + bank)) + " from the UltraNova..." : juce::String("Asking the UltraNova for its current sound...")); startTimer(15);
    }
    void timerCallback() override
    {
        if (port == nullptr) { stopTimer(); return; }
        if (writer.busy()) { tickWriter(); return; }
        const int before = reader.index; reader.tick(nowMs(), *port); using S = dev::Reader::State;
        if (reader.state == S::Busy) { if (reader.index != before) status("Reading bank " + juce::String::charToString((juce::juce_wchar) ('A' + reader.bank)) + ": " + juce::String(reader.index) + " of 128"); if (reader.wholeBank && reader.index != before) showSoFar(); return; }
        stopTimer(); writeLog(); const bool failed = reader.state == S::Failed; if (failed) { if (reader.wholeBank && deviceBank == reader.bank) { editor = {}; rebuildView(); } queue.clear(); if (saving) saving = false; }
        if (reader.state == S::Failed)
        {
            if (blocksRun && blocksRun() == blocksAtStart) { status("No audio is running, so no MIDI moves. Choose an audio output in the app's audio settings (or press play in the DAW)."); return; }
            if (!reader.oddReply.empty()) { status("The synth answered with something unexpected (" + juce::String((int) reader.oddReply.size()) + " bytes). Saved in device-log.txt in the library folder."); return; }
            const juce::String got = reader.patches.empty() ? juce::String() : " after " + juce::String((int) reader.patches.size()) + " patches (those are not saved)";
            status("No answer from the UltraNova" + got + ". Check that both MIDI input and output are set to it, and close the Novation apps."); return;
        }
        lib::Bank b; for (auto& r : reader.patches) b.push_back({ r, {} }); std::error_code ec; lib::fs::path file;
        if (reader.wholeBank) { if (synth) { synth->bank[(size_t) reader.bank] = b; synth->known[(size_t) reader.bank] = true; synth->save(reader.bank); } if (deviceBank == reader.bank) { const int row = selRow, top = rowTop; showSynthBank(reader.bank, true); if (row >= 0 && row < (int) view.size()) { selRow = row; rowTop = top; } } if (deviceBank == reader.bank || afterRead.isNotEmpty()) status(afterRead.isNotEmpty() ? afterRead : "Bank " + letter(reader.bank) + " of the UltraNova. Right-click a patch or the bank for more."); afterRead.clear(); if (!queue.empty()) { const auto rest = queue; juce::Timer::callAfterDelay(50, [safe = juce::Component::SafePointer<LibraryView>(this), rest] { if (safe) { safe->queue.clear(); safe->readNext(rest); } }); } return; }
        {
            if (onSound) onSound(reader.patches.front(), true); if (saving) { saving = false; saveDialog(reader.patches.front()); return; } const auto dir = root / "Grabbed Patches"; lib::fs::create_directories(dir, ec); file = dir / "Grabbed.syx";
            for (int i = 2; ; ++i) { auto l = lib::readBank(file); if (!l.ok) break; if (l.bank.size() < lib::kMaxBank && l.info.rejected == 0) { l.bank.push_back(b.front()); b = l.bank; break; } file = dir / ("Grabbed " + std::to_string(i) + ".syx"); }
        }
        const bool ok = lib::writeBank(file, b) && lib::readBank(file).bank.size() == b.size(); search.setText({}, false); reload(); if (ok) selectByPath(file);
        if (!view.empty()) { selRow = (int) view.size() - 1; rowTop = juce::jmax(0, selRow - tableRows() + 1); }
        const auto name = jstr(lib::nameOf(reader.patches.back()));
        if (!ok) status("Read from the synth, but the file could not be written. Is the library folder writable?");
        else status("Grabbed \"" + name + "\" and set the controls.");
    }
    // The last exchange as plain text, to check what a real synth answers. Stays on this computer; holds a request and one patch, no serial number.
    void writeLog()
    {
        std::string s = "UltraNova Controller, last exchange with the synth\nresult: " + std::string(reader.state == dev::Reader::State::Done ? "ok" : "failed") + "\npatches read: " + std::to_string(reader.patches.size())
                      + "\nasked: " + dev::hex(reader.lastRequest) + "\nlast patch: " + (reader.patches.empty() ? std::string("none") : dev::hex(reader.patches.back())) + "\nunexpected answer: " + (reader.oddReply.empty() ? std::string("none") : dev::hex(reader.oddReply)) + "\n";
        lib::writeFileAtomic(root / "device-log.txt", s.data(), s.size());
    }
    // ----- live view of a bank in the synth -----
    static juce::String letter(int b) { return juce::String::charToString((juce::juce_wchar) ('A' + b)); }
    void showSynthBank(int b, bool haveIt)
    {
        if (port == nullptr) { status("No connection to a synth."); return; }
        const bool have = synth && synth->known[(size_t) b], reading = reader.state == dev::Reader::State::Busy && reader.wholeBank;
        if (busy() && !haveIt && !have && !reading) { status("Still busy with the UltraNova. Wait for it to finish."); return; }
        deviceBank = b; selPath.clear(); openFile.clear(); editor = {}; selRow = -1; rowTop = 0; for (size_t i = 0; i < items.size(); ++i) if (items[i].k == Item::Device && items[i].deviceBank == b) selItem = (int) i;
        if (synth && synth->known[(size_t) b]) { editor.bank = synth->bank[(size_t) b]; selRow = editor.bank.empty() ? -1 : 0; status("Bank " + letter(b) + " of the UltraNova, as read " + synth->when(b) + ". Double-click a patch to play it. Right-click the bank to read it again."); }
        else if (reading) { if (reader.bank != b && std::find(queue.begin(), queue.end(), b) == queue.end()) queue.push_back(b); if (reader.bank == b) showSoFar(); status("Reading bank " + letter(reader.bank) + (reader.bank == b ? juce::String("...") : ". Bank " + letter(b) + " is next.")); }
        else if (!haveIt) startRead(true, b);
        rebuildView(); repaint();
    }
    void showSoFar() { if (deviceBank != reader.bank) return; for (size_t i = editor.bank.size(); i < reader.patches.size(); ++i) editor.bank.push_back({ reader.patches[i], {} }); rebuildView(); repaint(); }
    void readNext(std::vector<int> rest) { if (rest.empty() || busy()) return; const int b = rest.front(); queue.assign(rest.begin() + 1, rest.end()); if (synth) synth->known[(size_t) b] = false; if (deviceBank == b) editor = {}; startRead(true, b); }
    juce::String saveCopy(const lib::Bank& b, const char* folder, const juce::String& name)   // returns the new bank's name, empty when it could not be written and read back
    {
        std::error_code ec; const auto dir = root / folder; lib::fs::create_directories(dir, ec); const auto file = lib::uniquePath(dir, lib::safeFileName(name.toStdString()), ".syx");
        return lib::writeBank(file, b) && lib::readBank(file).bank.size() == b.size() ? jstr(file.stem().u8string()) : juce::String();
    }
    void saveSynthBank(int b)
    {
        if (!synth || !synth->known[(size_t) b]) { status("Click the bank first, so it is read from the synth."); return; }
        const auto n = saveCopy(synth->bank[(size_t) b], "My Patches", "UltraNova Bank " + letter(b) + " " + juce::Time::getCurrentTime().formatted("%Y-%m-%d")); reload(); status(n.isEmpty() ? "Could not write the file. Is the library folder writable?" : "Saved as " + n + " in My Patches.");
    }
    // ----- storing in the synth -----
    void store(std::vector<lib::Raw> list, int b, int slot, const juce::String& what)
    {
        if (port == nullptr || list.empty()) return; if (busy()) { status("Still busy with the UltraNova. Wait for it to finish."); return; }
        if (slot + (int) list.size() > 128) list.resize((size_t) (128 - slot));
        const int n = (int) list.size(); const auto range = n == 1 ? "slot " + juce::String(slot).paddedLeft('0', 3) : "slots " + juce::String(slot).paddedLeft('0', 3) + " to " + juce::String(slot + n - 1).paddedLeft('0', 3);
        auto safe = juce::Component::SafePointer<LibraryView>(this);
        confirm("Store in the UltraNova", what + " will replace bank " + letter(b) + ", " + range + ", in the synth.\n\nThe patches there now are saved first in the Backups folder.\nOn the synth, GLOBAL page 1, Protect must be Off.", "Back up and store", [safe, list, b, slot]
        { if (safe) safe->beginStore(list, b, slot); });
    }
    void tickWriter()
    {
        using W = dev::Writer::State; writer.tick(nowMs(), *port); const int n = (int) writer.patches.size();
        if (writer.state == W::Reading) { const auto t = "Backing up bank " + letter(writer.bank) + ": " + juce::String(writer.read()) + " of " + juce::String(n); if (t != status_) status(t); return; }
        if (writer.state == W::WaitForBackup)
        {
            lib::Bank old; for (auto& r : writer.old) old.push_back({ r, {} });
            backupName = saveCopy(old, "Backups", "Bank " + letter(writer.bank) + (n == 128 ? juce::String() : " from " + juce::String(writer.first).paddedLeft('0', 3)) + " before " + juce::Time::getCurrentTime().formatted("%Y-%m-%d %H.%M.%S"));
            writer.allow(backupName.isNotEmpty()); if (backupName.isNotEmpty()) return;
        }
        if (writer.state == W::Writing) { const auto t = "Storing in bank " + letter(writer.bank) + ": " + juce::String(writer.written) + " of " + juce::String(n) + ". Leave the synth on."; if (t != status_) status(t); return; }
        stopTimer(); writeStoreLog(); const int b = writer.bank;
        const bool one = writer.state == W::Done && n == 1 && synth && synth->known[(size_t) b]; if (one) synth->put(b, writer.first, writer.patches.front()); else if (synth) synth->known[(size_t) b] = false;
        reload(); if (one && (deviceBank == b || saved)) { showSynthBank(b, true); selRow = writer.first; }
        if (writer.state == W::Done) { if (deviceBank == b && !one) startRead(true, b); afterRead = "Stored and checked " + juce::String(n) + (n == 1 ? " patch" : " patches") + " in bank " + letter(b) + ". The old ones are in Backups, " + backupName + "."; status(afterRead); if (deviceBank != b || one) afterRead.clear(); if (one && onLoad && saved) onLoad(b, writer.first); saved = false; return; }
        if (blocksRun && blocksRun() == blocksAtStart) status("No audio is running, so no MIDI moves. Nothing was stored.");
        else if (backupName.isEmpty()) status(writer.old.empty() ? "The UltraNova did not answer, so nothing was stored." : "The backup could not be written, so nothing was stored.");
        else { storeFailed();
        status("Stopped at slot " + juce::String(writer.first + writer.written).paddedLeft('0', 3) + ": the synth did not keep the patch. Set Protect to Off (GLOBAL button, page 1) and try again. " + juce::String(writer.written) + " stored; the old ones are in Backups."); }
        backupName.clear();
    }
    void keepCopy(const std::vector<lib::Raw>& list, const juce::String& name)   // an imported bank also stays on the computer, once
    {
        lib::Bank b; for (auto& r : list) { if (b.size() >= lib::kMaxBank) break; b.push_back({ r, {} }); }
        std::error_code ec; if (lib::fs::exists(root / "My Patches" / lib::fs::u8path(lib::safeFileName(name.toStdString()) + ".syx"), ec)) return; saveCopy(b, "My Patches", name); reload();
    }
    void storeFailed()
    {
        auto safe = juce::Component::SafePointer<LibraryView>(this); const auto list = writer.patches; const int b = writer.bank, slot = writer.first, done = writer.written;
        confirm("The UltraNova did not store it", juce::String(done == 0 ? "Nothing changed in the synth." : juce::String(done) + " patches were stored before it stopped.") + "\n\nThe usual cause is Memory Protect. On the synth itself:\n1. Press the GLOBAL button.\n2. On page 1, turn the first knob until Protect says Off.\n3. Press Try again.\n\nYour patches stay in My Patches on this computer.", "Try again",
            [safe, list, b, slot] { if (safe) safe->beginStore(list, b, slot); });
    }
    void beginStore(const std::vector<lib::Raw>& list, int b, int slot)
    {
        if (port == nullptr || busy()) return;
        if (linkBusy && linkBusy()) { status("The synth is answering another request. Try again."); return; }
        blocksAtStart = blocksRun ? blocksRun() : 0; writer.start(b, slot, list, nowMs(), *port); status("Backing up bank " + letter(b) + "..."); startTimer(15);
    }
    void writeStoreLog()
    {
        const bool ok = writer.state == dev::Writer::State::Done; 
        std::string s = "UltraNova Controller, last store\nresult: " + std::string(ok ? "ok" : "failed") + "\nbank: " + std::string(1, char('A' + writer.bank)) + "\nfirst slot: " + std::to_string(writer.first) + "\nstored: " + std::to_string(writer.written) + " of " + std::to_string(writer.patches.size()) + "\nvalues tidied by the synth in: " + std::to_string(writer.adjusted)
                      + "\nheader: " + (writer.synthHeader ? "synth" : "file") + "\nstatus reply: " + dev::hex(writer.status) + (ok ? "" : "\nsent: " + dev::hex(writer.lastSent) + "\nread back: " + dev::hex(writer.oddReply)) + "\n";
        lib::writeFileAtomic(root / "store-log.txt", s.data(), s.size());
    }
    std::vector<lib::Raw> openPatches() const { std::vector<lib::Raw> v; for (auto& e : editor.bank) v.push_back(e.raw); return v; }
    void storeOne(int v, int b)
    {
        const int bi = bankIndex(v); if (bi < 0) return; const auto raw = editor.bank[(size_t) bi].raw; auto safe = juce::Component::SafePointer<LibraryView>(this);
        prompt("Store in bank " + letter(b), "Slot in bank " + letter(b) + " (0 to 127):", juce::String(bi), [safe, raw, b](const juce::String& t)
        { if (!safe) return; const auto d = t.trim(); const int slot = d.getIntValue(); if (d.isEmpty() || !d.containsOnly("0123456789") || slot > 127) { safe->status("The slot must be a number from 0 to 127. Nothing was stored."); return; } safe->store({ raw }, b, slot, "\"" + jstr(lib::nameOf(raw)) + "\""); });
    }
    void fileToSynth(const juce::File& f, int b)
    {
        juce::MemoryBlock mb; if (!f.loadFileAsData(mb)) { status("Could not read " + f.getFileName()); return; }
        auto imp = lib::importSysex(static_cast<const uint8_t*>(mb.getData()), mb.getSize()); if (imp.patches.empty()) { status("No UltraNova patches found in " + f.getFileName()); return; }
        if (imp.patches.size() == 1)
        {
            auto safe = juce::Component::SafePointer<LibraryView>(this); const auto raw = imp.patches.front(); const int here = deviceBank == b ? juce::jmax(0, bankIndex(selRow)) : 0;
            prompt("Store in bank " + letter(b), "\"" + jstr(lib::nameOf(raw)) + "\" goes to slot (0 to 127):", juce::String(here), [safe, raw, b](const juce::String& t) { if (safe && t.trim().isNotEmpty() && t.trim().containsOnly("0123456789") && t.getIntValue() < 128) safe->store({ raw }, b, t.getIntValue(), "\"" + jstr(lib::nameOf(raw)) + "\""); });
            return;
        }
        keepCopy(imp.patches, f.getFileNameWithoutExtension());
        store(imp.patches, b, 0, f.getFileName() + " (" + juce::String((int) juce::jmin((size_t) 128, imp.patches.size())) + " patches)");
    }
    void chooseFile(std::function<void(const juce::File&)> then)
    {
        auto safe = juce::Component::SafePointer<LibraryView>(this); chooser = std::make_unique<juce::FileChooser>("Import a .syx file", juce::File(), "*.syx");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe, then](const juce::FileChooser& fc) { if (safe && fc.getResult().existsAsFile()) then(fc.getResult()); });
    }
    juce::PopupMenu bankMenu(int base) const { juce::PopupMenu m; for (int i = 0; i < 4; ++i) m.addItem(base + i, "Bank " + letter(i), port != nullptr && !busy()); return m; }
    void show(juce::PopupMenu& m, const char* under, std::function<void(int)> then)
    { m.setLookAndFeel(&getLookAndFeel()); auto o = juce::PopupMenu::Options(); if (under) o = o.withTargetComponent(this).withTargetScreenArea(localAreaToGlobal(at(under).toNearestInt())); auto safe = juce::Component::SafePointer<LibraryView>(this); m.showMenuAsync(o, [safe, then](int r) { if (safe && r > 0) then(r); }); }
    void importMenu()
    {
        juce::PopupMenu m; m.addItem(1, "As a new bank on my computer..."); m.addItem(2, "Into the open bank...", !openFile.empty()); m.addSubMenu("Into the UltraNova", bankMenu(10), port != nullptr);
        show(m, "import", [this](int r) { chooseFile([this, r](const juce::File& f) { if (r >= 10) fileToSynth(f, r - 10); else importFile(f, r == 2); }); });
    }
    void exportMenu()
    {
        if (editor.bank.empty()) { status("Open a bank first."); return; } const int v = selRow, bi = bankIndex(v);
        juce::PopupMenu m; m.addItem(1, bi >= 0 ? "Selected patch: " + jstr(lib::nameOf(editor.bank[(size_t) bi].raw)) : juce::String("Selected patch"), bi >= 0); m.addItem(2, "The whole bank (" + juce::String((int) editor.bank.size()) + " patches)");
        show(m, "export", [this, v](int r) { tableCommand(r == 1 ? 6 : 8, v); });
    }
    void toSynthMenu()
    {
        if (editor.bank.empty() || deviceBank >= 0) { status(deviceBank >= 0 ? "This bank is already in the synth. Open one of your own banks first, or use Import." : "Open a bank on your computer first."); return; }
        const int v = selRow, bi = bankIndex(v); juce::PopupMenu m; if (bi >= 0) m.addSubMenu("Store \"" + jstr(lib::nameOf(editor.bank[(size_t) bi].raw)) + "\" in", bankMenu(10)); m.addSubMenu("Store the whole bank (" + juce::String((int) editor.bank.size()) + ") in", bankMenu(20));
        show(m, "reset", [this, v](int r) { if (r >= 20) store(openPatches(), r - 20, 0, "\"" + jstr(openFile.stem().u8string()) + "\""); else storeOne(v, r - 10); });
    }
    void audition(int v)
    {
        const int bi = bankIndex(v); if (bi < 0 || port == nullptr) return; const auto& raw = editor.bank[(size_t) bi].raw;
        if (!port->sendSysex(dev::forEditBuffer(raw))) { status("The last message is still waiting to go out. Try again."); return; }
        if (onSound) onSound(raw, false); status("Playing \"" + jstr(lib::nameOf(raw)) + "\" on the UltraNova. It is not stored there: use Save or To synth to keep it.");
    }

    lib::fs::path targetFolder() const
    {
        if (selItem >= 0 && items[(size_t) selItem].node >= 0) { const auto& n = nodes[(size_t) items[(size_t) selItem].node]; return n.isBank ? n.path.parent_path() : n.path; }
        return root;
    }
    void newFolder()
    {
        auto safe = juce::Component::SafePointer<LibraryView>(this); const auto dir = targetFolder();
        prompt("New folder", "Name of the new folder:", "New folder", [safe, dir](const juce::String& s)
        { if (!safe) return; std::error_code ec; const auto p = lib::uniquePath(dir, lib::safeFileName(s.toStdString()), ""); lib::fs::create_directories(p, ec); safe->selPath = p; safe->reload(); safe->selectByPath(p); safe->status(ec ? "Could not create the folder" : "Folder created"); });
    }
    void newBank()
    {
        auto safe = juce::Component::SafePointer<LibraryView>(this); const auto dir = targetFolder();
        prompt("New bank", "Name of the new bank (a .syx file):", "New bank", [safe, dir](const juce::String& s)
        { if (!safe) return; const auto p = lib::uniquePath(dir, lib::safeFileName(s.toStdString()), ".syx"); const bool ok = lib::writeBank(p, {}); safe->reload(); if (ok) safe->selectByPath(p); safe->status(ok ? "Bank created" : "Could not create the bank"); });
    }
    void selectByPath(const lib::fs::path& p) { for (size_t i = 0; i < items.size(); ++i) if (items[i].node >= 0 && nodes[(size_t) items[i].node].path == p) { selectItem((int) i); return; } }

    // Reads a .syx file from anywhere. Into the open bank (dropped on the list) or as a new bank in the selected folder.
    void importFile(const juce::File& f, bool intoOpenBank)
    {
        juce::MemoryBlock mb; if (!f.loadFileAsData(mb)) { status("Could not read " + f.getFileName()); return; }
        auto imp = lib::importSysex(static_cast<const uint8_t*>(mb.getData()), mb.getSize());
        const juce::String skipped = imp.rejected ? ", " + juce::String(imp.rejected) + " skipped" + (imp.reasons.empty() ? juce::String() : " (" + jstr(imp.reasons.front()) + ")") : juce::String();
        if (imp.patches.empty()) { status("No UltraNova patches found in " + f.getFileName() + skipped); return; }
        if (intoOpenBank && !openFile.empty()) { const bool ok = editor.append(imp.patches); edited(ok ? "Added " + juce::String((int) imp.patches.size()) + " patches" + skipped : "The bank is full (128 patches)"); return; }
        const auto p = lib::uniquePath(targetFolder(), lib::safeFileName(f.getFileNameWithoutExtension().toStdString()), ".syx");
        lib::Bank b; for (auto& r : imp.patches) { if (b.size() >= lib::kMaxBank) break; b.push_back({ r, {} }); }
        const bool ok = lib::writeBank(p, b); reload(); if (ok) selectByPath(p);
        status(ok ? "Imported " + juce::String((int) b.size()) + " patches as " + jstr(p.stem().u8string()) + skipped : "Could not write the new bank");
    }

    void treeMenu(int i)
    {
        const bool onNode = i >= 0 && items[(size_t) i].node >= 0, isBank = onNode && nodes[(size_t) items[(size_t) i].node].isBank, isRoot = i >= 0 && items[(size_t) i].root, isDevice = i >= 0 && items[(size_t) i].k == Item::Device;
        if (isDevice)
        {
            const int b = items[(size_t) i].deviceBank; const bool known = synth && synth->known[(size_t) b]; juce::PopupMenu d;
            d.addItem(1, "Read again from the synth", port != nullptr && !busy()); d.addItem(2, "Save a copy in My Patches", known); d.addItem(3, "Import a .syx file into this bank...", port != nullptr && !busy());
            show(d, nullptr, [this, b](int r) { if (r == 1) { if (synth) synth->known[(size_t) b] = false; showSynthBank(b, false); } else if (r == 2) saveSynthBank(b); else chooseFile([this, b](const juce::File& f) { fileToSynth(f, b); }); });
            return;
        }
        juce::PopupMenu m; m.addItem(1, "New folder"); m.addItem(2, "New bank"); m.addItem(3, "Import .syx file...");
        if (isBank) { m.addSeparator(); m.addSubMenu("Store this bank in the UltraNova", bankMenu(20), port != nullptr); m.addItem(4, "Rename..."); m.addItem(5, "Export bank as .syx..."); m.addItem(6, "Move to trash..."); }
        else if (onNode) { m.addSeparator(); m.addItem(4, "Rename..."); m.addItem(6, "Move to trash..."); }
        m.addSeparator(); m.addItem(7, "Backup the whole library..."); m.addItem(8, "Restore from a backup..."); m.addItem(9, "Choose library folder..."); m.addItem(10, "Show the library folder");
        (void) isRoot;
        auto safe = juce::Component::SafePointer<LibraryView>(this);
        m.setLookAndFeel(&getLookAndFeel());
        m.showMenuAsync(juce::PopupMenu::Options(), [safe, i](int r) { if (safe && r) safe->treeCommand(r, i); });
    }
    void treeCommand(int r, int i)
    {
        const bool onNode = i >= 0 && items[(size_t) i].node >= 0; const lib::Node* n = onNode ? &nodes[(size_t) items[(size_t) i].node] : nullptr;
        auto safe = juce::Component::SafePointer<LibraryView>(this);
        if (r >= 20) { store(openPatches(), r - 20, 0, "\"" + jstr(openFile.stem().u8string()) + "\""); return; }
        switch (r)
        {
            case 1: newFolder(); break; case 2: newBank(); break;
            case 3: chooser = std::make_unique<juce::FileChooser>("Import a .syx file", juce::File(), "*.syx");
                    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe](const juce::FileChooser& fc) { if (safe && fc.getResult().existsAsFile()) { safe->importFile(fc.getResult(), false); } }); break;
            case 4: if (n) { const auto path = n->path; const bool bank = n->isBank;
                        prompt("Rename", "New name:", jstr(bank ? path.stem().u8string() : path.filename().u8string()), [safe, path, bank](const juce::String& s)
                        { if (!safe) return; std::error_code ec; const auto to = path.parent_path() / (lib::safeFileName(s.toStdString()) + (bank ? ".syx" : ""));
                          if (lib::fs::exists(to, ec)) { safe->status("That name is already used"); return; }
                          lib::fs::rename(path, to, ec); if (!ec && bank && lib::fs::exists(lib::metaPath(path), ec)) lib::fs::rename(lib::metaPath(path), lib::metaPath(to), ec);
                          if (safe->selPath == path) safe->selPath = to; safe->reload(); safe->status(ec ? "Could not rename" : "Renamed"); }); } break;
            case 5: if (n && n->isBank) { const auto src = n->path; chooser = std::make_unique<juce::FileChooser>("Export bank as .syx", toFile(src).getSiblingFile(toFile(src).getFileName()), "*.syx");
                        chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [safe, src](const juce::FileChooser& fc)
                        { if (!safe || fc.getResult() == juce::File()) return; auto l = lib::readBank(src); const auto bytes = lib::exportSysex(l.bank); auto out = fc.getResult().withFileExtension("syx");
                          safe->status(out.replaceWithData(bytes.data(), bytes.size()) ? "Exported " + juce::String((int) l.bank.size()) + " patches to " + out.getFileName() : "Could not write the file"); }); } break;
            case 6: if (n) { const auto path = n->path; confirm("Move to trash", "Move \"" + jstr(path.filename().u8string()) + "\" to the trash? You can restore it from there.", "Move to trash", [safe, path]
                        { if (!safe) return; const bool ok = toFile(path).moveToTrash(); if (ok && path.extension() == ".syx") toFile(lib::metaPath(path)).moveToTrash();
                          if (safe->selPath == path) { safe->selPath.clear(); } safe->reload(); safe->selectItem(0); safe->status(ok ? "Moved to the trash" : "Could not move it to the trash"); }); } break;
            case 7: chooser = std::make_unique<juce::FileChooser>("Choose where the backup folder goes", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory));
                    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [safe](const juce::FileChooser& fc)
                    { if (!safe || !fc.getResult().isDirectory()) return; std::string err; const auto d = lib::backup(safe->root, toPath(fc.getResult()), err);
                      safe->status(d.empty() ? "Backup failed: " + jstr(err) : "Backup saved in " + jstr(d.filename().u8string())); }); break;
            case 8: chooser = std::make_unique<juce::FileChooser>("Choose a backup folder (UltraNova-library-...)", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory));
                    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [safe](const juce::FileChooser& fc)
                    { if (!safe || !fc.getResult().isDirectory()) return; const auto r = lib::restore(toPath(fc.getResult()), safe->root); safe->reload();
                      safe->status(!r.err.empty() ? "Restore failed: " + jstr(r.err) : "Restored " + juce::String(r.copied) + " new, " + juce::String(r.renamed) + " added as (restored), " + juce::String(r.same) + " already there. Nothing was overwritten."); }); break;
            case 9: chooser = std::make_unique<juce::FileChooser>("Choose the library folder", toFile(root));
                    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [safe](const juce::FileChooser& fc)
                    { if (!safe || !fc.getResult().isDirectory()) return; safe->root = toPath(fc.getResult()); safe->selPath.clear(); safe->openFile.clear(); safe->editor = {}; safe->rebuildView(); safe->reload();
                      if (safe->onRootChanged) safe->onRootChanged(fc.getResult()); safe->status("Library: " + fc.getResult().getFullPathName()); }); break;
            case 10: toFile(root).revealToUser(); break;
            default: break;
        }
    }

    void tableMenu(int v)
    {
        juce::PopupMenu m; const bool has = v >= 0; const bool bankOpen = !openFile.empty();
        if (has)
        {
            const int bi = bankIndex(v); const auto meta = editor.bank[(size_t) bi].meta;
            if (deviceBank >= 0) { m.addItem(9, "Play on the UltraNova", port != nullptr); m.addItem(10, "Copy to my computer (Grabbed Patches)"); m.addItem(6, "Export this patch as .syx..."); m.addItem(11, "Import a .syx patch into this slot...", !busy()); m.addSeparator(); m.addItem(8, "Export the bank as .syx..."); }
            else {
            m.addItem(9, "Play on the UltraNova (stores nothing)", port != nullptr); m.addSeparator();
            m.addItem(1, "Rename..."); m.addItem(2, meta.star ? "Remove favourite" : "Mark as favourite");
            juce::PopupMenu cat; cat.addItem(100, "None", true, meta.category.empty()); for (size_t i = 0; i < lib::categories().size(); ++i) cat.addItem(101 + (int) i, lib::categories()[i], true, meta.category == lib::categories()[i]); cat.addSeparator(); cat.addItem(199, "Other...");
            juce::PopupMenu gen; gen.addItem(200, "None", true, meta.genre.empty()); for (size_t i = 0; i < lib::genres().size(); ++i) gen.addItem(201 + (int) i, lib::genres()[i], true, meta.genre == lib::genres()[i]); gen.addSeparator(); gen.addItem(299, "Other...");
            m.addSubMenu("Category", cat); m.addSubMenu("Genre", gen); m.addSeparator();
            m.addItem(3, "Move up", bi > 0); m.addItem(4, "Move down", bi + 1 < (int) editor.bank.size()); m.addItem(5, "Remove from the bank"); m.addItem(6, "Export this patch as .syx..."); m.addSubMenu("Store in the UltraNova", bankMenu(20), port != nullptr);
            }
        }
        if (bankOpen) { if (has) m.addSeparator(); m.addItem(7, "Import .syx file into this bank..."); m.addItem(8, "Export the bank as .syx..."); }
        if (m.getNumItems() == 0) return;
        auto safe = juce::Component::SafePointer<LibraryView>(this);
        m.setLookAndFeel(&getLookAndFeel());
        m.showMenuAsync(juce::PopupMenu::Options(), [safe, v](int r) { if (safe && r) safe->tableCommand(r, v); });
    }
    void tableCommand(int r, int v)
    {
        auto safe = juce::Component::SafePointer<LibraryView>(this); const int bi = bankIndex(v);
        if (r >= 20 && r < 24) { storeOne(v, r - 20); return; }
        if (r == 10 && bi >= 0) { lib::Bank one; one.push_back(editor.bank[(size_t) bi]); const auto n = saveCopy(one, "Grabbed Patches", jstr(lib::nameOf(one.front().raw))); reload(); status(n.isEmpty() ? juce::String("Could not write the file.") : "Copied to Grabbed Patches as " + n + "."); return; }
        if (r == 11) { selRow = v; chooseFile([this](const juce::File& f) { fileToSynth(f, deviceBank); }); return; }
        if (r == 9) loadRow(v);
        else if (r == 1) renameRow(v);
        else if (r == 2) toggleStar(v);
        else if (r == 3 && bi >= 0) { if (editor.move((size_t) bi, -1)) { edited("Moved up"); selRow = juce::jmax(0, selRow - 1); } }
        else if (r == 4 && bi >= 0) { if (editor.move((size_t) bi, 1)) { edited("Moved down"); selRow = juce::jmin((int) view.size() - 1, selRow + 1); } }
        else if (r == 5) removeRow(v);
        else if (r == 100) setMetaField(v, true, {}); else if (r >= 101 && r <= 198) setMetaField(v, true, jstr(lib::categories()[(size_t) (r - 101)]));
        else if (r == 199) prompt("Category", "Your own category:", {}, [safe, v](const juce::String& s) { if (safe) safe->setMetaField(v, true, s); });
        else if (r == 200) setMetaField(v, false, {}); else if (r >= 201 && r <= 298) setMetaField(v, false, jstr(lib::genres()[(size_t) (r - 201)]));
        else if (r == 299) prompt("Genre", "Your own genre:", {}, [safe, v](const juce::String& s) { if (safe) safe->setMetaField(v, false, s); });
        else if (r == 6 && bi >= 0)
        {
            const auto bytes = lib::exportSysex(editor.bank, (size_t) bi, 1); const auto name = jstr(lib::safeFileName(lib::nameOf(editor.bank[(size_t) bi].raw)));
            chooser = std::make_unique<juce::FileChooser>("Export patch as .syx", toFile(openFile).getSiblingFile(name + ".syx"), "*.syx");
            chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [safe, bytes](const juce::FileChooser& fc)
            { if (!safe || fc.getResult() == juce::File()) return; auto out = fc.getResult().withFileExtension("syx"); safe->status(out.replaceWithData(bytes.data(), bytes.size()) ? "Exported to " + out.getFileName() : "Could not write the file"); });
        }
        else if (r == 7) { chooser = std::make_unique<juce::FileChooser>("Import a .syx file", juce::File(), "*.syx");
            chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe](const juce::FileChooser& fc) { if (safe && fc.getResult().existsAsFile()) safe->importFile(fc.getResult(), true); }); }
        else if (r == 8) { const auto bytes = lib::exportSysex(editor.bank); const auto name = deviceBank >= 0 ? "UltraNova Bank " + letter(deviceBank) : jstr(openFile.stem().u8string()) + " export";
            chooser = std::make_unique<juce::FileChooser>("Export bank as .syx", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(name + ".syx"), "*.syx");
            chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [safe, bytes](const juce::FileChooser& fc)
            { if (!safe || fc.getResult() == juce::File()) return; auto out = fc.getResult().withFileExtension("syx"); safe->status(out.replaceWithData(bytes.data(), bytes.size()) ? "Exported to " + out.getFileName() : "Could not write the file"); }); }
    }

    // ----- small dialogs (async, so nothing blocks the host) -----
    void prompt(const juce::String& title, const juce::String& msg, const juce::String& initial, std::function<void(const juce::String&)> done)
    {
        auto* w = new juce::AlertWindow(title, msg, juce::MessageBoxIconType::NoIcon, this); w->setLookAndFeel(&*dlook);
        w->addTextEditor("t", initial); w->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey)); w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        w->enterModalState(true, juce::ModalCallbackFunction::create([w, done, keep = dlook](int r) { if (r == 1 && done) done(w->getTextEditorContents("t")); w->setLookAndFeel(nullptr); }), true);
    }
    void confirm(const juce::String& title, const juce::String& msg, const juce::String& okText, std::function<void()> done)
    {
        auto* w = new juce::AlertWindow(title, msg, juce::MessageBoxIconType::NoIcon, this); w->setLookAndFeel(&*dlook);
        w->addButton(okText, 1, juce::KeyPress(juce::KeyPress::returnKey)); w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        w->enterModalState(true, juce::ModalCallbackFunction::create([w, done, keep = dlook](int r) { if (r == 1 && done) done(); w->setLookAndFeel(nullptr); }), true);
    }

    std::map<juce::String, Rect> g; std::function<juce::Font(float)> font; lib::fs::path root, selPath, openFile;
    std::vector<lib::Node> nodes; std::vector<Item> items; std::vector<int> view; lib::BankEditor editor;
    int selItem = 0, selRow = -1, treeTop = 0, rowTop = 0; bool dropHint = false; juce::Point<float> hover { -1, -1 }; juce::String status_;
    std::vector<int> queue; bool saving = false, saved = false; int loadCount = 0, saveBank = 3, saveSlot = 0;
    juce::TextEditor search; std::unique_ptr<juce::FileChooser> chooser; dev::Reader reader; dev::Writer writer; int deviceBank = -1; juce::String backupName, afterRead; juce::uint32 blocksAtStart = 0; juce::SharedResourcePointer<DialogLook> dlook;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LibraryView)
};
}
