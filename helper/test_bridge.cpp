// Bytes from the synth and to the synth must arrive unchanged, also long patch dumps cut in pieces. Needs no device.
// With --port (needs /dev/snd/seq) a make-believe synth that sends back what it gets sits behind the real port; run the test with --port in the background, then with --talk.
#include "Bridge.h"
#include <algorithm>
#include <condition_variable>
#include <csignal>
#include <deque>
#include <iostream>
#include <mutex>
#include <random>
static int bad = 0, all = 0; static void ok(bool b, const std::string& t) { ++all; if (!b) { ++bad; std::cout << "FAIL " << t << "\n"; } }
static std::vector<uint8_t> through(const std::vector<uint8_t>& a, int cut) { unh::Coder c, d; std::vector<uint8_t> r; for (size_t i = 0; i < a.size(); i += size_t(cut)) c.fromSynth(a.data() + i, int(std::min(size_t(cut), a.size() - i)), [&](snd_seq_event_t& e) { const auto b = d.toSynth(e); r.insert(r.end(), b.begin(), b.end()); }); return r; }
struct Echo : unh::Synth { std::mutex m; std::deque<uint8_t> q; std::condition_variable v; int read(uint8_t* d, int room, int ms) override { std::unique_lock<std::mutex> l(m); v.wait_for(l, std::chrono::milliseconds(ms), [&] { return !q.empty(); }); int n = 0; while (n < room && n < 64 && !q.empty()) { d[n++] = q.front(); q.pop_front(); } return n; } bool write(const uint8_t* d, int n) override { { std::lock_guard<std::mutex> l(m); q.insert(q.end(), d, d + n); } v.notify_all(); return true; } };
static std::atomic<bool> stop{false};
// The other side, as a DAW does it: finds the port by its name, sends a bank of patch dumps and notes, and wants every byte back.
static int talk() {
    snd_seq_t* q = nullptr; if (snd_seq_open(&q, "default", SND_SEQ_OPEN_DUPLEX, 0) != 0) return 2;
    snd_seq_set_client_pool_input(q, 2000); snd_seq_set_client_pool_output(q, 2000); const int me = snd_seq_create_simple_port(q, "daw", SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ | SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE, SND_SEQ_PORT_TYPE_APPLICATION);
    int client = -1, port = -1; snd_seq_client_info_t* ci; snd_seq_port_info_t* pi; snd_seq_client_info_alloca(&ci); snd_seq_port_info_alloca(&pi); snd_seq_client_info_set_client(ci, -1);
    while (snd_seq_query_next_client(q, ci) >= 0) { snd_seq_port_info_set_client(pi, snd_seq_client_info_get_client(ci)); snd_seq_port_info_set_port(pi, -1); while (snd_seq_query_next_port(q, pi) >= 0) if (std::string(snd_seq_port_info_get_name(pi)) == "UltraNova MIDI") { client = snd_seq_port_info_get_client(pi); port = snd_seq_port_info_get_port(pi); } }
    ok(client >= 0, "the port is there by its name"); if (client < 0) return 1;
    ok(snd_seq_connect_from(q, me, client, port) == 0 && snd_seq_connect_to(q, me, client, port) == 0, "it can be connected both ways"); snd_seq_nonblock(q, 1);
    std::vector<uint8_t> sent, got; unh::Coder c; auto take = [&](int ms) { const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms); do { snd_seq_event_t* e = nullptr; while (snd_seq_event_input(q, &e) >= 0 && e) if (e->type < SND_SEQ_EVENT_CLIENT_START || e->type >= SND_SEQ_EVENT_SYSEX) { const auto b = c.toSynth(*e); got.insert(got.end(), b.begin(), b.end()); } std::this_thread::sleep_for(std::chrono::milliseconds(1)); } while (std::chrono::steady_clock::now() < end); };
    std::mt19937 g(7);
    for (int i = 0; i < 128; ++i) {
        std::vector<uint8_t> d{0xF0, 0, 0x20, 0x29}; while (d.size() < 434) d.push_back(uint8_t(g() & 127)); d.push_back(0xF7); snd_seq_event_t e; snd_seq_ev_clear(&e); snd_seq_ev_set_source(&e, uint8_t(me)); snd_seq_ev_set_subs(&e); snd_seq_ev_set_direct(&e); snd_seq_ev_set_sysex(&e, unsigned(d.size()), d.data());
        while (snd_seq_event_output_direct(q, &e) == -EAGAIN) take(1);
        sent.insert(sent.end(), d.begin(), d.end()); snd_seq_ev_clear(&e); snd_seq_ev_set_source(&e, uint8_t(me)); snd_seq_ev_set_subs(&e); snd_seq_ev_set_direct(&e); snd_seq_ev_set_noteon(&e, 0, uint8_t(i), 100); while (snd_seq_event_output_direct(q, &e) == -EAGAIN) take(1);
        for (uint8_t b : {uint8_t(0x90), uint8_t(i), uint8_t(100)}) sent.push_back(b); take(5);
    }
    take(1500); ok(got == sent, "128 patch dumps and 128 notes came back unchanged: " + std::to_string(got.size()) + " of " + std::to_string(sent.size()) + " bytes"); std::cout << all << " checks, " << bad << " failed\n"; return bad != 0;
}
int main(int n, char** v) {
    if (n > 1 && std::string(v[1]) == "--talk") return talk();
    if (n > 1 && std::string(v[1]) == "--port") { std::signal(SIGTERM, [](int) { stop = true; }); unh::Port p; if (!p.open()) { std::cout << "no sequencer\n"; return 2; } Echo e; p.run(e, stop); return 0; }
    std::mt19937 g(1); std::vector<uint8_t> dump{0xF0, 0x00, 0x20, 0x29, 0x03, 0x01, 0x7F}; while (dump.size() < 434) dump.push_back(uint8_t(g() & 127)); dump.push_back(0xF7);
    for (int cut : {1, 7, 32, 64, 4096}) {
        ok(through(dump, cut) == dump, "a patch dump in pieces of " + std::to_string(cut));
        std::vector<uint8_t> bank; for (int i = 0; i < 128; ++i) bank.insert(bank.end(), dump.begin(), dump.end()); ok(through(bank, cut) == bank, "a whole bank");
        const std::vector<uint8_t> play{0x90, 60, 100, 0xB0, 1, 64, 0xE0, 0, 64, 0xC0, 5, 0xD0, 70, 0x80, 60, 0, 0xF8, 0xFA, 0xFE, 0xB0, 99, 0, 0xB0, 98, 5, 0xB0, 6, 1}; ok(through(play, cut) == play, "notes, controllers, clock");
        const std::vector<uint8_t> run{0x90, 60, 100, 62, 100, 64, 0}, full{0x90, 60, 100, 0x90, 62, 100, 0x90, 64, 0}; ok(through(run, cut) == full, "running status is written out");
        std::vector<uint8_t> mix = dump; mix.insert(mix.begin() + 100, 0xF8); auto r = through(mix, cut); ok(std::count(r.begin(), r.end(), 0xF8) == 1 && (r.erase(std::find(r.begin(), r.end(), 0xF8)), r == dump), "a clock tick inside a dump");
    }
    std::vector<uint8_t> junk(20000); for (auto& b : junk) b = uint8_t(g()); through(junk, 64); ok(true, "junk");
    std::cout << all << " checks, " << bad << " failed\n"; return bad != 0;
}
