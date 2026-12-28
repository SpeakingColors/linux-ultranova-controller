// The plugin's own connection to the UltraNova, used inside a DAW. DAWs differ a lot in what MIDI a plugin may send (some drop
// SysEx completely), so the plugin opens the synth's MIDI port itself and fetches the synth's USB sound itself.
#pragma once
#include <atomic>
#include <functional>
#include <juce_audio_devices/juce_audio_devices.h>
#include "Resampler.h"

namespace nova
{
// Sound from an audio input of the computer (normally the synth's own USB audio), added to the plugin's output.
class UsbSound : private juce::AudioIODeviceCallback
{
public:
    ~UsbSound() override { close(); }
    static std::unique_ptr<juce::AudioIODeviceType> makeType()
    {
       #if JUCE_WINDOWS
        std::unique_ptr<juce::AudioIODeviceType> t(juce::AudioIODeviceType::createAudioIODeviceType_WASAPI(juce::WASAPIDeviceMode::shared));
       #elif JUCE_MAC
        std::unique_ptr<juce::AudioIODeviceType> t(juce::AudioIODeviceType::createAudioIODeviceType_CoreAudio());
       #else
        std::unique_ptr<juce::AudioIODeviceType> t(juce::AudioIODeviceType::createAudioIODeviceType_ALSA());
       #endif
        if (t) t->scanForDevices(); return t;
    }
    static juce::StringArray inputs() { auto t = makeType(); return t ? t->getDeviceNames(true) : juce::StringArray(); }
    static bool isNova(const juce::String& n) { return n.containsIgnoreCase("ultranova"); }
    // On Linux a sound card another program holds (the DAW or the sound server) reports "no channels".
    static juce::String plain(const juce::String& e) { return e.isEmpty() ? juce::String("Could not open the sound") : e.containsIgnoreCase("no channels") || e.containsIgnoreCase("busy") ? juce::String("In use by another program") : e; }
    // wanted: empty = the UltraNova's own USB audio. Message thread.
    bool open(const juce::String& wanted, double hostRate, int hostBlock)
    {
        close(); auto t = makeType(); if (!t) { error = "No audio system"; return false; }
        juce::String name; for (auto& n : t->getDeviceNames(true)) if (wanted.isEmpty() ? isNova(n) : n == wanted) { name = n; break; }
        if (name.isEmpty()) { error = "No USB sound found"; return false; }
        std::unique_ptr<juce::AudioIODevice> d(t->createDevice({}, name)); if (!d) { error = "Could not open the sound"; return false; }
        double rate = d->getCurrentSampleRate(); const auto rates = d->getAvailableSampleRates(); if (!rates.contains(rate)) rate = rates.contains(hostRate) ? hostRate : rates.isEmpty() ? 48000.0 : rates.getLast();
        juce::BigInteger in; in.setRange(0, juce::jmin(2, juce::jmax(1, d->getInputChannelNames().size())), true);
        const auto err = d->open(in, {}, rate, d->getDefaultBufferSize()); if (err.isNotEmpty() || !d->isOpen()) { error = plain(err); return false; }
        { const juce::SpinLock::ScopedLockType l(lock); bridge.prepare(d->getCurrentSampleRate(), hostRate, d->getCurrentBufferSizeSamples(), hostBlock); }
        device = std::move(d); deviceName = name; error.clear(); active = true; openedAt = juce::Time::getMillisecondCounter(); firstFrames = 0; info = juce::String(device->getCurrentSampleRate(), 0) + " Hz, block " + juce::String(device->getCurrentBufferSizeSamples()) + ", " + juce::String(device->getCurrentBitDepth()) + " bit; DAW " + juce::String(hostRate, 0) + " Hz, block " + juce::String(hostBlock); device->start(this); return true;
    }
    void close() { active = false; if (device) { device->stop(); device->close(); device.reset(); } deviceName.clear(); }
    bool isRunning() const { return active.load(); }   // any thread
    bool isOpen() const { return device != nullptr && active.load(); }
    bool lost() const { return failed.load(); }
    void addTo(juce::AudioBuffer<float>& b)   // audio thread
    {
        if (!active.load() || b.getNumChannels() < 1) return; const juce::SpinLock::ScopedTryLockType l(lock); if (!l.isLocked()) return;
        bridge.addTo(b.getWritePointer(0), b.getNumChannels() > 1 ? b.getWritePointer(1) : nullptr, b.getNumSamples());
    }
    float delayMs() const { return bridge.delay.load(); }
    // Plain numbers for finding sound trouble: what Windows promised, what really arrives, and how often it was late.
    juce::String report()
    {
        const auto now = juce::Time::getMillisecondCounter(); const double frames = (double) bridge.framesIn(); if (now - openedAt < 2000) return {}; if (firstFrames == 0) { firstFrames = frames; firstAt = now; return {}; }
        const double secs = (now - firstAt) / 1000.0; if (secs < 5) return {};
        return deviceName + "\n" + info + "\narrives at " + juce::String((frames - firstFrames) / secs, 1) + " Hz\ndelay " + juce::String(delayMs(), 1) + " ms\ngaps " + juce::String(bridge.underruns.load()) + "\n";
    }
    juce::String deviceName, error, info;
private:
    void audioDeviceIOCallbackWithContext(const float* const* in, int numIn, float* const* out, int numOut, int n, const juce::AudioIODeviceCallbackContext&) override
    {
        if (numIn > 0 && in[0] != nullptr) bridge.write(in[0], numIn > 1 && in[1] != nullptr ? in[1] : in[0], n);
        for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) juce::FloatVectorOperations::clear(out[c], n);
    }
    void audioDeviceAboutToStart(juce::AudioIODevice*) override { failed = false; }
    void audioDeviceStopped() override {}
    void audioDeviceError(const juce::String&) override { failed = true; }
    juce::uint32 openedAt = 0, firstAt = 0; double firstFrames = 0; ClockBridge bridge; juce::SpinLock lock; std::unique_ptr<juce::AudioIODevice> device; std::atomic<bool> active { false }, failed { false };
};

// The synth's MIDI port, opened by the plugin. A small thread sends what is due every millisecond, so notes keep their place inside a block.
class SynthPort : private juce::MidiInputCallback, private juce::Thread
{
public:
    std::function<void(const juce::uint8*, int)> onReceive;   // MIDI thread
    std::function<void(juce::MidiBuffer&)> collect;            // sender thread: what the plugin wants to send now
    enum class State { Off, Missing, Busy, Connected };
    SynthPort() : juce::Thread("UltraNova MIDI") {}
    ~SynthPort() override { close(); }
    static bool isNova(const juce::String& n) { return n.containsIgnoreCase("ultranova") && !n.containsIgnoreCase("automap"); }
    static juce::StringArray names() { juce::StringArray o; const auto ins = juce::MidiInput::getAvailableDevices(); for (auto& d : juce::MidiOutput::getAvailableDevices()) for (auto& i : ins) if (sameUnit(i.name, d.name)) { o.addIfNotAlreadyThere(d.name); break; } return o; }
    bool open(const juce::String& wanted)   // message thread. Empty = the first UltraNova
    {
        close(); juce::MidiDeviceInfo in, out;
        for (auto& d : juce::MidiOutput::getAvailableDevices()) if (wanted.isEmpty() ? isNova(d.name) : d.name == wanted) { out = d; break; }
        for (auto& d : juce::MidiInput::getAvailableDevices()) if (out.identifier.isNotEmpty() && sameUnit(d.name, out.name)) { in = d; break; }
        if (out.identifier.isEmpty() || in.identifier.isEmpty()) { state = State::Missing; return false; }
        auto o = juce::MidiOutput::openDevice(out.identifier); auto i = o ? juce::MidiInput::openDevice(in.identifier, this) : nullptr;
        if (!o || !i) { state = State::Busy; name = out.name; return false; }
        { const juce::ScopedLock l(portLock); output = std::move(o); input = std::move(i); held.clear(); }
        name = out.name; state = State::Connected; input->start(); startThread(juce::Thread::Priority::high); return true;
    }
    void close()
    {
        const bool was = state.exchange(State::Off) == State::Connected; stopThread(2000);
        std::unique_ptr<juce::MidiInput> i; { const juce::ScopedLock l(portLock); if (was) releaseNotes(); testOut = nullptr; i = std::move(input); output.reset(); }
        if (i) i->stop();
    }
    // Tests only: everything that would go to the synth goes to this function; answers come in through receive().
    void openTest(std::function<void(const juce::MidiMessage&)> f) { close(); { const juce::ScopedLock l(portLock); testOut = std::move(f); } name = "UltraNova"; state = State::Connected; startThread(); }
    void receive(const juce::MidiMessage& m) { handleIncomingMidiMessage(nullptr, m); }
    bool stillThere() const { if (testOut) return true; for (auto& d : juce::MidiOutput::getAvailableDevices()) if (d.name == name) return true; return false; }
    bool connected() const { return state.load() == State::Connected; }
    // Audio thread: a short message that must go out at this time (milliseconds, high resolution clock).
    void at(double due, const juce::uint8* d, int n)
    {
        if (n < 1 || n > 3) return; int a, na, b, nb; fifo.prepareToWrite(1, a, na, b, nb); if (na + nb < 1) return; auto& e = events[size_t(na ? a : b)]; e.due = due; e.n = juce::uint8(n); for (int i = 0; i < n; ++i) e.d[i] = d[i]; fifo.finishedWrite(1);
    }
    std::atomic<State> state { State::Off }; juce::String name; std::atomic<juce::uint32> ticks { 0 };
private:
    // Windows numbers the output side of a port ("2- UltraNova", "MIDIOUT2 (UltraNova)"); compare what is left of the name
    static bool sameUnit(const juce::String& a, const juce::String& b) { return a == b || (isNova(a) && isNova(b)); }
    void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& m) override { if (onReceive) onReceive(m.getRawData(), m.getRawDataSize()); }
    void releaseNotes() { for (auto& k : held) if (k.second) put(juce::MidiMessage::noteOff(k.first >> 7, k.first & 127)); held.clear(); }
    void send(const juce::MidiMessage& m) { if (m.isNoteOnOrOff()) held[m.getChannel() << 7 | m.getNoteNumber()] = m.isNoteOn(); put(m); }
    void put(const juce::MidiMessage& m) { if (testOut) testOut(m); else if (output) output->sendMessageNow(m); }
    void run() override
    {
        juce::MidiBuffer out;
        while (!threadShouldExit())
        {
            { const juce::ScopedLock l(portLock);
              if (output || testOut)
              {
                  const double now = juce::Time::getMillisecondCounterHiRes();
                  while (fifo.getNumReady() > 0) { int a, na, b, nb; fifo.prepareToRead(1, a, na, b, nb); const auto e = events[size_t(na ? a : b)]; if (e.due > now + 0.5 && e.due < now + 500.0) break; fifo.finishedRead(1); send(juce::MidiMessage(e.d, e.n)); }
                  if (collect) { out.clear(); collect(out); for (const auto m : out) send(m.getMessage()); }
              } }
            ticks.fetch_add(1); wait(1);
        }
    }
    std::function<void(const juce::MidiMessage&)> testOut;
    struct Event { double due = 0; juce::uint8 d[3] {}, n = 0; };
    juce::CriticalSection portLock; std::unique_ptr<juce::MidiInput> input; std::unique_ptr<juce::MidiOutput> output; std::map<int, bool> held; juce::AbstractFifo fifo { 4096 }; std::array<Event, 4096> events;
};
}
