#include "cube/algs.hpp"
#include "cube/algs_data.hpp"
#include "cube/zz_f2l_data.hpp"
#include "cube/cube.hpp"

#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace cube {

using Key = uint64_t;
using KeyFn = std::function<Key(const Cube&)>;
using Pred = std::function<bool(const Cube&)>;

namespace {

Cube applyMoves(Cube c, const std::vector<int>& moves) {
    for (int t : moves) c = applyTransform(c, tokenMove(t));
    return c;
}

std::vector<int> inverseMoves(const std::vector<int>& moves) {
    std::vector<int> out;
    out.reserve(moves.size());
    for (auto it = moves.rbegin(); it != moves.rend(); ++it) out.push_back(inverseToken(*it));
    return out;
}

Cube inverseState(const std::vector<int>& moves) { return applyMoves(Cube::solved(), inverseMoves(moves)); }

bool topCornersOriented(const Cube& c) {
    for (int i = 0; i < 4; ++i)
        if (c.co[i] != 0) return false;
    return true;
}
bool topEdgesOriented(const Cube& c) {
    for (int i = 0; i < 4; ++i)
        if (c.eo[i] != 0) return false;
    return true;
}
bool areCornersOriented(const Cube& c) {
    for (int i = 0; i < N_CORNERS; ++i)
        if (c.co[i] != 0) return false;
    return true;
}
bool areEdgesOriented(const Cube& c) {
    for (int i = 0; i < N_EDGES; ++i)
        if (c.eo[i] != 0) return false;
    return true;
}
bool areCornersSolved(const Cube& c) {
    for (int i = 0; i < N_CORNERS; ++i)
        if (c.cp[i] != i || c.co[i] != 0) return false;
    return true;
}
bool cornersSolvedUpToU(const Cube& c) {
    for (int u = 0; u < 4; ++u) {
        Cube x = c;
        if (u) x = applyMoves(c, {makeToken(0, u)});
        bool ok = true;
        for (int i = 0; i < N_CORNERS; ++i)
            if (x.cp[i] != i || x.co[i] != 0) { ok = false; break; }
        if (ok) return true;
    }
    return false;
}
bool isF2L(const Cube& c) {
    for (int i = 4; i < 8; ++i)
        if (c.cp[i] != i || c.co[i] != 0) return false;
    for (int i = 4; i < 12; ++i)
        if (c.ep[i] != i || c.eo[i] != 0) return false;
    return true;
}
bool solvedUpToU(const Cube& c) {
    if (!centersSolved(c)) return false;
    if (c == Cube::solved()) return true;
    for (int k = 1; k < 4; ++k) {
        const Cube& u = tokenMove(makeToken(0, k));
        if (c == u) return true;
    }
    return false;
}
bool rouxBlocksSolved(const Cube& c) {
    // Left block: corners DLF(5), DBL(6); edges DL(6), FL(9), BL(10).
    // Right block: corners DFR(4), DRB(7); edges DR(4), FR(8), BR(11).
    for (int i : {4, 5, 6, 7})
        if (c.cp[i] != i || c.co[i] != 0) return false;
    for (int i : {4, 6, 8, 9, 10, 11})
        if (c.ep[i] != i || c.eo[i] != 0) return false;
    return true;
}

Key keyOrient(const Cube& c) {
    Key k = 0;
    for (int i = 0; i < 4; ++i) k = k * 3 + c.co[i];
    for (int i = 0; i < 4; ++i) k = k * 2 + c.eo[i];
    return k;
}
Key keyCornerOrient(const Cube& c) {
    Key k = 0;
    for (int i = 0; i < 4; ++i) k = k * 3 + c.co[i];
    return k;
}
Key keyEdgeOrient(const Cube& c) {
    Key k = 0;
    for (int i = 0; i < 4; ++i) k = (k << 1) | c.eo[i];
    return k;
}
Key keyTopCorner(const Cube& c) {
    Key k = 0;
    for (int i = 0; i < 4; ++i) {
        k = (k << 3) | c.cp[i];
        k = (k << 2) | c.co[i];
    }
    return k;
}
Key keyTopEdge(const Cube& c) {
    Key k = 0;
    for (int i = 0; i < 4; ++i) {
        k = (k << 4) | c.ep[i];
        k = (k << 1) | c.eo[i];
    }
    return k;
}
Key keyFullTop(const Cube& c) { return (keyTopCorner(c) << 20) | keyTopEdge(c); }
Key keyTopCornerEo(const Cube& c) { return (keyTopCorner(c) << 4) | keyEdgeOrient(c); }

int cornerPos(const Cube& c, int id) {
    for (int i = 0; i < 8; ++i) if (c.cp[i] == id) return i;
    return -1;
}
int edgePos(const Cube& c, int id) {
    for (int i = 0; i < 12; ++i) if (c.ep[i] == id) return i;
    return -1;
}
Key keyPair(const Cube& c, int cid, int eid) {
    int cp = cornerPos(c, cid), ep = edgePos(c, eid);
    int co = cp >= 0 ? c.co[cp] : 0, eo = ep >= 0 ? c.eo[ep] : 0;
    int cc = cp * 3 + co;
    int ee = ep * 2 + eo;
    return static_cast<Key>(cc) * 24 + ee;
}
Key keyPairEo(const Cube& c, int cid, int eid) {
    return (keyPair(c, cid, eid) << 4) | keyEdgeOrient(c);
}

struct Entry {
    std::vector<int> moves;
    std::string caseName;
    std::string alg;
};

struct Table {
    std::unordered_map<Key, Entry> map;
    bool built = false;
    int accepted = 0;
};

struct CandidateSpec {
    KeyFn key;
    Pred pre;
    Pred goal;
    bool requireCenters = true;
    int slot = -1; // >=0: slot-specific F2L key
};

bool candidateKey(const CandidateSpec& spec, const std::vector<int>& moves, Key& keyOut) {
    if (moves.empty()) return false;
    Cube c = inverseState(moves);
    if (!spec.pre(c)) return false;
    if (spec.requireCenters && !centersSolved(c)) return false;
    Cube after = applyMoves(c, moves);
    if (!spec.goal(after)) return false;
    keyOut = spec.key(c);
    return true;
}

bool addCandidateKey(Table& t, const std::string& caseName, const std::vector<int>& moves,
                     const std::string& algText, Key key) {
    auto it = t.map.find(key);
    if (it != t.map.end() && it->second.moves.size() <= moves.size()) return false;
    t.map[key] = Entry{moves, caseName, algText};
    ++t.accepted;
    return true;
}

bool addCandidate(Table& t, const CandidateSpec& spec, const std::string& caseName,
                  const std::vector<int>& moves, const std::string& algText) {
    Key key = 0;
    if (!candidateKey(spec, moves, key)) return false;
    return addCandidateKey(t, caseName, moves, algText, key);
}

// Shortest sequence of x/y/z rotation tokens reaching each of the 24
// whole-cube orientations. Used to append a corrective regrip so that a
// normalized algorithm preserves the centre frame exactly.
const std::vector<std::vector<int>>& rotationPaths() {
    static const std::vector<std::vector<int>> paths = [] {
        std::vector<std::vector<int>> out(numRotations());
        std::vector<int> seen(numRotations(), -1);
        std::vector<int> queue;
        seen[0] = 0;
        queue.push_back(0);
        for (size_t qi = 0; qi < queue.size(); ++qi) {
            int o = queue[qi];
            for (int base = ROTATION_BASE; base < ROTATION_BASE + 3; ++base) {
                for (int p = 1; p <= 3; ++p) {
                    int tok = makeToken(base, p);
                    int no = nextOrientation(o, tok);
                    if (seen[no] >= 0) continue;
                    seen[no] = o;
                    out[no] = out[o];
                    out[no].push_back(tok);
                    queue.push_back(no);
                }
            }
        }
        return out;
    }();
    return paths;
}

Cube applyTokenMoves(Cube c, const std::vector<int>& moves) {
    for (int t : moves) c = applyTransform(c, tokenMove(t));
    return c;
}

std::vector<int> normalizeRaw(const char* alg) {
    std::vector<int> norm;
    std::string err;
    if (!normalizeAlg(alg, norm, &err)) return {};
    norm = simplifyAlg(norm);
    auto& paths = rotationPaths();
    // The normalized token stream may leave the core rotated relative to the
    // fixed frame (wide/slice moves).  Appending the matching whole-cube
    // rotation regrip restores the centre frame, so the sequence is a valid
    // transform on centre-solved states.
    for (size_t o = 0; o < paths.size(); ++o) {
        std::vector<int> cand = norm;
        cand.insert(cand.end(), paths[o].begin(), paths[o].end());
        cand = simplifyAlg(cand);
        Cube c = applyTokenMoves(Cube::solved(), cand);
        if (centersSolved(c)) return cand;
    }
    return {};
}

// If an algorithm has only U-layer corner permutation (an AUF) and leaves
// corner orientation untouched, append the inverse U turn so it preserves the
// corners exactly.  Essential for edge-keyed tables (ELL/EPLL), where the
// lookup key does not encode corners.
std::vector<int> canonicalizeCornerAuf(std::vector<int> moves) {
    Cube action = applyTokenMoves(Cube::solved(), moves);
    if (!areCornersOriented(action)) return {};
    auto cornersExact = [](const Cube& c) {
        for (int i = 0; i < N_CORNERS; ++i)
            if (c.cp[i] != i || c.co[i] != 0) return false;
        return true;
    };
    if (cornersExact(action)) return moves;
    for (int p = 1; p <= 3; ++p) {
        Cube c = applyTransform(action, tokenMove(makeToken(0, p)));
        if (!cornersExact(c)) continue;
        moves.push_back(makeToken(0, p));
        return simplifyAlg(moves);
    }
    return {};
}

Table& tableFor(AlgSet set);
AlgMatch lookupGeneric(AlgSet set, const Cube& c, const KeyFn& key, const Pred& goal);

} // namespace

// ---- public predicates ----
bool f2lSolved(const Cube& c) { return isF2L(c); }
bool allCornersSolved(const Cube& c) { return areCornersSolved(c); }
bool allEdgesOriented(const Cube& c) { return areEdgesOriented(c); }
bool allCornersOriented(const Cube& c) { return areCornersOriented(c); }
bool blockEdgesSolved(const Cube& c) { return rouxBlocksSolved(c); }


namespace {

void buildColl(Table& t);
void buildCmll(Table& t);
void buildOllcp(Table& t);
void buildZbll(Table& t);
void buildEll(Table& t);
void buildF2lSlot(Table& t, int slot);
void buildWvls(Table& t);
void buildZbls(Table& t);
void buildVhls(Table& t);
void buildZzF2l(Table& t);

void buildOll(Table& t) {
    for (int i = 0; i < algs_data::RAW_ALGS_COUNT; ++i) {
        const auto& r = algs_data::RAW_ALGS[i];
        if (std::string(r.set) != "OLL") continue;
        auto moves = normalizeRaw(r.alg);
        CandidateSpec spec{keyOrient, [](const Cube& c) { return isF2L(c) && centersSolved(c); },
                           [](const Cube& c) {
                               return isF2L(c) && topCornersOriented(c) && topEdgesOriented(c) &&
                                      centersSolved(c);
                           }};
        addCandidate(t, spec, r.caseName, moves, r.alg);
    }
    t.built = true;
}

void buildPll(Table& t) {
    for (int i = 0; i < algs_data::RAW_ALGS_COUNT; ++i) {
        const auto& r = algs_data::RAW_ALGS[i];
        if (std::string(r.set) != "PLL") continue;
        auto moves = normalizeRaw(r.alg);
        CandidateSpec spec{keyFullTop, [](const Cube& c) { return isF2L(c) && centersSolved(c); },
                           [](const Cube& c) { return solvedUpToU(c); }};
        addCandidate(t, spec, r.caseName, moves, r.alg);
    }
    t.built = true;
}

void buildEoll(Table& t) {
    for (int i = 0; i < algs_data::RAW_ALGS_COUNT; ++i) {
        const auto& r = algs_data::RAW_ALGS[i];
        if (std::string(r.set) != "OLL") continue;
        auto moves = normalizeRaw(r.alg);
        CandidateSpec spec{keyEdgeOrient, [](const Cube& c) { return isF2L(c) && centersSolved(c); },
                           [](const Cube& c) {
                               return isF2L(c) && topEdgesOriented(c) && centersSolved(c);
                           }};
        addCandidate(t, spec, r.caseName, moves, r.alg);
    }
    t.built = true;
}

void buildOcll(Table& t) {
    for (int i = 0; i < algs_data::RAW_ALGS_COUNT; ++i) {
        const auto& r = algs_data::RAW_ALGS[i];
        if (std::string(r.set) != "OLL") continue;
        auto moves = normalizeRaw(r.alg);
        CandidateSpec spec{keyCornerOrient,
                           [](const Cube& c) {
                               return isF2L(c) && topEdgesOriented(c) && centersSolved(c);
                           },
                           [](const Cube& c) {
                               return isF2L(c) && topCornersOriented(c) && centersSolved(c);
                           }};
        addCandidate(t, spec, r.caseName, moves, r.alg);
    }
    t.built = true;
}

void buildCpll(Table& t) {
    for (int i = 0; i < algs_data::RAW_ALGS_COUNT; ++i) {
        const auto& r = algs_data::RAW_ALGS[i];
        if (std::string(r.set) != "PLL") continue;
        auto moves = normalizeRaw(r.alg);
        CandidateSpec spec{keyTopCorner,
                           [](const Cube& c) {
                               return isF2L(c) && areCornersOriented(c) && centersSolved(c);
                           },
                           [](const Cube& c) {
                               return isF2L(c) && areCornersSolved(c) && areCornersOriented(c) &&
                                      centersSolved(c);
                           }};
        addCandidate(t, spec, r.caseName, moves, r.alg);
    }
    t.built = true;
}

void buildEpll(Table& t) {
    for (int i = 0; i < algs_data::RAW_ALGS_COUNT; ++i) {
        const auto& r = algs_data::RAW_ALGS[i];
        if (std::string(r.set) != "PLL") continue;
        auto moves = canonicalizeCornerAuf(normalizeRaw(r.alg));
        CandidateSpec spec{keyTopEdge,
                           [](const Cube& c) {
                               return isF2L(c) && areCornersSolved(c) && centersSolved(c);
                           },
                           [](const Cube& c) { return solvedUpToU(c); }};
        addCandidate(t, spec, r.caseName, moves, r.alg);
    }
    t.built = true;
}

Table& tableFor(AlgSet set) {
    static Table tables[20];
    static std::once_flag once[20];
    const int idx = static_cast<int>(set);
    std::call_once(once[idx], [&]() {
        switch (set) {
            case AlgSet::OLL: buildOll(tables[idx]); break;
            case AlgSet::PLL: buildPll(tables[idx]); break;
            case AlgSet::EOLL: buildEoll(tables[idx]); break;
            case AlgSet::OCLL: buildOcll(tables[idx]); break;
            case AlgSet::CPCLL: buildCpll(tables[idx]); break;
            case AlgSet::EPLL: buildEpll(tables[idx]); break;
            case AlgSet::COLL: buildColl(tables[idx]); break;
            case AlgSet::CMLL: buildCmll(tables[idx]); break;
            case AlgSet::OLLCP: buildOllcp(tables[idx]); break;
            case AlgSet::ZBLL: buildZbll(tables[idx]); break;
            case AlgSet::ELL: buildEll(tables[idx]); break;
            case AlgSet::F2L: buildF2lSlot(tables[idx], 0); break;
            case AlgSet::WVLS: buildWvls(tables[idx]); break;
            case AlgSet::ZBLS: buildZbls(tables[idx]); break;
            case AlgSet::VHLS: buildVhls(tables[idx]); break;
            case AlgSet::ZZF2L: buildZzF2l(tables[idx]); break;
            default: break;
        }
    });
    return tables[idx];
}

AlgMatch lookupInTable(Table& t, AlgSet set, const Cube& c, const KeyFn& key, const Pred& goal) {
    AlgMatch out;
    out.set = set;
    // Already at the goal, allowing a U adjustment to reach the exact goal.
    for (int t0 = 0; t0 < 4; ++t0) {
        std::vector<int> mv;
        if (t0) mv.push_back(makeToken(0, t0));
        if (goal(applyMoves(c, mv))) {
            out.found = true;
            out.skipped = mv.empty();
            out.moves = std::move(mv);
            out.alg = formatAlg(out.moves);
            return out;
        }
    }
    for (int k = 0; k < 4; ++k) {
        std::vector<int> pre;
        if (k) pre.push_back(makeToken(0, k));
        Cube x = applyMoves(c, pre);
        for (int j = 0; j < 4; ++j) {
            Cube y = x;
            if (j) y = applyTransform(tokenMove(makeToken(0, 4 - j)), x); // U^{-j} * x
            auto it = t.map.find(key(y));
            if (it == t.map.end()) continue;
            std::vector<int> base = pre;
            base.insert(base.end(), it->second.moves.begin(), it->second.moves.end());
            Cube after = applyMoves(c, base);
            for (int q = 0; q < 4; ++q) {
                std::vector<int> cand = base;
                if (q) cand.push_back(makeToken(0, q));
                Cube candState = after;
                if (q) candState = applyMoves(after, {makeToken(0, q)});
                if (goal(candState)) {
                    out.found = true;
                    out.caseName = it->second.caseName;
                    out.moves = std::move(cand);
                    out.alg = formatAlg(out.moves);
                    return out;
                }
            }
        }
    }
    return out;
}

AlgMatch lookupGeneric(AlgSet set, const Cube& c, const KeyFn& key, const Pred& goal) {
    return lookupInTable(tableFor(set), set, c, key, goal);
}

} // namespace

AlgMatch lookupOLL(const Cube& c) { return lookupGeneric(AlgSet::OLL, c, keyOrient,
    [](const Cube& x) { return isF2L(x) && topCornersOriented(x) && topEdgesOriented(x) && centersSolved(x); }); }
AlgMatch lookupEOLL(const Cube& c) { return lookupGeneric(AlgSet::EOLL, c, keyEdgeOrient,
    [](const Cube& x) { return isF2L(x) && topEdgesOriented(x) && centersSolved(x); }); }
AlgMatch lookupOCLL(const Cube& c) { return lookupGeneric(AlgSet::OCLL, c, keyCornerOrient,
    [](const Cube& x) { return isF2L(x) && topCornersOriented(x) && centersSolved(x); }); }
AlgMatch lookupPLL(const Cube& c) { return lookupGeneric(AlgSet::PLL, c, keyFullTop,
    [](const Cube& x) { return x.isSolved(); }); }
AlgMatch lookupCPLL(const Cube& c) { return lookupGeneric(AlgSet::CPCLL, c, keyTopCorner,
    [](const Cube& x) { return isF2L(x) && areCornersSolved(x) && areCornersOriented(x) && centersSolved(x); }); }
AlgMatch lookupEPLL(const Cube& c) { return lookupGeneric(AlgSet::EPLL, c, keyTopEdge,
    [](const Cube& x) { return x.isSolved(); }); }


namespace {

bool blockEdgesOnly(const Cube& c) {
    for (int i : {4, 6, 8, 9, 10, 11})
        if (c.ep[i] != i || c.eo[i] != 0) return false;
    return true;
}

void buildColl(Table& t) {
    for (int i = 0; i < algs_data::RAW_ALGS_COUNT; ++i) {
        const auto& r = algs_data::RAW_ALGS[i];
        const std::string set = r.set;
        if (set != "COLL" && set != "PLL") continue;
        auto moves = normalizeRaw(r.alg);
        CandidateSpec spec{keyTopCorner,
                           [](const Cube& c) {
                               return isF2L(c) && areEdgesOriented(c) && centersSolved(c);
                           },
                           [](const Cube& c) {
                               return isF2L(c) && cornersSolvedUpToU(c) && areEdgesOriented(c) &&
                                      centersSolved(c);
                           }};
        addCandidate(t, spec, r.caseName, moves, r.alg);
    }
    t.built = true;
}

void buildCmll(Table& t) {
    for (int i = 0; i < algs_data::RAW_ALGS_COUNT; ++i) {
        const auto& r = algs_data::RAW_ALGS[i];
        if (std::string(r.set) != "CMLL") continue;
        auto moves = normalizeRaw(r.alg);
        CandidateSpec spec{keyTopCorner,
                           [](const Cube& c) {
                               for (int j = 4; j < 8; ++j)
                                   if (c.cp[j] != j || c.co[j] != 0) return false;
                               return blockEdgesOnly(c);
                           },
                           [](const Cube& c) {
                               return cornersSolvedUpToU(c) && blockEdgesOnly(c);
                           },
                           false};
        addCandidate(t, spec, r.caseName, moves, r.alg);
    }
    t.built = true;
}

void buildOllcp(Table& t) {
    for (int i = 0; i < algs_data::RAW_ALGS_COUNT; ++i) {
        const auto& r = algs_data::RAW_ALGS[i];
        const std::string set = r.set;
        if (set != "OLLCP" && set != "COLL" && set != "PLL") continue;
        auto moves = normalizeRaw(r.alg);
        CandidateSpec spec{keyTopCornerEo,
                           [](const Cube& c) { return isF2L(c) && centersSolved(c); },
                           [](const Cube& c) {
                               return isF2L(c) && cornersSolvedUpToU(c) && areEdgesOriented(c) &&
                                      centersSolved(c);
                           }};
        addCandidate(t, spec, r.caseName, moves, r.alg);
    }
    t.built = true;
}

void buildZbll(Table& t) {
    for (int i = 0; i < algs_data::RAW_ALGS_COUNT; ++i) {
        const auto& r = algs_data::RAW_ALGS[i];
        const std::string set = r.set;
        if (set != "ZBLL" && set != "PLL") continue;
        auto moves = normalizeRaw(r.alg);
        CandidateSpec spec{keyFullTop,
                           [](const Cube& c) {
                               return isF2L(c) && areEdgesOriented(c) && centersSolved(c);
                           },
                           [](const Cube& c) { return solvedUpToU(c); }};
        addCandidate(t, spec, r.caseName, moves, r.alg);
    }
    t.built = true;
}

void buildEll(Table& t) {
    for (int i = 0; i < algs_data::RAW_ALGS_COUNT; ++i) {
        const auto& r = algs_data::RAW_ALGS[i];
        const std::string set = r.set;
        // The community ELL set covers edge-permutation cases with flipped
        // edges; oriented-edge cases (EPLL) come from the PLL set.
        if (set != "ELL" && set != "PLL") continue;
        auto moves = canonicalizeCornerAuf(normalizeRaw(r.alg));
        CandidateSpec spec{keyTopEdge,
                           [](const Cube& c) {
                               return isF2L(c) && areCornersSolved(c) && centersSolved(c);
                           },
                           [](const Cube& c) { return solvedUpToU(c); }};
        addCandidate(t, spec, r.caseName, moves, r.alg);
    }
    t.built = true;
}

} // namespace

AlgMatch lookupCOLL(const Cube& c) {
    return lookupGeneric(AlgSet::COLL, c, keyTopCorner, [](const Cube& x) {
        return isF2L(x) && areCornersSolved(x) && areEdgesOriented(x) && centersSolved(x);
    });
}
AlgMatch lookupCMLL(const Cube& c) {
    return lookupGeneric(AlgSet::CMLL, c, keyTopCorner,
                         [](const Cube& x) { return areCornersSolved(x) && blockEdgesOnly(x); });
}
AlgMatch lookupOLLCP(const Cube& c) {
    return lookupGeneric(AlgSet::OLLCP, c, keyTopCornerEo, [](const Cube& x) {
        return isF2L(x) && areCornersSolved(x) && areEdgesOriented(x) && centersSolved(x);
    });
}
AlgMatch lookupZBLL(const Cube& c) {
    return lookupGeneric(AlgSet::ZBLL, c, keyFullTop,
                         [](const Cube& x) { return x.isSolved(); });
}
AlgMatch lookupELL(const Cube& c) {
    return lookupGeneric(AlgSet::ELL, c, keyTopEdge,
                         [](const Cube& x) { return x.isSolved(); });
}


namespace {

// The dataset F2L algorithms are written for the front-right slot.  Rotating
// the whole algorithm by y^k lets us build a table for every slot.
int yOrientation(int k) {
    static int cached[4] = {-1, -1, -1, -1};
    if (cached[0] < 0) {
        int o = 0;
        cached[0] = 0;
        for (int i = 1; i < 4; ++i) {
            o = nextOrientation(o, makeToken(16, 1)); // y
            cached[i] = o;
        }
    }
    return cached[k & 3];
}

std::vector<int> rotateAlg(const std::vector<int>& moves, int orientation) {
    // Conjugate rotation tokens as well so that a trailing corrective regrip
    // (for algorithms containing wide/slice moves) survives the rotation and
    // keeps the centre frame solved.
    static const auto rotMap = [] {
        std::array<std::array<int, 9>, 24> m{};
        for (int o = 0; o < numRotations(); ++o) {
            const Cube& v = rotationTransform(o);
            Cube vinv = invertTransform(v);
            for (int r = 0; r < 9; ++r) {
                int t = ROTATION_BASE * 3 + r;
                Cube conj = compose(compose(v, tokenMove(t)), vinv);
                int found = t;
                for (int k = ROTATION_BASE * 3; k < NUM_MOVE_TOKENS; ++k) {
                    if (tokenMove(k) == conj) {
                        found = k;
                        break;
                    }
                }
                m[static_cast<size_t>(o)][static_cast<size_t>(r)] = found;
            }
        }
        return m;
    }();
    std::vector<int> out;
    out.reserve(moves.size());
    for (int t : moves) {
        if (isRotationToken(t)) {
            out.push_back(rotMap[static_cast<size_t>(orientation)]
                                [static_cast<size_t>(t - ROTATION_BASE * 3)]);
        } else {
            out.push_back(orientationMapToken(orientation, t));
        }
    }
    return simplifyAlg(out);
}

bool slotCase(const Cube& c, int slot) {
    if (!centersSolved(c)) return false;
    int cid = 4 + slot, eid = 8 + slot;
    for (int i = 4; i < 8; ++i)
        if (i != cid && (c.cp[i] != i || c.co[i] != 0)) return false;
    for (int i = 4; i < 12; ++i)
        if (i != eid && (c.ep[i] != i || c.eo[i] != 0)) return false;
    int cp = cornerPos(c, cid), ep = edgePos(c, eid);
    if (cp < 0 || ep < 0) return false;
    return (cp < 4 || cp == cid) && (ep < 4 || ep == eid);
}

void buildF2lSlot(Table& t, int slot) {
    for (int i = 0; i < algs_data::RAW_ALGS_COUNT; ++i) {
        const auto& r = algs_data::RAW_ALGS[i];
        if (std::string(r.set) != "F2L") continue;
        auto base = normalizeRaw(r.alg);
        for (int k = 0; k < 4; ++k) {
            auto moves = rotateAlg(base, yOrientation(k));
            if (moves.empty()) continue;
            Cube c = inverseState(moves);
            if (!slotCase(c, slot)) continue;
            Cube after = applyMoves(c, moves);
            if (!isF2L(after) || !centersSolved(after)) continue;
            Key key = keyPair(c, 4 + slot, 8 + slot);
            auto it = t.map.find(key);
            if (it != t.map.end() && it->second.moves.size() <= moves.size()) continue;
            t.map[key] = Entry{moves, r.caseName, r.alg};
        }
    }
    t.built = true;
}

Table& f2lTable(int slot) {
    static Table tables[4];
    static std::once_flag once[4];
    std::call_once(once[slot], [&]() { buildF2lSlot(tables[slot], slot); });
    return tables[slot];
}

AlgMatch lookupTable(Table& t, AlgSet set, const Cube& c, const KeyFn& key, const Pred& goal) {
    return lookupInTable(t, set, c, key, goal);
}

Key keyWvls(const Cube& c) {
    // The FR last-pair state alone does not identify a Winter Variation case:
    // all 27 cases share one pair configuration and differ only in the
    // orientations of the four U-layer corners. Key on both.
    return (keyPair(c, 4, 8) << 7) | keyCornerOrient(c);
}

void buildWvls(Table& t) {
    for (int i = 0; i < algs_data::RAW_ALGS_COUNT; ++i) {
        const auto& r = algs_data::RAW_ALGS[i];
        if (std::string(r.set) != "WVLS") continue;
        auto moves = normalizeRaw(r.alg);
        CandidateSpec spec{keyWvls,
                           [](const Cube& c) { return slotCase(c, 0); },
                           [](const Cube& c) {
                               return isF2L(c) && topCornersOriented(c) && areEdgesOriented(c) &&
                                      centersSolved(c);
                           }};
        Key key = 0;
        if (candidateKey(spec, moves, key)) {
            addCandidateKey(t, r.caseName, moves, r.alg, key);
            continue;
        }
        // One imported alternative (in the FL group) is written for the
        // mirrored last-slot frame.  Rotate the whole algorithm about U to
        // bring its slot to the canonical front-right frame, verify it as an
        // FR-slot Winter Variation case, and keep it under that case's key.
        for (int k = 1; k < 4; ++k) {
            auto rotated = rotateAlg(moves, yOrientation(k));
            if (!candidateKey(spec, rotated, key)) continue;
            addCandidateKey(t, r.caseName, rotated, r.alg, key);
            break;
        }
    }
    t.built = true;
}

void buildZbls(Table& t) {
    for (int i = 0; i < algs_data::RAW_ALGS_COUNT; ++i) {
        const auto& r = algs_data::RAW_ALGS[i];
        if (std::string(r.set) != "ZBLS") continue;
        auto moves = normalizeRaw(r.alg);
        CandidateSpec spec{KeyFn([](const Cube& c) { return keyPairEo(c, 4, 8); }),
                           [](const Cube& c) { return slotCase(c, 0); },
                           [](const Cube& c) {
                               return isF2L(c) && areEdgesOriented(c) && centersSolved(c);
                           }};
        addCandidate(t, spec, r.caseName, moves, r.alg);
    }
    t.built = true;
}

void buildVhls(Table& t) {
    for (int i = 0; i < algs_data::RAW_ALGS_COUNT; ++i) {
        const auto& r = algs_data::RAW_ALGS[i];
        if (std::string(r.set) != "VHLS") continue;
        auto moves = normalizeRaw(r.alg);
        CandidateSpec spec{KeyFn([](const Cube& c) { return keyPairEo(c, 4, 8); }),
                           [](const Cube& c) { return slotCase(c, 0); },
                           [](const Cube& c) {
                               return isF2L(c) && areEdgesOriented(c) && centersSolved(c);
                           }};
        addCandidate(t, spec, r.caseName, moves, r.alg);
    }
    t.built = true;
}

Key keyFullPair(const Cube& c, int cid, int eid) {
    int cp = cornerPos(c, cid), ep = edgePos(c, eid);
    if (cp < 0 || ep < 0) return ~Key(0);
    return static_cast<Key>(cp * 3 + c.co[cp]) * 24 + ep * 2 + c.eo[ep];
}

bool targetSlotSolved(const Cube& c, int slot) {
    if (!centersSolved(c)) return false;
    // Cross must remain solved.
    for (int i = 4; i < 8; ++i)
        if (c.ep[i] != i || c.eo[i] != 0) return false;
    int cid = 4 + slot, eid = 8 + slot;
    if (c.cp[cid] != cid || c.co[cid] != 0) return false;
    if (c.ep[eid] != eid || c.eo[eid] != 0) return false;
    return true;
}

void buildZzF2l(Table& t) {
    // The generated table contains a solution for every pair configuration
    // (including twisted corners) reachable with EO intact, for all 4 slots.
    for (int i = 0; i < algs_data::ZZ_F2L_RAW_COUNT; ++i) {
        const auto& r = algs_data::ZZ_F2L_RAW[i];
        if (r.slot < 0 || r.slot > 3) continue;
        std::vector<int> moves;
        parseAlg(r.alg, moves, nullptr);
        moves = simplifyAlg(moves);
        if (moves.empty()) continue;
        Cube c = inverseState(moves);
        int slot = r.slot;
        int cid = 4 + slot, eid = 8 + slot;
        if (!centersSolved(c)) continue;
        // Verify the other three slots and cross are solved and EO is intact.
        bool others = true;
        for (int q = 4; q < 8; ++q)
            if (q != cid && (c.cp[q] != q || c.co[q] != 0)) others = false;
        for (int q = 4; q < 12; ++q)
            if (q != eid && (c.ep[q] != q || c.eo[q] != 0)) others = false;
        if (!others) continue;
        Cube after = applyMoves(c, moves);
        if (!isF2L(after) || !areEdgesOriented(after) || !centersSolved(after)) continue;
        // Include the slot in the key: the four slots share the same
        // relative pair coordinates but need different algorithms.
        Key k = (keyFullPair(c, cid, eid) << 2) | static_cast<Key>(slot);
        auto it = t.map.find(k);
        if (it != t.map.end() && it->second.moves.size() <= moves.size()) continue;
        t.map[k] = Entry{moves, r.alg, r.alg};
        ++t.accepted;
    }
    t.built = true;
}

} // namespace

AlgMatch lookupF2LPairSlot(const Cube& c, int slot) {
    if (slot < 0 || slot > 3) return {};
    Table& t = f2lTable(slot);
    return lookupTable(t, AlgSet::F2L, c, KeyFn([slot](const Cube& x) {
                           return keyPair(x, 4 + slot, 8 + slot);
                       }),
                       [slot](const Cube& x) { return targetSlotSolved(x, slot); });
}

AlgMatch lookupF2LPair(const Cube& c) { return lookupF2LPairSlot(c, 0); }

bool f2lPairKeyCovered(const Cube& c) {
    Table& t = f2lTable(0);
    for (int k = 0; k < 4; ++k) {
        std::vector<int> pre;
        if (k) pre.push_back(makeToken(0, k));
        Cube x = applyMoves(c, pre);
        if (t.map.count(keyPair(x, 4, 8))) return true;
    }
    return false;
}

AlgMatch lookupWVLS(const Cube& c) {
    // keyWvls lives in the anonymous namespace where table builders are; keep a
    // matching local definition here.
    return lookupGeneric(AlgSet::WVLS, c,
                         KeyFn([](const Cube& x) {
                             return (keyPair(x, 4, 8) << 7) | keyCornerOrient(x);
                         }),
                         [](const Cube& x) {
                             return isF2L(x) && topCornersOriented(x) && areEdgesOriented(x) &&
                                    centersSolved(x);
                         });
}
AlgMatch lookupZBLS(const Cube& c) {
    return lookupGeneric(AlgSet::ZBLS, c, KeyFn([](const Cube& x) { return keyPairEo(x, 4, 8); }),
                         [](const Cube& x) {
                             return isF2L(x) && areEdgesOriented(x) && centersSolved(x);
                         });
}
AlgMatch lookupVHLS(const Cube& c) {
    return lookupGeneric(AlgSet::VHLS, c, KeyFn([](const Cube& x) { return keyPairEo(x, 4, 8); }),
                         [](const Cube& x) {
                             return isF2L(x) && areEdgesOriented(x) && centersSolved(x);
                         });
}
AlgMatch lookupZZF2L(const Cube& c, int slot) {
    if (slot < 0 || slot > 3) return {};
    return lookupInTable(tableFor(AlgSet::ZZF2L), AlgSet::ZZF2L, c,
                         KeyFn([slot](const Cube& x) {
                             return (keyFullPair(x, 4 + slot, 8 + slot) << 2) |
                                    static_cast<Key>(slot);
                         }),
                         [slot](const Cube& x) {
                             return targetSlotSolved(x, slot) && areEdgesOriented(x);
                         });
}

} // namespace cube
