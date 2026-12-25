// The Modulation and Effects pages: all three LFOs, envelopes 3 to 6, all 20 modulation slots, and the settings of every effect.
// Value lists come from the tables of Novation's public user guide.
#pragma once
#include "UnovaUi.h"

namespace unova
{
inline const juce::StringArray& syncNames()   // 1 = 32nd triplet ... 35 = 64 beats, 0 = off
{
    static const juce::StringArray n { "Off", "32nd T", "32nd", "16th T", "16th", "8th T", "16th D", "8th", "4th T", "8th D", "4th", "1 + 1/3", "4th D", "2nd", "2 + 2/3", "3 beats", "4 beats", "5 + 1/3", "6 beats", "8 beats", "10 + 2/3", "12 beats", "13 + 1/3", "16 beats", "18 beats", "18 + 2/3", "20 beats", "21 + 1/3", "24 beats", "28 beats", "30 beats", "32 beats", "36 beats", "42 beats", "48 beats", "64 beats" };
    return n;
}
inline juce::StringArray syncPart(int from, int count) { juce::StringArray o; for (int i = 0; i < count; ++i) o.add(syncNames()[from + i]); return o; }

struct FxKnob { juce::String label, id; int lo = 0; juce::StringArray names; int hi = 127; bool centred = false;
    int top() const { return names.isEmpty() ? hi : lo + names.size() - 1; }
    juce::String text(int v) const { if (!names.isEmpty()) return v >= lo && v <= top() ? names[v - lo] : juce::String(v); return centred ? (v > 64 ? "+" : "") + juce::String(v - 64) : juce::String(v); } };
inline std::vector<FxKnob> fxKnobs(int effect)   // the order of fxNames()
{
    auto n = [](int b, int i) { return "nrpn_" + juce::String(b) + "_" + juce::String(i); };
    if (effect == 1) return { { "Bass Level", n(0, 105), 0, {}, 127, true }, { "Mid Level", n(0, 107), 0, {}, 127, true }, { "Treble Level", n(0, 109), 0, {}, 127, true }, { "Bass Freq", n(0, 104) }, { "Mid Freq", n(0, 106) }, { "Treble Freq", n(0, 108) } };
    if (effect == 2 || effect == 3) { const int o = effect == 2 ? 110 : 116; return { { "Ratio", n(0, o) }, { "Threshold", n(0, o + 1), 0, {}, 60 }, { "Attack", n(0, o + 2) }, { "Release", n(0, o + 3) }, { "Hold", n(0, o + 4) }, { "Auto Gain", n(0, o + 5) } }; }
    if (effect == 4 || effect == 5) { const int o = effect == 4 ? 0 : 3; return { { "Type", n(1, o), 0, { "Diode", "Valve", "Clipper", "XOver", "Rectify", "BitsDown", "RateDown" } }, { "Compensate", n(1, o + 1) }, { "Output", n(1, o + 2) } }; }
    if (effect == 6 || effect == 7) { const int o = effect == 6 ? 6 : 12; return { { "Time", n(1, o) }, { "Sync", n(1, o + 1), 0, syncPart(0, 20) }, { "Feedback", n(1, o + 2) }, { "Width", n(1, o + 3) }, { "L/R Ratio", n(1, o + 4), 0, { "1/1", "4/3", "3/4", "3/2", "2/3", "2/1", "1/2", "3/1", "1/3", "4/1", "1/4", "1/Off", "Off/1" } }, { "Slew", n(1, o + 5) } }; }
    if (effect == 8 || effect == 9) { const int o = effect == 8 ? 18 : 21; return { { "Type", n(1, o), 0, { "Chamber", "Sm Room", "Lg Room", "Sm Hall", "Lg Hall", "Gt Hall" } }, { "Decay", n(1, o + 1) }, { "Damping", n(1, o + 2), 0, {}, 127, true } }; }
    if (effect >= 10 && effect <= 13) { const int o = 24 + 6 * (effect - 10); return { { "Type", n(1, o), 0, { "Phaser", "Chorus" } }, { "Rate", n(1, o + 1) }, { "Sync", n(1, o + 2), 0, syncNames() }, { "Feedback", n(1, o + 3), 0, {}, 127, true }, { "Depth", n(1, o + 4) }, { "Delay", n(1, o + 5) } }; }
    if (effect == 14) return { { "Sync", n(1, 49), 4, syncPart(1, 19) }, { "Mode", n(1, 50), 0, { "Mono16", "MonoAlt1", "MonoAlt2", "Stereo16", "SterAlt1", "SterAlt2" } }, { "Level", n(1, 51) }, { "Slew", n(1, 52) }, { "Decay", n(1, 53) }, { "L/R Delay", n(1, 54), 0, {}, 127, true } };
    return {};
}

// The blue value of an effect setting: drag up or down, wheel, double click resets, click for the list when it has names. The page draws the text.
class FxValue : public juce::Component, public juce::SettableTooltipClient
{
public:
    FxValue(juce::RangedAudioParameter* p, FxKnob k, juce::Rectangle<float> box) : param(p), fk(std::move(k))
    { setBounds(box.toNearestInt()); setMouseCursor(fk.names.isEmpty() ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::PointingHandCursor); setTooltip(fk.label + ": drag up or down, wheel, double click resets" + (fk.names.isEmpty() ? "" : ", click for the list")); }
    void mouseDown(const juce::MouseEvent&) override { start = juce::roundToInt(pget(param)); moved = false; param->beginChangeGesture(); }
    void mouseDrag(const juce::MouseEvent& e) override { const int px = fk.names.isEmpty() ? 2 : 8, d = e.getDistanceFromDragStartY() / px; if (d != 0) moved = true; if (moved) set(start - d); }
    void mouseUp(const juce::MouseEvent& e) override
    {
        param->endChangeGesture(); if (moved || fk.names.isEmpty() || e.getNumberOfClicks() > 1) return;
        juce::PopupMenu m; m.setLookAndFeel(&getLookAndFeel()); for (int i = 0; i < fk.names.size(); ++i) m.addItem(i + 1, fk.names[i], true, fk.lo + i == juce::roundToInt(pget(param)));
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [safe = juce::Component::SafePointer<FxValue>(this)](int r) { if (safe != nullptr && r > 0) safe->one(safe->fk.lo + r - 1); });
    }
    void mouseDoubleClick(const juce::MouseEvent&) override { one(juce::roundToInt(param->convertFrom0to1(param->getDefaultValue()))); }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w) override { if (w.deltaY != 0.0f) one(juce::roundToInt(pget(param)) + (w.deltaY > 0 ? 1 : -1)); }
private:
    void set(int v) { v = juce::jlimit(fk.lo, fk.top(), v); if (v != juce::roundToInt(pget(param))) pset(param, (float) v); }
    void one(int v) { param->beginChangeGesture(); set(v); param->endChangeGesture(); }
    juce::RangedAudioParameter* param; FxKnob fk; int start = 0; bool moved = false;
};

// A row of small buttons: LFO 1 2 3, envelope 3 4 5 6, pages of the slot list.
class Tabs : public juce::Component, public juce::SettableTooltipClient
{
public:
    Tabs(juce::StringArray t, int current, juce::Rectangle<float> box, std::function<void(int)> f) : names(std::move(t)), cur(current), pick(std::move(f)) { setBounds(box.toNearestInt()); setMouseCursor(juce::MouseCursor::PointingHandCursor); }
    juce::Rectangle<float> tab(int i) const { const float w = (float) getWidth() / (float) names.size(); return { w * (float) i, 0, w - 3.0f, (float) getHeight() }; }
    void paint(juce::Graphics& g) override { for (int i = 0; i < names.size(); ++i) { const auto r = tab(i).reduced(0.5f); g.setColour(juce::Colour(i == cur ? 0xff2E4D80 : 0xff15171C)); g.fillRoundedRectangle(r, 3); g.setColour(juce::Colour(i == cur ? 0xff6CC9F5 : 0xff444444)); g.drawRoundedRectangle(r, 3, 1); g.setColour(i == cur ? juce::Colours::white : juce::Colour(0xffAEB5C2)); g.setFont(makeFont(400, false, 13.0f)); g.drawText(names[i], r, juce::Justification::centred, false); } }
    void mouseDown(const juce::MouseEvent& e) override { for (int i = 0; i < names.size(); ++i) if (tab(i).contains(e.position) && i != cur) { juce::MessageManager::callAsync([p = pick, i] { p(i); }); return; } }
private:
    juce::StringArray names; int cur; std::function<void(int)> pick;
};

// A few bits of a packed value as a list.
class BitsBox : public juce::Component, public juce::SettableTooltipClient
{
public:
    BitsBox(juce::RangedAudioParameter* p, int s, int w, juce::StringArray o, const TextRun& run, juce::Rectangle<float> box, const juce::String& name) : param(p), shift(s), mask((1 << w) - 1), options(std::move(o)), font(run.font), col(run.col) { setBounds(box.toNearestInt()); setMouseCursor(juce::MouseCursor::PointingHandCursor); setTooltip(name + " (click to choose)"); }
    int value() const { return (juce::roundToInt(pget(param)) >> shift) & mask; }
    void refresh() { if (value() != last) repaint(); }
    void paint(juce::Graphics& g) override { last = value(); g.setColour(col); g.setFont(font); g.drawText(options[last], getLocalBounds(), juce::Justification::centred, false); }
    void mouseDown(const juce::MouseEvent&) override
    {
        juce::PopupMenu m; m.setLookAndFeel(&getLookAndFeel()); for (int i = 0; i < options.size(); ++i) m.addItem(i + 1, options[i], true, i == value());
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [safe = juce::Component::SafePointer<BitsBox>(this)](int r) { if (safe == nullptr || r < 1) return; auto& b = *safe; const int v = (juce::roundToInt(pget(b.param)) & ~(b.mask << b.shift)) | ((r - 1) << b.shift); b.param->beginChangeGesture(); pset(b.param, (float) v); b.param->endChangeGesture(); b.repaint(); });
    }
private:
    juce::RangedAudioParameter* param; int shift, mask, last = -1; juce::StringArray options; juce::Font font; juce::Colour col;
};

inline juce::String slotId(int slot, int field) { return (slot < 9 ? "nrpn_1_" : "nrpn_2_") + juce::String((slot < 9 ? 83 + 5 * slot : 5 * (slot - 9)) + field); }   // field: 0 source 1, 1 source 2, 2 touch, 3 depth, 4 destination

// "Edit Modulation Slot": the selected slot in large.
class SlotEditor : public juce::Component, public juce::TooltipClient
{
public:
    SlotEditor(const Finder& find, int slot, juce::Rectangle<float> box, std::function<void(int)> onSlot) : sel(slot), pick(std::move(onSlot))
    { for (int s = 0; s < 20; ++s) for (int f = 0; f < 5; ++f) ps[(size_t) s][(size_t) f] = find(slotId(s, f)); setBounds(box.toNearestInt().withHeight(300)); setMouseCursor(juce::MouseCursor::PointingHandCursor); }
    int v(int f, int s = -1) const { return juce::roundToInt(pget(ps[(size_t) (s < 0 ? sel : s)][(size_t) f])); }
    bool used(int s) const { return v(3, s) != 64 && v(0, s) + v(1, s) + v(2, s) > 0; }
    void refresh() { int h = 0; for (int s = 0; s < 20; ++s) h = h * 2 + used(s); juce::int64 k = h; for (int f = 0; f < 5; ++f) k = k * 131 + v(f); if (k != last) { last = k; repaint(); } }
    static juce::Rectangle<float> num(int s) { return { 22.0f * (float) (s % 10), 24.0f + 18.0f * (float) (s / 10), 20, 16 }; }
    static juce::Rectangle<float> src(int i) { return { 0, i ? 131.0f : 85.0f, 160, 20 }; } static juce::Rectangle<float> tch(int t) { return { 20.0f * (float) (t - 1), 174, 18, 16 }; } static juce::Rectangle<float> dst() { return { 0, 212, 160, 26 }; } static juce::Rectangle<float> dep() { return { 0, 248, 160, 14 }; }
    void paint(juce::Graphics& g) override
    {
        auto text = [&g](const juce::String& t, juce::Rectangle<float> r, juce::uint32 c, float px, juce::Justification j = juce::Justification::centredLeft) { g.setColour(juce::Colour(c)); g.setFont(makeFont(400, false, px)); g.drawText(t, r, j, true); };
        text("Edit Modulation Slot " + juce::String(sel + 1), { 0, 0, 250, 20 }, 0xffD8DEEA, 17);
        for (int s = 0; s < 20; ++s) { const auto r = num(s); g.setColour(juce::Colour(s == sel ? 0xff2E4D80 : 0xff141A2A)); g.fillRect(r); g.setColour(juce::Colour(s == sel ? 0xff6CC9F5 : 0xff555566)); g.drawRect(r, 1); text(juce::String(s + 1), r, s == sel || used(s) ? 0xffFFFFFF : 0xff6C7385, 11, juce::Justification::centred); }
        text("Source 1", { 0, 66, 160, 16 }, 0xff5FD79A, 14); text("Source 2", { 0, 112, 160, 16 }, 0xffE46CE3, 14); text("Touch", { 0, 157, 160, 16 }, 0xffA9AFBA, 14); text("Destination", { 0, 194, 160, 16 }, 0xffA9AFBA, 14);
        for (int i = 0; i < 2; ++i) { const auto r = src(i); g.setColour(juce::Colour(0xff0E0F12)); g.fillRoundedRectangle(r, 2); g.setColour(juce::Colour(0xff3B3E45)); g.drawRoundedRectangle(r.reduced(0.5f), 2, 1); text(modSourceNames()[juce::jlimit(0, modSourceNames().size() - 1, v(i))], r, 0xffDCE3F0, 13, juce::Justification::centred); }
        for (int t = 1; t <= 8; ++t) { const bool on = v(2) == t; if (on) { g.setColour(juce::Colour(0xff2E4D80)); g.fillRoundedRectangle(tch(t), 3); } text(juce::String(t), tch(t), on ? 0xffFFFFFF : 0xff8C93A3, 13, juce::Justification::centred); }
        const auto d = dst(); g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0D1F78), 0, d.getY(), juce::Colour(0xff1E3FB8), 0, d.getBottom(), false)); g.fillRoundedRectangle(d, 3); g.setColour(juce::Colour(0xff8DB8FF)); g.setFont(makeFont(400, true, 22)); g.drawText(modDestNames()[juce::jlimit(0, modDestNames().size() - 1, v(4))], d.reduced(8, 0), juce::Justification::centredLeft, true);
        const auto b = dep().withSizeKeepingCentre(160, 10); g.setGradientFill(juce::ColourGradient(juce::Colour(0xff1B2B6E), 0, 0, juce::Colour(0xff4D7BFF), 160, 0, false)); g.fillRect(b); g.setColour(juce::Colours::white); g.fillRect((float) v(3) / 127.0f * 160.0f - 1.5f, b.getY() - 2, 3.0f, 14.0f);
        text("Depth " + juce::String(v(3) > 64 ? "+" : "") + juce::String(v(3) - 64), { 170, 246, 80, 18 }, 0xffDCE3F0, 13);
    }
    juce::String getTooltip() override { const auto p = getMouseXYRelative().toFloat(); if (dep().contains(p)) return "How strongly the source moves the destination. Drag; double click for none."; if (dst().contains(p)) return "What this slot moves. Click to choose."; if (src(0).contains(p)) return "What does the moving. Click to choose."; if (src(1).contains(p)) return "A second source, multiplied with the first. Direct = not used."; for (int t = 1; t <= 8; ++t) if (tch(t).contains(p)) return "Touching tweak knob " + juce::String(t) + " drives this slot. Click again to switch it off."; for (int s = 0; s < 20; ++s) if (num(s).contains(p)) return "Slot " + juce::String(s + 1) + ". White numbers are in use."; return {}; }
    void mouseDown(const juce::MouseEvent& e) override
    {
        const auto p = e.position; for (int s = 0; s < 20; ++s) if (num(s).contains(p)) { juce::MessageManager::callAsync([f = pick, s] { f(s); }); return; }
        for (int i = 0; i < 2; ++i) if (src(i).contains(p)) { list(modSourceNames(), i, src(i), 32); return; } if (dst().contains(p)) { list(modDestNames(), 4, dst(), 22); return; }
        for (int t = 1; t <= 8; ++t) if (tch(t).contains(p)) { put(2, v(2) == t ? 0 : t); return; } dragging = dep().expanded(4, 4).contains(p); if (dragging) { ps[(size_t) sel][3]->beginChangeGesture(); mouseDrag(e); }
    }
    void mouseDrag(const juce::MouseEvent& e) override { if (dragging) { pset(ps[(size_t) sel][3], juce::jlimit(0.0f, 127.0f, e.position.x / 160.0f * 127.0f)); repaint(); } }
    void mouseUp(const juce::MouseEvent&) override { if (dragging) ps[(size_t) sel][3]->endChangeGesture(); dragging = false; }
    void mouseDoubleClick(const juce::MouseEvent& e) override { if (dep().expanded(4, 4).contains(e.position)) put(3, 64); }
private:
    void put(int f, int value) { auto* q = ps[(size_t) sel][(size_t) f]; if (!q) return; q->beginChangeGesture(); pset(q, (float) value); q->endChangeGesture(); repaint(); }
    void list(const juce::StringArray& n, int f, juce::Rectangle<float> r, int perColumn) { juce::PopupMenu m; m.setLookAndFeel(&getLookAndFeel()); for (int i = 0; i < n.size(); ++i) { if (i && i % perColumn == 0) m.addColumnBreak(); m.addItem(i + 1, n[i], true, i == v(f)); } m.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(localAreaToGlobal(r.toNearestInt())), [safe = juce::Component::SafePointer<SlotEditor>(this), f](int k) { if (safe != nullptr && k > 0) safe->put(f, k - 1); }); }
    std::array<std::array<juce::RangedAudioParameter*, 5>, 20> ps {}; int sel; std::function<void(int)> pick; juce::int64 last = -1; bool dragging = false;
};

// The 16 steps of the gator, left and right.
class GatorSteps : public juce::Component, public juce::SettableTooltipClient
{
public:
    GatorSteps(const Finder& find, juce::Rectangle<float> box) { for (int i = 0; i < 32; ++i) ps[(size_t) i] = find("nrpn_5_" + juce::String(i)); setBounds(box.toNearestInt()); setTooltip("The 16 gator steps, left (top) and right (bottom), 0 to 7. Drag to draw. The right row is used by the stereo modes."); setMouseCursor(juce::MouseCursor::CrosshairCursor); }
    void refresh() { juce::int64 h = 7; for (auto* p : ps) h = h * 9 + juce::roundToInt(pget(p)); if (h != last) { last = h; repaint(); } }
    juce::Rectangle<float> cell(int i) const { const float w = ((float) getWidth() - 14.0f) / 16.0f, h = ((float) getHeight() - 6.0f) / 2.0f; return { 14.0f + w * (float) (i % 16), (h + 6.0f) * (float) (i / 16), w - 2.0f, h }; }
    void paint(juce::Graphics& g) override
    {
        for (int i = 0; i < 32; ++i) { const auto c = cell(i); g.setColour(juce::Colour(i % 4 == 0 ? 0xff1B2438 : 0xff10141F)); g.fillRect(c); const float v = pget(ps[(size_t) i]) / 7.0f; g.setColour(juce::Colour(i < 16 ? 0xff7EE3E8 : 0xffC27BFF)); g.fillRect(c.withTop(c.getBottom() - juce::jmax(1.0f, c.getHeight() * juce::jlimit(0.0f, 1.0f, v)))); }
        g.setColour(juce::Colour(0xffA9AFBA)); g.setFont(makeFont(400, false, 12)); g.drawText("L", cell(0).withX(0).withWidth(12), juce::Justification::centredLeft, false); g.drawText("R", cell(16).withX(0).withWidth(12), juce::Justification::centredLeft, false);
    }
    void mouseDown(const juce::MouseEvent& e) override { draw(e.position); } void mouseDrag(const juce::MouseEvent& e) override { draw(e.position); }
private:
    void draw(juce::Point<float> p) { const int row = p.y > (float) getHeight() / 2 ? 1 : 0; for (int i = row * 16; i < row * 16 + 16; ++i) { const auto c = cell(i); if (p.x >= c.getX() && p.x < c.getRight() + 2) { auto* q = ps[(size_t) i]; const int v = juce::jlimit(0, 7, juce::roundToInt((c.getBottom() - p.y) / c.getHeight() * 7.0f)); if (juce::roundToInt(pget(q)) != v) { q->beginChangeGesture(); pset(q, (float) v); q->endChangeGesture(); repaint(); } } } }
    std::array<juce::RangedAudioParameter*, 32> ps {}; juce::int64 last = -1;
};
}
