// Drives the real plugin window with a pretend mouse against a pretend synth: every control must be reachable, move its parameter and
// send MIDI. Also checks the fallback for a synth that ignores a kind of message. Writes a picture of every page when given a folder.
#include "../src/Plugin.cpp"
#include <iostream>
#include "SimUltraNova.h"

static int fails = 0, checks = 0;
static void ok(bool c, const juce::String& what) { ++checks; if (!c) { ++fails; std::cout << "FAIL " << what << "\n"; } }
static void run(int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); }
template <class T> static void collect(juce::Component& c, std::vector<T*>& v) { for (auto* k : c.getChildren()) { if (auto* t = dynamic_cast<T*>(k)) v.push_back(t); collect(*k, v); } }
static juce::MouseEvent ev(juce::Component& c, juce::Point<float> at, juce::Point<float> down, bool dragged)
{ const auto t = juce::Time::getCurrentTime(); return { juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier, 0.5f, 0, 0, 0, 0, &c, &c, t, down, t, 1, dragged }; }
static void drag(juce::Component& c, juce::Point<float> from, juce::Point<float> by)
{ c.mouseDown(ev(c, from, from, false)); for (int i = 1; i <= 4; ++i) c.mouseDrag(ev(c, from + by * (float(i) / 4.0f), from, true)); c.mouseUp(ev(c, from + by, from, true)); }

struct Synth   // answers "current sound" and takes CC, and NRPN unless told not to
{
    dev::Raw sound = dev::initPatch(); bool nrpnWorks = true; SimUltraNova rules; int dumps = 0, stored = 0;
    void pump(CtlProcessor& p, juce::MidiBuffer& in)
    {
        juce::AudioBuffer<float> a(2, 512); juce::MidiBuffer m; m.swapWith(in); p.processBlock(a, m);
        for (const auto e : m)
        {
            const auto* d = e.data; const dev::Raw r(d, d + e.numBytes);
            if (r == dev::requestCurrent()) { auto s = sound; s[7] = 0; in.addEvent(s.data(), int(s.size()), 0); }
            else if (r.size() == 14 && r[7] == 0x41 && r[8] == 0x21) { auto s = dev::initPatch(); s[7] = 1; s[11] = r[11]; s[12] = r[12]; s[lib::kNameOff] = uint8_t('A' + r[11] - 1); s[lib::kNameOff + 1] = uint8_t('0' + r[12] % 10); in.addEvent(s.data(), int(s.size()), 0); ++stored; }
            else if (dev::isPatch(r)) { sound = r; ++dumps; }
            else if (e.numBytes == 3 && (d[0] & 0xF0) == 0xB0)
            {
                std::memset(rules.ccSet, 0, sizeof rules.ccSet); std::memset(rules.nrpnSet, 0, sizeof rules.nrpnSet); rules.receive(d[0], d[1], d[2]);
                for (int i = 0; i < 128; ++i) if (rules.ccSet[i]) dev::putValue(sound, "cc_" + std::to_string(i), rules.cc[i]);
                if (nrpnWorks) for (int b = 0; b < 128; ++b) for (int i = 0; i < 128; ++i) if (rules.nrpnSet[b][i]) dev::putValue(sound, "nrpn_" + std::to_string(b) + "_" + std::to_string(i), rules.nrpn[b][i]);
            }
        }
    }
};

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui; const auto lib = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("unova_window_test"); lib.deleteRecursively(); lib.createDirectory();
    auto p = std::make_unique<CtlProcessor>(); p->midiChoice = CtlProcessor::kOff; p->soundChoice = CtlProcessor::kOff; p->libraryRoot = lib.getFullPathName(); p->prepareToPlay(48000, 512);
    std::unique_ptr<juce::AudioProcessorEditor> edOwner(p->createEditor()); auto* ed = dynamic_cast<unova::Editor*>(edOwner.get()); ed->setVisible(true);
    Synth synth; juce::MidiBuffer in; auto live = [&](int ms) { for (int i = 0; i < ms; i += 10) { run(10); synth.pump(*p, in); } }; live(1500);
    std::vector<unova::Content*> cs; collect(*ed, cs); ok(cs.size() == 1, "window"); auto& content = *cs[0]; ok(content.linked, "the synth answers");
    auto par = [&](const char* id) { for (auto& s : p->slots) if (s.param->paramID == id) return s.param; return (juce::AudioParameterInt*) nullptr; };
    // is this control on top at its middle?
    auto reach = [&](juce::Component& c, const juce::String& what)
    { const auto mid = content.getLocalPoint(&c, c.getLocalBounds().getCentre()); auto* at = content.getComponentAt(mid); ok(at == &c || c.isParentOf(at), what + " is covered at " + mid.toString()); };
    auto each = [&](const juce::String& page)
    {
        std::vector<unova::Knob*> k; collect(content, k); int n = 0; std::vector<juce::Component::SafePointer<unova::Knob>> safe(k.begin(), k.end());
        for (auto& q : safe)
        {
            if (q == nullptr || !q->isVisible() || !q->isEnabled()) continue; const auto what = page + " knob " + juce::String(++n) + " (" + q->getTooltip().upToFirstOccurrenceOf(":", false, false) + ")"; reach(*q, what);
            const double was = q->getValue(); const bool up = was < (q->getMinimum() + q->getMaximum()) / 2; const auto m = q->getLocalBounds().toFloat().getCentre(); drag(*q, m, { 0, up ? -160.0f : 160.0f });
            if (q != nullptr) ok(q->getValue() != was, what + " does not turn");
        }
        std::vector<unova::Field*> f; collect(content, f); for (auto* q : f) reach(*q, page + " box " + q->getTooltip()); std::vector<unova::Dropdown*> d; collect(content, d); for (auto* q : d) reach(*q, page + " list " + q->getTooltip());
        std::vector<unova::Bar*> b; collect(content, b); for (auto* q : b) reach(*q, page + " bar " + q->getTooltip()); std::vector<unova::Fader*> fa; collect(content, fa); for (auto* q : fa) reach(*q, page + " fader " + q->getTooltip());
        std::vector<unova::EnvGraph*> g; collect(content, g); for (auto* q : g) reach(*q, page + " envelope graph"); std::vector<unova::BitSwitch*> bs; collect(content, bs); for (auto* q : bs) reach(*q, page + " switch " + q->getTooltip());
        std::vector<unova::FxValue*> v; collect(content, v); for (auto* q : v) reach(*q, page + " value " + q->getTooltip()); std::vector<unova::WaveDial*> w; collect(content, w); for (auto* q : w) reach(*q, page + " waveform"); std::vector<unova::FilterDial*> fd; collect(content, fd); for (auto* q : fd) reach(*q, page + " filter window"); std::vector<unova::LfoWindow*> lw; collect(content, lw); for (auto* q : lw) reach(*q, page + " LFO window");
        std::cout << page << ": " << n << " knobs, " << f.size() << " boxes, " << d.size() << " lists, " << b.size() << " bars, " << v.size() << " effect values\n"; live(60);
    };
    auto shot = [&](const juce::String& n) { if (argc < 2) return; run(120); juce::FileOutputStream o(juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]).getChildFile(n + ".png")); o.setPosition(0); o.truncate(); juce::PNGImageFormat().writeImageToStream(ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.5f), o); };
    for (const char* page : { "osc", "filter", "mod", "animate" }) { ed->showPage(page); live(100); shot(page); each(page); }
    for (int fx = 0; fx < 15; ++fx)   // the settings of every effect
    {
        *par("nrpn_0_99") = fx; live(150); ed->showPage("fx"); live(50); if (fx == 9) shot("fx"); if (fx == 14) shot("fx-gator"); each("fx " + unova::fxNames()[fx]);
        std::vector<unova::FxValue*> v; collect(content, v); const auto ks = unova::fxKnobs(fx); { std::vector<unova::Knob*> k; collect(content, k); for (size_t i = 0; i < ks.size(); ++i) ok(k[i]->getTooltip().startsWith(ks[i].label + ":"), "tooltip of " + ks[i].label + ": " + k[i]->getTooltip()); } ok(v.size() == ks.size(), "fx values");
        for (size_t i = 0; i < v.size() && i < ks.size(); ++i) { auto* q = par(ks[i].id.toRawUTF8()); const int was = q->get(); drag(*v[i], v[i]->getLocalBounds().toFloat().getCentre(), { 0, was < (ks[i].lo + ks[i].top() + 1) / 2 ? -40.0f : 40.0f }); ok(q->get() != was, unova::fxNames()[fx] + " value " + ks[i].label); }
    }
    ed->showPage("osc"); live(50); { std::vector<unova::WaveDial*> w; collect(content, w); auto* q = par("cc_19"); *q = 10; live(60); const auto m = w[0]->getLocalBounds().toFloat().getCentre();
        w[0]->mouseDown(ev(*w[0], m, m, false)); w[0]->mouseDrag(ev(*w[0], m + juce::Point<float>(0, -35), m, true)); ok(q->get() == 15, "waveform scrolls while held: " + juce::String(q->get())); shot("osc-scroll"); w[0]->mouseUp(ev(*w[0], m, m, true)); live(60);
        std::vector<unova::WavePicker*> pk; collect(content, pk); ok(pk.empty(), "no picker after a drag"); drag(*w[0], m, { 0, 0 }); pk.clear(); collect(content, pk); ok(pk.size() == 1, "click opens the picker"); content.closePicker(); }
    // the synth took it, and the log says so
    live(1500); *par("nrpn_1_22") = 11; live(1500); ok(dev::valueIn(synth.sound, "nrpn_1_22") == 11, "reverb decay arrives"); ok(synth.dumps == 0, "a synth that takes the knobs never gets a whole sound"); ok(lib.getChildFile("knob-log.txt").loadFileAsString().contains("nrpn_1_22: sent 11, synth has 11, taken"), "log");
    // the banks of the synth: read once, seen while they come in, no copy among the user's own patches
    {
        const auto files = [&] { return lib.getChildFile("My Patches").findChildFiles(juce::File::findFiles, true, "*.syx").size() + lib.getChildFile("Grabbed Patches").findChildFiles(juce::File::findFiles, true, "*.syx").size(); };
        ed->showPage("lib"); live(100); std::vector<unova::LibraryView*> lv; collect(content, lv); ok(lv.size() == 1, "librarian"); auto& v = *lv[0]; const int had = files(); shot("lib-start");
        v.openSynthBank(0); live(200); ok(v.shownPatches() > 0 && v.shownPatches() < 128, "patches show while they are read: " + juce::String(v.shownPatches())); shot("lib-reading");
        v.openSynthBank(1); live(100); v.openSynthBank(0); for (int i = 0; i < 100 && synth.stored < 256; ++i) live(200); live(300); ok(v.shownBank() == 0 && v.shownPatches() == 128, "the view stays on the bank that was clicked"); ok(synth.stored == 256, "bank B was read after it: " + juce::String(synth.stored));
        ok(files() == had, "reading makes no copies"); v.openSynthBank(1); live(50); ok(v.shownPatches() == 128 && synth.stored == 256, "a known bank is there at once, without reading"); shot("lib-bank");
        ed->showPage("osc"); live(50); ed->showPage("lib"); live(50); lv.clear(); collect(content, lv); lv[0]->openSynthBank(0); ok(lv[0]->shownPatches() == 128 && synth.stored == 256, "still known when the page opens again");
    }
    ed->link.chooseSound("My input"); ed->link.chooseMidi("off"); ed->onChosenWidth(1000); *p->channelParam = 2; p->shownSend = 2; CtlProcessor::remember("send_channel", "2");
    edOwner = nullptr;
    {   // a new instance starts with the last setup, a project keeps its own
        auto n = std::make_unique<CtlProcessor>(); ok(n->soundChoice == "My input" && n->midiChoice == "off" && n->editorWidth == 1000 && n->channelParam->get() == 2, "a new instance starts with the last setup");
        { std::unique_ptr<juce::AudioProcessorEditor> e(n->createEditor()); ok(e->getWidth() == 1000, "window size: " + juce::String(e->getWidth())); }
        n->soundChoice = {}; n->editorWidth = 1500; juce::MemoryBlock mb; n->getStateInformation(mb); auto o = std::make_unique<CtlProcessor>(); o->setStateInformation(mb.getData(), int(mb.getSize())); ok(o->soundChoice.isEmpty() && o->editorWidth == 1500, "a project keeps its own");
    }
    // the DAW's side-chain input: heard when chosen or when there is no USB sound, silent when Off, never twice
    {
        auto q = std::make_unique<CtlProcessor>(); q->midiChoice = CtlProcessor::kOff; q->prepareToPlay(48000, 512); ok(q->getBusCount(true) == 1 && !q->getPluginHasMainInput() && !q->isInputMain(0), "side-chain input");
        auto level = [&](int channels) { juce::MidiBuffer m; float l = 0, r = 0; for (int k = 0; k < 6; ++k) { juce::AudioBuffer<float> b(2, 512); b.clear(); for (int c = 0; c < channels; ++c) for (int i = 0; i < 512; ++i) b.setSample(c, i, c ? -0.25f : 0.5f); q->processBlock(b, m); l = b.getSample(0, 511); r = b.getSample(1, 511); } return std::pair<float, float>(l, r); };
        q->setSoundChoice("daw"); ok(level(2) == std::pair<float, float>(0.5f, -0.25f), "from the DAW, unchanged"); ok(q->peak.exchange(0) > 0.49f, "the meter shows it"); ok(q->soundText() == "From the DAW", q->soundText());
        q->setSoundChoice("off"); ok(level(2) == std::pair<float, float>(0.0f, 0.0f), "off is silent"); q->setSoundChoice({}); ok(level(2).first == 0.5f, "no USB sound: the DAW's input by itself"); q->setSoundChoice("My input"); ok(level(2).first == 0.0f, "another input: not both");
        float jump = 0, last = 0; juce::MidiBuffer m; for (int k = 0; k < 6; ++k) { if (k == 2) q->setSoundChoice("daw"); if (k == 4) q->setSoundChoice("off"); juce::AudioBuffer<float> b(2, 512); for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::fill(b.getWritePointer(c), 1.0f, 512); q->processBlock(b, m); for (int i = 0; i < 512; ++i) { jump = juce::jmax(jump, std::abs(b.getSample(0, i) - last)); last = b.getSample(0, i); } } ok(jump < 0.01f, "no click when switching: " + juce::String(jump));
        auto lay = [&](juce::AudioChannelSet i, juce::AudioChannelSet o) { juce::AudioProcessor::BusesLayout l; l.inputBuses.add(i); l.outputBuses.add(o); return q->setBusesLayout(l); }; const auto st = juce::AudioChannelSet::stereo(), mo = juce::AudioChannelSet::mono(), no = juce::AudioChannelSet::disabled(); q->setSoundChoice("daw");
        ok(lay(mo, st) && level(1) == std::pair<float, float>(0.5f, 0.5f), "mono input on both sides"); ok(lay(no, st) && level(2).first == 0.0f, "input switched off"); ok(q->soundText().contains("off"), "and the box says so"); ok(lay(st, mo) && std::abs(level(2).first - 0.125f) < 1e-6f, "mono output");
        ok(nova::UsbSound::plain("no channels") == "In use by another program", "plain words");
    }
    // a synth that ignores NRPN gets the value inside the sound; its other values stay
    {
        auto p2 = std::make_unique<CtlProcessor>(); p2->midiChoice = CtlProcessor::kOff; p2->soundChoice = CtlProcessor::kOff; p2->libraryRoot = lib.getFullPathName(); p2->prepareToPlay(48000, 512); std::unique_ptr<juce::AudioProcessorEditor> e2(p2->createEditor());
        Synth s2; s2.nrpnWorks = false; juce::MidiBuffer i2; auto live2 = [&](int ms) { for (int i = 0; i < ms; i += 10) { run(10); s2.pump(*p2, i2); } }; live2(1800); const auto before = s2.sound;
        for (auto& s : p2->slots) if (s.param->paramID == "nrpn_1_22") *s.param = 33; live2(2500); ok(dev::valueIn(s2.sound, "nrpn_1_22") == 33, "fallback: the value arrives"); ok(dev::soundDiff(before, s2.sound) == 1, "fallback: nothing else changes"); ok(s2.dumps == 1, "fallback: sent once, " + juce::String(s2.dumps));
    }
    std::cout << checks << " checks, " << fails << " failed\n"; p = nullptr; return fails ? 1 : 0;
}
