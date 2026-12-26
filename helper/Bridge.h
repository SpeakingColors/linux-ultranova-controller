// UltraNova USB Helper, the part that moves the MIDI: raw MIDI bytes on USB <-> a normal ALSA MIDI port called "UltraNova MIDI".
// Linux up to 7.3 has no driver for the UltraNova (it is not class compliant); 7.4 brings one, and then this program stays out of the way.
// Interface 1, endpoint 3, plain MIDI bytes both ways: the same bytes the synth gets from any driver, so nothing here knows about patches.
#pragma once
#include <alsa/asoundlib.h>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <libusb-1.0/libusb.h>
#include <memory>
#include <poll.h>
#include <string>
#include <thread>
#include <vector>

namespace unh {
constexpr uint16_t kVendor = 0x1235, kProduct = 0x0011; constexpr int kInterface = 1; constexpr uint8_t kIn = 0x83, kOut = 0x03;

// ---- bytes <-> ALSA events, without any device
struct Coder {
    snd_midi_event_t *in = nullptr, *out = nullptr;
    Coder() { snd_midi_event_new(256, &in); snd_midi_event_new(65536, &out); if (out) snd_midi_event_no_status(out, 1); }   // whole messages out, no running status
    ~Coder() { if (in) snd_midi_event_free(in); if (out) snd_midi_event_free(out); }
    Coder(const Coder&) = delete; Coder& operator=(const Coder&) = delete;
    void reset() { snd_midi_event_reset_encode(in); snd_midi_event_reset_decode(out); }
    void fromSynth(const uint8_t* d, int n, const std::function<void(snd_seq_event_t&)>& give) { for (int i = 0; i < n; ++i) { snd_seq_event_t e; snd_seq_ev_clear(&e); if (snd_midi_event_encode_byte(in, d[i], &e) == 1) give(e); } }
    std::vector<uint8_t> toSynth(const snd_seq_event_t& e) {
        std::vector<uint8_t> b(e.type == SND_SEQ_EVENT_SYSEX ? size_t(e.data.ext.len) + 16 : 16); const long n = snd_midi_event_decode(out, b.data(), long(b.size()), &e); b.resize(n > 0 ? size_t(n) : 0); return b;
    }
};

// ---- the USB side
struct Synth { virtual ~Synth() = default; virtual int read(uint8_t* d, int room, int ms) = 0; virtual bool write(const uint8_t* d, int n) = 0; };   // read: bytes, 0 = nothing yet, -1 = gone
enum class State { Waiting, NoAccess, Kernel, Busy, Connected, NoMidi };
inline const char* text(State s) {
    switch (s) {
        case State::Waiting: return "Waiting for the UltraNova. Connect its USB cable and switch it on.";
        case State::NoAccess: return "The UltraNova is there, but this computer does not let programs use it yet. Press Install once more.";
        case State::Kernel: return "Your Linux has its own UltraNova driver now. You can remove this helper.";
        case State::Busy: return "Another program uses the UltraNova's USB connection.";
        case State::Connected: return "Connected: your DAW sees \"UltraNova MIDI\".";
        case State::NoMidi: return "This system has no MIDI sequencer (snd-seq).";
    }
    return "";
}

class UsbSynth : public Synth {
public:
    static std::unique_ptr<Synth> open(State& why) {
        static libusb_context* ctx = nullptr; if (!ctx && libusb_init(&ctx) != 0) { ctx = nullptr; why = State::Waiting; return nullptr; }
        libusb_device** list = nullptr; const auto n = libusb_get_device_list(ctx, &list); std::unique_ptr<Synth> r; why = State::Waiting;
        for (ssize_t i = 0; i < n && !r; ++i) {
            libusb_device_descriptor dd{}; if (libusb_get_device_descriptor(list[i], &dd) != 0 || dd.idVendor != kVendor || dd.idProduct != kProduct) continue;
            libusb_device_handle* h = nullptr; const int rc = libusb_open(list[i], &h); if (rc != 0) { why = rc == LIBUSB_ERROR_ACCESS ? State::NoAccess : State::Waiting; continue; }
            if (libusb_kernel_driver_active(h, kInterface) == 1) { why = State::Kernel; libusb_close(h); continue; }   // never taken away from Linux
            if (libusb_claim_interface(h, kInterface) != 0) { why = State::Busy; libusb_close(h); continue; }
            auto u = std::unique_ptr<UsbSynth>(new UsbSynth); u->h = h; libusb_config_descriptor* c = nullptr;
            if (libusb_get_active_config_descriptor(list[i], &c) == 0) {   // both kinds of transfer carry the same bytes; take what the synth says
                for (int k = 0; k < c->bNumInterfaces; ++k) for (int a = 0; a < c->interface[k].num_altsetting; ++a) { const auto& d = c->interface[k].altsetting[a]; if (d.bInterfaceNumber == kInterface) for (int e = 0; e < d.bNumEndpoints; ++e) if (d.endpoint[e].bEndpointAddress == kIn) u->bulk = (d.endpoint[e].bmAttributes & 3) == LIBUSB_TRANSFER_TYPE_BULK; }
                libusb_free_config_descriptor(c);
            }
            why = State::Connected; r = std::move(u);
        }
        if (list) libusb_free_device_list(list, 1);
        return r;
    }
    ~UsbSynth() override { if (h) { libusb_release_interface(h, kInterface); libusb_close(h); } }
    int read(uint8_t* d, int room, int ms) override { int got = 0; const int rc = go(kIn, d, room, got, ms); if (got > 0) return got; return rc == 0 || rc == LIBUSB_ERROR_TIMEOUT || rc == LIBUSB_ERROR_INTERRUPTED || rc == LIBUSB_ERROR_OVERFLOW ? 0 : rc == LIBUSB_ERROR_PIPE ? (libusb_clear_halt(h, kIn), 0) : -1; }
    bool write(const uint8_t* d, int n) override {
        int stuck = 0;
        while (n > 0) { int done = 0; const int rc = go(kOut, const_cast<uint8_t*>(d), n < 256 ? n : 256, done, 1000); d += done; n -= done;
            if (rc != 0 && rc != LIBUSB_ERROR_TIMEOUT) return false;
            if (done == 0 && ++stuck > 3) return false; }
        return true;
    }
private:
    int go(uint8_t ep, uint8_t* d, int n, int& done, int ms) { return bulk ? libusb_bulk_transfer(h, ep, d, n, &done, unsigned(ms)) : libusb_interrupt_transfer(h, ep, d, n, &done, unsigned(ms)); }
    libusb_device_handle* h = nullptr; bool bulk = false;
};

// ---- the port other programs see; it exists only while the synth is connected
class Port {
public:
    bool open() {
        if (snd_seq_open(&q, "default", SND_SEQ_OPEN_DUPLEX, 0) != 0) { q = nullptr; return false; }
        snd_seq_set_client_name(q, "UltraNova"); snd_seq_set_client_pool_input(q, 2000); snd_seq_set_client_pool_output(q, 2000); snd_seq_set_input_buffer_size(q, 256 * 1024);
        id = snd_seq_create_simple_port(q, "UltraNova MIDI", SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ | SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE | SND_SEQ_PORT_CAP_DUPLEX, SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_HARDWARE | SND_SEQ_PORT_TYPE_PORT);
        return id >= 0;
    }
    ~Port() { if (q) snd_seq_close(q); }
    // Moves MIDI until the synth is gone or stop is set.
    void run(Synth& s, const std::atomic<bool>& stop) {
        std::atomic<bool> gone{false}; Coder c;
        std::thread in([&] { std::vector<uint8_t> b(4096); while (!stop && !gone) { const int n = s.read(b.data(), int(b.size()), 250); if (n < 0) gone = true; else if (n > 0) c.fromSynth(b.data(), n, [&](snd_seq_event_t& e) { snd_seq_ev_set_source(&e, uint8_t(id)); snd_seq_ev_set_subs(&e); snd_seq_ev_set_direct(&e); for (int k = 0; k < 300 && snd_seq_event_output_direct(q, &e) == -EAGAIN; ++k) std::this_thread::sleep_for(std::chrono::milliseconds(1)); }); } });   // a slow reader: wait for it a little
        snd_seq_nonblock(q, 1); pollfd p[4]; const int np = snd_seq_poll_descriptors(q, p, 4, POLLIN); std::vector<uint8_t> all;
        while (!stop && !gone) {
            if (snd_seq_event_input_pending(q, 0) <= 0 && poll(p, nfds_t(np), 250) <= 0) continue;
            snd_seq_event_t* e = nullptr; all.clear();
            while (all.size() < 1024) { const int rc = snd_seq_event_input(q, &e); if (rc == -ENOSPC) continue; if (rc < 0 || !e) break; const auto b = c.toSynth(*e); all.insert(all.end(), b.begin(), b.end()); }   // what waits together goes together
            if (!all.empty() && !s.write(all.data(), int(all.size()))) gone = true;
        }
        gone = true; in.join();
    }
private:
    snd_seq_t* q = nullptr; int id = -1;
};
}  // namespace unh
