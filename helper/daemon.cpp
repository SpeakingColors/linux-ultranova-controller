// The program that runs in the background: waits for the UltraNova, moves its MIDI, says how it goes in a small status file.
#include "Bridge.h"
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <fstream>
#include <sys/file.h>
#include <unistd.h>
static std::atomic<bool> stop{false};
int main() {
    const char* r = std::getenv("XDG_RUNTIME_DIR"); const std::string base = std::string(r && *r ? r : "/tmp") + "/studio87-ultranova-helper";
    const int lock = ::open((base + ".lock").c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600); if (lock < 0 || flock(lock, LOCK_EX | LOCK_NB) != 0) { std::puts("already running"); return 0; }
    if (ftruncate(lock, 0) == 0) { const auto me = std::to_string(getpid()); if (::write(lock, me.data(), me.size()) < 0) {} }
    for (int s : {SIGTERM, SIGINT, SIGHUP}) std::signal(s, [](int) { stop = true; });
    unh::State was = unh::State::NoMidi; bool first = true;
    auto say = [&](unh::State s) { if (!first && s == was) return; first = false; was = s; std::ofstream((base + ".status").c_str(), std::ios::trunc) << int(s) << "\n" << unh::text(s) << "\n"; std::printf("%s\n", unh::text(s)); std::fflush(stdout); };
    while (!stop) {
        unh::State why = unh::State::Waiting; auto u = unh::UsbSynth::open(why);
        if (u) { unh::Port p; if (p.open()) { say(unh::State::Connected); p.run(*u, stop); } else why = unh::State::NoMidi; }
        if (!stop) say(u && why == unh::State::Connected ? unh::State::Waiting : why);
        u.reset(); for (int i = 0; i < (why == unh::State::Kernel ? 100 : 10) && !stop; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    ::unlink((base + ".status").c_str()); return 0;
}
