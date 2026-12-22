// UltraNova Controller controller plugin (Studio 87). Sends and receives the MIDI CC / NRPN listed in map/params.csv.
// Parameters are automatable. Incoming CC from the device moves the parameters; the plugin never echoes it back.
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <memory>
#include "BinaryData.h"
#include "MidiCore.h"
#include "Device.h"
#include "ui/UnovaUi.h"
#include "catui/CatFrame.h"
#include "catui/RenderGate.h"

namespace
{
constexpr int kMaxParams = 640;     // the whole map (about 480) plus headroom
constexpr size_t kMsgsPerBlock = 48;   // at most this many MIDI messages per audio block (16 NRPNs), so a device is never flooded

ctl::ParseResult loadMap()
{
    return ctl::parseMap(std::string(BinaryData::params_csv, size_t(BinaryData::params_csvSize)));
}
}

class CtlProcessor : public juce::AudioProcessor, public dev::Port, private juce::AudioProcessorParameter::Listener, private juce::Timer
{
public:
    CtlProcessor() : AudioProcessor(BusesProperties()), mapRes(loadMap()), decoder(mapRes.params), outbox(mapRes.params)
    {
        auto ch = std::make_unique<juce::AudioParameterInt>(juce::ParameterID{ "midi_channel", 1 }, "MIDI channel", 1, 16, 1);
        channelParam = ch.get(); addParameter(ch.release());
        for (auto& p : mapRes.params)
        {
            if (p.kind == ctl::Kind::Pair || int(slots.size()) >= kMaxParams) continue;
            // Global / audio setup values (master tune, power-up patch, protect, routing) are never automated: a host lane must not rewrite the unit's setup
            auto ip = std::make_unique<juce::AudioParameterInt>(juce::ParameterID{ p.id, 1 }, p.name, p.minV, p.maxV, p.defV,
                                                                juce::AudioParameterIntAttributes().withAutomatable(!p.isGlobal()));
            Slot s; s.param = ip.get(); s.map = int(&p - mapRes.params.data()); slots.push_back(s);
            addParameter(ip.release());
        }
        // Added after the map parameters so no existing parameter moves. 0 = same channel as sending (the default).
        auto inCh = std::make_unique<juce::AudioParameterInt>(juce::ParameterID{ "midi_in_channel", 1 }, "MIDI input channel (0 = same as send)", 0, 16, 0,
                                                              juce::AudioParameterIntAttributes().withAutomatable(false));
        inChannelParam = inCh.get(); addParameter(inCh.release());
        pending = std::make_unique<std::atomic<int>[]>(slots.size()); lastRecv = std::make_unique<std::atomic<int>[]>(slots.size()); incoming = std::make_unique<std::atomic<int>[]>(slots.size());
        for (size_t i = 0; i < slots.size(); ++i) { pending[i] = -1; lastRecv[i] = -1; incoming[i] = -1; slots[i].param->addListener(this); }
        startTimerHz(30);
    }
    ~CtlProcessor() override { stopTimer(); for (auto& s : slots) s.param->removeListener(this); }

    const ctl::ParseResult mapRes;
    struct Slot { juce::AudioParameterInt* param = nullptr; int map = 0; };
    std::vector<Slot> slots;
    juce::AudioParameterInt* channelParam = nullptr;      // channel used for sending
    juce::AudioParameterInt* inChannelParam = nullptr;    // channel read when receiving, 0 = same as sending

    // Pushes the plugin's values to the device. Global / audio setup values are left out on purpose.
    void sendAll() { for (size_t i = 0; i < slots.size(); ++i) if (!mapRes.params[size_t(slots[i].map)].isGlobal()) pending[i] = slots[i].param->get(); }

    // ----- the synth side of the librarian (dev::Port, message thread) -----
    bool sendSysex(const dev::Raw& r) override
    {
        if (r.empty() || r.size() > sysexOut.size() || sysexOutLen.load(std::memory_order_acquire) != 0) return false;
        std::copy(r.begin(), r.end(), sysexOut.begin()); sysexOutLen.store(int(r.size()), std::memory_order_release); return true;
    }
    bool popSysex(dev::Raw& r) override
    {
        if (sysexFifo.getNumReady() < 2) return false;
        juce::uint8 h[2]; readFifo(h, 2); r.resize(size_t(h[0] << 8 | h[1])); readFifo(r.data(), int(r.size())); return true;
    }
    // Shows a patch on the controls. Nothing is sent: the synth already has this sound.
    void applyPatch(const dev::Raw& r) override
    {
        dev::forEachValue(r, [this](const char* id, int v)
        { for (size_t i = 0; i < slots.size(); ++i) if (mapRes.params[size_t(slots[i].map)].id == id) { const auto rg = slots[i].param->getRange(); incoming[i] = juce::jlimit(rg.getStart(), rg.getEnd(), v); break; } });
    }
    juce::uint32 blocksRun() const { return blocks.load(); }   // stands still when the host or the standalone app has no audio running, and then no MIDI moves either

    void prepareToPlay(double, int) override { decoder.reset(); }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override { return true; }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        juce::ScopedNoDenormals nd; audio.clear(); blocks.fetch_add(1);
        // 1. incoming from the device: CC messages are consumed here, everything else passes through unchanged
        // only the selected MIDI channel is read; controllers on other channels pass through unchanged
        const int sendCh = channelParam->get();
        juce::MidiBuffer passthru; const bool standalone = wrapperType == wrapperType_Standalone;
        for (const auto meta : midi)
        {
            // Novation SysEx is for the librarian and never passes on: a dump sent straight back could be taken as a write
            if (dev::isNovation(meta.data, size_t(meta.numBytes))) { storeSysex(meta.data, meta.numBytes); continue; }
            const auto msg = meta.getMessage();
            if (msg.isController() && ctl::channelAccepted(inChannelParam->get(), msg.getChannel(), sendCh))
            {
                if (auto e = decoder.feedCC(msg.getControllerNumber(), msg.getControllerValue()))
                    for (size_t i = 0; i < slots.size(); ++i) if (slots[i].map == e->paramIndex) { incoming[i] = e->value; break; }
            }
            else if (!standalone) passthru.addEvent(msg, meta.samplePosition);   // in the standalone app this would echo the synth's own notes back to it
        }
        midi.swapWith(passthru);
        if (const int len = sysexOutLen.load(std::memory_order_acquire); len > 0) { midi.addEvent(sysexOut.data(), len, 0); sysexOutLen.store(0, std::memory_order_release); }
        // 2. outgoing: changed parameters, a few per block
        outbox.setChannel(channelParam->get());
        for (size_t i = 0; i < slots.size(); ++i) { const int v = pending[i].exchange(-1); if (v >= 0) outbox.set(size_t(slots[i].map), v); }
        ctl::Msg out[kMsgsPerBlock]; const size_t n = outbox.drain(out, kMsgsPerBlock); int pos = 0;
        for (size_t k = 0; k < n; ++k)
        { const juce::uint8 bytes[3] = { out[k].status, out[k].d1, out[k].d2 }; midi.addEvent(bytes, out[k].len, juce::jmin(pos++, juce::jmax(0, audio.getNumSamples() - 1))); }
    }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "UltraNova Controller"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return true; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& dest) override
    {
        juce::XmlElement x("STATE"); x.setAttribute("v", 1); x.setAttribute("midi_channel", channelParam->get()); x.setAttribute("midi_in_channel", inChannelParam->get());
        if (editorWidth > 0) x.setAttribute("editor_w", editorWidth); if (libraryRoot.isNotEmpty()) x.setAttribute("lib_root", libraryRoot);
        for (auto& s : slots) x.setAttribute(s.param->paramID, s.param->get());
        copyXmlToBinary(x, dest);
    }
    // Tolerant on purpose: unknown attributes, a newer "v", missing or non-numeric values are skipped, and nothing here sends MIDI.
    void setStateInformation(const void* data, int size) override
    {
        if (data == nullptr || size <= 0) return;
        if (auto x = getXmlFromBinary(data, size))
        {
            if (!x->hasTagName("STATE")) return;
            int v = 0;
            if (readInt(*x, "editor_w", 0, 20000, v)) editorWidth = v;
            libraryRoot = x->getStringAttribute("lib_root");
            if (readInt(*x, "midi_channel", 1, 16, v)) *channelParam = v;
            if (readInt(*x, "midi_in_channel", 0, 16, v)) *inChannelParam = v;
            for (auto& s : slots) if (readInt(*x, s.param->paramID, s.param->getRange().getStart(), s.param->getRange().getEnd(), v)) setFromState(s, v);
        }
    }

    juce::String libraryRoot;   // folder of the Librarian page; empty means the default (Studio 87/UltraNova Controller/library in the user data folder)
    int editorWidth = 0;   // window width the user last chose, kept in the saved state so the window opens the same size next time
private:
    void readFifo(juce::uint8* to, int n)
    { int a, na, b, nb; sysexFifo.prepareToRead(n, a, na, b, nb); std::copy_n(sysexIn.begin() + a, na, to); std::copy_n(sysexIn.begin() + b, nb, to + na); sysexFifo.finishedRead(na + nb); }
    void storeSysex(const juce::uint8* d, int n)   // audio thread, no allocation; a message that does not fit is dropped whole
    {
        if (n > 8192 || sysexFifo.getFreeSpace() < n + 2) return;
        const juce::uint8 h[2] = { juce::uint8(n >> 8), juce::uint8(n & 255) }; int a, na, b, nb; sysexFifo.prepareToWrite(n + 2, a, na, b, nb);
        for (int i = 0; i < n + 2; ++i) sysexIn[size_t(i < na ? a + i : b + i - na)] = i < 2 ? h[i] : d[i - 2];
        sysexFifo.finishedWrite(n + 2);
    }
    juce::AbstractFifo sysexFifo { 65536 }; std::vector<juce::uint8> sysexIn = std::vector<juce::uint8>(65536);
    std::array<juce::uint8, 1024> sysexOut {}; std::atomic<int> sysexOutLen { 0 }; std::atomic<juce::uint32> blocks { 0 };
    static bool readInt(const juce::XmlElement& x, const juce::String& name, int lo, int hi, int& out)
    {
        return x.hasAttribute(name) && ctl::stateInt(x.getStringAttribute(name).trim().toStdString(), lo, hi, out);
    }
    void setFromState(Slot& s, int v)
    {
        const size_t i = size_t(&s - slots.data()); const auto r = s.param->getRange();
        v = juce::jlimit(r.getStart(), r.getEnd(), v); if (s.param->get() == v) return;   // unchanged: remembering it would swallow the next real move to this value
        lastRecv[i] = v; *s.param = v;   // restoring a project does not send MIDI
    }
    void parameterValueChanged(int, float) override {}
    void parameterGestureChanged(int, bool) override {}
    void timerCallback() override
    {
        if (lastSeen.size() != slots.size()) { lastSeen.resize(slots.size()); for (size_t i = 0; i < slots.size(); ++i) { lastSeen[i] = slots[i].param->get(); lastRecv[i] = -1; } }
        // device to host: a parameter set from incoming MIDI is never sent back out
        for (size_t i = 0; i < slots.size(); ++i)
        {
            const int v = incoming[i].exchange(-1); if (v < 0 || slots[i].param->get() == v) continue;
            lastRecv[i] = v; *slots[i].param = v;
        }
        // host or UI to device
        for (size_t i = 0; i < slots.size(); ++i)
        {
            const int v = slots[i].param->get(); if (v == lastSeen[i]) continue;
            lastSeen[i] = v;
            if (lastRecv[i].load() == v) lastRecv[i] = -1; else pending[i] = v;
        }
    }

    ctl::Decoder decoder; ctl::Outbox outbox;
    std::unique_ptr<std::atomic<int>[]> pending, lastRecv, incoming;
    std::vector<int> lastSeen;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CtlProcessor)
};

// ----- editor -----
class ParamRow : public juce::Component
{
public:
    ParamRow(juce::AudioParameterInt& p, const juce::String& info) : label(p.getName(100)), tip(info)
    {
        addAndMakeVisible(label); addAndMakeVisible(slider);
        slider.setSliderStyle(juce::Slider::LinearHorizontal); slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 48, 20);
        attach = std::make_unique<juce::SliderParameterAttachment>(p, slider);
        setTooltip(info);
    }
    void resized() override { auto r = getLocalBounds().reduced(4, 2); label.setBounds(r.removeFromLeft(r.getWidth() * 2 / 5)); slider.setBounds(r); }
    juce::Label label; juce::Slider slider; juce::String tip;
    void setTooltip(const juce::String& t) { label.setTooltip(t); }
    std::unique_ptr<juce::SliderParameterAttachment> attach;
};

class CtlEditor : public juce::AudioProcessorEditor, private juce::ListBoxModel
{
public:
    explicit CtlEditor(CtlProcessor& p) : AudioProcessorEditor(p), proc(p), frame("UltraNova Controller", 760, 560)
    {
        addAndMakeVisible(frame); auto& c = frame.content();
        std::set<juce::String> groups; for (auto& s : proc.slots) groups.insert(juce::String(proc.mapRes.params[size_t(s.map)].group));
        group.addItem("All groups", 1); int id = 2; for (auto& g : groups) group.addItem(g, id++);
        group.setSelectedId(1, juce::dontSendNotification); group.onChange = [this] { rebuild(); };
        filter.setTextToShowWhenEmpty("search", juce::Colours::grey); filter.onTextChange = [this] { rebuild(); };
        sendAll.setButtonText("Send all"); sendAll.setTooltip("Sends the plugin's value of every patch parameter to the device now, replacing the sound being edited. Global / audio setup values are not sent."); sendAll.onClick = [this] { proc.sendAll(); };
        chLabel.setText("MIDI channel", juce::dontSendNotification);
        chSlider.setSliderStyle(juce::Slider::IncDecButtons); chSlider.setTextBoxStyle(juce::Slider::TextBoxLeft, false, 36, 24);
        chAttach = std::make_unique<juce::SliderParameterAttachment>(*proc.channelParam, chSlider);
        int hw = 0, manual = 0; for (auto& s : proc.slots) { hw += proc.mapRes.params[size_t(s.map)].hwVerified; manual++; }
        int pairs = 0; for (auto& q : proc.mapRes.params) pairs += q.kind == ctl::Kind::Pair;
        status.setText(juce::String(manual) + " parameters from the manual, " + juce::String(hw) + " tested on the device" + (pairs ? ", " + juce::String(pairs) + " two-CC controls not supported yet" : "")
                       + ". Turn on CC receive and transmit on the device.", juce::dontSendNotification);
        status.setFont(juce::FontOptions(12.0f));
        for (auto* w : std::initializer_list<juce::Component*>{ &group, &filter, &sendAll, &chLabel, &chSlider, &status, &list }) c.addAndMakeVisible(w);
        list.setModel(this); list.setRowHeight(30);
        frame.header().onInfo = [this] { juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "UltraNova Controller",
            "Free and open source by Studio 87. Values come from the maker's MIDI list. Only messages listed in the map are sent. Support: ko-fi.com/studio87"); };
        rebuild(); setResizable(true, true); getConstrainer()->setFixedAspectRatio(760.0 / 560.0); setResizeLimits(380, 280, 1900, 1400); setSize(760, 560);
    }
    void resized() override
    {
        frame.setBounds(getLocalBounds()); auto r = frame.content().getLocalBounds().reduced(10);
        auto top = r.removeFromTop(28); group.setBounds(top.removeFromLeft(160)); top.removeFromLeft(8); filter.setBounds(top.removeFromLeft(160)); top.removeFromLeft(8);
        sendAll.setBounds(top.removeFromLeft(90)); top.removeFromLeft(8); chLabel.setBounds(top.removeFromLeft(90)); chSlider.setBounds(top.removeFromLeft(90));
        r.removeFromTop(6); status.setBounds(r.removeFromBottom(34)); list.setBounds(r);
    }
private:
    int getNumRows() override { return int(shown.size()); }
    void paintListBoxItem(int, juce::Graphics&, int, int, bool) override {}
    juce::Component* refreshComponentForRow(int row, bool, juce::Component* existing) override
    {
        delete existing; if (row < 0 || row >= int(shown.size())) return nullptr;
        auto& s = proc.slots[size_t(shown[size_t(row)])]; auto& m = proc.mapRes.params[size_t(s.map)];
        juce::String addr = m.kind == ctl::Kind::CC ? "CC " + juce::String(m.a) : "NRPN " + juce::String(m.a) + ":" + juce::String(m.b) + (m.kind == ctl::Kind::NRPN14 ? " (14 bit)" : "");
        return new ParamRow(*s.param, addr + (m.rangeFromManual ? ", range from the manual" : ", range 0 to 127 assumed") + (m.hwVerified ? ", tested on hardware" : ", not tested on hardware yet"));
    }
    void rebuild()
    {
        shown.clear(); const auto g = group.getSelectedId() == 1 ? juce::String() : group.getText(); const auto f = filter.getText().toLowerCase();
        for (size_t i = 0; i < proc.slots.size(); ++i)
        {
            auto& m = proc.mapRes.params[size_t(proc.slots[i].map)];
            if (g.isNotEmpty() && juce::String(m.group) != g) continue;
            if (f.isNotEmpty() && !(juce::String(m.name).toLowerCase().contains(f) || juce::String(m.group).toLowerCase().contains(f))) continue;
            shown.push_back(int(i));
        }
        list.updateContent(); list.repaint();
    }
    CtlProcessor& proc; catui::CatFrame frame; juce::ComboBox group; juce::TextEditor filter; juce::TextButton sendAll; juce::Label chLabel, status; juce::Slider chSlider;
    std::unique_ptr<juce::SliderParameterAttachment> chAttach; juce::ListBox list; std::vector<int> shown;
};

juce::AudioProcessorEditor* CtlProcessor::createEditor()
{
    // The real window is built from the mockup. The list of every parameter (CtlEditor) opens from the gear button.
    auto* ed = new unova::Editor(*this);
    ed->restoreWidth(editorWidth); ed->onWidth = [this](int w) { editorWidth = w; };
    ed->getLibraryRoot = [this] { return libraryRoot.isNotEmpty() ? juce::File(libraryRoot) : unova::defaultLibraryRoot(); };
    ed->setLibraryRoot = [this](const juce::File& f) { libraryRoot = f.getFullPathName(); };
    ed->port = this; ed->blocksRun = [this] { return blocksRun(); };
    ed->showPage(std::getenv("UNOVA_PAGE") ? std::getenv("UNOVA_PAGE") : "osc");   // build the first page again now that the hooks exist
    ed->openAllParameters = [this]
    {
        juce::DialogWindow::LaunchOptions o; o.content.setOwned(new CtlEditor(*this)); o.dialogTitle = "All parameters"; o.componentToCentreAround = nullptr;
        o.dialogBackgroundColour = juce::Colour(0xff161638); o.escapeKeyTriggersCloseButton = true; o.useNativeTitleBar = true; o.resizable = true; o.launchAsync();
    };
    return ed;
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CtlProcessor(); }
