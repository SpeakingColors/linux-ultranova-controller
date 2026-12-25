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

// Patch numbers run through all four banks: 0 = A 000, 511 = D 127.
inline int stepped(int bank, int slot, int d) { const int all = lib::kMaxBank * 4; return (((bank * int(lib::kMaxBank) + slot + d) % all) + all) % all; }
// Finds a sound among banks that were read before: bank * 128 + slot, or -1 when it is not there or there more than once.
template <class Banks> int whereIs(const Raw& r, const Banks& banks)
{
    int at = -1; if (!isPatch(r)) return -1;
    for (int b = 0; b < 4; ++b) for (size_t i = 0; i < banks[size_t(b)].size(); ++i) if (soundDiff(banks[size_t(b)][i].raw, r) == 0) { if (at >= 0) return -1; at = b * int(lib::kMaxBank) + int(i); }
    return at;
}
Raw initPatch();

inline int valueOf(const Raw& r, const PatchByte& m)
{
    if (m.width == 14) return r[m.byte] << 7 | r[size_t(m.byte) + 1];
    return (r[m.byte] >> m.shift) & ((1 << m.width) - 1);
}
// Calls set(parameter id, value) for every parameter the patch contains.
template <class F> void forEachValue(const Raw& r, F&& set) { if (isPatch(r)) for (auto& m : kPatchMap) set(m.id, valueOf(r, m)); }

// One parameter inside a sound. valueIn gives -1 when its place is not known.
inline const PatchByte* placeOf(const std::string& id) { for (auto& m : kPatchMap) if (id == m.id) return &m; return nullptr; }
inline int valueIn(const Raw& r, const std::string& id) { const auto* m = placeOf(id); return m && isPatch(r) ? valueOf(r, *m) : -1; }
inline bool putValue(Raw& r, const std::string& id, int v)
{
    const auto* m = placeOf(id); if (!m || !isPatch(r) || v < 0 || v >= (1 << m->width)) return false;
    if (m->width == 14) { r[m->byte] = uint8_t(v >> 7); r[size_t(m->byte) + 1] = uint8_t(v & 127); return true; }
    const int mask = ((1 << m->width) - 1) << m->shift; r[m->byte] = uint8_t(((r[m->byte] & ~mask) | (v << m->shift)) & 127); return true;
}
// Did the synth take a value we sent? Compares its sound before and after. Ignored: nothing at all changed in the sound.
enum class Taken { Yes, Ignored, Other, Unknown };
inline Taken taken(const Raw& before, const Raw& after, const std::string& id, int v)
{
    const int now = valueIn(after, id); if (now < 0) return Taken::Unknown; if (now == v) return Taken::Yes;
    if (!isPatch(before)) return Taken::Unknown; return soundDiff(before, after) == 0 ? Taken::Ignored : Taken::Other;
}
inline std::string kindOf(const std::string& id) { return id.substr(0, id.rfind('_')); }   // cc, nrpn_0, nrpn_1: taken or ignored as a kind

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
    virtual int bank() { return -1; }            // 0..3 = A..D, -1 until the synth or we said so
    virtual void selectPatch(int /*bank, -1 = stay*/, int /*slot*/) {}   // bank select (CC 32: 1 = A) and program change
    virtual void locate(int /*bank*/, int /*slot*/) {}                  // we found out where the synth is; sends nothing
    virtual void queryProgram() {}               // asks the synth to announce its patch
    // Global and audio settings (NRPN 64:x). -1 until the synth sent the value or we set it: never show a guess.
    virtual int global(const std::string&) { return -1; }
    virtual void setGlobal(const std::string&, int) {}
    virtual std::vector<std::pair<std::string, int>> takeMoved() { return {}; }   // the controls of the sound that were sent since the last call
    virtual unsigned heard() { return 0; }       // counts MIDI messages from the synth
    virtual std::string lastValueText() { return {}; }   // the value of that control in words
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

// A plain starting sound made here: one saw, both filters open, no effects. Every value not listed is 0; amounts that go both ways rest at 64.
inline Raw initPatch()
{
    Raw r(lib::kPatchSize, 0); const uint8_t head[9] = { 0xF0, 0x00, 0x20, 0x29, 0x03, 0x01, 0x7F, 0x00, 0x20 }; std::copy(head, head + 9, r.begin()); r[9] = 0x10; r.back() = 0xF7;
    const char* name = "New Sound"; for (size_t i = 0, n = 9; i < lib::kNameLen; ++i) r[lib::kNameOff + i] = uint8_t(i < n ? name[i] : ' ');
    auto put = [&r](const std::string& id, int v) { for (auto& m : kPatchMap) if (id == m.id) { if (m.width == 14) { r[m.byte] = uint8_t(v >> 7); r[size_t(m.byte) + 1] = uint8_t(v & 127); } else r[m.byte] = uint8_t((r[m.byte] & ~(((1 << m.width) - 1) << m.shift)) | (v << m.shift)); return; } };
    auto nr = [&put](int bank, int num, int v) { put("nrpn_" + std::to_string(bank) + "_" + std::to_string(num), v); };
    for (int b : { 83, 105, 109, 315, 316, 334 }) r[size_t(b)] = 64;                                     // centred values our map has no name for
    for (int c : { 9, 21, 26, 27, 31, 37, 39, 43, 48, 49, 59, 78, 79, 86, 87, 91, 92, 93, 94, 95, 108, 109, 112, 113, 114 }) put("cc_" + std::to_string(c), 64);
    for (int c : { 28, 40, 50 }) put("cc_" + std::to_string(c), 66);                                      // pitch wheel: two semitones
    for (int c : { 20, 23, 30, 34, 42, 45, 51, 8, 74, 83, 70, 110, 116 }) put("cc_" + std::to_string(c), 127);
    put("cc_3", 2); put("cc_15", 20); put("cc_76", 64); put("cc_19", 2); put("cc_29", 2); put("cc_41", 2);   // polyphonic, saw on all three (only Osc 1 is up in the mixer)
    put("cc_60", 3); put("cc_68", 3); put("cc_82", 3); put("cc_69", 127); put("cc_84", 127); put("cc_88", 40);
    put("cc_105", 63); put("cc_106", 60); put("cc_73", 2); put("cc_75", 90); put("cc_72", 30);
    for (int a : { 1, 15, 29, 43, 57 })                           // filter envelope and envelopes 3 to 6: attack, decay, sustain, release follow each other
    { nr(0, a, 4); nr(0, a + 1, 70); nr(0, a + 2, 64); nr(0, a + 3, 40); nr(0, a + 4, 64); nr(0, a + 5, 127); nr(0, a + 7, 64); nr(0, a + 8, 64); nr(0, a + 9, 64); nr(0, a + 11, 127); }
    nr(0, 0, 64); for (int l : { 76, 85, 94 }) nr(0, l, 64); nr(0, 97, 1); for (int e = 104; e <= 109; ++e) nr(0, e, 64);
    for (int c : { 110, 116 }) { nr(0, c, 10); nr(0, c + 1, 44); nr(0, c + 3, 64); nr(0, c + 4, 32); nr(0, c + 5, 127); }
    for (int d : { 1, 4 }) { nr(1, d, 100); nr(1, d + 1, 64); } for (int d : { 6, 12 }) { nr(1, d, 64); nr(1, d + 2, 64); nr(1, d + 3, 127); }
    for (int d : { 18, 21 }) { nr(1, d, 4); nr(1, d + 1, 90); nr(1, d + 2, 64); } for (int d : { 24, 30, 36, 42 }) { nr(1, d, 1); nr(1, d + 1, 20); nr(1, d + 3, 74); nr(1, d + 4, 64); nr(1, d + 5, 64); }
    nr(1, 49, 7); nr(1, 51, 127); nr(1, 52, 16); nr(1, 53, 64); nr(1, 54, 64); nr(1, 56, 64); nr(1, 57, 127); nr(1, 58, 40); nr(1, 63, 3); nr(1, 64, 64); nr(2, 63, 140);
    for (int k = 0; k < 20; ++k) nr(k < 9 ? 1 : 2, k < 9 ? 86 + 5 * k : 5 * (k - 9) + 3, 64);         // modulation depths
    return r;
}
}
