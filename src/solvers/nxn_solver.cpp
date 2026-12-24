#include "cube/nxn_solver.hpp"

#include "cube/cube.hpp"
#include "cube/methods.hpp"
#include "cube/nxn_model.hpp"
#include "cube/pipeline.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <map>
#include <memory>
#include <numeric>
#include <queue>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cube::nxn {
namespace {

Move inverseMove(Move m) {
    if (m.power == 1) m.power = 3;
    else if (m.power == 3) m.power = 1;
    return m;
}

Move layerMove(int face, uint32_t depth = 1, uint32_t width = 1, int power = 1) {
    Move m;
    m.kind = Move::Kind::Layer;
    m.face = static_cast<uint8_t>(face);
    m.depth = depth;
    m.width = width;
    m.power = static_cast<uint8_t>(power);
    return m;
}

Move rotationMove(int axisFace, int power = 1) {
    Move m;
    m.kind = Move::Kind::Rotation;
    m.face = static_cast<uint8_t>(axisFace);
    m.depth = 1;
    m.width = 1;
    m.power = static_cast<uint8_t>(power);
    return m;
}

int moveHTM(const Move&) { return 1; }
int moveQTM(const Move& m) { return m.power == 2 ? 2 : 1; }

// Array composition for permutations in dst->src form:
// applying A then B yields composePerm(A, B)[k] = A[B[k]].
std::vector<int> composePerm(const std::vector<int>& a, const std::vector<int>& b) {
    std::vector<int> out(a.size());
    for (size_t k = 0; k < a.size(); ++k) out[k] = a[static_cast<size_t>(b[k])];
    return out;
}

bool isIdentityPerm(const std::vector<int>& p) {
    for (size_t i = 0; i < p.size(); ++i)
        if (p[i] != static_cast<int>(i)) return false;
    return true;
}

bool isThreeCycle(const std::vector<int>& p, std::array<int, 3>& cyc) {
    int moved = 0;
    int first = -1;
    for (int i = 0; i < static_cast<int>(p.size()); ++i) {
        if (p[static_cast<size_t>(i)] != i) {
            if (first < 0) first = i;
            ++moved;
        }
    }
    if (moved != 3 || first < 0) return false;
    int d0 = first;
    int d1 = p[static_cast<size_t>(d0)];
    if (d1 == d0 || d1 < 0 || d1 >= static_cast<int>(p.size())) return false;
    int d2 = p[static_cast<size_t>(d1)];
    if (d2 == d0 || d2 == d1 || p[static_cast<size_t>(d2)] != d0) return false;
    cyc = {d0, d1, d2};
    return true;
}

enum class OrbitKind { Wing = 0, Center = 1 };

std::vector<int> orbitSlots(const Model& m, OrbitKind kind, int oi) {
    if (kind == OrbitKind::Wing) return m.wingOrbits[static_cast<size_t>(oi)].slots;
    return m.centerOrbits[static_cast<size_t>(oi)].slots;
}

int orbitSize(const Model& m, OrbitKind kind, int oi) {
    return static_cast<int>(orbitSlots(m, kind, oi).size());
}

int orbitCount(const Model& m, OrbitKind kind) {
    return static_cast<int>(kind == OrbitKind::Wing ? m.wingOrbits.size()
                                                    : m.centerOrbits.size());
}

std::vector<int> orbitMovePerm(const Model& m, OrbitKind kind, int oi, const Move& mv) {
    if (kind == OrbitKind::Wing) return wingOrbitPerm(m, oi, mv);
    return centerOrbitPerm(m, oi, mv);
}

bool sequenceOrbitPerm(const Model& m, OrbitKind kind, int oi, const std::vector<Move>& seq,
                       std::vector<int>& out) {
    int sz = orbitSize(m, kind, oi);
    out.resize(static_cast<size_t>(sz));
    std::iota(out.begin(), out.end(), 0);
    for (const Move& mv : seq) {
        std::vector<int> q = orbitMovePerm(m, kind, oi, mv);
        if (static_cast<int>(q.size()) != sz) return false;
        out = composePerm(out, q);
    }
    return true;
}

bool sequenceCornerPerm(const Model& m, const std::vector<Move>& seq, std::vector<int>& out) {
    out.resize(8);
    std::iota(out.begin(), out.end(), 0);
    for (const Move& mv : seq) {
        int gi = m.generatorIndex(mv);
        if (gi < 0) return false;
        std::vector<int> q(8);
        for (int i = 0; i < 8; ++i)
            q[static_cast<size_t>(i)] = m.cornerGenPerm[static_cast<size_t>(gi)][static_cast<size_t>(i)];
        out = composePerm(out, q);
    }
    return true;
}

void applyCycle(std::vector<int>& arr, int a, int b, int c) {
    // q[a]=b, q[b]=c, q[c]=a => new[a]=old[b], new[b]=old[c], new[c]=old[a].
    int oldA = arr[static_cast<size_t>(a)];
    int oldB = arr[static_cast<size_t>(b)];
    int oldC = arr[static_cast<size_t>(c)];
    arr[static_cast<size_t>(a)] = oldB;
    arr[static_cast<size_t>(b)] = oldC;
    arr[static_cast<size_t>(c)] = oldA;
}

// ---------------------------------------------------------------------------
// Base pure macros for each orbit

struct PureMacro {
    bool ok = false;
    std::vector<Move> moves;
    std::array<int, 3> cyc{};
};

bool verifyPureMacro(const Model& m, OrbitKind kind, int oi, const std::vector<Move>& seq,
                     PureMacro& out) {
    std::vector<int> target;
    if (!sequenceOrbitPerm(m, kind, oi, seq, target)) return false;
    std::array<int, 3> cyc{};
    if (!isThreeCycle(target, cyc)) return false;
    // All other orbits of both kinds and all corners must be fixed.
    for (int oj = 0; oj < orbitCount(m, OrbitKind::Wing); ++oj) {
        if (kind == OrbitKind::Wing && oj == oi) continue;
        std::vector<int> p;
        if (!sequenceOrbitPerm(m, OrbitKind::Wing, oj, seq, p)) return false;
        if (!isIdentityPerm(p)) return false;
    }
    for (int oj = 0; oj < orbitCount(m, OrbitKind::Center); ++oj) {
        if (kind == OrbitKind::Center && oj == oi) continue;
        std::vector<int> p;
        if (!sequenceOrbitPerm(m, OrbitKind::Center, oj, seq, p)) return false;
        if (!isIdentityPerm(p)) return false;
    }
    std::vector<int> corners;
    if (!sequenceCornerPerm(m, seq, corners)) return false;
    if (!isIdentityPerm(corners)) return false;
    out.ok = true;
    out.moves = seq;
    out.cyc = cyc;
    return true;
}

PureMacro findBaseWingMacro(const Model& m, int oi) {
    const int N = m.N;
    // Wing commutator: A B A^-1 B^-1 with B = U R D R'.
    const std::vector<Move> B = {layerMove(0, 1, 1, 1), layerMove(1, 1, 1, 1),
                                 layerMove(3, 1, 1, 1), layerMove(1, 1, 1, 3)};
    const std::vector<Move> Binv = inverseMoves(B);
    for (int pass = 0; pass < 2; ++pass) {
        std::vector<int> faces;
        if (pass == 0) faces = {0, 3};
        else faces = {0, 1, 2, 3, 4, 5};
        for (int face : faces) {
            for (int d = 2; d <= N - 1; ++d) {
                Move A = layerMove(face, static_cast<uint32_t>(d), 1, 1);
                std::vector<Move> seq;
                seq.push_back(A);
                seq.insert(seq.end(), B.begin(), B.end());
                seq.push_back(inverseMove(A));
                seq.insert(seq.end(), Binv.begin(), Binv.end());
                PureMacro pm;
                if (verifyPureMacro(m, OrbitKind::Wing, oi, seq, pm)) return pm;
            }
        }
    }
    return {};
}

PureMacro findBaseCenterMacro(const Model& m, int oi) {
    const int N = m.N;
    const Move U = layerMove(0, 1, 1, 1);
    const Move Uinv = inverseMove(U);
    for (int d1 = 2; d1 <= N - 1; ++d1) {
        Move r = layerMove(1, static_cast<uint32_t>(d1), 1, 1);
        Move rinv = inverseMove(r);
        for (int d2 = 2; d2 <= N - 1; ++d2) {
            if (d1 + d2 == N + 1) continue;
            Move l = layerMove(4, static_cast<uint32_t>(d2), 1, 1);
            Move linv = inverseMove(l);
            // r U' l' U r' U' l U
            std::vector<Move> seq = {r, Uinv, linv, U, rinv, Uinv, l, U};
            PureMacro pm;
            if (verifyPureMacro(m, OrbitKind::Center, oi, seq, pm)) return pm;
        }
    }
    return {};
}

// ---------------------------------------------------------------------------
// Conjugation setup tables

struct SetupGen {
    Move move;
    std::vector<int> pieceMove; // destination position of piece at src i
};

struct SetupTable {
    bool ok = false;
    std::string error;
    int size = 0;
    std::vector<Move> baseMoves;
    std::array<int, 3> baseCyc{};
    std::vector<SetupGen> gens;
    // Indexed by key = (a*size+b)*size+c.
    std::vector<int> parent;    // -2 unvisited, -1 root
    std::vector<int> parentGen; // generator index
};

uint64_t setupCacheKey(int N, OrbitKind kind, int oi) {
    return (static_cast<uint64_t>(N) << 32) |
           (static_cast<uint64_t>(kind == OrbitKind::Center ? 1 : 0) << 31) |
           static_cast<uint64_t>(oi);
}

std::unique_ptr<SetupTable> buildSetupTable(const Model& m, OrbitKind kind, int oi) {
    auto table = std::make_unique<SetupTable>();
    PureMacro base = kind == OrbitKind::Wing ? findBaseWingMacro(m, oi) : findBaseCenterMacro(m, oi);
    if (!base.ok) {
        table->error = "no pure " + std::string(kind == OrbitKind::Wing ? "wing" : "centre") +
                       " 3-cycle macro for orbit " + std::to_string(oi) +
                       " at size " + std::to_string(m.N);
        return table;
    }
    table->baseMoves = base.moves;
    table->baseCyc = base.cyc;
    const int S = orbitSize(m, kind, oi);
    table->size = S;

    // Build unique piece-movement generators from the model's single-layer
    // generator set.
    std::map<std::vector<int>, int> seen;
    for (const Move& mv : m.generators) {
        std::vector<int> q = orbitMovePerm(m, kind, oi, mv);
        if (static_cast<int>(q.size()) != S) continue;
        if (isIdentityPerm(q)) continue;
        std::vector<int> piece(S);
        for (int dst = 0; dst < S; ++dst) piece[static_cast<size_t>(q[static_cast<size_t>(dst)])] = dst;
        auto it = seen.find(piece);
        if (it != seen.end()) continue;
        seen.emplace(piece, static_cast<int>(table->gens.size()));
        table->gens.push_back(SetupGen{mv, std::move(piece)});
    }

    const int totalKeys = S * S * S;
    table->parent.assign(static_cast<size_t>(totalKeys), -2);
    table->parentGen.assign(static_cast<size_t>(totalKeys), -1);
    auto encode = [S](int a, int b, int c) { return (a * S + b) * S + c; };
    int startKey = encode(base.cyc[0], base.cyc[1], base.cyc[2]);
    table->parent[static_cast<size_t>(startKey)] = -1;
    std::vector<int> queue;
    queue.push_back(startKey);
    size_t head = 0;
    int visited = 1;
    while (head < queue.size()) {
        int key = queue[head++];
        int c = key % S;
        int b = (key / S) % S;
        int a = key / (S * S);
        for (size_t g = 0; g < table->gens.size(); ++g) {
            const auto& pm = table->gens[g].pieceMove;
            int na = pm[static_cast<size_t>(a)];
            int nb = pm[static_cast<size_t>(b)];
            int nc = pm[static_cast<size_t>(c)];
            int nk = encode(na, nb, nc);
            if (table->parent[static_cast<size_t>(nk)] != -2) continue;
            table->parent[static_cast<size_t>(nk)] = key;
            table->parentGen[static_cast<size_t>(nk)] = static_cast<int>(g);
            queue.push_back(nk);
            ++visited;
        }
    }
    if (visited != S * (S - 1) * (S - 2)) {
        table->error = "setup BFS reached " + std::to_string(visited) + " of " +
                       std::to_string(S * (S - 1) * (S - 2)) + " ordered triples for orbit " +
                       std::to_string(oi) + " at size " + std::to_string(m.N);
        return table;
    }
    table->ok = true;
    return table;
}

const SetupTable& setupTableFor(const Model& m, OrbitKind kind, int oi, std::string* err) {
    static std::map<uint64_t, std::unique_ptr<SetupTable>> cache;
    uint64_t key = setupCacheKey(m.N, kind, oi);
    auto it = cache.find(key);
    if (it == cache.end()) {
        auto t = buildSetupTable(m, kind, oi);
        auto* raw = t.get();
        cache.emplace(key, std::move(t));
        it = cache.find(key);
        if (!raw->ok && err) *err = raw->error;
    } else if (!it->second->ok && err) {
        *err = it->second->error;
    }
    return *it->second;
}

bool conjugated3Cycle(const Model& m, OrbitKind kind, int oi, int a, int b, int c,
                      std::vector<Move>& out, std::string* err) {
    const SetupTable& table = setupTableFor(m, kind, oi, err);
    if (!table.ok) return false;
    const int S = table.size;
    int targetKey = (a * S + b) * S + c;
    if (a < 0 || b < 0 || c < 0 || a >= S || b >= S || c >= S || a == b || b == c || a == c) {
        if (err) *err = "invalid 3-cycle target";
        return false;
    }
    if (table.parent[static_cast<size_t>(targetKey)] == -2) {
        if (err) *err = "unreachable 3-cycle target triple";
        return false;
    }
    std::vector<Move> setupRev;
    int cur = targetKey;
    while (table.parent[static_cast<size_t>(cur)] != -1) {
        int g = table.parentGen[static_cast<size_t>(cur)];
        setupRev.push_back(table.gens[static_cast<size_t>(g)].move);
        cur = table.parent[static_cast<size_t>(cur)];
    }
    std::reverse(setupRev.begin(), setupRev.end());
    out.clear();
    std::vector<Move> invSetup = inverseMoves(setupRev);
    out.insert(out.end(), invSetup.begin(), invSetup.end());
    out.insert(out.end(), table.baseMoves.begin(), table.baseMoves.end());
    out.insert(out.end(), setupRev.begin(), setupRev.end());
    return true;
}

// ---------------------------------------------------------------------------
// Piece extraction helpers

struct CornerState {
    std::array<int, 8> cp{};
    std::array<int, 8> co{};
};

bool extractCorners(const Model& m, const State& s, CornerState& out, std::string* err) {
    auto fail = [&](const std::string& msg) {
        if (err) *err = msg;
        return false;
    };
    for (int i = 0; i < 8; ++i) {
        int arr[3] = {
            s.f[static_cast<size_t>(m.cornerSticker[static_cast<size_t>(i)][0])],
            s.f[static_cast<size_t>(m.cornerSticker[static_cast<size_t>(i)][1])],
            s.f[static_cast<size_t>(m.cornerSticker[static_cast<size_t>(i)][2])],
        };
        int ori = -1;
        for (int o = 0; o < 3; ++o) {
            if (arr[o] == 0 || arr[o] == 3) {
                ori = o;
                break;
            }
        }
        if (ori < 0) return fail("corner has no U/D color");
        int a = arr[(ori + 1) % 3];
        int b = arr[(ori + 2) % 3];
        int found = -1;
        for (int j = 0; j < 8; ++j) {
            int pc0 = cornerFacelet[j][0] / 9;
            int pc1 = cornerFacelet[j][1] / 9;
            int pc2 = cornerFacelet[j][2] / 9;
            if (pc0 == arr[ori] && pc1 == a && pc2 == b) {
                found = j;
                break;
            }
        }
        if (found < 0) return fail("corner has an impossible color combination");
        out.cp[static_cast<size_t>(i)] = found;
        out.co[static_cast<size_t>(i)] = ori;
    }
    return true;
}

struct WingOrbitInfo {
    bool midge = false;
    int size = 0;
    std::vector<int> homePair; // [pos*2+0/1] canonical solved colors
    std::vector<int> orderedMap; // non-midge: ordered pair -> local home pos
    std::vector<int> unorderedMap; // midge: unordered pair -> local home pos
};

std::vector<WingOrbitInfo> buildWingOrbitInfo(const Model& m) {
    std::vector<WingOrbitInfo> out;
    out.reserve(m.wingOrbits.size());
    for (const auto& orb : m.wingOrbits) {
        WingOrbitInfo info;
        info.midge = orb.midge;
        info.size = static_cast<int>(orb.slots.size());
        info.homePair.resize(static_cast<size_t>(info.size * 2));
        info.orderedMap.assign(36, -1);
        info.unorderedMap.assign(36, -1);
        for (int i = 0; i < info.size; ++i) {
            const WingSlot& ws = m.wingSlots[static_cast<size_t>(orb.slots[static_cast<size_t>(i)])];
            int c0 = ws.faceColor[0];
            int c1 = ws.faceColor[1];
            info.homePair[static_cast<size_t>(i * 2)] = c0;
            info.homePair[static_cast<size_t>(i * 2 + 1)] = c1;
            info.orderedMap[static_cast<size_t>(c0 * 6 + c1)] = i;
            int lo = std::min(c0, c1), hi = std::max(c0, c1);
            info.unorderedMap[static_cast<size_t>(lo * 6 + hi)] = i;
        }
        out.push_back(std::move(info));
    }
    return out;
}

struct VirtualState {
    CornerState corners;
    std::vector<int> ep;
    std::vector<int> eo;
    std::vector<std::vector<int>> wingCur;
    std::vector<std::vector<int>> wingTarget;
    int midgeOrbit = -1;
};

bool extractVirtualState(const Model& m, const State& s, VirtualState& out, std::string* err,
                         bool computeTarget = true) {
    auto fail = [&](const std::string& msg) {
        if (err) *err = msg;
        return false;
    };
    if (!extractCorners(m, s, out.corners, err)) return false;
    const std::vector<WingOrbitInfo> winfo = buildWingOrbitInfo(m);
    const int nWingOrbits = static_cast<int>(m.wingOrbits.size());
    out.ep.assign(12, 0);
    out.eo.assign(12, 0);
    out.wingCur.assign(static_cast<size_t>(nWingOrbits), {});
    out.midgeOrbit = -1;
    for (int oi = 0; oi < nWingOrbits; ++oi) {
        const WingOrbit& orb = m.wingOrbits[static_cast<size_t>(oi)];
        const WingOrbitInfo& info = winfo[static_cast<size_t>(oi)];
        std::vector<int>& cur = out.wingCur[static_cast<size_t>(oi)];
        cur.resize(static_cast<size_t>(info.size));
        for (int k = 0; k < info.size; ++k) {
            const WingSlot& ws = m.wingSlots[static_cast<size_t>(orb.slots[static_cast<size_t>(k)])];
            int c0 = s.f[static_cast<size_t>(ws.sticker[0])];
            int c1 = s.f[static_cast<size_t>(ws.sticker[1])];
            int j = -1;
            if (info.midge) {
                int lo = std::min(c0, c1), hi = std::max(c0, c1);
                j = info.unorderedMap[static_cast<size_t>(lo * 6 + hi)];
            } else {
                j = info.orderedMap[static_cast<size_t>(c0 * 6 + c1)];
            }
            if (j < 0) return fail("invalid wing colour combination in orbit " + std::to_string(oi));
            cur[static_cast<size_t>(k)] = j;
            if (info.midge) {
                out.midgeOrbit = oi;
                int edgeLoc = ws.edgeLoc;
                int pieceEdge = m.wingSlots[static_cast<size_t>(orb.slots[static_cast<size_t>(j)])].legacyEdge;
                if (edgeLoc < 0 || edgeLoc >= 12 || pieceEdge < 0 || pieceEdge >= 12)
                    return fail("invalid midge mapping");
                int hc0 = info.homePair[static_cast<size_t>(j * 2)];
                int hc1 = info.homePair[static_cast<size_t>(j * 2 + 1)];
                int flip = !(hc0 == c0 && hc1 == c1);
                out.ep[static_cast<size_t>(edgeLoc)] = pieceEdge;
                out.eo[static_cast<size_t>(edgeLoc)] = flip;
            }
        }
    }
    if (m.N % 2 == 0) {
        std::vector<int> cpv(out.corners.cp.begin(), out.corners.cp.end());
        int cpar = permParity(cpv);
        std::iota(out.ep.begin(), out.ep.end(), 0);
        std::fill(out.eo.begin(), out.eo.end(), 0);
        if (cpar) std::swap(out.ep[0], out.ep[1]);
    } else if (out.midgeOrbit < 0) {
        return fail("missing midge orbit on odd cube");
    }
    if (computeTarget) {
        const int nCenterOrbits = static_cast<int>(m.centerOrbits.size());
        (void)nCenterOrbits;
        out.wingTarget.assign(static_cast<size_t>(nWingOrbits), {});
        auto edgeFace = [](int e, int s) { return edgeFacelet[e][s] / 9; };
        auto edgePieceColor = [](int p, int s) { return edgeFacelet[p][s] / 9; };
        for (int oi = 0; oi < nWingOrbits; ++oi) {
            const WingOrbit& orb = m.wingOrbits[static_cast<size_t>(oi)];
            const WingOrbitInfo& info = winfo[static_cast<size_t>(oi)];
            if (info.midge) continue;
            auto& target = out.wingTarget[static_cast<size_t>(oi)];
            target.resize(static_cast<size_t>(info.size), -1);
            std::vector<bool> used(static_cast<size_t>(info.size), false);
            for (int k = 0; k < info.size; ++k) {
                const WingSlot& ws = m.wingSlots[static_cast<size_t>(orb.slots[static_cast<size_t>(k)])];
                int e = ws.edgeLoc;
                if (e < 0 || e >= 12) return fail("invalid wing edge location");
                int piece = out.ep[static_cast<size_t>(e)];
                int ori = out.eo[static_cast<size_t>(e)];
                if (piece < 0 || piece >= 12) return fail("invalid virtual edge piece");
                int cDest0 = ori == 0 ? edgePieceColor(piece, 0) : edgePieceColor(piece, 1);
                int cDest1 = ori == 0 ? edgePieceColor(piece, 1) : edgePieceColor(piece, 0);
                int destF0 = edgeFace(e, 0);
                bool onDest0 = ws.faceColor[0] == destF0;
                int col0 = onDest0 ? cDest0 : cDest1;
                int col1 = onDest0 ? cDest1 : cDest0;
                int j = info.orderedMap[static_cast<size_t>(col0 * 6 + col1)];
                if (j < 0 || used[static_cast<size_t>(j)])
                    return fail("wing target colour pair not found in orbit " + std::to_string(oi));
                used[static_cast<size_t>(j)] = true;
                target[static_cast<size_t>(k)] = j;
            }
        }
    }
    return true;
}

std::vector<std::vector<int>> extractCenterCur(const Model& m, const State& s) {
    std::vector<std::vector<int>> centerCur(m.centerOrbits.size());
    for (size_t ci = 0; ci < m.centerOrbits.size(); ++ci) {
        const CenterOrbit& orb = m.centerOrbits[ci];
        auto& cur = centerCur[ci];
        cur.resize(orb.slots.size());
        for (size_t k = 0; k < orb.slots.size(); ++k) {
            const CenterSlot& cs = m.centerSlots[static_cast<size_t>(orb.slots[k])];
            cur[k] = s.f[static_cast<size_t>(cs.sticker)];
        }
    }
    return centerCur;
}

std::vector<int> centerGoalForOrbit(const Model& m, int ci) {
    const CenterOrbit& orb = m.centerOrbits[static_cast<size_t>(ci)];
    std::vector<int> goal(orb.slots.size());
    for (size_t k = 0; k < orb.slots.size(); ++k)
        goal[k] = m.centerSlots[static_cast<size_t>(orb.slots[k])].faceColor;
    return goal;
}

struct FixedCenterInfo {
    bool ok = false;
    Move rotationMoves[9];
};

// Whole-cube rotation moves x/y/z powers 1..3 as nxn::Move values.
std::array<Move, 9> rotationTokens() {
    std::array<Move, 9> out{};
    int idx = 0;
    for (int axisFace : {1, 0, 2}) { // x, y, z
        for (int p = 1; p <= 3; ++p) out[static_cast<size_t>(idx++)] = rotationMove(axisFace, p);
    }
    return out;
}

bool fixedCenterQ(const Model& m, const Move& mv, std::vector<int>& q) {
    // q[f] = old face slot whose fixed centre moves to face slot f.
    const CenterOrbit& orb = m.centerOrbits[static_cast<size_t>(m.fixedCenterOrbit)];
    q.resize(6);
    if (orb.slots.size() != 6) return false;
    const Geometry& g = geometry(m.N);
    const auto& fp = g.movePerm(mv);
    const int n2 = m.N * m.N;
    for (int f = 0; f < 6; ++f) {
        const CenterSlot& cs = m.centerSlots[static_cast<size_t>(orb.slots[static_cast<size_t>(f)])];
        int srcSticker = static_cast<int>(fp[static_cast<size_t>(cs.sticker)]);
        q[static_cast<size_t>(f)] = srcSticker / n2;
    }
    return true;
}

bool findFixedCenterPrefix(const Model& m, const State& s, std::vector<Move>& prefix,
                           std::string* err) {
    prefix.clear();
    if (m.fixedCenterOrbit < 0) return true;
    const CenterOrbit& orb = m.centerOrbits[static_cast<size_t>(m.fixedCenterOrbit)];
    if (orb.slots.size() != 6) {
        if (err) *err = "unexpected fixed centre orbit size";
        return false;
    }
    std::array<int, 6> startColors{};
    for (int f = 0; f < 6; ++f) {
        const CenterSlot& cs = m.centerSlots[static_cast<size_t>(orb.slots[static_cast<size_t>(f)])];
        startColors[static_cast<size_t>(f)] = s.f[static_cast<size_t>(cs.sticker)];
    }
    bool solved = true;
    for (int f = 0; f < 6; ++f)
        if (startColors[static_cast<size_t>(f)] != f) solved = false;
    if (solved) return true;
    auto rots = rotationTokens();
    std::array<std::vector<int>, 9> qs;
    for (size_t i = 0; i < 9; ++i) {
        if (!fixedCenterQ(m, rots[i], qs[i])) {
            if (err) *err = "failed to compute fixed centre rotation";
            return false;
        }
    }
    auto encode = [](const std::array<int, 6>& c) {
        int code = 0;
        for (int i = 0; i < 6; ++i) code = code * 6 + c[static_cast<size_t>(i)];
        return code;
    };
    auto decode = [](int code) {
        std::array<int, 6> c{};
        for (int i = 5; i >= 0; --i) {
            c[static_cast<size_t>(i)] = code % 6;
            code /= 6;
        }
        return c;
    };
    std::array<int, 6> goal{};
    for (int i = 0; i < 6; ++i) goal[static_cast<size_t>(i)] = i;
    const int goalCode = encode(goal);
    std::unordered_map<int, int> parent;
    std::unordered_map<int, int> parentMove;
    std::queue<int> queue;
    int startCode = encode(startColors);
    parent[startCode] = -1;
    queue.push(startCode);
    int found = -1;
    while (!queue.empty()) {
        int code = queue.front();
        queue.pop();
        if (code == goalCode) {
            found = code;
            break;
        }
        auto cur = decode(code);
        for (size_t g = 0; g < 9; ++g) {
            std::array<int, 6> next{};
            for (int f = 0; f < 6; ++f)
                next[static_cast<size_t>(f)] = cur[static_cast<size_t>(qs[g][static_cast<size_t>(f)])];
            int nc = encode(next);
            if (parent.count(nc)) continue;
            parent[nc] = code;
            parentMove[nc] = static_cast<int>(g);
            queue.push(nc);
        }
    }
    if (found < 0) {
        if (err) *err = "fixed centre orientation is unreachable";
        return false;
    }
    std::vector<Move> rev;
    int cur = found;
    while (parent[cur] != -1) {
        int g = parentMove[cur];
        rev.push_back(rots[static_cast<size_t>(g)]);
        cur = parent[cur];
    }
    std::reverse(rev.begin(), rev.end());
    prefix = std::move(rev);
    return true;
}

bool findParitySlice(const Model& m, int wingOrbit, Move& out) {
    const WingOrbit& orb = m.wingOrbits[static_cast<size_t>(wingOrbit)];
    if (orb.midge) return false;
    for (int face : {1, 4, 0, 3, 2, 5}) {
        for (int d = 2; d <= m.N - 1; ++d) {
            // Avoid the central slice on odd cubes (would move fixed centres/midges).
            if (m.N % 2 == 1 && d == (m.N + 1) / 2) continue;
            Move mv = layerMove(face, static_cast<uint32_t>(d), 1, 1);
            std::vector<int> q = wingOrbitPerm(m, wingOrbit, mv);
            if (isIdentityPerm(q)) continue;
            if ((permParity(q) & 1) == 0) continue;
            bool identityOther = true;
            for (size_t oj = 0; oj < m.wingOrbits.size(); ++oj) {
                if (static_cast<int>(oj) == wingOrbit) continue;
                std::vector<int> po = wingOrbitPerm(m, static_cast<int>(oj), mv);
                if (!isIdentityPerm(po)) {
                    identityOther = false;
                    break;
                }
            }
            if (!identityOther) continue;
            std::vector<int> corners;
            if (!sequenceCornerPerm(m, {mv}, corners) || !isIdentityPerm(corners)) continue;
            out = mv;
            return true;
        }
    }
    return false;
}

struct WingSolveContext {
    const Model& model;
    std::vector<WingOrbitInfo> info;
    std::vector<std::vector<int>> cur; // per orbit local position -> home local position
    std::vector<CornerState> unused;
};

} // namespace

// ---------------------------------------------------------------------------
// 3x3 token rewriting into pure outer face turns

namespace {

struct TokenDecompositionCache {
    std::array<std::vector<int>, NUM_MOVE_TOKENS> decomp{};
    bool ready = false;

    static Cube applySeq(const Cube& start, const std::vector<int>& seq) {
        Cube c = start;
        for (int t : seq) c = applyTransform(c, tokenMove(t));
        return c;
    }

    void build() {
        if (ready) return;
        // Rotation paths from identity to each of the 24 orientations.
        std::array<std::vector<int>, 24> rotPath;
        {
            std::vector<int> parent(24, -1), parentTok(24, -1);
            std::queue<int> q;
            parent[0] = 0;
            q.push(0);
            while (!q.empty()) {
                int o = q.front();
                q.pop();
                for (int base = ROTATION_BASE; base < ROTATION_BASE + 3; ++base) {
                    for (int p = 1; p <= 3; ++p) {
                        int tok = makeToken(base, p);
                        int no = nextOrientation(o, tok);
                        if (parent[static_cast<size_t>(no)] != -1) continue;
                        parent[static_cast<size_t>(no)] = o;
                        parentTok[static_cast<size_t>(no)] = tok;
                        q.push(no);
                    }
                }
            }
            for (int o = 0; o < 24; ++o) {
                std::vector<int> rev;
                int cur = o;
                while (cur != 0) {
                    rev.push_back(parentTok[static_cast<size_t>(cur)]);
                    cur = parent[static_cast<size_t>(cur)];
                }
                std::reverse(rev.begin(), rev.end());
                rotPath[static_cast<size_t>(o)] = std::move(rev);
            }
        }
        // Face token sequences of length 0..2 from solved, keyed by Cube facelets.
        struct FaceSeq {
            Cube cube;
            std::vector<int> seq;
        };
        std::vector<FaceSeq> faceSeqs;
        faceSeqs.push_back({Cube::solved(), {}});
        std::vector<int> faceTokens;
        for (int base = 0; base < 6; ++base)
            for (int p = 1; p <= 3; ++p) faceTokens.push_back(makeToken(base, p));
        for (int t : faceTokens)
            faceSeqs.push_back({applyTransform(Cube::solved(), tokenMove(t)), {t}});
        for (size_t i = 0; i < faceTokens.size(); ++i) {
            for (size_t j = 0; j < faceTokens.size(); ++j) {
                Cube c = applyTransform(Cube::solved(), tokenMove(faceTokens[i]));
                c = applyTransform(c, tokenMove(faceTokens[j]));
                faceSeqs.push_back({c, {faceTokens[i], faceTokens[j]}});
            }
        }
        for (int t = 0; t < NUM_MOVE_TOKENS; ++t) {
            int base = tokenBase(t);
            if (base < 6) {
                decomp[static_cast<size_t>(t)] = {t};
                continue;
            }
            Cube target = tokenMove(t);
            bool found = false;
            for (int o = 0; o < 24 && !found; ++o) {
                const Cube& oc = rotationTransform(o);
                for (const auto& fs : faceSeqs) {
                    Cube c = applyTransform(oc, fs.cube);
                    if (c == target) {
                        std::vector<int> seq = rotPath[static_cast<size_t>(o)];
                        seq.insert(seq.end(), fs.seq.begin(), fs.seq.end());
                        decomp[static_cast<size_t>(t)] = std::move(seq);
                        found = true;
                        break;
                    }
                }
            }
            if (!found) {
                // Identity fallback; rewrite will detect net rotation mismatch.
                decomp[static_cast<size_t>(t)] = {t};
            }
        }
        ready = true;
    }
};

TokenDecompositionCache& tokenCache() {
    static TokenDecompositionCache c;
    return c;
}

} // namespace

bool rewriteCube3SolutionToFaces(const std::vector<int>& tokens, std::vector<int>& outTokens,
                                 std::string* err) {
    auto fail = [&](const std::string& msg) {
        if (err) *err = msg;
        return false;
    };
    TokenDecompositionCache& cache = tokenCache();
    cache.build();
    std::vector<int> expanded;
    expanded.reserve(tokens.size() * 3);
    for (int t : tokens) {
        if (t < 0 || t >= NUM_MOVE_TOKENS) return fail("token out of range");
        const auto& d = cache.decomp[static_cast<size_t>(t)];
        expanded.insert(expanded.end(), d.begin(), d.end());
    }
    int pend = 0; // identity orientation
    outTokens.clear();
    outTokens.reserve(expanded.size());
    for (int t : expanded) {
        int base = tokenBase(t);
        if (base >= ROTATION_BASE) {
            pend = nextOrientation(pend, t);
        } else if (base < 6) {
            int mapped = orientationMapToken(pend, t);
            if (tokenBase(mapped) >= 6)
                return fail("face token was not mapped to a face token");
            outTokens.push_back(mapped);
        } else {
            return fail("token decomposition left a non-face, non-rotation move");
        }
    }
    if (pend != 0) return fail("solution sequence does not have net identity centre action");
    outTokens = simplifyAlg(outTokens);
    for (int t : outTokens) {
        if (tokenBase(t) >= 6) return fail("rewritten solution is not face-turn only");
    }
    return true;
}

// ---------------------------------------------------------------------------
// 3x3 reduced solve

bool solveReducedCube3(const State& reducedFacelets, int N, std::vector<Move>& outMoves,
                       std::string* err, const std::string& metric,
                       const std::string& optimalMode) {
    (void)N;
    if (reducedFacelets.N != 3) {
        if (err) *err = "reduced cube state must be 3x3x3";
        return false;
    }
    Facelets f{};
    for (int i = 0; i < N_FACELETS; ++i)
        f[static_cast<size_t>(i)] = reducedFacelets.f[static_cast<size_t>(i)];
    Cube c;
    std::string lerr;
    if (!fromFacelets(f, c, &lerr)) {
        if (err) *err = "reduced 3x3x3 state is invalid: " + lerr;
        return false;
    }
    PlanConfig cfg;
    const std::string met = metric.empty() ? "htm" : metric;
    const std::string mode = optimalMode.empty() ? "fast" : optimalMode;
    if (met != "htm" && met != "qtm") {
        if (err) *err = "unknown final-stage metric '" + metric + "'";
        return false;
    }
    if (mode != "fast" && mode != "optimal") {
        if (err) *err = "unknown final-stage optimal mode '" + optimalMode + "'";
        return false;
    }
    if (mode == "optimal" || met == "qtm") {
        cfg.method = Method::Optimal;
        cfg.metric = met == "qtm" ? Metric::QTM : Metric::HTM;
        cfg.optimalMode = mode == "optimal" ? OptimalMode::ProvenOptimal : OptimalMode::Fast;
    } else {
        cfg.method = Method::CFOP;
    }
    SolveSession ss;
    if (!ss.start(c, cfg, &lerr)) {
        if (err) *err = "reduced 3x3 solve failed to start: " + lerr;
        return false;
    }
    SolveStatus st = SolveStatus::Running;
    int guard = 0;
    while (st == SolveStatus::Running && ++guard < 200000) st = ss.step(2000000);
    if (st != SolveStatus::Done) {
        if (err) *err = "reduced 3x3 solve failed: " + ss.error();
        return false;
    }
    std::vector<int> faceTokens;
    if (!rewriteCube3SolutionToFaces(ss.solution().moves, faceTokens, &lerr)) {
        if (err) *err = lerr;
        return false;
    }
    outMoves.clear();
    for (int t : faceTokens) {
        int base = tokenBase(t);
        if (base < 0 || base >= 6) {
            if (err) *err = "rewritten token is not an outer face turn";
            return false;
        }
        outMoves.push_back(layerMove(base, 1, 1, tokenPower(t)));
    }
    // Verify on the reduced 3x3 cube.
    Cube finalCube = c;
    for (int t : faceTokens) finalCube = applyTransform(finalCube, tokenMove(t));
    if (!finalCube.isSolved()) {
        if (err) *err = "rewritten 3x3 solution did not solve reduced state";
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Main reduction solver

namespace {

void applyPermToArray(std::vector<int>& arr, const std::vector<int>& q) {
    std::vector<int> next(arr.size());
    for (size_t i = 0; i < arr.size(); ++i) next[i] = arr[static_cast<size_t>(q[i])];
    arr.swap(next);
}

bool solveCenterSubset(const Model& m, int ci, std::vector<int>& cur,
                       const std::vector<int>& goal, const std::vector<bool>& want,
                       std::vector<Move>& outMoves, const std::function<bool()>& cancelled,
                       bool& wasCancelled, std::string* err) {
    const int S = static_cast<int>(cur.size());
    int guard = 0;
    for (;;) {
        if (cancelled && cancelled()) {
            wasCancelled = true;
            if (err) *err = "cancelled";
            return false;
        }
        int a = -1;
        for (int k = 0; k < S; ++k)
            if (want[static_cast<size_t>(k)] &&
                cur[static_cast<size_t>(k)] != goal[static_cast<size_t>(k)]) {
                a = k;
                break;
            }
        if (a < 0) return true;
        if (++guard > 4 * S + 200) {
            if (err) *err = "centre greedy loop did not converge";
            return false;
        }
        int G = goal[static_cast<size_t>(a)];
        int X = cur[static_cast<size_t>(a)];
        int b = -1;
        for (int k = 0; k < S; ++k) {
            if (k == a) continue;
            if (cur[static_cast<size_t>(k)] == G && goal[static_cast<size_t>(k)] != G) {
                b = k;
                break;
            }
        }
        if (b < 0) {
            if (err) *err = "centre greedy failed to find misplaced source";
            return false;
        }
        int c = -1;
        for (int k = 0; k < S; ++k) {
            if (k == a || k == b) continue;
            if (goal[static_cast<size_t>(k)] == X) {
                c = k;
                break;
            }
        }
        if (c < 0) {
            if (err) *err = "centre greedy failed to find target slot for colour";
            return false;
        }
        std::vector<Move> macro;
        if (!conjugated3Cycle(m, OrbitKind::Center, ci, a, b, c, macro, err)) return false;
        for (const Move& mv : macro) outMoves.push_back(mv);
        applyCycle(cur, a, b, c);
    }
}

bool solveWingSubset(const Model& m, int oi, std::vector<int>& cur,
                     const std::vector<int>& target, const std::vector<bool>& want,
                     std::vector<Move>& outMoves, const std::function<bool()>& cancelled,
                     bool& wasCancelled, std::string* err) {
    const int S = static_cast<int>(cur.size());
    int guard = 0;
    for (;;) {
        if (cancelled && cancelled()) {
            wasCancelled = true;
            if (err) *err = "cancelled";
            return false;
        }
        std::vector<int> curInv(static_cast<size_t>(S));
        for (int i = 0; i < S; ++i) curInv[static_cast<size_t>(cur[static_cast<size_t>(i)])] = i;
        std::vector<int> needed(static_cast<size_t>(S));
        for (int p = 0; p < S; ++p)
            needed[static_cast<size_t>(p)] =
                curInv[static_cast<size_t>(target[static_cast<size_t>(p)])];
        int a = -1;
        for (int k = 0; k < S; ++k)
            if (want[static_cast<size_t>(k)] && needed[static_cast<size_t>(k)] != k) {
                a = k;
                break;
            }
        if (a < 0) return true;
        if (++guard > 4 * S + 200) {
            if (err) *err = "wing greedy loop did not converge";
            return false;
        }
        int b = needed[static_cast<size_t>(a)];
        int c = needed[static_cast<size_t>(b)];
        std::vector<Move> macro;
        if (c != a) {
            if (!conjugated3Cycle(m, OrbitKind::Wing, oi, a, b, c, macro, err)) return false;
            for (const Move& mv : macro) outMoves.push_back(mv);
            applyCycle(cur, a, b, c);
        } else {
            int d = -1;
            for (int k = 0; k < S; ++k)
                if (k != a && k != b && needed[static_cast<size_t>(k)] != k) {
                    d = k;
                    break;
                }
            if (d < 0) {
                if (err) *err = "odd wing permutation not resolved by parity slice";
                return false;
            }
            int e = needed[static_cast<size_t>(d)];
            if (e == a || e == b || e == d) {
                if (err) *err = "wing greedy 2-cycle merge mismatch";
                return false;
            }
            if (!conjugated3Cycle(m, OrbitKind::Wing, oi, a, b, e, macro, err)) return false;
            for (const Move& mv : macro) outMoves.push_back(mv);
            applyCycle(cur, a, b, e);
        }
    }
}

bool solveCrossFaceMoves(const Cube& c3, std::vector<Move>& outMoves, std::string* err) {
    auto fail = [&](const std::string& msg) {
        if (err) *err = msg;
        return false;
    };
    // The engine's CFOP pipeline is white-bottom and internally solves the
    // physical U cross (0..3). Relabel the virtual cube by a z2 rotation so its
    // D cross becomes the solver's U cross, then conjugate the solution moves
    // back to the original frame.
    const int ori = nextOrientation(0, makeToken(ROTATION_BASE + 2, 2));
    Cube rot = relabelState(c3, ori);
    PlanConfig cfg;
    cfg.method = Method::CFOP;
    cfg.stopAfter = "cross";
    SolveSession ss;
    std::string serr;
    if (!ss.start(rot, cfg, &serr)) return fail("cross stage failed to start: " + serr);
    SolveStatus st = SolveStatus::Running;
    int guard = 0;
    while (st == SolveStatus::Running && ++guard < 200000) st = ss.step(2000000);
    if (st != SolveStatus::Done) return fail("cross stage failed: " + ss.error());
    std::vector<int> tokens = ss.solution().moves;
    bool facesOnly = true;
    for (int t : tokens)
        if (tokenBase(t) >= 6) {
            facesOnly = false;
            break;
        }
    std::vector<int> faceTokens;
    if (facesOnly) {
        faceTokens = tokens;
    } else if (!rewriteCube3SolutionToFaces(tokens, faceTokens, &serr)) {
        return fail("cross stage rewrite failed: " + serr);
    }
    outMoves.clear();
    Cube verify = c3;
    for (int t : faceTokens) {
        int mapped = orientationMapToken(ori, t);
        int base = tokenBase(mapped);
        if (base < 0 || base >= 6) return fail("cross stage produced a non-face turn");
        Move mv = layerMove(base, 1, 1, tokenPower(mapped));
        outMoves.push_back(mv);
        verify = applyTransform(verify, tokenMove(mapped));
    }
    if (!crossSolved(verify) || !centersSolved(verify))
        return fail("cross stage verification failed");
    return true;
}

bool solveReductionInternal(const State& input, const ReductionOptions& opt,
                            ReductionResult& result) {
    auto fail = [&](const std::string& msg) {
        result.ok = false;
        result.error = msg;
        return false;
    };
    auto cancelled = [&]() {
        if (opt.cancelled && opt.cancelled()) {
            result.cancelled = true;
            result.error = "cancelled";
            return true;
        }
        return false;
    };

    const std::string method = opt.method.empty() ? "reduction" : opt.method;
    if (method != "reduction" && method != "beginner" && method != "yau")
        return fail("unknown NxN method '" + opt.method + "'");
    const int N = input.N;
    if (N < 3) return fail("NxN solver requires size >= 3");

    std::string verr;
    if (!isValidState(input, &verr)) return fail("invalid NxN state: " + verr);

    const Model& m = modelRef(N);
    const bool isYau = method == "yau";
    std::string thirdId = opt.thirdStageId;
    if (thirdId.empty()) {
        if (method == "reduction" && N != 4) thirdId = "reduce_to_3x3";
        else thirdId = "three_by_three";
    }
    if (thirdId != "three_by_three" && thirdId != "reduce_to_3x3")
        return fail("unsupported third stage id '" + thirdId + "'");
    const std::string thirdName =
        thirdId == "reduce_to_3x3" ? "Reduced 3x3x3 stage" : "3x3x3 stage";

    struct StageBuf {
        std::string id;
        std::string name;
        std::vector<Move> moves;
    };
    std::vector<StageBuf> stages;
    if (isYau) {
        stages.push_back({"first_centers", "First two centres", {}});
        stages.push_back({"cross_edges", "Cross edges", {}});
        stages.push_back({"remaining_centers", "Remaining centres", {}});
        stages.push_back({"edge_pairing", "Edge pairing", {}});
        stages.push_back({thirdId, thirdName, {}});
    } else {
        stages.push_back({"centers", "Centres", {}});
        stages.push_back({"edge_pairing", "Edge pairing", {}});
        stages.push_back({thirdId, thirdName, {}});
    }
    auto appendMoves = [&](StageBuf& st, const std::vector<Move>& ms) {
        st.moves.insert(st.moves.end(), ms.begin(), ms.end());
    };
    auto notifyStage = [&](int idx) {
        if (opt.onStage)
            opt.onStage(idx, static_cast<int>(stages.size()), stages[static_cast<size_t>(idx)].id,
                        stages[static_cast<size_t>(idx)].name);
    };
    auto isCrossEdge = [](int e) { return e == 4 || e == 5 || e == 6 || e == 7; };

    if (cancelled()) return false;

    // 1. Normalise fixed centre orientation on odd cubes with a whole-cube
    //    rotation. Stage 1 owns the prefix and parity slices so stopping after
    //    the first stage still yields a coherent canonical frame.
    std::vector<Move> prefix;
    if (!findFixedCenterPrefix(m, input, prefix, &verr)) return fail(verr);
    State work = prefix.empty() ? input : applyMoves(input, prefix);
    appendMoves(stages[0], prefix);

    VirtualState vs;
    if (!extractVirtualState(m, work, vs, &verr, true)) return fail(verr);
    std::vector<std::vector<int>> centerCur = extractCenterCur(m, work);
    const int nWingOrbits = static_cast<int>(m.wingOrbits.size());
    const int nCenterOrbits = static_cast<int>(m.centerOrbits.size());

    // 2. Parity slices per non-midge wing orbit (before centres are solved).
    for (int oi = 0; oi < nWingOrbits; ++oi) {
        const WingOrbit& orb = m.wingOrbits[static_cast<size_t>(oi)];
        if (orb.midge) continue;
        const std::vector<int>& cur = vs.wingCur[static_cast<size_t>(oi)];
        const std::vector<int>& target = vs.wingTarget[static_cast<size_t>(oi)];
        const int S = static_cast<int>(cur.size());
        std::vector<int> curInv(static_cast<size_t>(S));
        for (int i = 0; i < S; ++i) curInv[static_cast<size_t>(cur[static_cast<size_t>(i)])] = i;
        std::vector<int> needed(static_cast<size_t>(S));
        for (int pos = 0; pos < S; ++pos)
            needed[static_cast<size_t>(pos)] = curInv[static_cast<size_t>(target[static_cast<size_t>(pos)])];
        if (permParity(needed) & 1) {
            if (!opt.parity) {
                return fail("parity handling is disabled but wing orbit " +
                            std::to_string(oi) + " has an odd permutation");
            }
            Move slice;
            if (!findParitySlice(m, oi, slice))
                return fail("no parity slice available for wing orbit " + std::to_string(oi));
            for (int oj = 0; oj < nWingOrbits; ++oj) {
                std::vector<int> q = wingOrbitPerm(m, oj, slice);
                if (!q.empty()) applyPermToArray(vs.wingCur[static_cast<size_t>(oj)], q);
            }
            for (int cj = 0; cj < nCenterOrbits; ++cj) {
                std::vector<int> q = centerOrbitPerm(m, cj, slice);
                if (!q.empty()) applyPermToArray(centerCur[static_cast<size_t>(cj)], q);
            }
            appendMoves(stages[0], {slice});
            work = applyMoves(work, {slice});
            if (cancelled()) return false;
        }
    }

    auto solveCenters = [&](StageBuf& st, const std::vector<bool>* subsetByOrbitFace) -> bool {
        for (int ci = 0; ci < nCenterOrbits; ++ci) {
            const CenterOrbit& orb = m.centerOrbits[static_cast<size_t>(ci)];
            if (orb.fixed) continue;
            std::vector<int> goal = centerGoalForOrbit(m, ci);
            std::vector<bool> want(goal.size(), true);
            if (subsetByOrbitFace)
                for (size_t k = 0; k < goal.size(); ++k)
                    want[k] = (*subsetByOrbitFace)[static_cast<size_t>(goal[k])];
            bool wasCancelled = false;
            std::string cerr;
            if (!solveCenterSubset(m, ci, centerCur[static_cast<size_t>(ci)], goal, want, st.moves,
                                   opt.cancelled, wasCancelled, &cerr)) {
                if (wasCancelled) {
                    result.cancelled = true;
                    result.error = "cancelled";
                }
                return fail(cerr);
            }
        }
        return true;
    };

    auto solveWings = [&](StageBuf& st, bool onlyCrossSlots) -> bool {
        for (int oi = 0; oi < nWingOrbits; ++oi) {
            const WingOrbit& orb = m.wingOrbits[static_cast<size_t>(oi)];
            if (orb.midge) continue;
            const int S = static_cast<int>(orb.slots.size());
            std::vector<bool> want(static_cast<size_t>(S), true);
            if (onlyCrossSlots) {
                for (int k = 0; k < S; ++k) {
                    const WingSlot& ws =
                        m.wingSlots[static_cast<size_t>(orb.slots[static_cast<size_t>(k)])];
                    want[static_cast<size_t>(k)] = isCrossEdge(ws.edgeLoc);
                }
            }
            bool wasCancelled = false;
            std::string werr;
            if (!solveWingSubset(m, oi, vs.wingCur[static_cast<size_t>(oi)],
                                 vs.wingTarget[static_cast<size_t>(oi)], want, st.moves,
                                 opt.cancelled, wasCancelled, &werr)) {
                if (wasCancelled) {
                    result.cancelled = true;
                    result.error = "cancelled";
                }
                return fail(werr);
            }
        }
        return true;
    };

    auto reducedCube3 = [&]() -> Cube {
        Cube c3 = Cube::solved();
        for (int i = 0; i < 8; ++i) {
            c3.cp[static_cast<size_t>(i)] = static_cast<uint8_t>(vs.corners.cp[static_cast<size_t>(i)]);
            c3.co[static_cast<size_t>(i)] = static_cast<uint8_t>(vs.corners.co[static_cast<size_t>(i)]);
        }
        for (int i = 0; i < 12; ++i) {
            c3.ep[static_cast<size_t>(i)] = static_cast<uint8_t>(vs.ep[static_cast<size_t>(i)]);
            c3.eo[static_cast<size_t>(i)] = static_cast<uint8_t>(vs.eo[static_cast<size_t>(i)]);
        }
        for (int i = 0; i < 6; ++i) c3.ce[static_cast<size_t>(i)] = static_cast<uint8_t>(i);
        return c3;
    };

    auto solveThirdStage = [&](StageBuf& st) -> bool {
        Cube c3 = reducedCube3();
        if (!isValidState(c3, &verr)) return fail("reduced 3x3 cube is invalid: " + verr);
        State reduced = State::solved(3);
        Facelets f = toFacelets(c3);
        for (int i = 0; i < N_FACELETS; ++i)
            reduced.f[static_cast<size_t>(i)] = f[static_cast<size_t>(i)];
        std::vector<Move> faceMoves;
        if (!solveReducedCube3(reduced, 3, faceMoves, &verr, opt.metric, opt.optimalMode))
            return fail(verr);
        appendMoves(st, faceMoves);
        return true;
    };

    auto applyAndResync = [&](StageBuf& st, size_t start, bool resyncCenter,
                             bool resyncVirtual) -> bool {
        if (st.moves.size() > start) {
            std::vector<Move> delta(st.moves.begin() + static_cast<long>(start), st.moves.end());
            work = applyMoves(work, delta);
        }
        if (resyncVirtual && !extractVirtualState(m, work, vs, &verr, true)) return fail(verr);
        if (resyncCenter) centerCur = extractCenterCur(m, work);
        return true;
    };

    // Keep the cached virtual/centre views exact after the initial parity slices.
    if (!extractVirtualState(m, work, vs, &verr, true)) return fail(verr);
    centerCur = extractCenterCur(m, work);

    if (!isYau) {
        notifyStage(0);
        {
            size_t start = stages[0].moves.size();
            if (!solveCenters(stages[0], nullptr)) return false;
            if (!applyAndResync(stages[0], start, true, true)) return false;
        }
        if (cancelled()) return false;

        notifyStage(1);
        {
            size_t start = stages[1].moves.size();
            if (!solveWings(stages[1], false)) return false;
            if (!applyAndResync(stages[1], start, true, true)) return false;
        }
        if (cancelled()) return false;

        notifyStage(2);
        if (!solveThirdStage(stages[2])) return false;
        if (cancelled()) return false;
    } else {
        // Stage 0: first two opposite centres (U/D), after the parity slices
        // already placed in stage 0 above.
        notifyStage(0);
        {
            size_t start = stages[0].moves.size();
            std::vector<bool> firstFaces(6, false);
            firstFaces[0] = true; // U
            firstFaces[3] = true; // D
            if (!solveCenters(stages[0], &firstFaces)) return false;
            if (!applyAndResync(stages[0], start, true, true)) return false;
        }
        if (cancelled()) return false;

        // Stage 1: cross edges. On odd cubes the four D-layer midge edges are
        // solved with outer face turns (CFOP cross stage on the virtual 3x3),
        // then all wing slots belonging to those cross edges are paired.
        notifyStage(1);
        if (N % 2 == 1) {
            Cube c3 = reducedCube3();
            if (!isValidState(c3, &verr)) return fail("virtual 3x3 cube is invalid: " + verr);
            std::vector<Move> crossMoves;
            if (!solveCrossFaceMoves(c3, crossMoves, &verr)) return fail(verr);
            size_t start = stages[1].moves.size();
            appendMoves(stages[1], crossMoves);
            if (!applyAndResync(stages[1], start, true, true)) return false;
            if (cancelled()) return false;
        }
        {
            size_t start = stages[1].moves.size();
            if (!solveWings(stages[1], true)) return false;
            if (!applyAndResync(stages[1], start, true, true)) return false;
        }
        if (cancelled()) return false;

        // Stage 2: remaining centres. Pure centre 3-cycles preserve the cross
        // midges and wing pieces solved above.
        notifyStage(2);
        {
            size_t start = stages[2].moves.size();
            if (!solveCenters(stages[2], nullptr)) return false;
            if (!applyAndResync(stages[2], start, true, true)) return false;
        }
        if (cancelled()) return false;

        // Stage 3: finish wing pairing (targets follow the current virtual
        // 3x3 edge permutation so the final outer-turn stage lands solved).
        notifyStage(3);
        {
            size_t start = stages[3].moves.size();
            if (!solveWings(stages[3], false)) return false;
            if (!applyAndResync(stages[3], start, true, true)) return false;
        }
        if (cancelled()) return false;

        // Stage 4: solve the reduced 3x3x3.
        notifyStage(4);
        if (!solveThirdStage(stages[4])) return false;
        if (cancelled()) return false;
    }

    // Assemble and verify the full solution.
    result.moves.clear();
    size_t total = 0;
    for (const auto& st : stages) total += st.moves.size();
    result.moves.reserve(total);
    result.htm = 0;
    result.qtm = 0;
    for (const auto& st : stages) {
        for (const Move& mv : st.moves) {
            result.moves.push_back(mv);
            result.htm += moveHTM(mv);
            result.qtm += moveQTM(mv);
        }
    }
    State verified = applyMoves(input, result.moves);
    if (!verified.isSolved()) return fail("NxN reduction solution failed verification");

    result.stages.clear();
    for (auto& st : stages)
        result.stages.push_back(SolveStage{st.id, st.name, std::move(st.moves)});
    result.ok = true;
    return true;
}

} // namespace

ReductionResult solveNxNSync(const State& state, const ReductionOptions& opt) {
    ReductionResult result;
    solveReductionInternal(state, opt, result);
    return result;
}

bool cubeNStageGoal(const State& state, const std::string& method, const std::string& stageId,
                    std::string* err) {
    auto fail = [&](const std::string& msg) {
        if (err) *err = msg;
        return false;
    };
    if (state.N < 3) return fail("NxN stage goal requires size >= 3");
    std::string verr;
    if (!isValidState(state, &verr)) return fail("invalid NxN state: " + verr);
    const Model& m = modelRef(state.N);
    const int nWingOrbits = static_cast<int>(m.wingOrbits.size());
    const int nCenterOrbits = static_cast<int>(m.centerOrbits.size());
    const std::vector<std::vector<int>> centerCur = extractCenterCur(m, state);

    auto centersOk = [&](bool firstOnly) {
        for (int ci = 0; ci < nCenterOrbits; ++ci) {
            const std::vector<int> goal = centerGoalForOrbit(m, ci);
            for (size_t k = 0; k < goal.size(); ++k) {
                if (firstOnly && goal[k] != 0 && goal[k] != 3) continue;
                if (centerCur[static_cast<size_t>(ci)][k] != goal[k]) {
                    return fail("stage goal: centres are not solved");
                }
            }
        }
        return true;
    };

    auto validateWings = [&](VirtualState& vs) -> bool {
        if (!extractVirtualState(m, state, vs, err, true)) return false;
        return true;
    };

    auto wingsPaired = [&]() {
        VirtualState vs;
        if (!validateWings(vs)) return false;
        for (int oi = 0; oi < nWingOrbits; ++oi) {
            if (m.wingOrbits[static_cast<size_t>(oi)].midge) continue;
            if (vs.wingCur[static_cast<size_t>(oi)] != vs.wingTarget[static_cast<size_t>(oi)])
                return fail("stage goal: wing edges are not paired");
        }
        return true;
    };

    auto crossOk = [&](VirtualState& vs) -> bool {
        if (!validateWings(vs)) return false;
        auto isCross = [](int e) { return e == 4 || e == 5 || e == 6 || e == 7; };
        if (state.N % 2 == 1) {
            for (int e = 0; e < 12; ++e) {
                if (!isCross(e)) continue;
                if (vs.ep[static_cast<size_t>(e)] != e || vs.eo[static_cast<size_t>(e)] != 0)
                    return fail("stage goal: cross midge edges are not solved");
            }
        }
        for (int oi = 0; oi < nWingOrbits; ++oi) {
            const WingOrbit& orb = m.wingOrbits[static_cast<size_t>(oi)];
            if (orb.midge) continue;
            for (size_t k = 0; k < orb.slots.size(); ++k) {
                const WingSlot& ws = m.wingSlots[static_cast<size_t>(orb.slots[k])];
                if (!isCross(ws.edgeLoc)) continue;
                if (vs.wingCur[static_cast<size_t>(oi)][k] !=
                    vs.wingTarget[static_cast<size_t>(oi)][k])
                    return fail("stage goal: cross wing edges are not paired");
            }
        }
        return true;
    };

    if (method == "reduction" || method == "beginner") {
        if (stageId == "centers") return centersOk(false);
        if (stageId == "edge_pairing") {
            if (!centersOk(false)) return false;
            return wingsPaired();
        }
        if (stageId == "three_by_three" || stageId == "reduce_to_3x3") {
            if (!state.isSolved()) return fail("stage goal: cube is not solved");
            return true;
        }
        return fail("unknown NxN stage '" + stageId + "' for method '" + method + "'");
    }
    if (method == "yau") {
        if (stageId == "first_centers") return centersOk(true);
        if (stageId == "cross_edges") {
            if (!centersOk(true)) return false;
            VirtualState vs;
            return crossOk(vs);
        }
        if (stageId == "remaining_centers") {
            if (!centersOk(false)) return false;
            VirtualState vs;
            return crossOk(vs);
        }
        if (stageId == "edge_pairing") {
            if (!centersOk(false)) return false;
            if (!wingsPaired()) return false;
            VirtualState vs;
            return crossOk(vs);
        }
        if (stageId == "three_by_three") {
            if (!state.isSolved()) return fail("stage goal: cube is not solved");
            return true;
        }
        return fail("unknown NxN stage '" + stageId + "' for method 'yau'");
    }
    return fail("unknown NxN method '" + method + "'");
}

} // namespace cube::nxn
