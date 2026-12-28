// The bottom strip: which synth port and sound the plugin uses, the level of the synth's sound, and a keyboard that plays the synth.
#pragma once
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace unova
{
struct LinkHooks
{
    std::function<juce::String()> midiText, soundText, midiChoice, soundChoice; std::function<bool()> problem, soundOpen; bool hasDaw = false; std::function<juce::StringArray()> midiNames, soundNames;
    std::function<void(const juce::String&)> chooseMidi, chooseSound; std::function<void(int, int)> key; std::function<bool(int)> lit; std::function<float()> peak;
};

class Strip : public juce::Component, public juce::TooltipClient, private juce::Timer
{
public:
    static constexpr int kLow = 36, kHigh = 96, kWhites = 36;   // C1 to C6
    Strip(LinkHooks& h, std::function<juce::Font(float)> f, bool app) : hooks(h), font(std::move(f)), standalone(app) { setWantsKeyboardFocus(app); startTimerHz(30); }
    void paint(juce::Graphics& g) override
    {
        const auto r = getLocalBounds(); g.setGradientFill(juce::ColourGradient(juce::Colour(0xff26272B), 0, 0, juce::Colour(0xff15161A), 0, (float) r.getHeight(), false)); g.fillRect(r); g.setColour(juce::Colour(0xff0B0B0C)); g.fillRect(r.withHeight(2));
        box(g, midiBox(), "Synth", shownMidi, bad); box(g, soundBox(), "Sound", shownSound, false); meter(g);
        for (int n = kLow; n <= kHigh; ++n) if (!black(n)) { const auto k = keyRect(n).toFloat(); const bool on = down[n]; g.setGradientFill(juce::ColourGradient(on ? juce::Colour(0xff6CC9F5) : juce::Colour(0xffF1F2F4), 0, k.getY(), on ? juce::Colour(0xff398BC4) : juce::Colour(0xffC6CAD1), 0, k.getBottom(), false)); g.fillRoundedRectangle(k.reduced(0.7f, 0), 3.0f);
            if (n % 12 == 0) { g.setColour(juce::Colour(0xff3A3B40)); g.setFont(font(10.0f)); g.drawText("C" + juce::String(n / 12 - 2), k.withTrimmedTop(k.getHeight() - 16), juce::Justification::centred, false); } }
        for (int n = kLow; n <= kHigh; ++n) if (black(n)) { const auto k = keyRect(n).toFloat(); const bool on = down[n]; g.setColour(juce::Colour(0xff08080A)); g.fillRoundedRectangle(k, 2.5f); g.setColour(on ? juce::Colour(0xff398BC4) : juce::Colour(0xff2B2D33)); g.fillRoundedRectangle(k.reduced(2.0f, 0).withTrimmedBottom(5), 2.0f); }
    }
    void mouseDown(const juce::MouseEvent& e) override
    {
        const auto p = e.getPosition(); if (standalone) grabKeyboardFocus();
        if (midiBox().contains(p)) { menu(true); return; } if (soundBox().contains(p)) { menu(false); return; }
        play(keyAt(p), p);
    }
    void mouseDrag(const juce::MouseEvent& e) override { if (held >= 0) { const int n = keyAt(e.getPosition()); if (n != held && n >= 0) play(n, e.getPosition()); } }
    void mouseUp(const juce::MouseEvent&) override { stop(); }
    // Computer keys play notes in the app only: inside a DAW the DAW owns the keyboard.
    bool keyPressed(const juce::KeyPress& k) override { const auto c = juce::CharacterFunctions::toLowerCase((juce::juce_wchar) k.getKeyCode()); if (c == 'z' || c == 'x') { octave = juce::jlimit(1, 6, octave + (c == 'x' ? 1 : -1)); return true; } return juce::String(kKeys).containsChar(c); }
    bool keyStateChanged(bool) override
    {
        if (!standalone) return false; bool any = false; const juce::String ks(kKeys);
        for (int i = 0; i < ks.length(); ++i) { const bool d = hasKeyboardFocus(true) && juce::KeyPress::isKeyCurrentlyDown(juce::CharacterFunctions::toUpperCase(ks[i])); if (d && typed[i] < 0) { typed[i] = juce::jlimit(0, 127, 12 * octave + 12 + i); send(typed[i], 100); any = true; } else if (!d && typed[i] >= 0) { send(typed[i], 0); typed[i] = -1; any = true; } }
        return any;
    }
    void focusLost(FocusChangeType) override { for (auto& t : typed) if (t >= 0) { send(t, 0); t = -1; } }
    juce::String getTooltip() override
    {
        const auto p = getMouseXYRelative();
        if (midiBox().contains(p)) return standalone ? "In the app the MIDI port is set with the Options button at the top left." : bad ? "The plugin cannot open the UltraNova's MIDI port. If it says in use, switch the UltraNova off in the DAW's MIDI settings and close the UltraNova app: only one program can use the port on Windows." : "The MIDI port the plugin uses to talk to the synth. Click to choose.";
        if (soundBox().contains(p)) return shownSound.startsWith("In use") ? "Another program, often the DAW itself, already uses this sound card, so the plugin cannot open it too. Click, choose From the DAW, then pick the synth's input in the side-chain box your DAW shows for this plugin." : shownSound.startsWith("From the DAW") ? "The DAW sends the synth's sound to the plugin. In the DAW, pick the audio interface input the synth is plugged into as this plugin's side-chain input." : "Where the plugin gets the synth's sound: the UltraNova's own USB audio, the DAW (its side-chain input), another input, or off. Click to choose.";
        if (meterBox().expanded(0, 10).contains(p)) return "Level of the synth's sound in this plugin, in dB.";
        return keyAt(p) >= 0 ? juce::String("Click or drag to play the synth. Lower on a key is louder.") + (standalone ? " Computer keys A to K play too, Z and X change the octave." : "") : juce::String();
    }
private:
    static constexpr const char* kKeys = "awsedftgyhujk";
    static bool black(int n) { const int k = n % 12; return k == 1 || k == 3 || k == 6 || k == 8 || k == 10; }
    juce::Rectangle<int> midiBox() const { return { 10, 8, 270, 23 }; } juce::Rectangle<int> soundBox() const { return { 10, 35, 270, 23 }; } juce::Rectangle<int> meterBox() const { return { 18, 65, 254, 8 }; }
    juce::Rectangle<int> keyRect(int n) const
    {
        const float x0 = 302.0f, w = ((float) getWidth() - x0 - 12.0f) / kWhites; int white = 0; for (int i = kLow; i < n; ++i) white += !black(i);
        if (n >= kLow && black(n)) return juce::Rectangle<float>(x0 + (float) white * w - w * 0.3f, 10, w * 0.6f, 52).toNearestInt(); return juce::Rectangle<float>(x0 + (float) white * w, 10, w, (float) getHeight() - 20.0f).toNearestInt();
    }
    int keyAt(juce::Point<int> p) const { for (int pass = 0; pass < 2; ++pass) for (int n = kLow; n <= kHigh; ++n) if (black(n) == (pass == 0) && keyRect(n).contains(p)) return n; return -1; }
    void send(int n, int v) { if (hooks.key) hooks.key(n, v); }
    void play(int n, juce::Point<int> p) { stop(); if (n < 0) return; const auto k = keyRect(n); held = n; send(n, juce::jlimit(30, 127, 30 + 97 * (p.y - k.getY()) / juce::jmax(1, k.getHeight() - 10))); }
    void stop() { if (held >= 0) send(held, 0); held = -1; }
    void box(juce::Graphics& g, juce::Rectangle<int> r, const juce::String& label, const juce::String& text, bool warn)
    {
        g.setColour(juce::Colour(0xff0B0E16)); g.fillRoundedRectangle(r.toFloat(), 4.0f); g.setColour(warn ? juce::Colour(0xffFFD100) : juce::Colour(0xff444A5C)); g.drawRoundedRectangle(r.toFloat().reduced(0.5f), 4.0f, 1.0f); g.setFont(font(12.0f));
        g.setColour(juce::Colour(0xffAEB5C2)); g.drawText(label, r.withTrimmedLeft(8), juce::Justification::centredLeft, false); g.setColour(warn ? juce::Colour(0xffFFD100) : juce::Colour(0xffE8EAF0)); g.drawText(text, r.withTrimmedLeft(56).withTrimmedRight(22), juce::Justification::centredLeft, true);
        juce::Path t; const float x = (float) r.getRight() - 14.0f, y = (float) r.getCentreY(); t.addTriangle(x - 4, y - 2, x + 4, y - 2, x, y + 3); g.setColour(juce::Colour(0xffAEB5C2)); g.fillPath(t);
    }
    static float place(float db) { return juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 63.0f); }
    void meter(juce::Graphics& g)
    {
        const auto m = meterBox().toFloat(); g.setColour(juce::Colour(0xff05070D)); g.fillRoundedRectangle(m, 2.0f); const float f = place(level);
        const auto part = [&](float a, float b, juce::uint32 c) { const float x0 = m.getX() + m.getWidth() * a, x1 = m.getX() + m.getWidth() * juce::jmin(b, f); if (x1 > x0) { g.setColour(juce::Colour(c)); g.fillRect(x0, m.getY(), x1 - x0, m.getHeight()); } };
        part(0, place(-12), 0xff6CC9F5); part(place(-12), place(0), 0xffA43DFF); part(place(0), 1, 0xffFF1383); g.setFont(font(9.0f));
        for (int db : { -60, -48, -36, -24, -12, 0 }) { const float x = m.getX() + m.getWidth() * place((float) db); g.setColour(juce::Colour(0xff6F80AC)); g.fillRect(x, m.getBottom(), 1.0f, 3.0f); g.setColour(juce::Colour(0xff9FB4E8)); g.drawText(juce::String(db), juce::Rectangle<float>(x - 14, m.getBottom() + 3, 28, 11), juce::Justification::centred, false); }
    }
    void menu(bool midi)
    {
        if (midi && standalone) return; auto choose = midi ? hooks.chooseMidi : hooks.chooseSound; if (!choose) return; const auto names = midi ? hooks.midiNames() : hooks.soundNames(); const auto cur = midi ? hooks.midiChoice() : hooks.soundChoice();
        juce::PopupMenu m; m.setLookAndFeel(&getLookAndFeel()); m.addItem(1, midi ? "Find the UltraNova by itself" : "The UltraNova's USB sound", true, cur.isEmpty()); m.addItem(2, midi ? "Off: send MIDI through the DAW" : "Off", true, cur == "off"); if (!midi && hooks.hasDaw) m.addItem(3, "From the DAW: this plugin's side-chain input", true, cur == "daw"); m.addSeparator();
        for (int i = 0; i < names.size(); ++i) m.addItem(10 + i, names[i], true, cur == names[i]); if (names.isEmpty()) m.addItem(9, midi ? "No MIDI ports found" : "No sound inputs found", false);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(localAreaToGlobal(midi ? midiBox() : soundBox())), [safe = juce::Component::SafePointer<Strip>(this), choose, names](int r) { if (safe == nullptr || r < 1) return; if (r == 1) choose({}); else if (r == 2) choose("off"); else if (r == 3) choose("daw"); else if (r >= 10) choose(names[r - 10]); });
    }
    void timerCallback() override
    {
        if (!isShowing()) return; bool dirty = false; const float pk = hooks.peak ? hooks.peak() : 0.0f, db = juce::Decibels::gainToDecibels(pk, -100.0f), next = db > level ? db : juce::jmax(-100.0f, level - 1.2f); if (std::abs(next - level) > 0.05f) { level = next; repaint(meterBox().expanded(4, 2)); }
        if (hooks.midiText) { const auto t = hooks.midiText(); const bool b = hooks.problem && hooks.problem(); if (t != shownMidi || b != bad) { shownMidi = t; bad = b; dirty = true; } } if (hooks.soundText) { const auto t = hooks.soundText(); if (t != shownSound) { shownSound = t; dirty = true; } }
        if (hooks.lit) for (int n = kLow; n <= kHigh; ++n) { const bool d = hooks.lit(n); if (d != down[n]) { down[n] = d; repaint(keyRect(n).expanded(12, 0)); } } if (dirty) repaint(0, 0, 296, getHeight());
    }
    LinkHooks& hooks; std::function<juce::Font(float)> font; bool standalone, bad = false; juce::String shownMidi, shownSound; float level = -100; bool down[128] {}; int held = -1, octave = 4; int typed[13] { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };
};
}
