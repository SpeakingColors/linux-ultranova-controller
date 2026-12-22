// Device: the synth side of the UltraNova librarian. Pure C++17, no JUCE, tested by tests/test_device.cpp.
//  - Requests only read. The single thing that is ever sent to the synth besides them is a patch for its edit buffer
//    (audition): that is temporary memory, a stored slot is never written. There is no code here that can store.
//  - A reply is checked before use (size, header, data bytes). Anything else is reported, never applied.
#pragma once
#include "Library.h"
#include "PatchMap.h"
#include <functional>

namespace dev
{
using Raw = lib::Raw;
constexpr int kReplyTimeoutMs = 2000, kTries = 2;

inline Raw request(uint8_t type, uint8_t cmd, uint8_t bank, uint8_t prog)
{ return { 0xF0, 0x00, 0x20, 0x29, 0x03, 0x01, 0x7F, type, cmd, 0x00, 0x00, uint8_t(bank & 0x7F), uint8_t(prog & 0x7F), 0xF7 }; }
inline Raw requestCurrent() { return request(0x40, 0x21, 0, 0); }                          // the sound being edited now
inline Raw requestStored(int bank /*0..3 = A..D*/, int prog) { return request(0x41, 0x21, uint8_t(bank + 1), uint8_t(prog)); }

inline bool isNovation(const uint8_t* d, size_t n) { return n >= 4 && d[0] == 0xF0 && d[1] == 0x00 && d[2] == 0x20 && d[3] == 0x29; }

inline bool isPatch(const Raw& r)
{
    static const uint8_t head[7] = { 0xF0, 0x00, 0x20, 0x29, 0x03, 0x01, 0x7F };
    if (r.size() != lib::kPatchSize || r.back() != 0xF7 || r[7] > 1) return false;
    for (size_t i = 0; i < 7; ++i) if (r[i] != head[i]) return false;
    for (size_t i = 1; i + 1 < r.size(); ++i) if (r[i] > 0x7F) return false;
    return true;
}
// A patch as the library keeps it in files: "stored patch" type, no write flag, no bank, slot 0. The sound is untouched.
inline Raw forFile(Raw r) { if (isPatch(r)) { r[7] = 0x01; r[8] &= 0x7E; r[11] = 0; r[12] = 0; } return r; }
// The same patch addressed to the edit buffer: type 0, write flag off. Empty when r is not a patch.
inline Raw forEditBuffer(Raw r) { if (!isPatch(r)) return {}; r[7] = 0x00; r[8] &= 0x7E; r[11] = 0; r[12] = 0; return r; }

inline int valueOf(const Raw& r, const PatchByte& m)
{
    if (m.width == 14) return r[m.byte] << 7 | r[size_t(m.byte) + 1];
    return (r[m.byte] >> m.shift) & ((1 << m.width) - 1);
}
// Calls set(parameter id, value) for every parameter the patch contains.
template <class F> void forEachValue(const Raw& r, F&& set) { if (isPatch(r)) for (auto& m : kPatchMap) set(m.id, valueOf(r, m)); }

inline std::string hex(const Raw& r, size_t most = 4096)
{ static const char* d = "0123456789ABCDEF"; std::string s; for (size_t i = 0; i < r.size() && i < most; ++i) { if (i) s += ' '; s += d[r[i] >> 4]; s += d[r[i] & 15]; } return s; }

// What the reader needs from the plugin. Everything is called on the message thread.
struct Port
{
    virtual ~Port() = default;
    virtual bool sendSysex(const Raw&) = 0;      // false when the previous message is still waiting to go out
    virtual bool popSysex(Raw&) = 0;             // next Novation message that arrived, oldest first
    virtual void applyPatch(const Raw&) = 0;     // moves the plugin's controls, sends nothing
    // Which patch slot the synth is on. -1 until it told us (program change) or we chose one.
    virtual int program() { return -1; }
    virtual unsigned programSeq() { return 0; }  // counts program changes heard from the synth
    virtual void selectProgram(int) {}           // program change in the bank the synth is on
    virtual void queryProgram() {}               // asks the synth to announce its patch
    virtual unsigned heard() { return 0; }       // counts MIDI messages from the synth
    virtual std::pair<std::string, int> lastMoved() { return { {}, 0 }; }   // name and value of the last control that moved
};

// Asks for the current patch or for the 128 patches of one bank, one at a time: the next request leaves only after the answer
// to the last one, so the synth is never flooded. One retry per patch, then it stops and says what is missing.
class Reader
{
public:
    enum class State { Idle, Busy, Done, Failed };
    State state = State::Idle; bool wholeBank = false; int bank = 0, index = 0;
    std::vector<Raw> patches; Raw lastRequest, oddReply;

    void startCurrent(long long now, Port& p) { begin(false, 0, now, p); }
    void startBank(int b, long long now, Port& p) { begin(true, b, now, p); }
    void cancel() { state = State::Idle; }
    void tick(long long now, Port& p)
    {
        if (state != State::Busy) return;
        if (!sent) { trySend(now, p); return; }
        Raw r;
        while (p.popSysex(r))
        {
            if (r == lastRequest) continue;                                          // our own message echoed back
            if (!isPatch(r)) { oddReply = r; continue; }
            if (wholeBank && r[7] == 1 && (r[12] != index || (r[11] != 0 && r[11] != bank + 1))) { oddReply = r; continue; }   // a late or wrong slot
            patches.push_back(forFile(r)); tries = 0;
            if (!wholeBank || ++index >= int(lib::kMaxBank)) { state = State::Done; return; }
            sent = false; trySend(now, p); return;
        }
        if (now - sentAt < kReplyTimeoutMs) return;
        if (++tries >= kTries) { state = State::Failed; return; }
        sent = false; trySend(now, p);
    }
private:
    void begin(bool whole, int b, long long now, Port& p)
    {
        Raw junk; while (p.popSysex(junk)) {}
        wholeBank = whole; bank = std::clamp(b, 0, 3); index = 0; tries = 0; patches.clear(); oddReply.clear(); state = State::Busy; sent = false; trySend(now, p);
    }
    void trySend(long long now, Port& p)
    {
        lastRequest = wholeBank ? requestStored(bank, index) : requestCurrent();
        if (p.sendSysex(lastRequest)) { sent = true; sentAt = now; waitFrom = 0; }
        else { if (waitFrom == 0) waitFrom = now; if (now - waitFrom >= kReplyTimeoutMs) state = State::Failed; }
    }
    bool sent = false; int tries = 0; long long sentAt = 0, waitFrom = 0;
};
}
