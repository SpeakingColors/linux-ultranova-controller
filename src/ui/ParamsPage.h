// Settings and every parameter, inside the plugin window and in its own look (replaces the old separate list window).
// Pages instead of a scrollbar. Drag a bar, use the wheel, double click to reset.
#pragma once
#include <functional>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>

namespace unova
{
struct ParamItem { juce::AudioParameterInt* p = nullptr; juce::String name, group, address; bool tested = false; std::function<bool()> unknown; };
struct ParamsHooks { std::function<std::vector<ParamItem>()> items; std::function<void()> sendAll; juce::AudioParameterInt* sendChannel = nullptr; juce::AudioParameterInt* receiveChannel = nullptr; };

class ParamsPage : public juce::Component, public juce::TooltipClient, private juce::Timer
{
public:
    std::function<void()> onClose;
    static constexpr int kCols = 3, kRows = 18;
    ParamsPage(ParamsHooks h, std::function<juce::Font(float)> f) : hooks(std::move(h)), font(std::move(f))
    {
        if (hooks.items) all = hooks.items(); for (auto& i : all) groups.addIfNotAlreadyThere(i.group);
        addAndMakeVisible(search); search.setTextToShowWhenEmpty("Search a control", juce::Colour(0xff8C93A3)); search.setFont(font(12.0f));
        search.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff0B0E16)); search.setColour(juce::TextEditor::outlineColourId, juce::Colour(0xff444444));
        search.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colour(0xff6F80AC)); search.setColour(juce::TextEditor::textColourId, juce::Colour(0xffDDDDEE));
        search.onTextChange = [this] { page = 0; rebuild(); }; rebuild(); startTimerHz(15);
    }
    void resized() override { search.setBounds(bGroup().getRight() + 8, 46, 170, 28); }
    void paint(juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour(juce::Colour(0xff0B0B0C)); g.fillRoundedRectangle(r, 12.0f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff26272B), 0, 0, juce::Colour(0xff0E0F12), 0, r.getHeight(), false)); g.fillRoundedRectangle(r.reduced(1.5f), 11.0f);
        g.setColour(juce::Colour(0xffEEEEEE)); g.setFont(font(19.0f)); g.drawText("Settings and all controls", getLocalBounds().withHeight(40).withTrimmedRight(56), juce::Justification::centredRight, false);
        button(g, bGroup(), (group.isEmpty() ? juce::String("All groups") : group) + "  v"); button(g, bSend(), "Send all");
        stepper(g, bCh(), "Send channel", hooks.sendChannel ? juce::String(hooks.sendChannel->get()) : "-");
        const int rc = hooks.receiveChannel ? hooks.receiveChannel->get() : 0; stepper(g, bRx(), "Receive channel", rc == 0 ? juce::String("Same") : juce::String(rc));
        button(g, bPrev(), "<"); button(g, bNext(), ">"); button(g, bClose(), "X");
        g.setColour(juce::Colour(0xffAEB5C2)); g.setFont(font(12.0f)); g.drawText(juce::String(page + 1) + " of " + juce::String(pages()), juce::Rectangle<int>(bPrev().getRight(), 46, bNext().getX() - bPrev().getRight(), 28), juce::Justification::centred, false);
        for (int i = 0; i < kCols * kRows; ++i)
        {
            const int k = page * kCols * kRows + i; if (k >= (int) shown.size()) break; const auto& it = all[(size_t) shown[(size_t) k]]; const auto c = cell(i);
            const bool over = i == hover; g.setColour(juce::Colour(over ? 0xff1B2233 : (i % kRows) & 1 ? 0xff0E1220 : 0xff121729)); g.fillRoundedRectangle(c.toFloat(), 3.0f);
            g.setColour(juce::Colour(0xffE8EAF0)); g.setFont(font(12.0f)); g.drawText(it.name, c.withTrimmedLeft(8).withWidth(c.getWidth() - 152), juce::Justification::centredLeft, true);
            const auto b = bar(c).toFloat(); g.setColour(juce::Colour(0xff05070D)); g.fillRoundedRectangle(b, 3.0f);
            const float v = static_cast<const juce::RangedAudioParameter*>(it.p)->getValue(); if (v > 0) { g.setColour(juce::Colour(0xff6CC9F5)); g.fillRoundedRectangle(b.withWidth(juce::jmax(4.0f, b.getWidth() * v)), 3.0f); }
            g.setColour(juce::Colour(0xffFFD100)); g.drawText(it.unknown && it.unknown() ? juce::String("?") : it.address == "NRPN 64:0" ? juce::String(it.p->get() ? "On" : "Off") : juce::String(it.p->get()), c.withLeft(c.getRight() - 48).withTrimmedRight(8), juce::Justification::centredRight, false);
        }
        if (shown.empty()) { g.setColour(juce::Colour(0xffAEB5C2)); g.setFont(font(14.0f)); g.drawText("No control matches.", getLocalBounds(), juce::Justification::centred, false); }
    }
    void mouseDown(const juce::MouseEvent& e) override
    {
        const auto p = e.getPosition(); drag = -1;
        if (bClose().contains(p)) { if (onClose) onClose(); return; }
        if (bPrev().contains(p)) { page = (page + pages() - 1) % pages(); repaint(); return; }
        if (bNext().contains(p)) { page = (page + 1) % pages(); repaint(); return; }
        if (bSend().contains(p)) { if (hooks.sendAll) hooks.sendAll(); return; }
        if (bGroup().contains(p)) { groupMenu(); return; }
        for (auto [r, prm] : { std::pair<juce::Rectangle<int>, juce::AudioParameterInt*>{ bCh(), hooks.sendChannel }, { bRx(), hooks.receiveChannel } })
            if (r.contains(p) && prm != nullptr) { if (p.x < r.getX() + 24) *prm = prm->get() - 1; else if (p.x > r.getRight() - 24) *prm = prm->get() + 1; repaint(); return; }
        const int i = cellAt(p); if (i < 0 || !bar(cell(i % (kCols * kRows))).expanded(4, 6).contains(p)) return;
        drag = i; item(i).p->beginChangeGesture(); mouseDrag(e);
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (drag < 0) return; const auto b = bar(cell(drag % (kCols * kRows))).toFloat(); item(drag).p->setValueNotifyingHost(juce::jlimit(0.0f, 1.0f, (e.position.x - b.getX()) / b.getWidth())); repaint();
    }
    void mouseUp(const juce::MouseEvent&) override { if (drag >= 0) item(drag).p->endChangeGesture(); drag = -1; }
    void mouseDoubleClick(const juce::MouseEvent& e) override { const int i = cellAt(e.getPosition()); if (i >= 0) nudge(i, static_cast<const juce::RangedAudioParameter*>(item(i).p)->getDefaultValue()); }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        const int i = cellAt(e.getPosition()); if (i < 0) return; auto* p = item(i).p; if (!bar(cell(i % (kCols * kRows))).expanded(4, 6).contains(e.getPosition())) return;
        nudge(i, p->convertTo0to1((float) (p->get() + (w.deltaY > 0 ? 1 : -1))));
    }
    void mouseMove(const juce::MouseEvent& e) override { const int i = cellAt(e.getPosition()); const int h = i < 0 ? -1 : i % (kCols * kRows); at = e.getPosition(); if (h != hover) { hover = h; repaint(); } }
    void mouseExit(const juce::MouseEvent&) override { hover = -1; repaint(); }
    juce::String getTooltip() override
    {
        if (bSend().contains(at)) return "Sends every sound setting shown here to the synth's current sound. Global and audio setup values are not sent.";
        if (bCh().contains(at)) return "MIDI channel used to send. Must match the UltraNova's channel."; if (bRx().contains(at)) return "MIDI channel that is read. Same follows the send channel.";
        const int i = cellAt(at); if (i < 0) return {}; const auto& it = item(i); return it.name + " (" + it.group + "), " + it.address + (it.tested ? "" : ", not confirmed on a real synth yet") + ". Drag the bar, wheel for fine steps, double click resets.";
    }
private:
    juce::Rectangle<int> bGroup() const { return { 14, 46, 150, 28 }; } juce::Rectangle<int> bSend() const { return { 350, 46, 80, 28 }; }
    juce::Rectangle<int> bCh() const { return { 442, 46, 160, 28 }; } juce::Rectangle<int> bRx() const { return { 612, 46, 180, 28 }; }
    juce::Rectangle<int> bNext() const { return { getWidth() - 44, 46, 30, 28 }; } juce::Rectangle<int> bPrev() const { return { getWidth() - 144, 46, 30, 28 }; } juce::Rectangle<int> bClose() const { return { getWidth() - 44, 9, 30, 26 }; }
    juce::Rectangle<int> cell(int i) const { const int gap = 10, w = (getWidth() - 28 - gap * (kCols - 1)) / kCols, h = (getHeight() - 84 - 12) / kRows; return { 14 + (i / kRows) * (w + gap), 84 + (i % kRows) * h, w, h - 3 }; }
    static juce::Rectangle<int> bar(juce::Rectangle<int> c) { return { c.getRight() - 140, c.getCentreY() - 5, 92, 10 }; }
    int pages() const { return juce::jmax(1, ((int) shown.size() + kCols * kRows - 1) / (kCols * kRows)); }
    int cellAt(juce::Point<int> p) const { for (int i = 0; i < kCols * kRows; ++i) if (cell(i).contains(p)) { const int k = page * kCols * kRows + i; return k < (int) shown.size() ? k : -1; } return -1; }
    const ParamItem& item(int k) const { return all[(size_t) shown[(size_t) k]]; }
    void nudge(int i, float v) { auto* p = item(i).p; p->beginChangeGesture(); p->setValueNotifyingHost(juce::jlimit(0.0f, 1.0f, v)); p->endChangeGesture(); repaint(); }
    void button(juce::Graphics& g, juce::Rectangle<int> r, const juce::String& t) const
    { g.setColour(juce::Colour(r.contains(at) ? 0xff20242C : 0xff15171C)); g.fillRoundedRectangle(r.toFloat(), 4.0f); g.setColour(juce::Colour(0xff444444)); g.drawRoundedRectangle(r.toFloat().reduced(0.5f), 4.0f, 1.0f); g.setColour(juce::Colour(0xffEEEEEE)); g.setFont(font(12.0f)); g.drawText(t, r.reduced(4, 0), juce::Justification::centred, true); }
    void stepper(juce::Graphics& g, juce::Rectangle<int> r, const juce::String& name, const juce::String& v) const
    { button(g, r, name + "  " + v); g.setColour(juce::Colour(0xff6CC9F5)); g.setFont(font(16.0f)); g.drawText("-", r.withWidth(24), juce::Justification::centred, false); g.drawText("+", r.withLeft(r.getRight() - 24), juce::Justification::centred, false); }
    void rebuild()
    {
        shown.clear(); const auto q = search.getText().trim();
        for (size_t i = 0; i < all.size(); ++i) if ((group.isEmpty() || all[i].group == group) && (q.isEmpty() || all[i].name.containsIgnoreCase(q) || all[i].group.containsIgnoreCase(q))) shown.push_back((int) i);
        page = juce::jmin(page, pages() - 1); repaint();
    }
    void groupMenu()
    {
        juce::PopupMenu m; m.addItem(1, "All groups", true, group.isEmpty()); for (int i = 0; i < groups.size(); ++i) m.addItem(i + 2, groups[i], true, groups[i] == group);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(localAreaToGlobal(bGroup())).withMaximumNumColumns(3), [safe = juce::Component::SafePointer<ParamsPage>(this)](int r) { if (safe && r > 0) { safe->group = r == 1 ? juce::String() : safe->groups[r - 2]; safe->page = 0; safe->rebuild(); } });
    }
    void timerCallback() override
    {
        juce::int64 s = page; for (int i = 0; i < kCols * kRows; ++i) { const int k = page * kCols * kRows + i; if (k >= (int) shown.size()) break; s = s * 131 + item(k).p->get(); } if (s != sig) { sig = s; repaint(); }
    }
    ParamsHooks hooks; std::function<juce::Font(float)> font; std::vector<ParamItem> all; std::vector<int> shown; juce::StringArray groups; juce::String group; juce::TextEditor search; int page = 0, hover = -1, drag = -1; juce::Point<int> at { -1, -1 }; juce::int64 sig = -1;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ParamsPage)
};
}
