// UltraNova USB Helper: the window you double click. Install, Remove, and how the connection is. --install / --remove work without a window.
#include <juce_gui_basics/juce_gui_basics.h>
#include "BinaryData.h"
#include "Setup.h"
#include <iostream>
namespace {
const juce::Colour bg0 { 0xff1f2126 }, bg1 { 0xff111216 }, ink { 0xfff4f5f7 }, dim { 0xffa9adb8 }, mint { 0xff02ebba }, pink { 0xffff1383 }, grey { 0xff33363f };
struct Look : juce::LookAndFeel_V4 {
    juce::Font getTextButtonFont(juce::TextButton&, int h) override { return juce::Font(juce::FontOptions(juce::jmin(19.f, (float) h * .42f), juce::Font::bold)); }
    void drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour& c, bool hi, bool down) override { auto r = b.getLocalBounds().toFloat().reduced(1.f); g.setColour(down ? c.darker(.2f) : hi ? c.brighter(.15f) : c); g.fillRoundedRectangle(r, 9.f); g.setColour(juce::Colours::white.withAlpha(b.hasKeyboardFocus(true) ? .7f : .14f)); g.drawRoundedRectangle(r, 9.f, 1.2f); }
};
class Panel : public juce::Component, private juce::Thread, private juce::Timer {
public:
    Panel() : Thread("setup") {
        for (auto* b : { &main, &second, &close }) { addAndMakeVisible(*b); b->setLookAndFeel(&look); }
        paintButton(close, "Close", grey); close.onClick = [] { juce::JUCEApplication::getInstance()->systemRequestedQuit(); };
        main.onClick = [this] { go(false); }; second.onClick = [this] { go(true); }; setSize(560, 400); home(); startTimer(700);
    }
    ~Panel() override { stopThread(200000); for (auto* b : { &main, &second, &close }) b->setLookAndFeel(nullptr); }
    bool busy() const { return isThreadRunning(); }
    void paint(juce::Graphics& g) override {
        g.setGradientFill({ bg0, 0, 0, bg1, 0, (float) getHeight(), false }); g.fillAll(); g.drawImage(icon, { 40.f, 36.f, 104.f, 104.f }, juce::RectanglePlacement::centred);
        g.setColour(ink); g.setFont(juce::FontOptions(33.f, juce::Font::bold)); g.drawText("UltraNova USB Helper", 164, 46, 370, 44, juce::Justification::left);
        g.setColour(dim); g.setFont(juce::FontOptions(18.f)); g.drawText("Version " HELPER_VERSION "   Studio 87", 164, 94, 360, 26, juce::Justification::left);
        g.setColour(headCol); g.setFont(juce::FontOptions(23.f, juce::Font::bold)); g.drawFittedText(head, 40, 164, 480, 34, juce::Justification::left, 1);
        g.setColour(dim); g.setFont(juce::FontOptions(17.f)); g.drawFittedText(body, 40, 202, 480, 92, juce::Justification::topLeft, 4, 1.f);
    }
    void resized() override { main.setBounds(40, 318, second.isVisible() ? 230 : 330, 50); second.setBounds(280, 318, 110, 50); close.setBounds(second.isVisible() ? 400 : 380, 318, second.isVisible() ? 120 : 140, 50); }
private:
    static void paintButton(juce::TextButton& b, const juce::String& t, juce::Colour c) { b.setButtonText(t); b.setColour(juce::TextButton::buttonColourId, c); b.setColour(juce::TextButton::textColourOffId, c.getPerceivedBrightness() > .55f ? juce::Colour(0xff101114) : ink); }
    void say(const juce::String& h, const juce::String& b, juce::Colour c) { if (h == head && b == body) return; head = h; body = b; headCol = c; repaint(); }
    void home() {
        const bool there = unh::Setup::installed(); paintButton(main, there ? "Install again" : "Install", mint); paintButton(second, "Remove", grey); second.setVisible(there); failedText.clear();
        if (!there) say("Ready to install.", "Gives the UltraNova a normal MIDI port on Linux before 7.4. It starts by itself when you log in. Asks for your password once, for the USB connection. MIDI only: the sound still comes through the audio cables.", ink);
        resized(); timerCallback();
    }
    void timerCallback() override {
        if (busy() || failedText.isNotEmpty() || !unh::Setup::installed()) return;
        const int s = unh::Setup::state(); say(s == 4 ? "Installed and connected." : s < 0 ? "Installed, but not running." : "Installed.", s < 0 ? juce::String("Press Install again to start it.") : unh::Setup::status(), s == 4 ? mint : ink);
    }
    void go(bool rem) { if (busy()) return; removing = rem; failedText.clear(); for (auto* b : { &main, &second, &close }) b->setEnabled(false); say(rem ? "Removing..." : "Installing...", "Your system may ask for your password.", dim); startThread(); }
    void run() override {
        const auto r = removing ? unh::Setup::remove() : unh::Setup::install(BinaryData::ultranovahelper, (size_t) BinaryData::ultranovahelperSize); if (!r.failed() && !removing) sleep(900);
        juce::MessageManager::callAsync([p = juce::Component::SafePointer<Panel>(this), r] { if (!p) return; p->waitForThreadToExit(2000); for (auto* b : { &p->main, &p->second, &p->close }) b->setEnabled(true); p->home(); if (r.failed()) { p->failedText = r.getErrorMessage(); p->say("Not finished.", p->failedText, pink); } });
    }
    Look look; juce::Image icon = juce::ImageFileFormat::loadFrom(BinaryData::icon_png, (size_t) BinaryData::icon_pngSize); juce::TextButton main, second, close; juce::String head, body, failedText; juce::Colour headCol = ink; bool removing = false;
};
struct Window : juce::DocumentWindow {
    Window() : DocumentWindow("UltraNova USB Helper", bg1, closeButton | minimiseButton) { setUsingNativeTitleBar(true); setContentOwned(new Panel, true); const auto i = juce::ImageFileFormat::loadFrom(BinaryData::icon_png, (size_t) BinaryData::icon_pngSize); setIcon(i); if (auto* p = getPeer()) p->setIcon(i); setResizable(false, false); centreWithSize(getWidth(), getHeight()); setVisible(true); }
    void closeButtonPressed() override { if (!static_cast<Panel*>(getContentComponent())->busy()) juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
};
struct App : juce::JUCEApplication {
    const juce::String getApplicationName() override { return "UltraNova USB Helper"; } const juce::String getApplicationVersion() override { return HELPER_VERSION; } bool moreThanOneInstanceAllowed() override { return true; }
    void initialise(const juce::String& line) override {
        if (line.contains("--install") || line.contains("--remove")) { const auto r = line.contains("--install") ? unh::Setup::install(BinaryData::ultranovahelper, (size_t) BinaryData::ultranovahelperSize) : unh::Setup::remove(); std::cout << (r.failed() ? "failed: " + r.getErrorMessage() : juce::String("done")) << std::endl; setApplicationReturnValue(r.failed() ? 1 : 0); quit(); return; }
        win = std::make_unique<Window>();
    }
    void shutdown() override { win.reset(); }
    std::unique_ptr<Window> win;
};
}
START_JUCE_APPLICATION(App)
