// UltraNova Controller controller plugin (Studio 87). Sends and receives the MIDI CC / NRPN listed in map/params.csv.
// Parameters are automatable. Incoming CC from the device moves the parameters; the plugin never echoes it back.
#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <map>
#include <memory>
#include "BinaryData.h"
#include "MidiCore.h"
#include "Device.h"
#include "SynthLink.h"
#include "ui/UnovaUi.h"
#include <clap-juce-extensions/clap-juce-extensions.h>

namespace
{
constexpr int kMaxParams = 640;     // the whole map (about 480) plus headroom
constexpr size_t kMsgsPerBlock = 48;   // at most this many MIDI messages per audio block (16 NRPNs), so a device is never flooded

// What a value is called, for the DAW's automation lanes: the same words as in the window. Anything without a known name stays a number.
juce::String valueWord(const juce::String& id, const juce::String& name, int v)
{
    using namespace unova; const auto pick = [v](const juce::StringArray& a) { return v < a.size() ? a[v] : juce::String(v); }; const auto is = [&](std::initializer_list<const char*> l) { for (auto* c : l) if (id == c) return true; return false; };
    if (is({ "cc_19", "cc_29", "cc_41" })) return waveName(v);
    if (id == "cc_14") return pick({ "Off", "2 voices", "3 voices", "4 voices" });
    if (id == "cc_3") return pick(polyNames());
    if (id == "cc_12") return pick(portaNames());
    if (id == "cc_57") return pick(noiseNames());
    if (id == "cc_17" || name.endsWith("Phase Offset")) return pick(phaseNames());
    if (id == "cc_18") return v == 0 ? juce::String("Off") : pick(noteNames());
    if (is({ "cc_58", "cc_59" })) return (v > 64 ? "+" : "") + juce::String(v - 64) + " dB";
    if (is({ "cc_65", "cc_81", "nrpn_1_0", "nrpn_1_3" })) return pick(driveNames());
    if (is({ "cc_68", "cc_82" })) return v < 14 ? juce::String(filterType(v).name) : juce::String(v);
    if (id == "nrpn_1_65") return pick(arpNames());
    if (is({ "nrpn_1_62", "nrpn_1_66" })) return juce::String(v + 1);
    if (is({ "nrpn_1_63" })) return v + 1 < syncNames().size() ? syncNames()[v + 1] : juce::String(v);
    if (id == "nrpn_1_49") return v >= 4 && v - 3 < syncNames().size() ? syncNames()[v - 3] : juce::String(v);
    if (name.contains("Effect Select")) return pick(fxNames());
    if (name.endsWith("Touch Enable")) return v == 0 ? juce::String("Off") : v < 9 ? "Touch " + juce::String(v) : juce::String(v);
    if (id == "nrpn_1_67") return pick({ "Off", "On" });
    if (id == "cc_60") return pick({ "Bypass", "Single", "Series", "Parallel", "Parallel 2", "Drum" });
    if (id == "nrpn_0_97") return pick({ "1+2+3+4+5", "1>(2+3+4+5)", "1>2>(3+4+5)", "1>2>3>(4+5)", "1>2>3>4>5", "1>2 +3>4+5", "1>2>3 +4+5", "1>2>3>4 +5" });
    if (name.startsWith("Lfo") && name.endsWith("Waveform")) return pick(lfoNames());
    if (name.endsWith("Rate Sync") || name.endsWith("Delay Sync") || name.endsWith("Sync Time")) return pick(syncNames());
    if (name.startsWith("ModMatrix")) { if (name.contains("Source")) return pick(modSourceNames()); if (name.contains("Destination")) return pick(modDestNames()); if (name.contains("Depth")) return (v > 64 ? "+" : "") + juce::String(v - 64); }
    if (id.startsWith("nrpn_")) for (int e = 1; e < 15; ++e) for (auto& k : fxKnobs(e)) if (k.id == id) return k.text(v);
    for (auto* c : { "cc_26", "cc_28", "cc_37", "cc_40", "cc_48", "cc_50" }) if (id == c) return (v > 64 ? "+" : "") + juce::String(v - 64);
    return juce::String(v);
}
ctl::ParseResult loadMap()
{
    return ctl::parseMap(std::string(BinaryData::params_csv, size_t(BinaryData::params_csvSize)));
}
}

class CtlProcessor : public juce::AudioProcessor, public juce::VST3ClientExtensions, public clap_juce_extensions::clap_juce_audio_processor_capabilities, public dev::Port, private juce::AudioProcessorParameter::Listener, private juce::Timer
{
public:
    CtlProcessor() : AudioProcessor(buses()), mapRes(loadMap()), decoder(mapRes.params), outbox(mapRes.params)
    {
        auto ch = std::make_unique<juce::AudioParameterInt>(juce::ParameterID{ "midi_channel", 1 }, "MIDI channel", 1, 16, 1);
        channelParam = ch.get(); addParameter(ch.release());
        for (auto& p : mapRes.params)
        {
            if (p.kind == ctl::Kind::Pair || int(slots.size()) >= kMaxParams) continue;
            // Global / audio setup values (master tune, power-up patch, protect, routing) are never automated: a host lane must not rewrite the unit's setup
            auto ip = std::make_unique<juce::AudioParameterInt>(juce::ParameterID{ p.id, 1 }, p.name, p.minV, p.maxV, p.defV,
                                                                juce::AudioParameterIntAttributes().withAutomatable(!p.isGlobal())
                                                                    .withStringFromValueFunction([id = juce::String(p.id), nm = juce::String(p.name)](int v, int) { return valueWord(id, nm, v); })
                                                                    .withValueFromStringFunction([id = juce::String(p.id), nm = juce::String(p.name)](const juce::String& t) { for (int v = 0; v < 128; ++v) if (valueWord(id, nm, v).equalsIgnoreCase(t.trim())) return v; return t.getIntValue(); }));
            Slot s; s.param = ip.get(); s.map = int(&p - mapRes.params.data()); slots.push_back(s);
            addParameter(ip.release());
        }
        // Added after the map parameters so no existing parameter moves. 0 = same channel as sending (the default).
        auto inCh = std::make_unique<juce::AudioParameterInt>(juce::ParameterID{ "midi_in_channel", 1 }, "MIDI input channel (0 = same as send)", 0, 16, 0,
                                                              juce::AudioParameterIntAttributes().withAutomatable(false));
        inChannelParam = inCh.get(); addParameter(inCh.release());
        pending = std::make_unique<std::atomic<int>[]>(slots.size()); lastRecv = std::make_unique<std::atomic<int>[]>(slots.size()); incoming = std::make_unique<std::atomic<int>[]>(slots.size()); known = std::make_unique<std::atomic<bool>[]>(slots.size());
        for (size_t i = 0; i < slots.size(); ++i) { pending[i] = -1; lastRecv[i] = -1; incoming[i] = -1; known[i] = false; slots[i].param->addListener(this); }
        link.onReceive = [this](const juce::uint8* d, int n)
        {
            bool used; { const juce::SpinLock::ScopedLockType l(inLock); used = fromSynth(d, n); }
            if (used || n < 2 || n > 3 || d[0] >= 0xF0 || (d[0] & 0xF0) == 0xC0) return; int a, na, b, nb; fromKeys.prepareToWrite(1, a, na, b, nb); if (na + nb < 1) return;
            played[size_t(na ? a : b)] = { d[0], d[1], n > 2 ? d[2] : juce::uint8(0) }; fromKeys.finishedWrite(1);
        };
        link.collect = [this](juce::MidiBuffer& m) { const juce::SpinLock::ScopedLockType l(outLock); toSynth(m, 12); };
        useMine(); startTimerHz(30);
    }
    // In a DAW there is a second way for the synth's sound to come in: a side-chain input the DAW fills, for example with the audio
    // interface's inputs the synth is plugged into. The app has none, or it would open the microphone.
    static BusesProperties buses()
    {
        const auto out = BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true);
        return juce::PluginHostType::getPluginLoadedAs() == wrapperType_Standalone ? out : out.withInput("Synth sound", juce::AudioChannelSet::stereo(), true);
    }
    bool getPluginHasMainInput() const override { return false; }   // VST3 and CLAP: a side chain, not the track's own signal
    bool isInputMain(int) override { return false; }
    // What the user set up last: window size, synth port, sound input and MIDI channels. A new instance starts with it; a project keeps its own.
    static juce::File mineFile() { return unova::defaultLibraryRoot().getSiblingFile("my-setup.txt"); }
    static std::map<juce::String, juce::String> mine() { std::map<juce::String, juce::String> m; for (auto& l : juce::StringArray::fromLines(mineFile().loadFileAsString())) if (l.containsChar('=')) m[l.upToFirstOccurrenceOf("=", false, false)] = l.fromFirstOccurrenceOf("=", false, false); return m; }
    static void remember(const juce::String& key, const juce::String& value)
    { auto m = mine(); if (const auto it = m.find(key); it != m.end() && it->second == value) return; m[key] = value; juce::String t; for (auto& e : m) t << e.first << "=" << e.second << "\n"; mineFile().getParentDirectory().createDirectory(); mineFile().replaceWithText(t); }
    void useMine()
    {
        const auto m = mine(); const auto get = [&m](const char* k) { const auto it = m.find(k); return it == m.end() ? juce::String() : it->second; };
        midiChoice = get("synth_port"); setSoundChoice(get("synth_sound")); if (const int w = get("window").getIntValue(); w >= 674 && w <= 2696) editorWidth = w;
        if (const int c = get("send_channel").getIntValue(); c >= 1 && c <= 16) *channelParam = c; if (const int c = get("receive_channel").getIntValue(); c >= 0 && c <= 16) *inChannelParam = c;
        shownSend = channelParam->get(); shownReceive = inChannelParam->get();
    }
    int shownSend = 1, shownReceive = 0;
    ~CtlProcessor() override { stopTimer(); link.close(); sound.close(); for (auto& s : slots) s.param->removeListener(this); }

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
        applying = true;   // these moves are not "the last control you touched"
        dev::forEachValue(r, [this](const char* id, int v)
        { for (size_t i = 0; i < slots.size(); ++i) if (mapRes.params[size_t(slots[i].map)].id == id) { const auto rg = slots[i].param->getRange(); incoming[i] = juce::jlimit(rg.getStart(), rg.getEnd(), v); break; } });
    }
    int program() override { return prog.load(); }
    unsigned programSeq() override { return progSeq.load(); }
    int bank() override { return bankAt.load(); }
    void selectPatch(int b, int n) override { n &= 127; if (b >= 0 && b < 4) bankAt = b; else b = -1; prog = n; progOut = (b + 1) << 7 | n; }
    void locate(int b, int n) override { if (b >= 0 && b < 4 && n >= 0 && n < 128) { bankAt = b; prog = n; } }
    // Bank select as the UltraNova uses it: controller 32, 1 = bank A to 4 = bank D
    bool bankMessage(int cc, int v) { if (cc != 32) return cc == 0; if (v >= 1 && v <= 4) bankAt = v - 1; return true; }
    void queryProgram() override { askProgram = true; }
    int slotOf(const std::string& id) const { for (size_t i = 0; i < slots.size(); ++i) if (mapRes.params[size_t(slots[i].map)].id == id) return int(i); return -1; }
    int global(const std::string& id) override { const int i = slotOf(id); return i < 0 || !known[size_t(i)].load() ? -1 : slots[size_t(i)].param->get(); }
    void setGlobal(const std::string& id, int v) override   // always sends, also when the control already shows this value
    { const int i = slotOf(id); if (i < 0) return; auto& p = *slots[size_t(i)].param; v = juce::jlimit(p.getRange().getStart(), p.getRange().getEnd(), v); if (p.get() != v) lastRecv[size_t(i)] = v; p = v; known[size_t(i)] = true; pending[size_t(i)] = v; lastTouched = i; }
    std::vector<std::pair<std::string, int>> takeMoved() override { std::vector<std::pair<std::string, int>> v(sentNow.begin(), sentNow.end()); sentNow.clear(); return v; }
    unsigned heard() override { return heardCount.load(); }
    std::string lastValueText() override { const int i = lastTouched; return i < 0 ? std::string() : slots[size_t(i)].param->getCurrentValueAsText().toStdString(); }
    std::pair<std::string, int> lastMoved() override { const int i = lastTouched; return i < 0 ? std::pair<std::string, int>{ {}, 0 } : std::pair<std::string, int>{ mapRes.params[size_t(slots[size_t(i)].map)].name, slots[size_t(i)].param->get() }; }
    unova::Here here;   // the patch the window shows; kept while the window is closed
    juce::uint32 blocksRun() const { return blocks.load() + link.ticks.load(); }   // stands still when the host or the standalone app has no audio running, and then no MIDI moves either

    void prepareToPlay(double, int) override { if (!link.connected()) decoder.reset(); soundTried = false; dawGain.reset(getSampleRate() > 0 ? getSampleRate() : 48000.0, 0.01); dawGain.setCurrentAndTargetValue(takesDaw() ? 1.0f : 0.0f); }
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& l) const override { const auto o = l.getMainOutputChannelSet(); const auto i = l.getChannelSet(true, 0); return (i.isDisabled() || i == juce::AudioChannelSet::stereo() || i == juce::AudioChannelSet::mono()) && (o == juce::AudioChannelSet::stereo() || o == juce::AudioChannelSet::mono()); }

    // One message from the synth: a control change moves a control, a Novation dump goes to the librarian. Returns true when it was used up here.
    bool fromSynth(const juce::uint8* d, int n)
    {
        if (n < 1) return true;
        if (d[0] < 0xF8) heardCount.fetch_add(1);   // clock and active sensing do not count
        if (dev::isNovation(d, size_t(n))) { storeSysex(d, n); return true; }   // for the librarian and never passed on: a dump sent straight back could be taken as a write
        const int ch = (d[0] & 15) + 1, kind = d[0] & 0xF0; if (d[0] >= 0xF0 || !ctl::channelAccepted(inChannelParam->get(), ch, channelParam->get())) return false;
        if (kind == 0xB0 && n > 2)
        {
            if (bankMessage(d[1], d[2])) return false;
            if (auto e = decoder.feedCC(d[1], d[2])) for (size_t i = 0; i < slots.size(); ++i) if (slots[i].map == e->paramIndex) { incoming[i] = e->value; known[i] = true; break; }
            return true;
        }
        if (kind == 0xC0 && n > 1) { prog = d[1]; progSeq.fetch_add(1); }
        if ((kind == 0x90 || kind == 0x80) && n > 2) lit[d[1] & 127] = kind == 0x90 && d[2] > 0;
        return false;
    }
    // Everything the plugin itself wants to send now: librarian messages, patch changes, moved controls.
    void toSynth(juce::MidiBuffer& midi, size_t most)
    {
        if (const int len = sysexOutLen.load(std::memory_order_acquire); len > 0) { midi.addEvent(sysexOut.data(), len, 0); sysexOutLen.store(0, std::memory_order_release); }
        if (const int n = progOut.exchange(-1); n >= 0) { if (n >> 7) midi.addEvent(juce::MidiMessage::controllerEvent(channelParam->get(), 32, n >> 7), 0); midi.addEvent(juce::MidiMessage::programChange(channelParam->get(), n & 127), 0); }
        if (askProgram.exchange(false)) for (const auto& q : ctl::nrpn(channelParam->get(), 63, 0, 1)) midi.addEvent(juce::MidiMessage(q.status, q.d1, q.d2), 0);
        while (keyFifo.getNumReady() > 0) { int a, na, b, nb; keyFifo.prepareToRead(1, a, na, b, nb); const int k = keys[size_t(na ? a : b)]; keyFifo.finishedRead(1); const int note = k >> 8, vel = k & 127; midi.addEvent(vel ? juce::MidiMessage::noteOn(channelParam->get(), note, juce::uint8(vel)) : juce::MidiMessage::noteOff(channelParam->get(), note), 0); }
        outbox.setChannel(channelParam->get());
        for (size_t i = 0; i < slots.size(); ++i) { const int v = pending[i].exchange(-1); if (v >= 0) outbox.set(size_t(slots[i].map), v); }
        ctl::Msg out[kMsgsPerBlock]; const size_t n = outbox.drain(out, juce::jmin(most, kMsgsPerBlock));
        for (size_t k = 0; k < n; ++k) { const juce::uint8 bytes[3] = { out[k].status, out[k].d1, out[k].d2 }; midi.addEvent(bytes, out[k].len, 0); }
    }

    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        juce::ScopedNoDenormals nd; soundFromDaw(audio); blocks.fetch_add(1);
        const bool standalone = wrapperType == wrapperType_Standalone;
        if (!standalone && link.connected())
        {
            // The plugin holds the synth's port itself: notes and controllers from the track go to the synth, on the synth's channel.
            const double now = juce::Time::getMillisecondCounterHiRes(), ms = 1000.0 / juce::jmax(1.0, getSampleRate()); const auto ch = juce::uint8(channelParam->get() - 1);
            for (const auto meta : midi)
            {
                if (meta.numBytes < 2 || meta.numBytes > 3 || meta.data[0] >= 0xF0) continue;
                juce::uint8 d[3] = { juce::uint8((meta.data[0] & 0xF0) | ch), meta.data[1], meta.numBytes > 2 ? meta.data[2] : juce::uint8(0) }; const int kind = d[0] & 0xF0;
                if (kind == 0xB0) bankMessage(d[1], d[2]);
                if (kind == 0xC0) { prog = d[1]; progSeq.fetch_add(1); }
                if (kind == 0x90 || kind == 0x80) lit[d[1] & 127] = kind == 0x90 && d[2] > 0;
                link.at(now + meta.samplePosition * ms, d, meta.numBytes);
            }
            midi.clear();
            while (fromKeys.getNumReady() > 0) { int a, na, b, nb; fromKeys.prepareToRead(1, a, na, b, nb); const auto e = played[size_t(na ? a : b)]; fromKeys.finishedRead(1); midi.addEvent(e.data(), (e[0] & 0xF0) == 0xD0 ? 2 : 3, 0); }   // what is played on the synth itself, for a track that records it
        }
        else
        {
            juce::MidiBuffer passthru; { const juce::SpinLock::ScopedTryLockType l(inLock); if (l.isLocked()) for (const auto meta : midi) if (!fromSynth(meta.data, meta.numBytes) && !standalone) passthru.addEvent(meta.data, meta.numBytes, meta.samplePosition); }   // in the standalone app passing on would echo the synth's own notes back to it
            midi.swapWith(passthru); const juce::SpinLock::ScopedTryLockType l(outLock); if (l.isLocked()) toSynth(midi, kMsgsPerBlock);
        }
        sound.addTo(audio); float pk = 0; for (int c = 0; c < audio.getNumChannels(); ++c) pk = juce::jmax(pk, audio.getMagnitude(c, 0, audio.getNumSamples()));
        float was = peak.load(); while (pk > was && !peak.compare_exchange_weak(was, pk)) {}
    }

    // Turns the block into what the DAW sent on the side-chain input, or into silence. Input and output share the same channels.
    void soundFromDaw(juce::AudioBuffer<float>& audio)
    {
        const int in = juce::jmin(getChannelCountOfBus(true, 0), audio.getNumChannels()), out = juce::jmin(getChannelCountOfBus(false, 0), audio.getNumChannels()), n = audio.getNumSamples(); dawGain.setTargetValue(takesDaw() ? 1.0f : 0.0f);
        if (in < 1 || (!dawGain.isSmoothing() && dawGain.getTargetValue() <= 0.0f)) { dawGain.skip(n); audio.clear(); return; }
        if (in == 1 && out == 2) audio.copyFrom(1, 0, audio, 0, 0, n); else if (in == 2 && out == 1) { audio.addFrom(0, 0, audio, 1, 0, n); audio.applyGain(0, 0, n, 0.5f); }
        dawGain.applyGain(audio, n); for (int c = out; c < audio.getNumChannels(); ++c) audio.clear(c, 0, n);
    }
    // Chosen in the Sound box, or by itself while the synth's own USB sound is not there. Never together with an input the plugin opened: the synth would be heard twice.
    bool takesDaw() const { return dawMode.load() == 2 || (dawMode.load() == 1 && !sound.isRunning()); }
    void setSoundChoice(const juce::String& n) { soundChoice = n; dawMode = n == kDaw ? 2 : n.isEmpty() ? 1 : 0; }
    juce::SmoothedValue<float> dawGain; std::atomic<int> dawMode { 1 };   // 0 no, 1 when there is no USB sound, 2 yes

    // ----- connection to the synth (message thread) -----
    static constexpr const char* kOff = "off"; static constexpr const char* kDaw = "daw";
    nova::SynthPort link; nova::UsbSound sound; juce::String midiChoice, soundChoice; std::atomic<float> peak { 0 }; std::array<std::atomic<bool>, 128> lit {};
    void playKey(int note, int vel) { int a, na, b, nb; keyFifo.prepareToWrite(1, a, na, b, nb); if (na + nb < 1) return; keys[size_t(na ? a : b)] = note << 8 | juce::jlimit(0, 127, vel); keyFifo.finishedWrite(1); lit[size_t(note & 127)] = vel > 0; }
    void connectMidi() { if (wrapperType == wrapperType_Standalone) return; if (midiChoice == kOff) { link.close(); return; } link.open(midiChoice); }
    void connectSound() { const bool none = soundChoice == kOff || soundChoice == kDaw; if (none || getSampleRate() <= 0) { sound.close(); if (none) sound.error.clear(); return; } sound.open(soundChoice, getSampleRate(), getBlockSize()); }
    void keepConnected()   // twice a second, on the message thread
    {
        if (getSampleRate() > 0 && !soundTried) { soundTried = true; connectSound(); }
        const auto list = juce::MidiOutput::getAvailableDevices(); juce::String sig; for (auto& d : list) sig << d.identifier << "|";
        const bool changed = sig != midiSig; midiSig = sig;
        if (wrapperType != wrapperType_Standalone && midiChoice != kOff)
        {
            if (link.connected() && changed && !link.stillThere()) { link.close(); link.state = nova::SynthPort::State::Missing; }
            else if (!link.connected() && (changed || ++retry >= 6)) { retry = 0; connectMidi(); }
        }
        if (sound.isOpen() && ++logWait >= 20) { logWait = 0; const auto r = sound.report(); if (r.isNotEmpty()) { const auto f = unova::defaultLibraryRoot().getChildFile("sound-log.txt"); f.getParentDirectory().createDirectory(); f.replaceWithText(r); } }
        if (sound.isOpen()) soundWait = 0; if (soundChoice != kOff && soundChoice != kDaw && soundTried && (sound.lost() || (!sound.isOpen() && (changed || (++soundWait % 8 == 0 && soundWait <= 80))))) connectSound();   // a busy or late input: once more every four seconds, for forty seconds
    }
    // The synth hangs on the USB cable, but this Linux gives it no MIDI port (its driver is in Linux 7.4 and newer). Looked at every two seconds at most.
    static bool pluggedInWithoutDriver()
    {
       #if JUCE_LINUX
        static juce::uint32 at = 0; static bool there = false; const auto now = juce::Time::getMillisecondCounter(); if (at != 0 && now - at < 2000) return there; at = now | 1u; there = false;
        for (const auto& d : juce::File("/sys/bus/usb/devices").findChildFiles(juce::File::findDirectories, false)) if (d.getChildFile("idVendor").loadFileAsString().trim() == "1235" && d.getChildFile("idProduct").loadFileAsString().trim() == "0011") there = true;
        return there;
       #else
        return false;
       #endif
    }
    juce::String midiText() const
    {
        if (wrapperType == wrapperType_Standalone) return "Set in Options"; using S = nova::SynthPort::State;
        switch (link.state.load()) { case S::Connected: return link.name; case S::Busy: return "Port is in use"; case S::Missing: return pluggedInWithoutDriver() ? "Needs the USB helper" : "Not found"; default: return midiChoice == kOff ? "Off (through the DAW)" : "Connecting..."; }
    }
    juce::String soundText() const { return soundChoice == kOff ? juce::String("Off") : soundChoice == kDaw ? juce::String(getChannelCountOfBus(true, 0) > 0 ? "From the DAW" : "From the DAW: input is off") : sound.isOpen() ? sound.deviceName + ", " + juce::String(juce::roundToInt(sound.delayMs())) + " ms" : sound.error.isNotEmpty() ? sound.error : juce::String("Waiting"); }
    bool midiProblem() const { using S = nova::SynthPort::State; const auto st = link.state.load(); return st == S::Busy || st == S::Missing; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "UltraNova Controller"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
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
        x.setAttribute("synth_port", midiChoice); x.setAttribute("synth_sound", soundChoice);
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
            stateLoaded = true;
            int v = 0;
            if (readInt(*x, "editor_w", 0, 20000, v)) editorWidth = v;
            libraryRoot = x->getStringAttribute("lib_root");
            const auto m = x->getStringAttribute("synth_port", midiChoice), sd = x->getStringAttribute("synth_sound", soundChoice);   // projects of older versions say nothing when nothing was chosen: they get the last setup
            if (m != midiChoice) { midiChoice = m; reconnect = true; } if (sd != soundChoice) { setSoundChoice(sd); soundTried = false; }
            if (readInt(*x, "midi_channel", 1, 16, v)) *channelParam = v;
            if (readInt(*x, "midi_in_channel", 0, 16, v)) *inChannelParam = v;
            shownSend = channelParam->get(); shownReceive = inChannelParam->get();
            for (auto& s : slots) if (readInt(*x, s.param->paramID, s.param->getRange().getStart(), s.param->getRange().getEnd(), v)) setFromState(s, v);
        }
    }

    juce::String libraryRoot;   // folder of the Librarian page; empty means the default (Studio 87/UltraNova Controller/library in the user data folder)
    bool stateLoaded = false; int editorWidth = 0;   // window width the user last chose, kept in the saved state so the window opens the same size next time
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
    std::atomic<int> prog { -1 }, progOut { -1 }, bankAt { -1 }; std::atomic<unsigned> progSeq { 0 }, heardCount { 0 }; std::atomic<bool> askProgram { false }; int lastTouched = -1; bool applying = false;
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
        if (reconnect.exchange(false)) connectMidi();
        if (++slow >= 15)
        {
            slow = 0; keepConnected();
            if (getActiveEditor() != nullptr) { if (const int c = channelParam->get(); c != shownSend) { shownSend = c; remember("send_channel", juce::String(c)); } if (const int c = inChannelParam->get(); c != shownReceive) { shownReceive = c; remember("receive_channel", juce::String(c)); } }
        }
        if (lastSeen.size() != slots.size()) { lastSeen.resize(slots.size()); for (size_t i = 0; i < slots.size(); ++i) { lastSeen[i] = slots[i].param->get(); lastRecv[i] = -1; } }
        // device to host: a parameter set from incoming MIDI is never sent back out
        for (size_t i = 0; i < slots.size(); ++i)
        {
            const int v = incoming[i].exchange(-1); if (v < 0 || slots[i].param->get() == v) continue;
            lastRecv[i] = v; *slots[i].param = v; if (!applying) lastTouched = int(i);
        }
        const bool wasApplying = applying; applying = false;
        // host or UI to device
        for (size_t i = 0; i < slots.size(); ++i)
        {
            const int v = slots[i].param->get(); if (v == lastSeen[i]) continue;
            lastSeen[i] = v; if (!wasApplying) lastTouched = int(i);
            if (lastRecv[i].load() == v) lastRecv[i] = -1; else { pending[i] = v; known[i] = true; const auto& mp = mapRes.params[size_t(slots[i].map)]; if (!mp.isGlobal()) sentNow[mp.id] = v; }
        }
    }

    juce::SpinLock inLock, outLock; juce::AbstractFifo keyFifo { 256 }, fromKeys { 1024 }; std::array<int, 256> keys {}; std::array<std::array<juce::uint8, 3>, 1024> played {};
    int slow = 0, retry = 6, logWait = 0, soundWait = 0; juce::String midiSig; std::atomic<bool> reconnect { false }, soundTried { false };
    ctl::Decoder decoder; ctl::Outbox outbox;
    std::unique_ptr<std::atomic<int>[]> pending, lastRecv, incoming; std::unique_ptr<std::atomic<bool>[]> known;
    std::vector<int> lastSeen; std::map<std::string, int> sentNow;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CtlProcessor)
};

// ----- editor -----
juce::AudioProcessorEditor* CtlProcessor::createEditor()
{
    // The window is built from the mockup. The gear button opens src/ui/ParamsPage.h inside it.
    auto* ed = new unova::Editor(*this);
    ed->restoreWidth(editorWidth); ed->onWidth = [this](int w) { editorWidth = w; }; ed->onChosenWidth = [](int w) { remember("window", juce::String(w)); };
    ed->getLibraryRoot = [this] { return libraryRoot.isNotEmpty() ? juce::File(libraryRoot) : unova::defaultLibraryRoot(); };
    ed->setLibraryRoot = [this](const juce::File& f) { libraryRoot = f.getFullPathName(); };
    ed->params.items = [this]
    {
        std::vector<unova::ParamItem> v;
        for (auto& sl : slots)
        {
            const auto& m = mapRes.params[size_t(sl.map)];
            v.push_back({ sl.param, juce::String(m.name), juce::String(m.group), (m.kind == ctl::Kind::CC ? "CC " + juce::String(m.a) : "NRPN " + juce::String(m.a) + ":" + juce::String(m.b)), m.hwVerified, m.isGlobal() ? std::function<bool()>([this, id = m.id] { return global(id) < 0; }) : std::function<bool()>() });
        }
        return v;
    };
    ed->params.sendAll = [this] { sendAll(); }; ed->params.sendChannel = channelParam; ed->params.receiveChannel = inChannelParam;
    ed->link.midiText = [this] { return midiText(); }; ed->link.soundText = [this] { return soundText(); }; ed->link.problem = [this] { return midiProblem(); };
    ed->link.soundOpen = [this] { return sound.isOpen(); }; ed->link.hasDaw = getBusCount(true) > 0; ed->link.key = [this](int n, int v) { playKey(n, v); }; ed->link.lit = [this](int n) { return lit[size_t(n & 127)].load(); }; ed->link.peak = [this] { return peak.exchange(0.0f); };
    ed->link.midiNames = [] { return nova::SynthPort::names(); }; ed->link.soundNames = [] { return nova::UsbSound::inputs(); };
    ed->link.midiChoice = [this] { return midiChoice; }; ed->link.soundChoice = [this] { return soundChoice; };
    ed->link.chooseMidi = [this](const juce::String& n) { midiChoice = n; remember("synth_port", n); connectMidi(); updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true)); };
    ed->link.chooseSound = [this](const juce::String& n) { setSoundChoice(n); remember("synth_sound", n); connectSound(); updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true)); };
    ed->fresh = !stateLoaded; ed->port = this; ed->here = &here; ed->blocksRun = [this] { return blocksRun(); };
    ed->showPage(std::getenv("UNOVA_PAGE") ? std::getenv("UNOVA_PAGE") : "osc");   // build the first page again now that the hooks exist
    return ed;
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CtlProcessor(); }
