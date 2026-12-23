// Device: the synth side of the UltraNova librarian. Pure C++17, no JUCE, tested by tests/test_device.cpp.
//  - Reader only reads. forEditBuffer makes a patch for temporary memory (try a sound, nothing stored).
//  - Writer is the only code that stores. It cannot start writing before the slots it will replace were read and the caller
//    confirmed they are safe on disk, and it reads every patch back and stops at the first one that did not arrive.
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

// Asks for the device status. The answer's layout is not known yet, so it is only written to the logs.
inline Raw requestStatus() { return { 0xF0, 0x00, 0x20, 0x29, 0x03, 0x01, 0x7F, 0x60, 0x21, 0x00, 0x00, 0x00, 0x00, 0xF7 }; }
// The patch addressed to a stored slot. Only Writer uses this.
inline Raw forSlot(Raw r, int bank /*0..3*/, int slot) { if (!isPatch(r) || bank < 0 || bank > 3 || slot < 0 || slot > 127) return {}; r[7] = 0x01; r[8] = uint8_t((r[8] & 0x7F) | 0x01); r[11] = uint8_t(bank + 1); r[12] = uint8_t(slot); return r; }
// How many bytes of name and sound differ (header bytes are the synth's business).
inline int soundDiff(const Raw& a, const Raw& b) { if (a.size() != lib::kPatchSize || b.size() != a.size()) return 999; int n = 0; for (size_t i = lib::kNameOff; i < lib::kDataEnd; ++i) n += a[i] != b[i]; return n; }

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
    // Global and audio settings (NRPN 64:x). -1 until the synth sent the value or we set it: never show a guess.
    virtual int global(const std::string&) { return -1; }
    virtual void setGlobal(const std::string&, int) {}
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
    void startBank(int b, long long now, Port& p) { first = 0; count = int(lib::kMaxBank); begin(true, b, now, p); }
    void startRange(int b, int firstSlot, int n, long long now, Port& p) { first = std::clamp(firstSlot, 0, 127); count = std::clamp(n, 1, 128 - first); begin(true, b, now, p); }
    int total() const { return wholeBank ? count : 1; }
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
            if (wholeBank && r[7] == 1 && (r[12] != first + index || (r[11] != 0 && r[11] != bank + 1))) { oddReply = r; continue; }   // a late or wrong slot
            patches.push_back(forFile(r)); tries = 0;
            if (!wholeBank || ++index >= count) { state = State::Done; return; }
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
        lastRequest = wholeBank ? requestStored(bank, first + index) : requestCurrent();
        if (p.sendSysex(lastRequest)) { sent = true; sentAt = now; waitFrom = 0; }
        else { if (waitFrom == 0) waitFrom = now; if (now - waitFrom >= kReplyTimeoutMs) state = State::Failed; }
    }
    int first = 0, count = 128; bool sent = false; int tries = 0; long long sentAt = 0, waitFrom = 0;
};

// Stores patches in consecutive slots of one bank: read the old ones, wait for allow(), then write, read back and compare each.
class Writer
{
public:
    enum class State { Idle, Reading, WaitForBackup, Writing, Done, Failed };
    State state = State::Idle; int bank = 0, first = 0, written = 0, adjusted = 0; std::vector<Raw> patches, old; Raw oddReply, status, lastSent; bool synthHeader = false;
    bool busy() const { return state == State::Reading || state == State::WaitForBackup || state == State::Writing; }
    void start(int b, int firstSlot, std::vector<Raw> list, long long now, Port& p)
    {
        bank = b; first = firstSlot; written = adjusted = 0; old.clear(); oddReply.clear(); status.clear(); lastSent.clear(); synthHeader = false; at0 = 0; patches = std::move(list); state = State::Failed;
        if (b < 0 || b > 3 || firstSlot < 0 || patches.empty() || firstSlot + int(patches.size()) > 128) return;
        for (auto& r : patches) if (!isPatch(r)) return;
        state = State::Reading; reader.startRange(bank, first, int(patches.size()), now, p);
    }
    void allow(bool backupIsSafe) { if (state == State::WaitForBackup) { state = backupIsSafe ? State::Writing : State::Failed; phase = -2; tries = 0; } }
    int read() const { return reader.index; }
    void tick(long long now, Port& p)
    {
        if (state == State::Reading)
        {
            reader.tick(now, p);
            if (reader.state == Reader::State::Failed) { oddReply = reader.oddReply; state = State::Failed; }
            else if (reader.state == Reader::State::Done) { old = reader.patches; state = State::WaitForBackup; }
            return;
        }
        if (state != State::Writing) return;
        const int slot = first + written; const auto& want = patches[size_t(written)];
        if (phase == -2) { if (p.sendSysex(requestStatus())) { phase = -1; at = now; } else if (at0 == 0) at0 = now; else if (now - at0 > kReplyTimeoutMs) state = State::Failed; return; }
        if (phase == -1) { at0 = 0; Raw r; while (p.popSysex(r)) if (r != requestStatus() && !isPatch(r)) status = r; if (!status.empty() || now - at >= 400) phase = 0; return; }
        if (phase == 0)
        {
            lastSent = forSlot(want, bank, slot); if (lastSent.empty()) { state = State::Failed; return; }
            // Second attempt: older files carry other header bytes than the synth writes itself, so use the synth's own (from the patch it had in this slot).
            if (synthHeader || tries > 0) { const auto& o = old[size_t(written)]; lastSent[8] = uint8_t((o[8] & 0x7F) | 1); lastSent[9] = o[9]; lastSent[10] = o[10]; }
            if (p.sendSysex(lastSent)) { phase = 1; at = now; } else if (at0 == 0) at0 = now; else if (now - at0 > kReplyTimeoutMs) state = State::Failed;
            return;
        }
        at0 = 0;
        if (phase == 1) { if (now - at >= (tries > 0 ? kSlowSettleMs : kSettleMs)) { reader.startRange(bank, slot, 1, now, p); phase = 2; } return; }
        reader.tick(now, p); if (reader.state == Reader::State::Busy) return;
        const int d = reader.state == Reader::State::Done ? soundDiff(reader.patches.front(), want) : 999;
        const bool sameName = d < 999 && std::equal(want.begin() + long(lib::kNameOff), want.begin() + long(lib::kNameOff + lib::kNameLen), reader.patches.front().begin() + long(lib::kNameOff));
        if (d == 0 || (sameName && d <= 8)) { adjusted += d > 0; synthHeader = synthHeader || tries > 0; ++written; phase = 0; tries = 0; if (written >= int(patches.size())) state = State::Done; return; }   // a few corrected bytes are the synth tidying a value
        if (++tries >= kTries) { if (reader.state == Reader::State::Done) oddReply = reader.patches.front(); state = State::Failed; return; }
        phase = 0;
    }
    static constexpr int kSettleMs = 120, kSlowSettleMs = 700;
private:
    Reader reader; int phase = 0, tries = 0; long long at = 0, at0 = 0;
};
}
