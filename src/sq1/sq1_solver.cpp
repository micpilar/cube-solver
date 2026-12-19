#include "cube/puzzle.hpp"
#include "cube/sq1.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cube {
namespace {

using sq1::Move;
using sq1::Shape;
using sq1::State;

using Perm = std::array<uint8_t, 8>;

constexpr int FACT[8] = {1, 1, 2, 6, 24, 120, 720, 5040};
constexpr uint16_t CUT_BITS = (1u << 5) | (1u << 11);

int rankPerm(const Perm& p) {
    int r = 0;
    for (int i = 0; i < 8; ++i) {
        int c = 0;
        for (int j = i + 1; j < 8; ++j)
            if (p[j] < p[i]) ++c;
        r += c * FACT[7 - i];
    }
    return r;
}

Perm unrankPerm(int r) {
    std::array<uint8_t, 8> available = {0, 1, 2, 3, 4, 5, 6, 7};
    Perm p{};
    int remaining = 8;
    for (int i = 0; i < 8; ++i) {
        int f = FACT[7 - i];
        int idx = r / f;
        r %= f;
        p[i] = available[static_cast<size_t>(idx)];
        for (int j = idx; j + 1 < remaining; ++j)
            available[static_cast<size_t>(j)] = available[static_cast<size_t>(j + 1)];
        --remaining;
    }
    return p;
}

Perm compPerm(const Perm& a, const Perm& b) {
    Perm r{};
    for (int i = 0; i < 8; ++i) r[i] = a[b[i]];
    return r;
}

Perm invPerm(const Perm& p) {
    Perm r{};
    for (int i = 0; i < 8; ++i) r[p[i]] = static_cast<uint8_t>(i);
    return r;
}

int layerMask(const Perm& p) {
    int m = 0;
    for (int i = 0; i < 8; ++i)
        if (p[i] < 4) m |= 1 << i;
    return m;
}

uint16_t rotMask(uint16_t m, int k) {
    k %= 12;
    if (k < 0) k += 12;
    if (!k) return static_cast<uint16_t>(m & 0xFFF);
    return static_cast<uint16_t>(((m << k) | (m >> (12 - k))) & 0xFFF);
}

Shape twistShape(const Shape& s, int x, int y) {
    return Shape{rotMask(s.top, x), rotMask(s.bot, y), s.slice};
}

bool canSlashShape(const Shape& s) {
    return !(s.top & CUT_BITS) && !(s.bot & CUT_BITS);
}

Shape slashShape(const Shape& s) {
    return Shape{static_cast<uint16_t>((s.top & 0x3F) | ((s.bot & 0x3F) << 6)),
                 static_cast<uint16_t>(((s.top >> 6) & 0x3F) | (s.bot & 0xFC0)),
                 !s.slice};
}

uint32_t shapeKey(const Shape& s) {
    return static_cast<uint32_t>(s.top) | (static_cast<uint32_t>(s.bot) << 12) |
           (static_cast<uint32_t>(s.slice ? 1 : 0) << 24);
}

Shape shapeFromKey(uint32_t k) {
    return Shape{static_cast<uint16_t>(k & 0xFFF),
                 static_cast<uint16_t>((k >> 12) & 0xFFF), ((k >> 24) & 1u) != 0};
}

// ---------------------------------------------------------------------------
// Embedded macro generators (verified in-repo by exhaustive BFS closure tests).
// Each macro returns the puzzle to cubic slice-solved shape.

struct Macro {
    std::string name;
    std::vector<Move> moves;
    Perm sc{};
    Perm se{};
};

struct MacroBank {
    std::vector<Macro> all;
    std::vector<Perm> layerPerms;
    std::vector<const Macro*> co;
    std::vector<const Macro*> eo;
    std::vector<const Macro*> cp;
    std::vector<const Macro*> ep;
    std::vector<const Macro*> obl;
    std::vector<const Macro*> pbl;

    const Macro* find(const char* name) const {
        for (const auto& m : all)
            if (m.name == name) return &m;
        return nullptr;
    }

    void add(const char* name, const char* alg) {
        Macro m;
        m.name = name;
        std::string err;
        if (!sq1::parseMoves(alg, m.moves, &err))
            throw std::runtime_error(std::string("bad embedded Square-1 macro ") + name + ": " + err);
        m.moves = sq1::simplifyMoves(m.moves);
        State st = State::solved();
        for (const Move& mv : m.moves) {
            if (!sq1::applyMove(st, mv, &err))
                throw std::runtime_error(std::string("illegal embedded Square-1 macro ") + name +
                                         ": " + err);
        }
        if (!sq1::isCubicSlice(st))
            throw std::runtime_error(std::string("embedded Square-1 macro is not cubic: ") + name);
        m.sc = sq1::cornerPerm(st);
        m.se = sq1::edgePerm(st);
        all.push_back(std::move(m));
    }

    static std::vector<Perm> buildLayerPerms() {
        std::vector<Perm> out;
        out.reserve(576);
        std::array<uint8_t, 4> top = {0, 1, 2, 3};
        std::array<uint8_t, 4> botStart = {4, 5, 6, 7};
        do {
            std::array<uint8_t, 4> bot = botStart;
            do {
                Perm p{};
                for (int i = 0; i < 4; ++i) {
                    p[static_cast<size_t>(i)] = top[static_cast<size_t>(i)];
                    p[static_cast<size_t>(4 + i)] = bot[static_cast<size_t>(i)];
                }
                out.push_back(p);
            } while (std::next_permutation(bot.begin(), bot.end()));
        } while (std::next_permutation(top.begin(), top.end()));
        return out;
    }

    MacroBank() {
        all.reserve(32);
        add("co1", "(-3,3)");
        add("co2", "(3,0)");
        add("co3", "/(6,6)/(-1,-5)");
        add("co4", "(1,-3)/(5,-4)/(0,-2)");
        add("eo1", "(0,3)");
        add("eo2", "(3,3)");
        add("eo3", "(-3,-4)/(1,1)/(-1,0)");
        add("eo4", "/(-3,6)/(3,3)/(-3,6)/");
        add("cp1", "(6,6)");
        add("cp2", "(6,-3)");
        add("cp3", "(3,0)");
        add("cp4", "/(-3,3)/(-3,-3)/(6,0)/");
        add("cp5", "/(6,3)/(3,3)/(3,6)/");
        add("ep1", "(0,2)/(0,-3)/(1,1)/(-1,2)/(0,-2)");
        add("ep2", "(-3,5)/(6,0)/(1,1)/(5,-1)/(3,-5)");
        add("ep3", "(1,0)/(5,5)/(1,-5)/(5,5)/(6,1)");
        add("ep4", "(6,5)/(-5,4)/(-1,-1)/(6,-3)/(6,-5)");
        add("ep5", "(-5,0)/(-3,3)/(-1,-1)/(4,-2)/(5,0)");
        add("ep6", "(1,0)/(2,2)/(0,-2)/(3,3)/(1,0)/(4,4)/(0,-2)/(2,2)/(0,-1)/(3,3)/");
        add("obl1", "(4,5)/(6,6)/");
        add("obl2", "(-3,5)/(4,-2)/(-1,0)");
        add("pbl1", "(3,-3)");
        add("pbl2", "(-3,6)");
        add("pbl3", "/(-3,3)/(-3,-3)/(6,0)/");
        add("pbl4", "/(6,3)/(3,3)/(3,6)/");
        add("pbl5", "(0,2)/(0,-3)/(1,1)/(-1,2)/(0,-2)");
        add("pbl6", "(1,0)/(2,2)/(0,-2)/(3,3)/(1,0)/(4,4)/(0,-2)/(2,2)/(0,-1)/(3,3)/");

        layerPerms = buildLayerPerms();
        auto push = [&](std::vector<const Macro*>& dst, std::initializer_list<const char*> names) {
            for (const char* n : names) {
                const Macro* m = find(n);
                if (!m) throw std::runtime_error("missing embedded Square-1 macro");
                dst.push_back(m);
            }
        };
        push(co, {"co1", "co2", "co3", "co4"});
        push(eo, {"eo1", "eo2", "eo3", "eo4"});
        push(cp, {"cp1", "cp2", "cp3", "cp4", "cp5"});
        push(ep, {"ep1", "ep2", "ep3", "ep4", "ep5", "ep6"});
        push(obl, {"obl1", "obl2"});
        push(pbl, {"pbl1", "pbl2", "pbl3", "pbl4", "pbl5", "pbl6"});
    }
};

const MacroBank& macroBank() {
    static const MacroBank bank;
    return bank;
}

// ---------------------------------------------------------------------------
// BFS lookup tables

struct PermTable {
    std::vector<uint8_t> dist;
    std::vector<uint8_t> gen;
    std::vector<const Macro*> macros;
};

PermTable buildPermTable(const std::vector<const Macro*>& macros, bool useCorners,
                         const std::vector<Perm>& goals) {
    PermTable t;
    t.macros = macros;
    t.dist.assign(40320, 0xFF);
    t.gen.assign(40320, 0xFF);
    std::vector<Perm> invG;
    invG.reserve(macros.size());
    for (const Macro* m : macros) invG.push_back(invPerm(useCorners ? m->sc : m->se));
    std::vector<int> queue;
    queue.reserve(40320);
    for (const Perm& g : goals) {
        int r = rankPerm(g);
        if (t.dist[static_cast<size_t>(r)] == 0xFF) {
            t.dist[static_cast<size_t>(r)] = 0;
            queue.push_back(r);
        }
    }
    for (size_t qi = 0; qi < queue.size(); ++qi) {
        int r = queue[qi];
        Perm x = unrankPerm(r);
        uint8_t d = t.dist[static_cast<size_t>(r)];
        for (size_t gi = 0; gi < invG.size(); ++gi) {
            Perm pred = compPerm(x, invG[gi]);
            int pr = rankPerm(pred);
            if (t.dist[static_cast<size_t>(pr)] == 0xFF) {
                t.dist[static_cast<size_t>(pr)] = static_cast<uint8_t>(d + 1);
                t.gen[static_cast<size_t>(pr)] = static_cast<uint8_t>(gi);
                queue.push_back(pr);
            }
        }
    }
    return t;
}

struct OblTable {
    std::vector<uint8_t> dist;
    std::vector<uint8_t> gen;
    std::vector<const Macro*> macros;
    std::vector<uint8_t> masks;
    std::array<int16_t, 256> maskId{};
};

OblTable buildOblTable() {
    const MacroBank& bank = macroBank();
    OblTable t;
    t.macros = bank.obl;
    t.maskId.fill(-1);
    for (int m = 0; m < 256; ++m) {
        if (__builtin_popcount(static_cast<unsigned>(m)) == 4) {
            t.maskId[static_cast<size_t>(m)] = static_cast<int16_t>(t.masks.size());
            t.masks.push_back(static_cast<uint8_t>(m));
        }
    }
    const size_t n = t.masks.size(); // 70
    std::vector<Perm> invSc, invSe;
    for (const Macro* m : t.macros) {
        invSc.push_back(invPerm(m->sc));
        invSe.push_back(invPerm(m->se));
    }
    auto applyMask = [](int mask, const Perm& eff) {
        int nm = 0;
        for (int i = 0; i < 8; ++i)
            if (mask & (1 << eff[static_cast<size_t>(i)])) nm |= 1 << i;
        return nm;
    };
    const int N = static_cast<int>(n * n);
    t.dist.assign(static_cast<size_t>(N), 0xFF);
    t.gen.assign(static_cast<size_t>(N), 0xFF);
    int goalMask = 0x0f;
    int goal = static_cast<int>(t.maskId[static_cast<size_t>(goalMask)] * n +
                                t.maskId[static_cast<size_t>(goalMask)]);
    std::vector<int> queue;
    queue.reserve(static_cast<size_t>(N));
    t.dist[static_cast<size_t>(goal)] = 0;
    queue.push_back(goal);
    for (size_t qi = 0; qi < queue.size(); ++qi) {
        int st = queue[qi];
        int cm = t.masks[static_cast<size_t>(st / static_cast<int>(n))];
        int em = t.masks[static_cast<size_t>(st % static_cast<int>(n))];
        uint8_t d = t.dist[static_cast<size_t>(st)];
        for (size_t gi = 0; gi < t.macros.size(); ++gi) {
            int pc = applyMask(cm, invSc[gi]);
            int pe = applyMask(em, invSe[gi]);
            int ns = static_cast<int>(t.maskId[static_cast<size_t>(pc)] * n +
                                      t.maskId[static_cast<size_t>(pe)]);
            if (t.dist[static_cast<size_t>(ns)] == 0xFF) {
                t.dist[static_cast<size_t>(ns)] = static_cast<uint8_t>(d + 1);
                t.gen[static_cast<size_t>(ns)] = static_cast<uint8_t>(gi);
                queue.push_back(ns);
            }
        }
    }
    return t;
}

struct PblTable {
    std::vector<uint8_t> dist;
    std::vector<uint8_t> gen;
    std::vector<const Macro*> macros;
    std::vector<Perm> lp;
    std::vector<int16_t> lpIndex;
};

PblTable buildPblTable() {
    const MacroBank& bank = macroBank();
    PblTable t;
    t.macros = bank.pbl;
    t.lp = bank.layerPerms;
    t.lpIndex.assign(40320, -1);
    for (size_t i = 0; i < t.lp.size(); ++i)
        t.lpIndex[static_cast<size_t>(rankPerm(t.lp[i]))] = static_cast<int16_t>(i);
    const int L = static_cast<int>(t.lp.size()); // 576
    const size_t G = t.macros.size();
    std::vector<std::vector<uint16_t>> invC(G, std::vector<uint16_t>(static_cast<size_t>(L)));
    std::vector<std::vector<uint16_t>> invE(G, std::vector<uint16_t>(static_cast<size_t>(L)));
    for (size_t gi = 0; gi < G; ++gi) {
        const Macro& m = *t.macros[gi];
        for (int i = 0; i < L; ++i) {
            Perm nc = compPerm(t.lp[static_cast<size_t>(i)], m.sc);
            Perm ne = compPerm(t.lp[static_cast<size_t>(i)], m.se);
            int jc = t.lpIndex[static_cast<size_t>(rankPerm(nc))];
            int je = t.lpIndex[static_cast<size_t>(rankPerm(ne))];
            if (jc < 0 || je < 0) throw std::runtime_error("Square-1 PBL transition is not layer-preserving");
            invC[gi][static_cast<size_t>(jc)] = static_cast<uint16_t>(i);
            invE[gi][static_cast<size_t>(je)] = static_cast<uint16_t>(i);
        }
    }
    const int N = L * L;
    t.dist.assign(static_cast<size_t>(N), 0xFF);
    t.gen.assign(static_cast<size_t>(N), 0xFF);
    Perm id = {0, 1, 2, 3, 4, 5, 6, 7};
    const int idIdx = t.lpIndex[static_cast<size_t>(rankPerm(id))];
    const int goal = idIdx * L + idIdx;
    std::vector<int> queue;
    queue.reserve(static_cast<size_t>(N));
    t.dist[static_cast<size_t>(goal)] = 0;
    queue.push_back(goal);
    for (size_t qi = 0; qi < queue.size(); ++qi) {
        int st = queue[qi];
        int c = st / L;
        int e = st % L;
        uint8_t d = t.dist[static_cast<size_t>(st)];
        for (size_t gi = 0; gi < G; ++gi) {
            int pc = invC[gi][static_cast<size_t>(c)];
            int pe = invE[gi][static_cast<size_t>(e)];
            int ns = pc * L + pe;
            if (t.dist[static_cast<size_t>(ns)] == 0xFF) {
                t.dist[static_cast<size_t>(ns)] = static_cast<uint8_t>(d + 1);
                t.gen[static_cast<size_t>(ns)] = static_cast<uint8_t>(gi);
                queue.push_back(ns);
            }
        }
    }
    return t;
}

struct ShapeNode {
    uint8_t dist = 0;
    uint8_t mx = 0;
    uint8_t my = 0;
    bool slash = false;
};

struct ShapeTable {
    std::unordered_map<uint32_t, ShapeNode> nodes;
    uint8_t maxDist = 0;
};

ShapeTable buildShapeTable() {
    ShapeTable t;
    t.nodes.reserve(50000);
    Shape goal = sq1::solvedShape();
    std::vector<uint32_t> queue;
    queue.reserve(40000);
    uint32_t gk = shapeKey(goal);
    t.nodes.emplace(gk, ShapeNode{0, 0, 0, false});
    queue.push_back(gk);
    for (size_t qi = 0; qi < queue.size(); ++qi) {
        uint32_t k = queue[qi];
        ShapeNode nd = t.nodes[k];
        Shape y = shapeFromKey(k);
        if (nd.dist > t.maxDist) t.maxDist = nd.dist;
        for (int mx = 0; mx < 12; ++mx) {
            for (int my = 0; my < 12; ++my) {
                if (mx == 0 && my == 0) continue;
                Shape x = twistShape(y, -mx, -my);
                uint32_t xk = shapeKey(x);
                if (t.nodes.find(xk) == t.nodes.end()) {
                    t.nodes.emplace(xk, ShapeNode{static_cast<uint8_t>(nd.dist + 1),
                                                  static_cast<uint8_t>(mx),
                                                  static_cast<uint8_t>(my), false});
                    queue.push_back(xk);
                }
            }
        }
        if (canSlashShape(y)) {
            Shape x = slashShape(y);
            uint32_t xk = shapeKey(x);
            if (t.nodes.find(xk) == t.nodes.end()) {
                t.nodes.emplace(xk, ShapeNode{static_cast<uint8_t>(nd.dist + 1), 0, 0, true});
                queue.push_back(xk);
            }
        }
    }
    return t;
}

const PermTable& coTable() {
    static const PermTable t =
        buildPermTable(macroBank().co, true, macroBank().layerPerms);
    return t;
}
const PermTable& eoTable() {
    static const PermTable t =
        buildPermTable(macroBank().eo, false, macroBank().layerPerms);
    return t;
}
const PermTable& cpTable() {
    static const PermTable t =
        buildPermTable(macroBank().cp, true, {Perm{0, 1, 2, 3, 4, 5, 6, 7}});
    return t;
}
const PermTable& epTable() {
    static const PermTable t =
        buildPermTable(macroBank().ep, false, {Perm{0, 1, 2, 3, 4, 5, 6, 7}});
    return t;
}
const OblTable& oblTable() {
    static const OblTable t = buildOblTable();
    return t;
}
const PblTable& pblTable() {
    static const PblTable t = buildPblTable();
    return t;
}
const ShapeTable& shapeTable() {
    static const ShapeTable t = buildShapeTable();
    return t;
}

// ---------------------------------------------------------------------------
// Session

enum class StageKind { Cubeshape, CO, EO, CP, EP, OBL, PBL };

bool stageKindFromId(const std::string& id, StageKind& out) {
    if (id == "cubeshape") out = StageKind::Cubeshape;
    else if (id == "co") out = StageKind::CO;
    else if (id == "eo") out = StageKind::EO;
    else if (id == "cp") out = StageKind::CP;
    else if (id == "ep") out = StageKind::EP;
    else if (id == "obl") out = StageKind::OBL;
    else if (id == "pbl") out = StageKind::PBL;
    else return false;
    return true;
}

bool stageGoal(StageKind k, const State& s) {
    switch (k) {
    case StageKind::Cubeshape:
        return sq1::isCubicSlice(s);
    case StageKind::CO:
        return sq1::cornersOriented(s);
    case StageKind::EO:
        return sq1::cornersOriented(s) && sq1::edgesOriented(s);
    case StageKind::CP:
        return sq1::cornersOriented(s) && sq1::edgesOriented(s) &&
               sq1::cornersPermuted(s);
    case StageKind::EP:
        return sq1::cornersOriented(s) && sq1::edgesOriented(s) &&
               sq1::cornersPermuted(s) && sq1::edgesPermuted(s) && s.isSolved();
    case StageKind::OBL:
        return sq1::cornersOriented(s) && sq1::edgesOriented(s);
    case StageKind::PBL:
        return sq1::cornersOriented(s) && sq1::edgesOriented(s) &&
               sq1::cornersPermuted(s) && sq1::edgesPermuted(s) && s.isSolved();
    }
    return false;
}

bool stagePrecondition(StageKind k, const State& s, std::string& err) {
    if (!sq1::isValidState(s, &err)) return false;
    if (k == StageKind::Cubeshape) return true;
    if (!sq1::isCubicSlice(s)) {
        err = "a cubic shape with solved slice is required";
        return false;
    }
    switch (k) {
    case StageKind::Cubeshape:
        return true;
    case StageKind::CO:
    case StageKind::OBL:
        return true;
    case StageKind::EO:
        if (!sq1::cornersOriented(s)) {
            err = "corners must be oriented (run CO first)";
            return false;
        }
        return true;
    case StageKind::CP:
        if (!sq1::cornersOriented(s)) {
            err = "corners must be oriented (run CO first)";
            return false;
        }
        if (!sq1::edgesOriented(s)) {
            err = "edges must be oriented (run EO first)";
            return false;
        }
        return true;
    case StageKind::EP:
        if (!sq1::cornersOriented(s)) {
            err = "corners must be oriented (run CO first)";
            return false;
        }
        if (!sq1::edgesOriented(s)) {
            err = "edges must be oriented (run EO first)";
            return false;
        }
        if (!sq1::cornersPermuted(s)) {
            err = "corners must be permuted (run CP first)";
            return false;
        }
        return true;
    case StageKind::PBL:
        if (!sq1::cornersOriented(s) || !sq1::edgesOriented(s)) {
            err = "corners and edges must be oriented (run OBL first)";
            return false;
        }
        return true;
    }
    return false;
}

class Sq1Session final : public PuzzleSession {
public:
    bool start(const std::string& canonicalState, const PuzzleRunConfig& config,
               std::string* errOut) override;
    SolveStatus step(uint64_t workBudget = 4000000) override;
    void cancel() override { cancelled_ = true; }
    const Progress& progress() const override { return progress_; }
    const PuzzleSolveResult& result() const override { return result_; }
    const PuzzlePlanInfo& plan() const override { return plan_; }
    const std::string& error() const override { return error_; }

private:
    void reset();
    void emit();
    SolveStatus fail(const std::string& msg);
    SolveStatus finishCancel();
    SolveStatus finishSuccess();
    bool applyMacro(const Macro& m, const std::string& stageId);
    void finishStage(StageKind k);
    const PermTable& permTableFor(StageKind k) const;

    State original_;
    State cur_;
    PuzzleRunConfig cfg_;
    PuzzlePlanInfo plan_;
    PuzzleSolveResult result_;
    Progress progress_;
    Timer timer_;
    std::string methodId_;
    std::string error_;

    bool started_ = false;
    bool finished_ = false;
    bool cancelled_ = false;
    bool failed_ = false;
    SolveStatus finalStatus_ = SolveStatus::Running;

    size_t nextStage_ = 0;
    bool stageActive_ = false;
    StageKind activeKind_ = StageKind::Cubeshape;
    std::vector<Move> stageMoves_;
    uint64_t stageNodes_ = 0;
    double stageStartMs_ = 0.0;

    std::vector<Move> totalMoves_;
    uint64_t nodes_ = 0;
};

void Sq1Session::reset() {
    original_ = State::solved();
    cur_ = State::solved();
    cfg_ = PuzzleRunConfig{};
    plan_ = PuzzlePlanInfo{};
    result_ = PuzzleSolveResult{};
    progress_ = Progress{};
    timer_ = Timer{};
    methodId_.clear();
    error_.clear();
    started_ = false;
    finished_ = false;
    cancelled_ = false;
    failed_ = false;
    finalStatus_ = SolveStatus::Running;
    nextStage_ = 0;
    stageActive_ = false;
    stageMoves_.clear();
    stageNodes_ = 0;
    stageStartMs_ = 0.0;
    totalMoves_.clear();
    nodes_ = 0;
}

void Sq1Session::emit() {
    progress_.nodes = nodes_;
    progress_.elapsedMs = timer_.ms();
    progress_.nodesPerSec =
        progress_.elapsedMs > 0 ? static_cast<double>(progress_.nodes) * 1000.0 / progress_.elapsedMs
                                : 0.0;
    if (onProgress) onProgress(progress_);
}

SolveStatus Sq1Session::fail(const std::string& msg) {
    error_ = msg;
    failed_ = true;
    finished_ = true;
    finalStatus_ = SolveStatus::Error;
    result_.ok = false;
    result_.verified = false;
    result_.error = msg;
    result_.method = methodId_;
    result_.inputState = sq1::stateToString(original_);
    result_.nodes = nodes_;
    result_.elapsedMs = timer_.ms();
    result_.plan.clear();
    for (const auto& st : plan_.stages) result_.plan.push_back(st.id);
    progress_.kind = "error";
    progress_.phase = "error";
    progress_.message = msg;
    progress_.done = true;
    progress_.cancelled = false;
    emit();
    return SolveStatus::Error;
}

SolveStatus Sq1Session::finishCancel() {
    error_ = "cancelled";
    finished_ = true;
    finalStatus_ = SolveStatus::Cancelled;
    result_.ok = false;
    result_.verified = false;
    result_.error = "cancelled";
    result_.method = methodId_;
    result_.inputState = sq1::stateToString(original_);
    result_.nodes = nodes_;
    result_.elapsedMs = timer_.ms();
    result_.plan.clear();
    for (const auto& st : plan_.stages) result_.plan.push_back(st.id);
    progress_.kind = "error";
    progress_.phase = "cancelled";
    progress_.message = "cancelled";
    progress_.done = true;
    progress_.cancelled = true;
    emit();
    return SolveStatus::Cancelled;
}

const PermTable& Sq1Session::permTableFor(StageKind k) const {
    switch (k) {
    case StageKind::CO: return coTable();
    case StageKind::EO: return eoTable();
    case StageKind::CP: return cpTable();
    case StageKind::EP: return epTable();
    default: return coTable();
    }
}

bool Sq1Session::applyMacro(const Macro& m, const std::string& stageId) {
    std::string err;
    for (const Move& mv : m.moves) {
        if (!sq1::applyMove(cur_, mv, &err)) {
            error_ = "internal error in stage '" + stageId + "' applying macro " + m.name + ": " +
                     err;
            return false;
        }
        stageMoves_.push_back(mv);
    }
    return true;
}

void Sq1Session::finishStage(StageKind k) {
    PuzzleStageResult rep;
    rep.id = plan_.stages[nextStage_].id;
    rep.name = plan_.stages[nextStage_].name;
    rep.alg = sq1::formatMoves(stageMoves_);
    for (const Move& mv : stageMoves_) rep.moves.push_back(sq1::formatMove(mv));
    rep.htm = static_cast<int>(stageMoves_.size());
    rep.qtm = rep.htm;
    rep.nodes = stageNodes_;
    rep.elapsedMs = timer_.ms() - stageStartMs_;
    totalMoves_.insert(totalMoves_.end(), stageMoves_.begin(), stageMoves_.end());
    result_.stages.push_back(std::move(rep));

    if (stageGoal(k, cur_)) {
        // Verified above before calling; keep this call site explicit.
    }
    progress_.kind = "stage";
    progress_.stageId = plan_.stages[nextStage_].id;
    progress_.stageName = plan_.stages[nextStage_].name;
    progress_.stageIndex = static_cast<int>(nextStage_) + 1;
    progress_.stageCount = static_cast<int>(plan_.stages.size());
    progress_.phase = "done";
    progress_.message = "solved " + plan_.stages[nextStage_].name;
    progress_.solutions = 0;
    progress_.done = false;
    progress_.cancelled = false;
    emit();

    ++nextStage_;
    stageActive_ = false;
    stageMoves_.clear();
    stageNodes_ = 0;
}

SolveStatus Sq1Session::finishSuccess() {
    StageKind lastKind = StageKind::Cubeshape;
    if (!stageKindFromId(plan_.stages.back().id, lastKind))
        return fail("internal error: unknown stage '" + plan_.stages.back().id + "'");

    State replay = sq1::applyMoves(original_, totalMoves_);
    if (!stageGoal(lastKind, cur_))
        return fail("verification failed for final stage '" + plan_.stages.back().id + "'");
    if (!stageGoal(lastKind, replay))
        return fail("verification failed replaying solution for final stage '" +
                    plan_.stages.back().id + "'");
    if (!stageGoal(lastKind, replay) || replay != cur_)
        return fail("verification failed: replay state differs from solver state");

    result_.ok = true;
    result_.verified = true;
    result_.solved = replay.isSolved();
    result_.complete = !plan_.truncated && !plan_.singleStage;
    if (result_.complete && !result_.solved)
        return fail("verification failed: full plan did not solve the Square-1");
    result_.error.clear();
    result_.method = methodId_;
    result_.inputState = sq1::stateToString(original_);
    result_.solution = sq1::formatMoves(totalMoves_);
    result_.moves.clear();
    for (const Move& mv : totalMoves_) result_.moves.push_back(sq1::formatMove(mv));
    result_.plan.clear();
    for (const auto& st : plan_.stages) result_.plan.push_back(st.id);
    result_.htm = static_cast<int>(totalMoves_.size());
    result_.qtm = result_.htm;
    result_.nodes = nodes_;
    result_.elapsedMs = timer_.ms();
    result_.solutionsFound = 1;

    finished_ = true;
    finalStatus_ = SolveStatus::Done;
    progress_.kind = "done";
    progress_.stageId = plan_.stages.back().id;
    progress_.stageName = plan_.stages.back().name;
    progress_.stageIndex = static_cast<int>(plan_.stages.size());
    progress_.stageCount = static_cast<int>(plan_.stages.size());
    progress_.phase = "complete";
    progress_.message = "verified";
    progress_.solutions = 1;
    progress_.done = true;
    progress_.cancelled = false;
    progress_.nodes = nodes_;
    emit();
    return SolveStatus::Done;
}

bool Sq1Session::start(const std::string& canonicalState, const PuzzleRunConfig& config,
                       std::string* errOut) {
    reset();
    timer_ = Timer{};
    auto failStart = [&](const std::string& msg) {
        error_ = msg;
        result_.ok = false;
        result_.error = msg;
        if (errOut) *errOut = msg;
        return false;
    };

    State parsed;
    std::string perr;
    if (!sq1::parseState(canonicalState, parsed, &perr)) return failStart(perr);

    const PuzzleDescriptor* pdesc = findPuzzleDescriptor("sq1");
    std::string requestedMethod = config.method;
    if (requestedMethod.empty()) requestedMethod = "vandenbergh";
    const PuzzleMethodDescriptor* mdesc = findMethodDescriptor("sq1", requestedMethod);
    if (!mdesc) return failStart("unknown Square-1 method '" + config.method + "'");
    if (!mdesc->implemented) return failStart("Square-1 method '" + mdesc->id + "' is not implemented yet");
    if (pdesc && !pdesc->implemented) return failStart("Square-1 is not implemented yet");
    methodId_ = mdesc->id;

    // Validate generic options accepted by this puzzle.
    for (const auto& kv : config.options) {
        std::string key;
        for (char c : kv.first)
            key.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        if (key != "metric" && key != "nodes" && key != "size")
            return failStart("unknown option '" + kv.first + "' for Square-1");
    }

    PuzzlePlanInfo plan;
    std::string planErr;
    if (!buildPuzzlePlan("sq1", config, plan, &planErr)) return failStart(planErr);
    plan_ = plan;
    cfg_ = config;
    cfg_.method = methodId_;
    original_ = parsed;
    cur_ = parsed;
    result_.inputState = sq1::stateToString(parsed);
    result_.method = methodId_;
    result_.plan.clear();
    for (const auto& st : plan_.stages) result_.plan.push_back(st.id);

    if (plan_.singleStage) {
        StageKind k = StageKind::Cubeshape;
        if (!stageKindFromId(plan_.stages[0].id, k))
            return failStart("internal error: unknown Square-1 stage '" + plan_.stages[0].id + "'");
        std::string reason;
        if (!stagePrecondition(k, cur_, reason)) {
            return failStart("precondition failed for single stage '" + plan_.stages[0].id +
                             "': " + reason);
        }
    }

    started_ = true;
    progress_ = Progress{};
    progress_.kind = "stage";
    progress_.stageId = plan_.stages[0].id;
    progress_.stageName = plan_.stages[0].name;
    progress_.stageIndex = 1;
    progress_.stageCount = static_cast<int>(plan_.stages.size());
    progress_.phase = "ready";
    progress_.message = "ready";
    progress_.nodes = 0;
    progress_.solutions = 0;
    progress_.done = false;
    progress_.cancelled = false;
    return true;
}

SolveStatus Sq1Session::step(uint64_t workBudget) {
    if (!started_) return SolveStatus::Error;
    if (finished_) return finalStatus_;
    if (cancelled_) return finishCancel();
    if (workBudget == 0) return SolveStatus::Running;

    uint64_t work = 0;
    if (nextStage_ >= plan_.stages.size()) return finishSuccess();

    while (work < workBudget) {
        if (cancelled_) return finishCancel();
        if (cfg_.timeLimitMs > 0 && timer_.ms() > static_cast<double>(cfg_.timeLimitMs))
            return fail("time limit exceeded");
        if (cfg_.nodeLimit > 0 && nodes_ >= cfg_.nodeLimit) return fail("node limit exceeded");
        if (nextStage_ >= plan_.stages.size()) return finishSuccess();

        StageKind kind = activeKind_;
        std::string stageId = plan_.stages[nextStage_].id;
        std::string stageName = plan_.stages[nextStage_].name;
        if (!stageKindFromId(stageId, kind))
            return fail("internal error: unknown Square-1 stage '" + stageId + "'");

        if (!stageActive_) {
            std::string preErr;
            if (!stagePrecondition(kind, cur_, preErr))
                return fail("precondition failed for stage '" + stageId + "': " + preErr);
            stageActive_ = true;
            activeKind_ = kind;
            stageMoves_.clear();
            stageNodes_ = 0;
            stageStartMs_ = timer_.ms();
            progress_.kind = "stage";
            progress_.stageId = stageId;
            progress_.stageName = stageName;
            progress_.stageIndex = static_cast<int>(nextStage_) + 1;
            progress_.stageCount = static_cast<int>(plan_.stages.size());
            progress_.phase = "solving";
            progress_.message = "running " + stageName;
            progress_.solutions = 0;
            progress_.done = false;
            progress_.cancelled = false;
            emit();
        }

        bool done = false;
        switch (activeKind_) {
        case StageKind::Cubeshape: {
            if (sq1::isCubicSlice(cur_)) {
                done = true;
                break;
            }
            Shape sh = sq1::shapeOf(cur_);
            const ShapeTable& tab = shapeTable();
            auto it = tab.nodes.find(shapeKey(sh));
            if (it == tab.nodes.end())
                return fail("internal error: unreachable Square-1 shape " + sq1::stateToString(cur_));
            const ShapeNode& nd = it->second;
            if (nd.slash) {
                Move mv{true, 0, 0};
                std::string e;
                if (!sq1::applyMove(cur_, mv, &e))
                    return fail("internal error during cubeshape: " + e);
                stageMoves_.push_back(mv);
            } else {
                Move mv{false, static_cast<int8_t>(nd.mx), static_cast<int8_t>(nd.my)};
                sq1::applyTwist(cur_, mv.x, mv.y);
                stageMoves_.push_back(mv);
            }
            break;
        }
        case StageKind::CO:
        case StageKind::EO:
        case StageKind::CP:
        case StageKind::EP: {
            const PermTable& t = permTableFor(activeKind_);
            Perm p = (activeKind_ == StageKind::EO || activeKind_ == StageKind::EP)
                         ? sq1::edgePerm(cur_)
                         : sq1::cornerPerm(cur_);
            int r = rankPerm(p);
            uint8_t d = t.dist[static_cast<size_t>(r)];
            if (d == 0xFF)
                return fail("internal error: unreachable Square-1 " + stageId + " coordinate");
            if (d == 0) {
                done = true;
                break;
            }
            uint8_t gi = t.gen[static_cast<size_t>(r)];
            if (gi >= t.macros.size()) return fail("internal error: missing macro for " + stageId);
            if (!applyMacro(*t.macros[gi], stageId)) return fail(error_);
            ++stageNodes_;
            break;
        }
        case StageKind::OBL: {
            const OblTable& t = oblTable();
            int cm = layerMask(sq1::cornerPerm(cur_));
            int em = layerMask(sq1::edgePerm(cur_));
            int ci = t.maskId[static_cast<size_t>(cm)];
            int ei = t.maskId[static_cast<size_t>(em)];
            if (ci < 0 || ei < 0) return fail("internal error: invalid OBL mask");
            int idx = ci * 70 + ei;
            if (t.dist[static_cast<size_t>(idx)] == 0) {
                done = true;
                break;
            }
            uint8_t gi = t.gen[static_cast<size_t>(idx)];
            if (gi >= t.macros.size()) return fail("internal error: missing macro for obl");
            if (!applyMacro(*t.macros[gi], stageId)) return fail(error_);
            ++stageNodes_;
            break;
        }
        case StageKind::PBL: {
            const PblTable& t = pblTable();
            Perm cp = sq1::cornerPerm(cur_);
            Perm ep = sq1::edgePerm(cur_);
            int ci = t.lpIndex[static_cast<size_t>(rankPerm(cp))];
            int ei = t.lpIndex[static_cast<size_t>(rankPerm(ep))];
            if (ci < 0 || ei < 0) return fail("internal error: PBL coordinate is not layer-preserving");
            int idx = ci * 576 + ei;
            if (t.dist[static_cast<size_t>(idx)] == 0) {
                done = true;
                break;
            }
            uint8_t gi = t.gen[static_cast<size_t>(idx)];
            if (gi >= t.macros.size()) return fail("internal error: missing macro for pbl");
            if (!applyMacro(*t.macros[gi], stageId)) return fail(error_);
            ++stageNodes_;
            break;
        }
        }
        ++work;
        ++nodes_;

        if (done) {
            if (!stageGoal(activeKind_, cur_))
                return fail("verification failed for stage '" + stageId + "'");
            finishStage(activeKind_);
            if (nextStage_ >= plan_.stages.size()) return finishSuccess();
            if (work >= workBudget) {
                emit();
                return SolveStatus::Running;
            }
            continue;
        }
        if (work >= workBudget) {
            progress_.phase = "solving";
            progress_.message = "running " + stageName;
            emit();
            return SolveStatus::Running;
        }
    }
    emit();
    return SolveStatus::Running;
}

} // namespace

std::unique_ptr<PuzzleSession> createSq1Session() {
    return std::make_unique<Sq1Session>();
}

} // namespace cube
