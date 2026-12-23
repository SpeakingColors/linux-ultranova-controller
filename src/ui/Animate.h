// The Animate page (tweak knobs and touch pads) and the live summaries in the menu on the left.
// The tweak list is the "Tweak Parameters" table of Novation's public user guide, in its order: 0 = nothing, 1 = portamento time ...
// A patch keeps one number of this list per knob. There is no controller for it, so a change goes out as a patch for temporary memory.
#pragma once
#include "UnovaUi.h"

namespace unova
{
struct TweakItem { juce::String name, group, id; };
inline const std::vector<TweakItem>& tweakList()
{
    static const std::vector<TweakItem> list = []
    {
        std::vector<TweakItem> v { { "Off", "", "" }, { "PortTime", "Voice", "cc_5" }, { "FXWetLvl", "Effects", "cc_8" }, { "PstFXLvl", "Mixer", "cc_59" }, { "PanPosn", "Effects", "cc_10" }, { "UniDetune", "Voice", "cc_15" } };
        static const int osc[3][8] = { { 20, 21, 22, 23, 24, 25, 26, 27 }, { 30, 31, 33, 34, 35, 36, 37, 39 }, { 42, 43, 44, 45, 46, 47, 48, 49 } };
        static const char* on[8] = { "WTInt", "Pw/Idx", "VSync", "Hard", "Dense", "DnsDtn", "Semi", "Cents" };
        auto cc = [&v](const juce::String& n, const char* g, int c) { v.push_back({ n, g, "cc_" + juce::String(c) }); }; auto nr = [&v](const juce::String& n, const char* g, int b, int c) { v.push_back({ n, g, "nrpn_" + juce::String(b) + "_" + juce::String(c) }); };
        for (int o = 0; o < 3; ++o) for (int i = 0; i < 8; ++i) cc("O" + juce::String(o + 1) + on[i], o == 0 ? "Oscillator 1" : o == 1 ? "Oscillator 2" : "Oscillator 3", osc[o][i]);
        cc("O1Level", "Mixer", 51); cc("O2Level", "Mixer", 52); cc("O3Level", "Mixer", 53); cc("RM1*3Lvl", "Mixer", 54); cc("RM2*3Lvl", "Mixer", 55); cc("NoiseLvl", "Mixer", 56); cc("FBalance", "Filters", 61);
        cc("F1Freq", "Filters", 74); cc("F1Res", "Filters", 71); cc("F1DAmnt", "Filters", 63); cc("F1Track", "Filters", 69); cc("F2Freq", "Filters", 83); cc("F2Res", "Filters", 85); cc("F2DAmnt", "Filters", 80); cc("F2Track", "Filters", 84); cc("F1Env2", "Filters", 79); cc("F2Env2", "Filters", 87);
        cc("AmpAtt", "Envelopes", 73); cc("AmpDec", "Envelopes", 75); cc("AmpSus", "Envelopes", 70); cc("AmpRel", "Envelopes", 72);
        nr("FltAtt", "Envelopes", 0, 1); nr("FltDec", "Envelopes", 0, 2); nr("FltSus", "Envelopes", 0, 3); nr("FltRel", "Envelopes", 0, 4);
        nr("E3Delay", "Envelopes", 0, 14); nr("E3Att", "Envelopes", 0, 15); nr("E3Dec", "Envelopes", 0, 16); nr("E3Sus", "Envelopes", 0, 17); nr("E3Rel", "Envelopes", 0, 18);
        for (int l = 0; l < 3; ++l) { const auto n = "L" + juce::String(l + 1); nr(n + "Rate", "LFOs", 0, 76 + 9 * l); nr(n + "RSync", "LFOs", 0, 77 + 9 * l); nr(n + "Slew", "LFOs", 0, 72 + 9 * l); }
        for (int f = 1; f <= 5; ++f) cc("FX" + juce::String(f) + "Amnt", "Effects", 90 + f);
        nr("FXFedbck", "Effects", 0, 98); nr("Dst1Lvl", "Effects", 1, 2); nr("Dst2Lvl", "Effects", 1, 5);
        for (int d = 0; d < 2; ++d) { const auto n = "Dly" + juce::String(d + 1); nr(n + "Time", "Delay", 1, 6 + 6 * d); nr(n + "Sync", "Delay", 1, 7 + 6 * d); nr(n + "Fbck", "Delay", 1, 8 + 6 * d); nr(n + "Slew", "Delay", 1, 11 + 6 * d); }
        for (int c = 0; c < 4; ++c) { const auto n = "Ch" + juce::String(c + 1); nr(n + "Rate", "Chorus / Phaser", 1, 25 + 6 * c); nr(n + "Fbck", "Chorus / Phaser", 1, 27 + 6 * c); nr(n + "Depth", "Chorus / Phaser", 1, 28 + 6 * c); nr(n + "Delay", "Chorus / Phaser", 1, 29 + 6 * c); }
        nr("GtSlew", "Gator and Arp", 1, 52); nr("GtDecay", "Gator and Arp", 1, 53); nr("GtL/RDel", "Gator and Arp", 1, 54); nr("ArpGTime", "Gator and Arp", 1, 64); v.push_back({ "ArpSwing", "Gator and Arp", "" });   // no controller in the maker's list
       
        for (int k = 0; k < 20; ++k) nr("M" + juce::String(k + 1) + "Depth", "Modulation depth", k < 9 ? 1 : 2, k < 9 ? 86 + 5 * k : 5 * (k - 9) + 3);
        return v;
    }();
    return list;
}

using Finder = std::function<juce::RangedAudioParameter*(const juce::String&)>;

// One "Assigned to" display: click to choose what the tweak knob controls.
class TweakBox : public juce::Component, public juce::SettableTooltipClient
{
public:
    TweakBox(int knob, juce::Rectangle<float> box, std::function<int(int)> get, std::function<void(int, int)> set) : n(knob), value(std::move(get)), choose(std::move(set))
    { setBounds(box.toNearestInt()); setMouseCursor(juce::MouseCursor::PointingHandCursor); setTooltip("What tweak knob " + juce::String(knob + 1) + " controls. Click to choose. It belongs to the sound: press Save to keep it."); }
    juce::String text() const { const int v = value(n); return v < 0 ? juce::String("Not read") : v < (int) tweakList().size() ? tweakList()[(size_t) v].name : juce::String(v); }
    void refresh() { if (text() != last) repaint(); }
    void paint(juce::Graphics& g) override { last = text(); g.setColour(juce::Colour(0xff8DB8FF)); g.setFont(makeFont(400, true, 20.0f)); g.drawText(last, getLocalBounds().withTrimmedLeft(8), juce::Justification::centredLeft, true);
        juce::Path t; const float x = (float) getWidth() - 10.0f, y = (float) getHeight() / 2; t.addTriangle(x - 4, y - 2, x + 4, y - 2, x, y + 3); g.fillPath(t); }
    void mouseDown(const juce::MouseEvent&) override
    {
        if (value(n) < 0) return; juce::PopupMenu m; const auto& l = tweakList(); const int cur = value(n); m.addItem(1, "Off", true, cur == 0); std::vector<juce::String> groups;
        for (auto& i : l) if (i.group.isNotEmpty() && std::find(groups.begin(), groups.end(), i.group) == groups.end()) groups.push_back(i.group);
        for (auto& gr : groups) { juce::PopupMenu s; bool in = false; for (size_t i = 1; i < l.size(); ++i) if (l[i].group == gr) { s.addItem((int) i + 1, l[i].name, true, cur == (int) i); in |= cur == (int) i; } m.addSubMenu(gr, s, true, juce::Image(), in); }
        m.setLookAndFeel(&getLookAndFeel()); m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [safe = juce::Component::SafePointer<TweakBox>(this)](int r) { if (safe != nullptr && r > 0) safe->choose(safe->n, r - 1); });
    }
private:
    int n; std::function<int(int)> value; std::function<void(int, int)> choose; juce::String last;
};

// The two rows of touch pads: which envelopes a touched knob starts, and in which modulation slots it is used.
class TouchPads : public juce::Component, public juce::TooltipClient
{
public:
    explicit TouchPads(const Finder& find)
    {
        static const char* e[6] = { "cc_117", "nrpn_0_13", "nrpn_0_27", "nrpn_0_41", "nrpn_0_55", "nrpn_0_69" }; for (auto* i : e) env.push_back(find(i));
        for (int k = 0; k < 20; ++k) { const juce::String b = k < 9 ? "nrpn_1_" : "nrpn_2_"; const int o = k < 9 ? 83 + 5 * k : 5 * (k - 9); touch.push_back(find(b + juce::String(o + 2))); source.push_back(find(b + juce::String(o))); dest.push_back(find(b + juce::String(o + 4))); }
        for (int i = 0; i < 8; ++i) finger.push_back(find("nrpn_60_" + juce::String(i))); setBounds(351, 331, 938, 84); setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }
    static int touchOf(int v) { return v < 1 ? 0 : (v - 1) % 8 + 1; }
    bool envUsed(int t) const { for (auto* p : env) if (p && touchOf(juce::roundToInt(pget(p))) == t) return true; return false; }
    bool modUsed(int t) const { for (auto* p : touch) if (p && juce::roundToInt(pget(p)) == t) return true; return false; }
    bool touched(int t) const { auto* p = finger[(size_t) (t - 1)]; return p && pget(p) >= 64; }
    bool any() const { for (int t = 1; t <= 8; ++t) if (envUsed(t) || modUsed(t)) return true; return false; }
    void refresh() { int s = 0; for (int t = 1; t <= 8; ++t) s = s * 8 + envUsed(t) + 2 * modUsed(t) + 4 * touched(t); if (s != last) { last = s; repaint(); } }
    static juce::Rectangle<float> pad(int t, int row) { return { 118.25f * (float) (t - 1), row ? 44.0f : 0.0f, 110.0f, 40.0f }; }
    void paint(juce::Graphics& g) override
    {
        for (int t = 1; t <= 8; ++t) for (int row = 0; row < 2; ++row)
        {
            const bool on = row ? modUsed(t) : envUsed(t); const auto r = pad(t, row);
            if (on) g.setGradientFill(juce::ColourGradient(juce::Colour(0xff2D5C9B), 0, r.getY(), juce::Colour(0xff183766), 0, r.getBottom(), false)); else g.setColour(juce::Colour(0xff15171C));
            g.fillRoundedRectangle(r, 4); g.setColour(touched(t) ? juce::Colour(0xff6CC9F5) : juce::Colour(0xff3A3F4A)); g.drawRoundedRectangle(r.reduced(0.5f), 4, touched(t) ? 2.0f : 1.0f);
            g.setColour(on ? juce::Colours::white : juce::Colour(0xff8C93A3)); g.setFont(makeFont(400, false, 11.0f)); g.drawFittedText(row ? "In Mod\nSlot" : "Env\nTrigger", r.toNearestInt(), juce::Justification::centred, 2);
        }
    }
    juce::String getTooltip() override { const auto h = hit(getMouseXYRelative().toFloat()); if (h.first == 0) return {}; const auto n = juce::String(h.first);
        return h.second ? "Modulation slots that use touching knob " + n + ". Click to switch slots on or off." : "Envelopes that start when knob " + n + " is touched. Click to choose. On the synth, Animate TOUCH must be on."; }
    void mouseDown(const juce::MouseEvent& e) override
    {
        const auto h = hit(e.position); const int t = h.first; if (t == 0) return; juce::PopupMenu m; m.setLookAndFeel(&getLookAndFeel());
        if (h.second == 0)
        {
            static const char* n[6] = { "Amp envelope", "Filter envelope", "Envelope 3", "Envelope 4", "Envelope 5", "Envelope 6" }; static const char* w[4] = { "Off", "Re-trigger", "Trigger", "Enable" };
            for (int i = 0; i < 6; ++i) { auto* p = env[(size_t) i]; if (!p) continue; const int v = juce::roundToInt(pget(p)), mine = touchOf(v) == t ? (v - 1) / 8 + 1 : 0; juce::PopupMenu s; for (int k = 0; k < (i ? 4 : 2); ++k) s.addItem(1 + i * 4 + k, w[k], true, k == mine);
                m.addSubMenu(juce::String(n[i]) + (v > 0 && !mine ? " (now on knob " + juce::String(touchOf(v)) + ")" : juce::String()), s, true, juce::Image(), mine > 0); }
            ask(m, t, 0, [this, t](int r) { const int i = (r - 1) / 4, k = (r - 1) % 4; auto* p = env[(size_t) i]; if (k == 0 && touchOf(juce::roundToInt(pget(p))) != t) return; put(p, k == 0 ? 0 : (k - 1) * 8 + t); });
        }
        else
        {
            for (int k = 0; k < 20; ++k) { const int v = juce::roundToInt(pget(touch[(size_t) k])), d = juce::roundToInt(pget(dest[(size_t) k])), s = juce::roundToInt(pget(source[(size_t) k]));
                m.addItem(1 + k, "Slot " + juce::String(k + 1) + ": " + modSourceNames()[juce::jlimit(0, modSourceNames().size() - 1, s)] + " to " + modDestNames()[juce::jlimit(0, modDestNames().size() - 1, d)] + (v > 0 && v != t ? "  (knob " + juce::String(v) + ")" : juce::String()), true, v == t); }
            ask(m, t, 1, [this, t](int r) { auto* p = touch[(size_t) (r - 1)]; put(p, juce::roundToInt(pget(p)) == t ? 0 : t); });
        }
    }
private:
    static std::pair<int, int> hit(juce::Point<float> p) { for (int t = 1; t <= 8; ++t) for (int r = 0; r < 2; ++r) if (pad(t, r).contains(p)) return { t, r }; return { 0, 0 }; }
    void ask(juce::PopupMenu& m, int t, int row, std::function<void(int)> then) { m.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(localAreaToGlobal(pad(t, row).toNearestInt())), [safe = juce::Component::SafePointer<TouchPads>(this), then](int r) { if (safe != nullptr && r > 0) { then(r); safe->repaint(); } }); }
    static void put(juce::RangedAudioParameter* p, int v) { if (!p) return; p->beginChangeGesture(); pset(p, (float) v); p->endChangeGesture(); }
    std::vector<juce::RangedAudioParameter*> env, touch, source, dest, finger; int last = -1;
};

// The summaries at the right of the menu rows. Everything is read from the controls, nothing is an example.
inline void paintMenuRow(juce::Graphics& g, const juce::String& label, juce::Rectangle<float> r, const Finder& find, bool tweaks, const std::function<bool(int)>& touchUsed)
{
    auto v = [&find](const juce::String& id) { return juce::roundToInt(pget(find(id))); }; const juce::Colour on(0xffEEEEEE), off(0xff555A64), pink(0xffE9A8FF); float x = r.getRight() - 8.0f; const float cy = r.getCentreY() - 0.5f;
    auto word = [&](const juce::String& t, juce::Colour c, float px, float gap) { const auto f = makeFont(400, false, px); const float w = textWidth(f, t) + 1.0f; g.setFont(f); g.setColour(c); x -= w; g.drawText(t, juce::Rectangle<float>(x - 2, cy - 9, w + 4, 18), juce::Justification::centred, false); x -= gap; };
    if (label == "Voice") { static const char* n[5] = { "Mono", "Mono AG", "Poly 1", "Poly 2", "Mono 2" }; word(n[juce::jlimit(0, 4, v("cc_3"))], pink, 13, 7); word("Unison", v("cc_14") > 0 ? pink : off.brighter(0.4f), 13, 7); word("Portamento", v("cc_5") > 0 ? pink : off.brighter(0.4f), 13, 7); }
    else if (label.startsWith("Filter"))
    {
        const bool two = label.endsWithChar('2'); const char* ids[3] = { two ? "cc_80" : "cc_63", two ? "cc_85" : "cc_71", two ? "cc_83" : "cc_74" }; static const char* names[3] = { "D", "R", "F" };
        for (int i = 0; i < 3; ++i) { word(names[i], juce::Colour(0xffC9CED8), 12, 2); x -= 13; const float a0 = juce::degreesToRadians(-135.0f), f = (float) v(ids[i]) / 127.0f; juce::Path a, b; a.addCentredArc(x + 6.5f, cy, 5, 5, 0, a0, -a0, true); b.addCentredArc(x + 6.5f, cy, 5, 5, 0, a0, a0 + f * juce::degreesToRadians(270.0f), true);
            g.setColour(off); g.strokePath(a, juce::PathStrokeType(2.6f)); g.setColour(on); if (f > 0.01f) g.strokePath(b, juce::PathStrokeType(2.6f)); x -= 5; }
        word(filterType(v(two ? "cc_82" : "cc_68")).name, juce::Colours::white, 13, 0);
    }
    else if (label == "Modulation") for (int k = 0; k < 20; ++k) { const juce::String b = k < 9 ? "nrpn_1_" : "nrpn_2_"; const int o = k < 9 ? 83 + 5 * k : 5 * (k - 9); const bool used = v(b + juce::String(o + 3)) != 64 && (v(b + juce::String(o)) + v(b + juce::String(o + 1)) + v(b + juce::String(o + 2))) > 0; g.setColour(used ? on : juce::Colour(0xff3A3D44)); g.fillEllipse(r.getRight() - 97.0f + 9.0f * (float) (k % 10), cy - 6.5f + 8.0f * (float) (k / 10), 5, 5); }
    else if (label == "Envelopes")
    {
        static const char* e[6][4] = { { "cc_73", "cc_75", "cc_70", "cc_72" }, { "nrpn_0_1", "nrpn_0_2", "nrpn_0_3", "nrpn_0_4" }, { "nrpn_0_15", "nrpn_0_16", "nrpn_0_17", "nrpn_0_18" }, { "nrpn_0_29", "nrpn_0_30", "nrpn_0_31", "nrpn_0_32" }, { "nrpn_0_43", "nrpn_0_44", "nrpn_0_45", "nrpn_0_46" }, { "nrpn_0_57", "nrpn_0_58", "nrpn_0_59", "nrpn_0_60" } };
        for (int i = 0; i < 6; ++i) { const float x0 = r.getRight() - 128.0f + 42.0f * (float) (i % 3), y1 = cy - 1.5f + 11.0f * (float) (i / 3) , h = 8, a = (float) v(e[i][0]) / 127 * 10, d = (float) v(e[i][1]) / 127 * 10, s = (float) v(e[i][2]) / 127, rel = (float) v(e[i][3]) / 127 * 10; juce::Path p; p.startNewSubPath(x0, y1); p.lineTo(x0 + a, y1 - h); p.lineTo(x0 + a + d, y1 - h * s); p.lineTo(x0 + 24, y1 - h * s); p.lineTo(x0 + 24 + rel, y1); g.setColour(on); g.strokePath(p, juce::PathStrokeType(1.2f)); }
    }
    else if (label == "LFOs") for (int l = 0; l < 3; ++l)
    {
        const int w = v("nrpn_0_" + juce::String(70 + 9 * l)); const juce::Rectangle<float> b(r.getRight() - 153.0f + 51.0f * (float) l, cy - 7, 42, 14); juce::Path p;
        for (int i = 0; i <= 60; ++i) { const float t = (float) i / 30.0f, f = t - std::floor(t); const float y = w == 0 ? std::sin(juce::MathConstants<float>::twoPi * f) : w == 1 ? (f < 0.5f ? 4 * f - 1 : 3 - 4 * f) : w == 2 ? 2 * f - 1 : w == 3 ? (f < 0.5f ? 1.0f : -1.0f) : (float) (((int) (t * 4) * (w % 5 + 2) + w) % 7) / 3.0f - 1.0f; const float px = b.getX() + b.getWidth() * (float) i / 60.0f, py = b.getCentreY() - y * 6.0f; if (i) p.lineTo(px, py); else p.startNewSubPath(px, py); }
        g.setColour(on); g.strokePath(p, juce::PathStrokeType(1.4f));
    }
    else if (label == "Animate") { bool any = false; for (int t = 1; t <= 8; ++t) any |= touchUsed(t); word("Touch", any ? juce::Colours::white : off, 14.5f, 6); word("Tweak", tweaks ? juce::Colours::white : off, 14.5f, 8); for (int t = 8; t >= 1; --t) word(juce::String(t), touchUsed(t) ? juce::Colours::white : off, 14.5f, 3); }
    else if (label == "Effects") { word("Arp", (v("nrpn_1_61") & 1) ? juce::Colours::white : off, 14.5f, 6); word("Vocoder", (v("nrpn_1_55") & 1) ? juce::Colours::white : off, 14.5f, 8); for (int s = 5; s >= 1; --s) word(juce::String(s), v("nrpn_0_" + juce::String(98 + s)) > 0 ? juce::Colours::white : off, 14.5f, 3); }
}
inline juce::String menuRowState(const juce::String& label, const Finder& find)   // cheap check whether a row must be drawn again
{
    juce::String s; auto add = [&](const juce::String& id) { s << juce::roundToInt(pget(find(id))) << ","; }; juce::ignoreUnused(label);
    for (int c : { 3, 5, 14, 63, 68, 70, 71, 72, 73, 74, 75, 80, 82, 83, 85, 117 }) add("cc_" + juce::String(c)); for (int n : { 1, 2, 3, 4, 13, 27, 41, 55, 69, 70, 79, 88, 99, 100, 101, 102, 103 }) add("nrpn_0_" + juce::String(n)); for (int e : { 15, 29, 43, 57 }) for (int i = 0; i < 4; ++i) add("nrpn_0_" + juce::String(e + i)); add("nrpn_1_61"); add("nrpn_1_55");
    for (int k = 0; k < 20; ++k) for (int i = 0; i < 4; ++i) add((k < 9 ? "nrpn_1_" : "nrpn_2_") + juce::String((k < 9 ? 83 + 5 * k : 5 * (k - 9)) + i)); return s;
}
}
