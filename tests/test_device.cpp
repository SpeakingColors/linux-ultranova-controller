// Tests for src/Device.h and src/PatchMap.h against a simulated synth. The simulation follows the message layout we expect;
// it is not a recording of a real UltraNova.
#include "../src/Device.h"
#include "../src/MidiCore.h"
#include <cstdio>
#include <deque>
#include <random>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)
using dev::Raw;

static Raw patch(int type, int bank, int prog, unsigned seed)
{
    Raw r = { 0xF0, 0, 0x20, 0x29, 3, 1, 0x7F, uint8_t(type), 0, 9, 4, uint8_t(bank), uint8_t(prog), 0, 0x2A };
    std::string n = "P" + std::to_string(prog); n.resize(16, ' '); for (char c : n) r.push_back(uint8_t(c));
    std::mt19937 g(seed); while (r.size() < 525) r.push_back(uint8_t(g() & 127)); r.push_back(0xF7); return r;
}
struct Sim : dev::Port
{
    std::deque<Raw> in; std::vector<Raw> got; Raw applied; bool dead = false, busy = false, echo = false, odd = false; int dropEvery = 0, n = 0, stores = 0; bool strict = false, protect = false, tidy = false; std::map<std::pair<int, int>, Raw> mem;
    bool sendSysex(const Raw& r) override
    {
        if (busy) return false; got.push_back(r); ++n; if (echo) in.push_back(r); if (dead || (dropEvery && n % dropEvery == 0)) return true;
        if (odd) { in.push_back({ 0xF0, 0, 0x20, 0x29, 1, 2, 0xF7 }); return true; }
        if (r.size() == 526) { if (r[7] == 1 && (r[8] & 1)) { ++stores; if (!protect && !(strict && (r[9] != 0x10 || r[10] != 0))) { auto k = r; k[8] = 0x12; if (tidy) k[300] ^= 1; mem[{ r[11], r[12] }] = k; } } return true; }
        if (r[7] == 0x41 && mem.count({ r[11], r[12] })) { in.push_back(mem[{ r[11], r[12] }]); return true; }
        if (r[7] == 0x40) in.push_back(patch(0, 0, 0, 7)); else in.push_back(patch(1, r[11], r[12], 100u + r[12]));
        return true;
    }
    bool popSysex(Raw& r) override { if (in.empty()) return false; r = in.front(); in.pop_front(); return true; }
    void applyPatch(const Raw& r) override { applied = r; }
};
static long long run(dev::Reader& rd, Sim& s, long long t = 0) { for (int i = 0; i < 20000 && rd.state == dev::Reader::State::Busy; ++i) { t += 33; rd.tick(t, s); } return t; }

int main(int argc, char** argv)
{
    using S = dev::Reader::State;
    CHECK(dev::requestCurrent() == (Raw{ 0xF0, 0, 0x20, 0x29, 3, 1, 0x7F, 0x40, 0x21, 0, 0, 0, 0, 0xF7 }));
    CHECK(dev::requestStored(2, 5) == (Raw{ 0xF0, 0, 0x20, 0x29, 3, 1, 0x7F, 0x41, 0x21, 0, 0, 3, 5, 0xF7 }));
    { Sim s; dev::Reader r; r.startCurrent(0, s); run(r, s); CHECK(r.state == S::Done && r.patches.size() == 1 && lib::validate(r.patches[0].data(), r.patches[0].size()) && r.patches[0][7] == 1); }
    { Sim s; s.echo = true; dev::Reader r; r.startBank(1, 0, s); run(r, s); CHECK(r.state == S::Done && r.patches.size() == 128 && lib::nameOf(r.patches[127]) == "P127" && s.got.size() == 128 && s.got[9][11] == 2); }
    { Sim s; s.dropEvery = 5; dev::Reader r; r.startBank(0, 0, s); run(r, s); CHECK(r.state == S::Done && r.patches.size() == 128); for (int i = 0; i < 128; ++i) CHECK(lib::nameOf(r.patches[size_t(i)]) == "P" + std::to_string(i)); }
    { Sim s; s.dead = true; dev::Reader r; r.startCurrent(0, s); auto t = run(r, s); CHECK(r.state == S::Failed && s.got.size() == 2 && t < 4500); }
    { Sim s; s.busy = true; dev::Reader r; r.startCurrent(10, s); auto t = run(r, s, 10); CHECK(r.state == S::Failed && t < 2500 && s.got.empty()); }
    { Sim s; s.odd = true; dev::Reader r; r.startCurrent(0, s); run(r, s); CHECK(r.state == S::Failed && r.oddReply.size() == 7 && r.patches.empty()); }
    { Sim s; s.in.push_back(patch(1, 1, 99, 1)); dev::Reader r; r.startBank(0, 0, s); run(r, s); CHECK(r.state == S::Done && lib::nameOf(r.patches[0]) == "P0"); }   // left-overs are thrown away
    // whatever the synth puts in the control and version bytes, a grabbed patch must survive the trip to a file and back
    for (int v = 0; v < 128; ++v) { auto p = patch(v & 1, 2, 9, unsigned(v)); p[8] = p[9] = p[10] = p[13] = p[14] = uint8_t(v); CHECK(dev::isPatch(p)); auto f = dev::forFile(p); lib::Bank b; b.push_back({ f, {} }); auto bytes = lib::exportSysex(b); auto back = lib::importSysex(bytes.data(), bytes.size()); CHECK(back.patches.size() == 1 && lib::dataKey(back.patches[0]) == lib::dataKey(p)); }
    // storing: old patches first, nothing written before allow(), every patch read back
    using W = dev::Writer::State; auto go = [](dev::Writer& w, Sim& s, bool ok) { long long t = 0; for (int i = 0; i < 40000 && w.busy(); ++i) { t += 15; if (w.state == W::WaitForBackup) { CHECK(s.stores == 0); w.allow(ok); } w.tick(t, s); } };
    std::vector<Raw> bank; for (int i = 0; i < 128; ++i) bank.push_back(patch(1, 0, i, 9000u + unsigned(i)));
    { Sim s; dev::Writer w; w.start(3, 0, bank, 0, s); go(w, s, true); CHECK(w.state == W::Done && w.written == 128 && w.old.size() == 128 && w.adjusted == 0); for (int i = 0; i < 128; ++i) CHECK(dev::soundDiff(s.mem[{ 4, i }], bank[size_t(i)]) == 0 && lib::nameOf(w.old[size_t(i)]) == "P" + std::to_string(i)); CHECK(s.mem.size() == 128); }
    { Sim s; dev::Writer w; w.start(3, 0, bank, 0, s); go(w, s, false); CHECK(w.state == W::Failed && s.stores == 0); }                       // no backup, no writing
    { Sim s; s.protect = true; dev::Writer w; w.start(1, 7, { bank[0], bank[1] }, 0, s); go(w, s, true); CHECK(w.state == W::Failed && w.written == 0 && s.stores == dev::kTries && !w.oddReply.empty()); }   // memory protect on: stops at the first patch
    { Sim s; s.strict = true; for (int i = 0; i < 3; ++i) { auto k = bank[size_t(i + 9)]; k[8] = 0x20; k[9] = 0x10; k[10] = 0; k[11] = 4; k[12] = uint8_t(i); s.mem[{ 4, i }] = k; }   // a synth that wants its own header bytes: found on the second try, then used at once
      dev::Writer w; w.start(3, 0, { bank[0], bank[1], bank[2] }, 0, s); go(w, s, true); CHECK(w.state == W::Done && w.synthHeader && s.stores == 4 && dev::soundDiff(s.mem[{ 4, 2 }], bank[2]) == 0); }
    { Sim s; s.dropEvery = 7; dev::Writer w; w.start(0, 100, { bank.begin(), bank.begin() + 20 }, 0, s); go(w, s, true); CHECK(w.state == W::Done && s.mem.count({ 1, 119 }) && !s.mem.count({ 1, 99 }) && !s.mem.count({ 1, 120 })); }
    { Sim s; s.tidy = true; dev::Writer w; w.start(0, 0, { bank[5] }, 0, s); go(w, s, true); CHECK(w.state == W::Done && w.adjusted == 1); }
    { Sim s; dev::Writer w; w.start(0, 100, bank, 0, s); CHECK(w.state == W::Failed); w.start(4, 0, { bank[0] }, 0, s); CHECK(w.state == W::Failed); w.start(0, 0, { Raw(526, 0) }, 0, s); CHECK(w.state == W::Failed); CHECK(s.got.empty()); }
    // the edit buffer and file versions never carry the store type or the write flag
    { auto p = patch(1, 3, 40, 3); p[8] = 1; auto e = dev::forEditBuffer(p); CHECK(e.size() == 526 && e[7] == 0 && (e[8] & 1) == 0 && e[11] == 0 && e[12] == 0); auto f = dev::forFile(p); CHECK((f[8] & 1) == 0 && f[12] == 0); CHECK(lib::dataKey(e) == lib::dataKey(p) && lib::dataKey(f) == lib::dataKey(p)); CHECK(dev::forEditBuffer(Raw(526, 0)).empty()); }
    { auto p = patch(0, 0, 0, 2); p[100] = 0x80; CHECK(!dev::isPatch(p)); p = patch(0, 0, 0, 2); p.pop_back(); CHECK(!dev::isPatch(p)); p = patch(2, 0, 0, 2); CHECK(!dev::isPatch(p)); }
    // the byte map: every id exists in the parameter map, no two entries overlap, values are read back
    std::ifstream f(argc > 1 ? argv[1] : "map/params.csv"); std::stringstream ss; ss << f.rdbuf(); auto m = ctl::parseMap(ss.str()); std::map<std::string, ctl::Param> ids; for (auto& q : m.params) ids[q.id] = q;
    std::set<std::pair<int, int>> bits; int count = 0;
    for (auto& b : dev::kPatchMap)
    {
        ++count; CHECK(ids.count(b.id)); CHECK(b.byte >= lib::kDataOff && b.byte < lib::kDataEnd); if (ids.count(b.id)) CHECK(!ids[b.id].isGlobal());
        if (b.width == 14) { for (int k = 0; k < 7; ++k) { CHECK(bits.insert({ b.byte, k }).second); CHECK(bits.insert({ b.byte + 1, k }).second); } }
        else for (int k = 0; k < b.width; ++k) CHECK(bits.insert({ b.byte, b.shift + k }).second);
    }
    CHECK(count > 400);
    { auto p = patch(0, 0, 0, 5); p[447] = 1; p[448] = 12; p[451] = 0x2B; p[46] = 33; std::map<std::string, int> v; dev::forEachValue(p, [&](const char* id, int x) { v[id] = x; }); CHECK(v["nrpn_2_63"] == 140 && v["nrpn_5_0"] == 3 && v["nrpn_5_1"] == 5 && v["cc_19"] == 33); }
    // moving through the four banks, finding a sound in them, and our own starting sound
    CHECK(dev::stepped(3, 127, 1) == 0 && dev::stepped(0, 0, -1) == 511 && dev::stepped(1, 127, 1) == 256 && dev::stepped(2, 5, -1) == 260);
    { std::array<lib::Bank, 4> k; for (int i = 0; i < 128; ++i) k[1].push_back({ patch(1, 0, i, 500u + unsigned(i)), {} }); CHECK(dev::whereIs(patch(0, 0, 9, 509), k) == 137 && dev::whereIs(patch(0, 0, 9, 9), k) == -1); k[2].push_back(k[1][9]); CHECK(dev::whereIs(patch(0, 0, 9, 509), k) == -1); }
    { auto p = dev::initPatch(); CHECK(dev::isPatch(p) && p[7] == 0 && lib::nameOf(p) == "New Sound"); std::map<std::string, int> v; dev::forEachValue(p, [&](const char* id, int x) { v[id] = x; }); CHECK(v["cc_74"] == 127 && v["cc_51"] == 127 && v["cc_52"] == 0 && v["cc_19"] == 2 && v["nrpn_2_63"] == 140 && v["nrpn_1_86"] == 64); for (auto& [id, x] : v) CHECK(ids.count(id) && x <= ids[id].maxV); }
    if (fails) { std::printf("%d check(s) failed\n", fails); return 1; }
    std::printf("device tests passed\n"); return 0;
}
