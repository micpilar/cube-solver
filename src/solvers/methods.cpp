#include "cube/methods.hpp"

#include "cube/algs.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <functional>
#include <mutex>
#include <numeric>
#include <string>
#include <unordered_map>
#include <vector>
#include <cstdio>

namespace cube {

Cube applyMoves(const Cube& c, const std::vector<int>& moves) {
    Cube r = c;
    for (int t : moves) r = applyTransform(r, tokenMove(t));
    return r;
}

namespace {

// ---------------------------------------------------------------------------
// Move piece maps

struct MoveMaps {
    int cDest[54][8]{};
    int cAdd[54][8]{};
    int eDest[54][12]{};
    int eAdd[54][12]{};
    MoveMaps() {
        for (int t = 0; t < NUM_MOVE_TOKENS; ++t) {
            const Cube& m = tokenMove(t);
            for (int q = 0; q < 8; ++q) {
                int src = m.cp[q];
                cDest[t][src] = q;
                cAdd[t][src] = m.co[q];
            }
            for (int q = 0; q < 12; ++q) {
                int src = m.ep[q];
                eDest[t][src] = q;
                eAdd[t][src] = m.eo[q];
            }
        }
    }
};

const MoveMaps& moveMaps() {
    static const MoveMaps mm;
    return mm;
}

std::vector<int> tokensForBases(const std::vector<int>& bases) {
    std::vector<int> out;
    for (int b : bases)
        for (int p = 1; p <= 3; ++p) out.push_back(makeToken(b, p));
    return out;
}

int permCount(int n, int r) {
    int v = 1;
    for (int i = 0; i < r; ++i) v *= (n - i);
    return v;
}

int rankPositions(const int* pos, int k, int n) {
    bool used[16] = {};
    int rank = 0;
    for (int i = 0; i < k; ++i) {
        int smaller = 0;
        for (int p = 0; p < pos[i]; ++p)
            if (!used[p]) ++smaller;
        used[pos[i]] = true;
        rank += smaller * permCount(n - i - 1, k - i - 1);
    }
    return rank;
}

void unrankPositions(int rank, int k, int n, int* pos) {
    int avail[16];
    for (int i = 0; i < n; ++i) avail[i] = i;
    int m = n;
    for (int i = 0; i < k; ++i) {
        int f = permCount(n - i - 1, k - i - 1);
        int idx = rank / f;
        rank %= f;
        pos[i] = avail[idx];
        for (int j = idx; j + 1 < m; ++j) avail[j] = avail[j + 1];
        --m;
    }
}

int cornerPosOf(const Cube& c, int piece) {
    for (int i = 0; i < 8; ++i) if (c.cp[i] == piece) return i;
    return -1;
}
int edgePosOf(const Cube& c, int piece) {
    for (int i = 0; i < 12; ++i) if (c.ep[i] == piece) return i;
    return -1;
}

// BFS distance table for a projection onto a set of corner and edge pieces.
// The distance is to the state where those pieces are home and oriented.
// The state space is stored in a direct packed index (position digits times
// orientation digits) and BFS queue entries keep the unpacked digits in a
// 32-bit word, so expansion uses only shifts, masks and multiplies.
class ProjTable {
public:
    std::vector<int> cp, ep;
    std::vector<int> moves;
    int kc = 0, ke = 0;
    int cPosSpace = 1, cOriSpace = 1, ePosSpace = 1, eOriSpace = 1, eTotal = 1;
    int cPosWeight[4] = {1, 1, 1, 1};
    int cOriWeight[4] = {1, 1, 1, 1};
    int eWeight[4] = {1, 1, 1, 1};
    std::vector<uint8_t> dist;

    ProjTable() = default;
    ProjTable(std::vector<int> corners, std::vector<int> edges, std::vector<int> allowedMoves)
        : cp(std::move(corners)), ep(std::move(edges)), moves(std::move(allowedMoves)) {
        build();
    }

    int encodeCube(const Cube& c) const {
        int pos[4] = {0, 0, 0, 0}, ori[4] = {0, 0, 0, 0};
        for (int i = 0; i < kc; ++i) {
            int p = cornerPosOf(c, cp[i]);
            if (p < 0) return -1;
            pos[i] = p;
            ori[i] = c.co[p];
        }
        for (int i = 0; i < ke; ++i) {
            int p = edgePosOf(c, ep[i]);
            if (p < 0) return -1;
            pos[kc + i] = p;
            ori[kc + i] = c.eo[p];
        }
        return stateIndex(pos, ori);
    }

    int get(const Cube& c) const {
        if (dist.empty()) return 255;
        int idx = encodeCube(c);
        if (idx < 0 || idx >= static_cast<int>(dist.size())) return 255;
        return dist[idx];
    }

    bool solve(const Cube& start, std::vector<int>& out) const {
        if (dist.empty()) return false;
        int pos[4] = {0, 0, 0, 0}, ori[4] = {0, 0, 0, 0};
        for (int i = 0; i < kc; ++i) {
            int p = cornerPosOf(start, cp[i]);
            if (p < 0) return false;
            pos[i] = p;
            ori[i] = start.co[p];
        }
        for (int i = 0; i < ke; ++i) {
            int p = edgePosOf(start, ep[i]);
            if (p < 0) return false;
            pos[kc + i] = p;
            ori[kc + i] = start.eo[p];
        }
        int idx = stateIndex(pos, ori);
        if (dist[idx] == 255) return false;
        out.clear();
        const auto& mm = moveMaps();
        int guard = 0;
        while (dist[idx] > 0 && ++guard < 64) {
            bool moved = false;
            for (int tok : moves) {
                int npos[4] = {0, 0, 0, 0}, nori[4] = {0, 0, 0, 0};
                stepState(pos, ori, tok, npos, nori, mm);
                int ni = stateIndex(npos, nori);
                if (dist[ni] != 255 && dist[ni] + 1 == dist[idx]) {
                    out.push_back(tok);
                    idx = ni;
                    for (int i = 0; i < kc + ke; ++i) {
                        pos[i] = npos[i];
                        ori[i] = nori[i];
                    }
                    moved = true;
                    break;
                }
            }
            if (!moved) return false;
        }
        return dist[idx] == 0;
    }

    int distance(const Cube& c) const {
        if (dist.empty()) return 255;
        int idx = encodeCube(c);
        if (idx < 0 || idx >= static_cast<int>(dist.size())) return 255;
        return dist[idx];
    }

private:
    int stateIndex(const int* pos, const int* ori) const {
        int cPart = 0, ePart = 0;
        if (kc) {
            int cPos = 0, cOri = 0;
            for (int i = 0; i < kc; ++i) {
                cPos += pos[i] * cPosWeight[i];
                cOri += ori[i] * cOriWeight[i];
            }
            cPart = cPos * cOriSpace + cOri;
        }
        if (ke) {
            int ePos = 0, eMask = 0;
            for (int i = 0; i < ke; ++i) {
                ePos += pos[kc + i] * eWeight[i];
                eMask |= (ori[kc + i] & 1) << i;
            }
            ePart = ePos * eOriSpace + eMask;
        }
        return cPart * eTotal + ePart;
    }

    void stepState(const int* pos, const int* ori, int tok, int* npos, int* nori,
                   const MoveMaps& mm) const {
        for (int i = 0; i < kc; ++i) {
            int p = pos[i];
            npos[i] = mm.cDest[tok][p];
            int o = ori[i] + mm.cAdd[tok][p];
            if (o >= 3) o -= 3;
            nori[i] = o;
        }
        for (int i = 0; i < ke; ++i) {
            int p = pos[kc + i];
            npos[kc + i] = mm.eDest[tok][p];
            nori[kc + i] = (ori[kc + i] + mm.eAdd[tok][p]) & 1;
        }
    }

    // Queue entries store positions in the low 16 bits (4 bits per piece) and
    // orientations above that (2 bits per corner, 1 bit per edge).
    uint32_t packCode(const int* pos, const int* ori) const {
        uint32_t code = 0;
        for (int i = 0; i < kc; ++i) {
            code |= static_cast<uint32_t>(pos[i]) << (4 * i);
            code |= static_cast<uint32_t>(ori[i]) << (16 + 2 * i);
        }
        for (int i = 0; i < ke; ++i) {
            code |= static_cast<uint32_t>(pos[kc + i]) << (4 * (kc + i));
            code |= static_cast<uint32_t>(ori[kc + i] & 1) << (16 + 2 * kc + i);
        }
        return code;
    }

    void unpackCode(uint32_t code, int* pos, int* ori) const {
        for (int i = 0; i < kc; ++i) {
            pos[i] = static_cast<int>((code >> (4 * i)) & 15u);
            ori[i] = static_cast<int>((code >> (16 + 2 * i)) & 3u);
        }
        for (int i = 0; i < ke; ++i) {
            pos[kc + i] = static_cast<int>((code >> (4 * (kc + i))) & 15u);
            ori[kc + i] = static_cast<int>((code >> (16 + 2 * kc + i)) & 1u);
        }
    }

    static constexpr int ipow(int b, int e) {
        int r = 1;
        while (e-- > 0) r *= b;
        return r;
    }

    // Fast edge-only BFS with compile-time state layout. Edges dominate table
    // build time (the 4-edge cross table has ~190k reachable states).
    template <int KE>
    void buildEdges() {
        constexpr int PS = ipow(12, KE);
        constexpr int OS = 1 << KE;
        constexpr int TOTAL = PS * OS;
        constexpr auto W = [] {
            std::array<int, KE> w{};
            int v = 1;
            for (int i = KE - 1; i >= 0; --i) {
                w[static_cast<size_t>(i)] = v;
                v *= 12;
            }
            return w;
        }();
        dist.assign(static_cast<size_t>(TOTAL), 255);
        int goalPos = 0;
        uint32_t goalCode = 0;
        for (int i = 0; i < KE; ++i) {
            goalPos += ep[static_cast<size_t>(i)] * W[static_cast<size_t>(i)];
            goalCode |= static_cast<uint32_t>(ep[static_cast<size_t>(i)]) << (4 * i);
        }
        dist[static_cast<size_t>(goalPos * OS)] = 0;
        std::vector<uint32_t> queue;
        queue.reserve(TOTAL);
        queue.push_back(goalCode);
        const auto& mm = moveMaps();
        for (size_t head = 0; head < queue.size(); ++head) {
            const uint32_t code = queue[head];
            const uint32_t posBits = code & 0xFFFFu;
            const uint32_t oriBits = code >> 16;
            int p[KE], o[KE];
            int ePos = 0;
            int eMask = 0;
            for (int i = 0; i < KE; ++i) {
                p[i] = static_cast<int>((posBits >> (4 * i)) & 15u);
                o[i] = static_cast<int>((oriBits >> i) & 1u);
                ePos += p[i] * W[static_cast<size_t>(i)];
                eMask |= o[i] << i;
            }
            const uint8_t nd = static_cast<uint8_t>(dist[static_cast<size_t>(ePos * OS + eMask)] + 1);
            for (int tok : moves) {
                int nPos = 0, nMask = 0;
                uint32_t nCode = 0;
                for (int i = 0; i < KE; ++i) {
                    const int pi = p[i];
                    const int q = mm.eDest[tok][pi];
                    nPos += q * W[static_cast<size_t>(i)];
                    const int no = (o[i] + mm.eAdd[tok][pi]) & 1;
                    nMask |= no << i;
                    nCode |= static_cast<uint32_t>(q) << (4 * i);
                }
                const int ni = nPos * OS + nMask;
                if (dist[static_cast<size_t>(ni)] == 255) {
                    dist[static_cast<size_t>(ni)] = nd;
                    queue.push_back(nCode | (static_cast<uint32_t>(nMask) << 16));
                }
            }
        }
    }

    void build() {
        kc = static_cast<int>(cp.size());
        ke = static_cast<int>(ep.size());
        cPosSpace = 1;
        for (int i = 0; i < kc; ++i) cPosSpace *= 8;
        cOriSpace = 1;
        for (int i = 0; i < kc; ++i) cOriSpace *= 3;
        ePosSpace = 1;
        for (int i = 0; i < ke; ++i) ePosSpace *= 12;
        eOriSpace = 1 << ke;
        eTotal = ePosSpace * eOriSpace;
        for (int i = 0, w = 1; i < kc; ++i, w *= 8) cPosWeight[kc - 1 - i] = w;
        for (int i = 0, w = 1; i < kc; ++i, w *= 3) cOriWeight[kc - 1 - i] = w;
        for (int i = 0, w = 1; i < ke; ++i, w *= 12) eWeight[ke - 1 - i] = w;
        if (kc == 0 && ke >= 1 && ke <= 4) {
            switch (ke) {
                case 1: buildEdges<1>(); return;
                case 2: buildEdges<2>(); return;
                case 3: buildEdges<3>(); return;
                case 4: buildEdges<4>(); return;
            }
        }
        const int total = cPosSpace * cOriSpace * eTotal;
        dist.assign(static_cast<size_t>(total), 255);
        int pos[4] = {0, 0, 0, 0}, ori[4] = {0, 0, 0, 0};
        for (int i = 0; i < kc; ++i) pos[i] = cp[i];
        for (int i = 0; i < ke; ++i) pos[kc + i] = ep[i];
        const int goal = stateIndex(pos, ori);
        dist[goal] = 0;
        std::vector<uint32_t> queue;
        queue.reserve(200000);
        queue.push_back(packCode(pos, ori));
        const auto& mm = moveMaps();
        for (size_t head = 0; head < queue.size(); ++head) {
            const uint32_t code = queue[head];
            unpackCode(code, pos, ori);
            const uint8_t nd = static_cast<uint8_t>(dist[stateIndex(pos, ori)] + 1);
            for (int tok : moves) {
                int npos[4] = {0, 0, 0, 0}, nori[4] = {0, 0, 0, 0};
                stepState(pos, ori, tok, npos, nori, mm);
                const int ni = stateIndex(npos, nori);
                if (dist[ni] == 255) {
                    dist[ni] = nd;
                    queue.push_back(packCode(npos, nori));
                }
            }
        }
    }
};

// Orientation-mask BFS for a set of edge positions closed under the moves.
class EoMaskTable {
public:
    std::vector<int> positions;
    std::vector<int> moves;
    int n = 0;
    std::vector<uint8_t> dist;
    std::array<std::array<int, 8>, 54> srcIdx{};
    std::array<std::array<int, 8>, 54> xorMask{};
    std::array<int, 16> posIndex{};

    EoMaskTable() = default;
    EoMaskTable(std::vector<int> pos, std::vector<int> allowed) : positions(std::move(pos)), moves(std::move(allowed)) {
        build();
    }

    int maskOf(const Cube& c) const {
        int m = 0;
        for (int i = 0; i < n; ++i) m |= (c.eo[positions[i]] & 1) << i;
        return m;
    }

    int nextMask(int mask, int tok) const {
        int nm = 0;
        for (int j = 0; j < n; ++j) {
            int bit = ((mask >> srcIdx[tok][j]) & 1) ^ ((xorMask[tok][j] >> j) & 1);
            nm |= bit << j;
        }
        return nm;
    }

    int distance(const Cube& c) const {
        if (dist.empty()) return 255;
        return dist[maskOf(c)];
    }

    bool solve(const Cube& start, std::vector<int>& out) const {
        if (dist.empty()) return false;
        int mask = maskOf(start);
        if (dist[mask] == 255) return false;
        out.clear();
        int guard = 0;
        while (dist[mask] > 0 && ++guard < 64) {
            bool moved = false;
            for (int tok : moves) {
                int nm = nextMask(mask, tok);
                if (dist[nm] != 255 && dist[nm] + 1 == dist[mask]) {
                    out.push_back(tok);
                    mask = nm;
                    moved = true;
                    break;
                }
            }
            if (!moved) return false;
        }
        return dist[mask] == 0;
    }

private:
    void build() {
        n = static_cast<int>(positions.size());
        posIndex.fill(-1);
        for (int i = 0; i < n; ++i) posIndex[positions[i]] = i;
        for (int tok : moves) {
            const Cube& m = tokenMove(tok);
            for (int j = 0; j < n; ++j) {
                int gdest = positions[j];
                int gsrc = m.ep[gdest];
                srcIdx[tok][j] = posIndex[gsrc];
                xorMask[tok][j] = m.eo[gdest] ? (1 << j) : 0;
            }
        }
        int total = 1 << n;
        dist.assign(total, 255);
        dist[0] = 0;
        std::vector<uint32_t> q;
        q.reserve(total);
        q.push_back(0);
        for (size_t head = 0; head < q.size(); ++head) {
            int mask = static_cast<int>(q[head]);
            for (int tok : moves) {
                int nm = nextMask(mask, tok);
                if (dist[nm] == 255) {
                    dist[nm] = static_cast<uint8_t>(dist[mask] + 1);
                    q.push_back(static_cast<uint32_t>(nm));
                }
            }
        }
    }
};

constexpr int ALL_FACES[] = {0, 1, 2, 3, 4, 5};

std::vector<int> allFaceTokens() {
    return tokensForBases({0, 1, 2, 3, 4, 5});
}

// Cross: 4 D-layer edges.
ProjTable& crossTable() {
    static ProjTable t({}, {4, 5, 6, 7}, allFaceTokens());
    return t;
}

ProjTable& zzCrossEdgeTable() {
    // DR(4) and DL(6) placed while preserving DF/DB and EO using U,R,L.
    static ProjTable t({}, {4, 6}, tokensForBases({0, 1, 4}));
    return t;
}

ProjTable& fbCornerTable() {
    static ProjTable t({5, 6}, {}, allFaceTokens());
    return t;
}
ProjTable& fbEdgeTable() {
    static ProjTable t({}, {6, 9, 10}, allFaceTokens());
    return t;
}
ProjTable& petrusCornerTable() {
    static ProjTable t({7}, {}, allFaceTokens());
    return t;
}
ProjTable& petrusEdgeTable() {
    static ProjTable t({}, {4, 7, 11}, allFaceTokens());
    return t;
}

ProjTable& petrus2CornerTable() {
    static ProjTable t({6}, {}, tokensForBases({0, 2, 4}));
    return t;
}
ProjTable& petrus2EdgeTable() {
    static ProjTable t({}, {6, 10}, tokensForBases({0, 2, 4}));
    return t;
}


ProjTable& sbCornerTable() {
    static ProjTable t({4, 7}, {}, tokensForBases({0, 1, 10}));
    return t;
}
ProjTable& sbEdgeTable() {
    static ProjTable t({}, {4, 8, 11}, tokensForBases({0, 1, 10}));
    return t;
}


// ---- EOLine coordinate table ----
class EoLineTable {
public:
    static constexpr int FLIP_STATES = 2048;
    static constexpr int PAIR_STATES = 144;
    std::vector<uint8_t> dist;
    std::vector<uint16_t> flipMove;  // 2048 * 18
    int destEdge[18][12];
    int goalIndex = 0;

    EoLineTable() {
        buildFlipMoves();
        buildDest();
        buildDist();
    }

    int flipIndex(const Cube& c) const {
        uint16_t f = 0;
        for (int i = 0; i < 11; ++i) f = static_cast<uint16_t>(f * 2 + c.eo[i]);
        return f;
    }
    int indexOf(const Cube& c) const {
        int f = flipIndex(c);
        int p5 = edgePosOf(c, 5);
        int p7 = edgePosOf(c, 7);
        if (p5 < 0 || p7 < 0) return -1;
        return (f * PAIR_STATES) + p5 * 12 + p7;
    }
    int get(const Cube& c) const {
        int i = indexOf(c);
        return (i >= 0 && i < static_cast<int>(dist.size())) ? dist[i] : 255;
    }
    int applyIdx(int idx, int m) const {
        int f = idx / PAIR_STATES;
        int pair = idx % PAIR_STATES;
        int p5 = pair / 12, p7 = pair % 12;
        int nf = flipMove[static_cast<size_t>(f) * 18 + m];
        int n5 = destEdge[m][p5], n7 = destEdge[m][p7];
        return nf * PAIR_STATES + n5 * 12 + n7;
    }
    bool solve(const Cube& start, std::vector<int>& out) const {
        int idx = indexOf(start);
        if (idx < 0 || dist[idx] == 255) return false;
        out.clear();
        int guard = 0;
        while (dist[idx] > 0 && ++guard < 64) {
            bool moved = false;
            for (int m = 0; m < 18; ++m) {
                int ni = applyIdx(idx, m);
                if (dist[ni] != 255 && dist[ni] + 1 == dist[idx]) {
                    out.push_back(m);
                    idx = ni;
                    moved = true;
                    break;
                }
            }
            if (!moved) return false;
        }
        return dist[idx] == 0;
    }

private:
    void buildFlipMoves() {
        // Flip coordinate: 12-bit even mask; only 2048 reachable.
        std::array<int, 4096> maskToIdx{};
        maskToIdx.fill(-1);
        std::vector<int> idxToMask;
        for (int mask = 0; mask < 4096; ++mask) {
            if (__builtin_popcount(static_cast<unsigned>(mask)) % 2 == 0) {
                maskToIdx[mask] = static_cast<int>(idxToMask.size());
                idxToMask.push_back(mask);
            }
        }
        // We need the encoding to match flipIndex (eo[0..10] base2).
        // Build transition by applying move to the 12-bit eo vector.
        flipMove.assign(FLIP_STATES * 18, 0);
        for (int f = 0; f < FLIP_STATES; ++f) {
            int eo[12] = {};
            int sum = 0;
            int tmp = f;
            for (int i = 10; i >= 0; --i) { eo[i] = tmp & 1; sum += eo[i]; tmp >>= 1; }
            eo[11] = sum & 1;
            for (int m = 0; m < 18; ++m) {
                const Cube& mv = tokenMove(m);
                int neo[12] = {};
                for (int q = 0; q < 12; ++q) neo[q] = (eo[mv.ep[q]] + mv.eo[q]) & 1;
                int nf = 0;
                for (int i = 0; i < 11; ++i) nf = nf * 2 + neo[i];
                flipMove[static_cast<size_t>(f) * 18 + m] = static_cast<uint16_t>(nf);
            }
        }
    }
    void buildDest() {
        const auto& mm = moveMaps();
        for (int m = 0; m < 18; ++m)
            for (int p = 0; p < 12; ++p) destEdge[m][p] = mm.eDest[m][p];
    }
    void buildDist() {
        int total = FLIP_STATES * PAIR_STATES;
        dist.assign(total, 255);
        // Goal: flip=0, DF piece 5 at pos5, DB piece 7 at pos7.
        goalIndex = 0 * PAIR_STATES + 5 * 12 + 7;
        dist[goalIndex] = 0;
        std::vector<uint32_t> q;
        q.reserve(total);
        q.push_back(static_cast<uint32_t>(goalIndex));
        for (size_t head = 0; head < q.size(); ++head) {
            int idx = static_cast<int>(q[head]);
            uint8_t nd = static_cast<uint8_t>(dist[idx] + 1);
            for (int m = 0; m < 18; ++m) {
                int ni = applyIdx(idx, m);
                if (dist[ni] == 255) {
                    dist[ni] = nd;
                    q.push_back(static_cast<uint32_t>(ni));
                }
            }
        }
    }
};

EoLineTable& eoLineTable() {
    static EoLineTable t;
    return t;
}

// Cross distance under all 18 face tokens.
bool crossOk(const Cube& c) {
    for (int i = 4; i < 8; ++i)
        if (c.ep[i] != i || c.eo[i] != 0) return false;
    return true;
}
bool allEo(const Cube& c) {
    for (int i = 0; i < 12; ++i)
        if (c.eo[i] != 0) return false;
    return true;
}

// ---- IDA* with projected heuristics ----
struct IdaContext {
    const std::function<bool(const Cube&)>* goal = nullptr;
    std::vector<const ProjTable*> proj;
    const EoMaskTable* eoMask = nullptr;
    const EoLineTable* eoLine = nullptr;
    std::vector<int> moves;
    std::vector<int> path;
    uint64_t nodes = 0;
    uint64_t nodeLimit = 3000000;
    bool limitHit = false;
    int maxDepth = 30;
};

int heuristic(const IdaContext& ctx, const Cube& c) {
    int h = 0;
    for (const ProjTable* t : ctx.proj) {
        int d = t->get(c);
        if (d == 255) return 255;
        h = std::max(h, d);
    }
    if (ctx.eoMask) {
        int d = ctx.eoMask->distance(c);
        if (d == 255) return 255;
        h = std::max(h, d);
    }
    if (ctx.eoLine) {
        int d = ctx.eoLine->get(c);
        if (d == 255) return 255;
        h = std::max(h, d);
    }
    return h;
}

bool idaDfs(IdaContext& ctx, const Cube& c, int g, int bound, int prevBase, int prevOppBase) {
    if (++ctx.nodes > ctx.nodeLimit) {
        ctx.limitHit = true;
        return false;
    }
    if ((*ctx.goal)(c)) return true;
    int h = heuristic(ctx, c);
    if (h == 255 || g + h > bound) return false;
    if (g >= bound) return false;
    for (int tok : ctx.moves) {
        int b = tokenBase(tok);
        if (b == prevBase) continue;
        // Canonical ordering of commuting opposite face moves.
        if (b < 6 && prevBase >= 0 && prevBase < 6 && OPPOSITE_FACE[b] == prevBase && b < prevOppBase)
            continue;
        Cube nc = applyTransform(c, tokenMove(tok));
        ctx.path.push_back(tok);
        int nopp = (b < 6 && prevBase >= 0 && OPPOSITE_FACE[b] == prevBase) ? prevOppBase : b;
        if (idaDfs(ctx, nc, g + 1, bound, b, nopp)) return true;
        ctx.path.pop_back();
        if (ctx.limitHit) return false;
    }
    return false;
}

bool runIda(IdaContext& ctx, const Cube& start, int startBound = -1) {
    int h0 = heuristic(ctx, start);
    if (h0 == 255) return false;
    int bound = startBound >= 0 ? startBound : h0;
    while (bound <= ctx.maxDepth) {
        ctx.path.clear();
        ctx.nodes = 0;
        ctx.limitHit = false;
        if (idaDfs(ctx, start, 0, bound, -1, -1)) return true;
        if (ctx.limitHit) return false;
        ++bound;
    }
    return false;
}

// LSE exact tables.
class LseTables {
public:
    static constexpr int PERM_STATES = 720;
    static constexpr int EO_STATES = 64;
    static constexpr int CENTER_STATES = 4;
    static constexpr int TOTAL = PERM_STATES * EO_STATES * CENTER_STATES;
    static constexpr int FULL_TOTAL = TOTAL * 4;

    static constexpr int POS[6] = {0, 1, 2, 3, 5, 7}; // UR UF UL UB DF DB
    std::vector<uint8_t> distFull, distEo, distUlur; // distFull is corner-aware (4x TOTAL)
    std::vector<uint16_t> permNext[6];
    std::vector<uint8_t> eoNext[6];
    uint8_t centerNext[6][4];
    int centerPerms[4][4]; // code -> pieces at face slots {0,2,3,5}

    LseTables() {
        buildCenter();
        buildTransitions();
        distFull.assign(static_cast<size_t>(FULL_TOTAL), 255);
        {
            int goal = 0; // base index 0, cornerU 0
            distFull[goal] = 0;
            std::vector<uint32_t> q;
            q.reserve(FULL_TOTAL);
            q.push_back(static_cast<uint32_t>(goal));
            for (size_t head = 0; head < q.size(); ++head) {
                int idx = static_cast<int>(q[head]);
                uint8_t nd = static_cast<uint8_t>(distFull[idx] + 1);
                for (int j = 0; j < 6; ++j) {
                    int ni = nextFullIndex(idx, j);
                    if (distFull[ni] == 255) {
                        distFull[ni] = nd;
                        q.push_back(static_cast<uint32_t>(ni));
                    }
                }
            }
        }
        distEo = bfsFull([](int, int eo, int) { return eo == 0; });
        distUlur = bfsFull([](int perm, int eo, int) {
            if (eo != 0) return false;
            uint8_t p[6];
            unrankPerm(perm, p);
            return p[0] == 0 && p[2] == 2;
        });
    }

    static void rankInfo(int rank, uint8_t* p) { unrankPerm(rank, p); }

    static int rankPerm(const uint8_t* p) {
        static constexpr int FACT[6] = {1, 1, 2, 6, 24, 120};
        int rank = 0;
        for (int i = 0; i < 6; ++i) {
            int smaller = 0;
            for (int j = i + 1; j < 6; ++j)
                if (p[j] < p[i]) ++smaller;
            rank += smaller * FACT[5 - i];
        }
        return rank;
    }
    static void unrankPerm(int rank, uint8_t* p) {
        static constexpr int FACT[6] = {1, 1, 2, 6, 24, 120};
        int avail[6] = {0, 1, 2, 3, 4, 5};
        int m = 6;
        for (int i = 0; i < 6; ++i) {
            int f = FACT[5 - i];
            int k = rank / f;
            rank %= f;
            p[i] = static_cast<uint8_t>(avail[k]);
            for (int j = k; j + 1 < m; ++j) avail[j] = avail[j + 1];
            --m;
        }
    }

    int centerCode(const Cube& c) const {
        for (int code = 0; code < 4; ++code) {
            bool ok = true;
            static const int faces[4] = {0, 2, 3, 5};
            for (int j = 0; j < 4; ++j)
                if (c.ce[faces[j]] != centerPerms[code][j]) { ok = false; break; }
            if (ok) return code;
        }
        return -1;
    }

    int encodeCube(const Cube& c) const {
        uint8_t perm[6];
        static const int pieceToLocal[12] = {0, 1, 2, 3, -1, 4, -1, 5, -1, -1, -1, -1};
        for (int s = 0; s < 6; ++s) {
            int piece = c.ep[POS[s]];
            if (piece < 0 || piece >= 12 || pieceToLocal[piece] < 0) return -1;
            perm[s] = static_cast<uint8_t>(pieceToLocal[piece]);
        }
        int eo = 0;
        for (int s = 0; s < 6; ++s) eo |= (c.eo[POS[s]] & 1) << s;
        int cc = centerCode(c);
        if (cc < 0) return -1;
        return (rankPerm(perm) * EO_STATES + eo) * CENTER_STATES + cc;
    }

    int nextIndex(int idx, int j) const {
        int cc = idx % CENTER_STATES;
        int rest = idx / CENTER_STATES;
        int eo = rest % EO_STATES;
        int perm = rest / EO_STATES;
        int np = permNext[j][perm];
        int ne = eoNext[j][eo];
        int nc = centerNext[j][cc];
        return (np * EO_STATES + ne) * CENTER_STATES + nc;
    }

    int nextFullIndex(int idx, int j) const {
        int cu = idx % 4;
        int base = idx / 4;
        int nb = nextIndex(base, j);
        if (j < 3) cu = (cu + (j % 3) + 1) & 3;
        return nb * 4 + cu;
    }

    int cornerU(const Cube& c) const {
        // Returns t such that c's corners equal U^t applied to solved, else -1.
        for (int t = 0; t < 4; ++t) {
            Cube x = c;
            for (int i = 0; i < 4 - t; ++i) x = applyTransform(x, tokenMove(makeToken(0, 1)));
            bool ok = true;
            for (int q = 0; q < 8; ++q)
                if (x.cp[q] != q || x.co[q] != 0) { ok = false; break; }
            if (ok) return t;
        }
        return -1;
    }

    int encodeFull(const Cube& c) const {
        int b = encodeCube(c);
        if (b < 0) return -1;
        int cu = cornerU(c);
        if (cu < 0) return -1;
        return b * 4 + cu;
    }

    bool solve(const Cube& start, int which, std::vector<int>& out) const {
        const auto& dist = which == 2 ? distUlur : (which == 1 ? distEo : distFull);
        int idx = encodeFull(start);
        if (idx < 0 || idx >= static_cast<int>(dist.size()) || dist[idx] == 255) return false;
        out.clear();
        int guard = 0;
        while (dist[idx] > 0 && ++guard < 100) {
            bool moved = false;
            for (int j = 0; j < 6; ++j) {
                int ni = nextFullIndex(idx, j);
                if (dist[ni] != 255 && dist[ni] + 1 == dist[idx]) {
                    int base = (j < 3) ? 0 : 6;
                    int power = (j % 3) + 1;
                    out.push_back(makeToken(base, power));
                    idx = ni;
                    moved = true;
                    break;
                }
            }
            if (!moved) return false;
        }
        return dist[idx] == 0;
    }

private:
    void buildCenter() {
        // centerPerms[k]: centers after applying M^k to solved.
        for (int k = 0; k < 4; ++k) {
            Cube c = Cube::solved();
            int power = (k == 0) ? 0 : (k == 1 ? 1 : (k == 2 ? 2 : 3));
            if (power) c = applyTransform(c, tokenMove(makeToken(6, power)));
            static const int faces[4] = {0, 2, 3, 5};
            for (int j = 0; j < 4; ++j) centerPerms[k][j] = c.ce[faces[j]];
        }
        std::vector<int> moves = tokensForBases({0, 6});
        for (int j = 0; j < 6; ++j) {
            int tok = moves[j];
            for (int code = 0; code < 4; ++code) {
                Cube c = Cube::solved();
                static const int faces[4] = {0, 2, 3, 5};
                for (int q = 0; q < 4; ++q) c.ce[faces[q]] = static_cast<uint8_t>(centerPerms[code][q]);
                Cube nc = applyTransform(c, tokenMove(tok));
                centerNext[j][code] = static_cast<uint8_t>(centerCode(nc));
            }
        }
    }
    void buildTransitions() {
        std::vector<int> moves = tokensForBases({0, 6});
        std::array<int, 12> localOfGlobal;
        localOfGlobal.fill(-1);
        for (int i = 0; i < 6; ++i) localOfGlobal[POS[i]] = i;
        for (int j = 0; j < 6; ++j) {
            int tok = moves[j];
            const Cube& mv = tokenMove(tok);
            int srcLocal[6];
            int addBit[6];
            for (int s = 0; s < 6; ++s) {
                int gdest = POS[s];
                srcLocal[s] = localOfGlobal[mv.ep[gdest]];
                addBit[s] = mv.eo[gdest] & 1;
            }
            permNext[j].resize(PERM_STATES);
            for (int pr = 0; pr < PERM_STATES; ++pr) {
                uint8_t p[6], np[6];
                unrankPerm(pr, p);
                for (int s = 0; s < 6; ++s) np[s] = p[srcLocal[s]];
                permNext[j][pr] = static_cast<uint16_t>(rankPerm(np));
            }
            eoNext[j].resize(EO_STATES);
            for (int mask = 0; mask < EO_STATES; ++mask) {
                int nm = 0;
                for (int s = 0; s < 6; ++s) {
                    int bit = ((mask >> srcLocal[s]) & 1) ^ addBit[s];
                    nm |= bit << s;
                }
                eoNext[j][mask] = static_cast<uint8_t>(nm);
            }
        }
    }

    template <class GoalFn>
    std::vector<uint8_t> bfs(GoalFn isGoal, bool singleSolved) const {
        std::vector<uint8_t> dist(TOTAL, 255);
        std::vector<uint32_t> q;
        q.reserve(TOTAL);
        if (singleSolved) {
            // Solved state: identity perm, eo=0, center code 0.
            int idx = (0 * EO_STATES + 0) * CENTER_STATES + 0;
            dist[idx] = 0;
            q.push_back(static_cast<uint32_t>(idx));
        } else {
            for (int perm = 0; perm < PERM_STATES; ++perm)
                for (int eo = 0; eo < EO_STATES; ++eo)
                    for (int cc = 0; cc < CENTER_STATES; ++cc) {
                        if (!isGoal(perm, eo, cc)) continue;
                        int idx = (perm * EO_STATES + eo) * CENTER_STATES + cc;
                        dist[idx] = 0;
                        q.push_back(static_cast<uint32_t>(idx));
                    }
        }
        for (size_t head = 0; head < q.size(); ++head) {
            int idx = static_cast<int>(q[head]);
            uint8_t nd = static_cast<uint8_t>(dist[idx] + 1);
            for (int j = 0; j < 6; ++j) {
                int ni = nextIndex(idx, j);
                if (dist[ni] == 255) {
                    dist[ni] = nd;
                    q.push_back(static_cast<uint32_t>(ni));
                }
            }
        }
        return dist;
    }

    // Corner-aware BFS: goal states require corners exactly solved (cornerU=0),
    // so EO and UL/UR stages leave the corners in a clean state for the next
    // Roux LSE substage.
    template <class GoalFn>
    std::vector<uint8_t> bfsFull(GoalFn isGoal) const {
        std::vector<uint8_t> dist(FULL_TOTAL, 255);
        std::vector<uint32_t> q;
        q.reserve(FULL_TOTAL);
        for (int base = 0; base < TOTAL; ++base) {
            int cc = base % CENTER_STATES;
            int rest = base / CENTER_STATES;
            int eo = rest % EO_STATES;
            int perm = rest / EO_STATES;
            if (!isGoal(perm, eo, cc)) continue;
            int idx = base * 4; // cornerU = 0
            if (dist[idx] == 255) {
                dist[idx] = 0;
                q.push_back(static_cast<uint32_t>(idx));
            }
        }
        for (size_t head = 0; head < q.size(); ++head) {
            int idx = static_cast<int>(q[head]);
            uint8_t nd = static_cast<uint8_t>(dist[idx] + 1);
            for (int j = 0; j < 6; ++j) {
                int ni = nextFullIndex(idx, j);
                if (dist[ni] == 255) {
                    dist[ni] = nd;
                    q.push_back(static_cast<uint32_t>(ni));
                }
            }
        }
        return dist;
    }
};

constexpr int LseTables::POS[6];

LseTables& lseTables() {
    static LseTables t;
    return t;
}

// ---------------------------------------------------------------------------
// Petrus block-preserving macros
//
// Our Petrus block is at the back-bottom edge: corners DBL(6), DRB(7) and
// edges DR(4), DL(6), DB(7), BL(10), BR(11).  Short face-move sequences that
// restore these seven pieces as a transform can be used as macro moves while
// the block remains solved.  Enumerating face words up to length 4 yields a
// rich stabiliser (403 distinct transforms, 112 of which preserve edge
// orientation); these generate all edge-orientation masks and all remaining
// F2L piece configurations.

bool petrusBlockFixed(const Cube& c) {
    for (int i : {6, 7})
        if (c.cp[i] != i || c.co[i] != 0) return false;
    for (int i : {4, 6, 7, 10, 11})
        if (c.ep[i] != i || c.eo[i] != 0) return false;
    return true;
}

struct PetrusMacro {
    std::vector<int> moves;
    Cube trans;
    int eoSrc[7]{};
    int eoAdd[7]{};
};

constexpr int PETRUS_REM_EDGES[7] = {0, 1, 2, 3, 5, 8, 9};
constexpr int PETRUS_REM_CORNERS[6] = {0, 1, 2, 3, 4, 5};

struct PetrusMacroSet {
    std::vector<PetrusMacro> all;
    std::vector<PetrusMacro> eoPres;
    uint8_t eoDist[128];

    PetrusMacroSet() {
        std::map<std::string, std::vector<int>> best;
        std::vector<int> cur;
        // Enumerate face moves depth 1..4, no consecutive same face.
        for (int depth = 1; depth <= 4; ++depth) {
            std::function<void(int, const Cube&)> rec = [&](int d, const Cube& tr) {
                if (d == depth) {
                    if (!petrusBlockFixed(tr)) return;
                    if (tr == Cube::solved()) return;
                    std::string key;
                    key.reserve(40);
                    for (int i = 0; i < 8; ++i) { key.push_back(static_cast<char>(tr.cp[i])); key.push_back(static_cast<char>(tr.co[i])); }
                    for (int i = 0; i < 12; ++i) { key.push_back(static_cast<char>(tr.ep[i])); key.push_back(static_cast<char>(tr.eo[i])); }
                    auto it = best.find(key);
                    if (it == best.end() || it->second.size() > cur.size()) best[key] = cur;
                    return;
                }
                for (int b = 0; b < 6; ++b) {
                    if (!cur.empty() && tokenBase(cur.back()) == b) continue;
                    for (int p = 1; p <= 3; ++p) {
                        int tok = makeToken(b, p);
                        cur.push_back(tok);
                        Cube nt = applyTransform(tr, tokenMove(tok));
                        rec(d + 1, nt);
                        cur.pop_back();
                    }
                }
            };
            rec(0, Cube::solved());
        }
        int remEdgeLocal[12];
        std::fill(remEdgeLocal, remEdgeLocal + 12, -1);
        for (int i = 0; i < 7; ++i) remEdgeLocal[PETRUS_REM_EDGES[i]] = i;
        for (auto& [key, mv] : best) {
            PetrusMacro pm;
            pm.moves = mv;
            pm.trans = applyMoves(Cube::solved(), mv);
            for (int j = 0; j < 7; ++j) {
                int gd = PETRUS_REM_EDGES[j];
                pm.eoSrc[j] = remEdgeLocal[pm.trans.ep[gd]];
                pm.eoAdd[j] = pm.trans.eo[gd] & 1;
            }
            bool eoOk = true;
            for (int i = 0; i < 12; ++i)
                if (pm.trans.eo[i]) eoOk = false;
            all.push_back(pm);
            if (eoOk) eoPres.push_back(pm);
        }
        std::fill(eoDist, eoDist + 128, 255);
        int queue[128];
        int head = 0, tail = 0;
        eoDist[0] = 0;
        queue[tail++] = 0;
        while (head < tail) {
            int mask = queue[head++];
            for (const auto& m : all) {
                int nm = 0;
                for (int j = 0; j < 7; ++j)
                    nm |= (((mask >> m.eoSrc[j]) & 1) ^ m.eoAdd[j]) << j;
                if (eoDist[nm] == 255) {
                    eoDist[nm] = static_cast<uint8_t>(eoDist[mask] + 1);
                    queue[tail++] = nm;
                }
            }
        }
    }

    static int nextMask(int mask, const PetrusMacro& m) {
        int nm = 0;
        for (int j = 0; j < 7; ++j)
            nm |= (((mask >> m.eoSrc[j]) & 1) ^ m.eoAdd[j]) << j;
        return nm;
    }
};

PetrusMacroSet& petrusMacros() {
    static PetrusMacroSet ms;
    return ms;
}

// Exact distance table over the remaining Petrus F2L pieces (corners 4,5 and
// edges 5,8,9) using EO-preserving block macros.  All 56,700 states are
// reachable, so F2L completion is guaranteed from any EO-solved Petrus state.
class PetrusF2LTable {
public:
    static constexpr int CORNER_STATES = 270; // P(6,2) * 3^2
    static constexpr int EDGE_STATES = 210;   // P(7,3)
    static constexpr int TOTAL = CORNER_STATES * EDGE_STATES;
    std::vector<uint8_t> dist;
    std::vector<const PetrusMacro*> macros;
    std::vector<std::vector<uint16_t>> cornerNext; // [macro][270]
    std::vector<std::vector<uint16_t>> edgeNext;   // [macro][210]
    std::vector<std::array<int, 6>> cPosNew;
    std::vector<std::array<int, 7>> ePosNew;
    int cornerLocal[8]{};
    int edgeLocal[12]{};

    PetrusF2LTable() {
        auto& ms = petrusMacros();
        int nM = static_cast<int>(ms.eoPres.size());
        macros.reserve(nM);
        for (auto& m : ms.eoPres) macros.push_back(&m);
        std::fill(cornerLocal, cornerLocal + 8, -1);
        std::fill(edgeLocal, edgeLocal + 12, -1);
        for (int i = 0; i < 6; ++i) cornerLocal[PETRUS_REM_CORNERS[i]] = i;
        for (int i = 0; i < 7; ++i) edgeLocal[PETRUS_REM_EDGES[i]] = i;
        cornerNext.assign(nM, std::vector<uint16_t>(CORNER_STATES));
        edgeNext.assign(nM, std::vector<uint16_t>(EDGE_STATES));
        cPosNew.assign(nM, {});
        ePosNew.assign(nM, {});
        for (int k = 0; k < nM; ++k) {
            const Cube& tr = ms.eoPres[k].trans;
            int invcp[8], invep[12];
            for (int q = 0; q < 8; ++q) invcp[tr.cp[q]] = q;
            for (int q = 0; q < 12; ++q) invep[tr.ep[q]] = q;
            int cAdd[6];
            for (int p = 0; p < 6; ++p) {
                int gOld = PETRUS_REM_CORNERS[p];
                int q = invcp[gOld];
                int np = cornerLocal[q];
                cPosNew[k][p] = np;
                cAdd[p] = tr.co[q];
            }
            for (int p = 0; p < 7; ++p) {
                int gOld = PETRUS_REM_EDGES[p];
                int q = invep[gOld];
                ePosNew[k][p] = edgeLocal[q];
            }
            for (int cr = 0; cr < 30; ++cr) {
                int pos[2];
                unrankPositions(cr, 2, 6, pos);
                for (int o4 = 0; o4 < 3; ++o4) {
                    for (int o5 = 0; o5 < 3; ++o5) {
                        int n4 = cPosNew[k][pos[0]];
                        int n5 = cPosNew[k][pos[1]];
                        int no4 = (o4 + cAdd[pos[0]]) % 3;
                        int no5 = (o5 + cAdd[pos[1]]) % 3;
                        int npos[2] = {n4, n5};
                        int nrank = rankPositions(npos, 2, 6);
                        int ncidx = nrank * 9 + no4 * 3 + no5;
                        int cidx = cr * 9 + o4 * 3 + o5;
                        cornerNext[k][cidx] = static_cast<uint16_t>(ncidx);
                    }
                }
            }
            for (int er = 0; er < EDGE_STATES; ++er) {
                int pos[3];
                unrankPositions(er, 3, 7, pos);
                int npos[3] = {ePosNew[k][pos[0]], ePosNew[k][pos[1]], ePosNew[k][pos[2]]};
                edgeNext[k][er] = static_cast<uint16_t>(rankPositions(npos, 3, 7));
            }
        }
        dist.assign(TOTAL, 255);
        // Goal: piece 4 at local pos cornerLocal[4]=4, piece 5 at 5, both
        // oriented; edge 5 at edgeLocal[5]=4, edge 8 at 5, edge 9 at 6.
        const int goalCornerPos[2] = {4, 5};
        const int goalEdgePos[3] = {4, 5, 6};
        int goalC = rankPositions(goalCornerPos, 2, 6) * 9;
        int goalE = rankPositions(goalEdgePos, 3, 7);
        int goal = goalC * EDGE_STATES + goalE;
        std::vector<int> q;
        q.reserve(TOTAL);
        dist[goal] = 0;
        q.push_back(goal);
        for (size_t head = 0; head < q.size(); ++head) {
            int idx = q[head];
            int ci = idx / EDGE_STATES;
            int ei = idx % EDGE_STATES;
            uint8_t nd = static_cast<uint8_t>(dist[idx] + 1);
            for (int k = 0; k < nM; ++k) {
                int ni = cornerNext[k][ci] * EDGE_STATES + edgeNext[k][ei];
                if (dist[ni] == 255) {
                    dist[ni] = nd;
                    q.push_back(ni);
                }
            }
        }
    }

    int encodeCube(const Cube& c, int &ci, int &ei) const {
        int pos[2], co[2];
        int corners[2] = {4, 5};
        for (int j = 0; j < 2; ++j) {
            int p = cornerPosOf(c, corners[j]);
            if (p < 0 || cornerLocal[p] < 0) return -1;
            pos[j] = cornerLocal[p];
            co[j] = c.co[p];
        }
        int edges[3] = {5, 8, 9};
        int epos[3];
        for (int j = 0; j < 3; ++j) {
            int p = edgePosOf(c, edges[j]);
            if (p < 0 || edgeLocal[p] < 0) return -1;
            epos[j] = edgeLocal[p];
        }
        ci = rankPositions(pos, 2, 6) * 9 + co[0] * 3 + co[1];
        ei = rankPositions(epos, 3, 7);
        return 0;
    }

    bool solve(const Cube& start, std::vector<int>& out) const {
        int ci = 0, ei = 0;
        if (encodeCube(start, ci, ei) < 0) return false;
        int idx = ci * EDGE_STATES + ei;
        if (dist[idx] == 255) return false;
        out.clear();
        int guard = 0;
        while (dist[idx] > 0 && ++guard < 200) {
            bool moved = false;
            for (size_t k = 0; k < macros.size(); ++k) {
                int nci = cornerNext[k][ci];
                int nei = edgeNext[k][ei];
                int ni = nci * EDGE_STATES + nei;
                if (dist[ni] != 255 && dist[ni] + 1 == dist[idx]) {
                    const auto& mv = macros[k]->moves;
                    out.insert(out.end(), mv.begin(), mv.end());
                    ci = nci;
                    ei = nei;
                    idx = ni;
                    moved = true;
                    break;
                }
            }
            if (!moved) return false;
        }
        return dist[idx] == 0;
    }
};

PetrusF2LTable& petrusF2LTable() {
    static PetrusF2LTable t;
    return t;
}

} // namespace

// ---------------------------------------------------------------------------
// Public predicates

bool crossSolved(const Cube& c) { return crossOk(c); }
bool eoLineSolved(const Cube& c) {
    if (!allEo(c)) return false;
    return c.ep[5] == 5 && c.ep[7] == 7 && c.eo[5] == 0 && c.eo[7] == 0;
}
bool eoCrossSolved(const Cube& c) { return crossOk(c) && allEo(c); }
bool f2lComplete(const Cube& c) {
    if (!crossSolved(c)) return false;
    for (int i = 4; i < 8; ++i)
        if (c.cp[i] != i || c.co[i] != 0) return false;
    for (int i = 8; i < 12; ++i)
        if (c.ep[i] != i || c.eo[i] != 0) return false;
    return true;
}
bool fbSolved(const Cube& c) {
    for (int i : {5, 6})
        if (c.cp[i] != i || c.co[i] != 0) return false;
    for (int i : {6, 9, 10})
        if (c.ep[i] != i || c.eo[i] != 0) return false;
    return true;
}
bool sbSolved(const Cube& c) {
    for (int i : {4, 7})
        if (c.cp[i] != i || c.co[i] != 0) return false;
    for (int i : {4, 8, 11})
        if (c.ep[i] != i || c.eo[i] != 0) return false;
    return true;
}
bool blocksSolved(const Cube& c) { return fbSolved(c) && sbSolved(c); }

// ---------------------------------------------------------------------------
// Frame distances

int crossFrameDistance(const Cube& c) { return crossTable().distance(c); }
int eoLineFrameDistance(const Cube& c) { return eoLineTable().get(c); }
int fbFrameDistance(const Cube& c) {
    int a = fbCornerTable().distance(c), b = fbEdgeTable().distance(c);
    if (a == 255 || b == 255) return 255;
    return std::max(a, b);
}
int petrusFrameDistance(const Cube& c) {
    int a = petrusCornerTable().distance(c), b = petrusEdgeTable().distance(c);
    if (a == 255 || b == 255) return 255;
    return std::max(a, b);
}

// ---------------------------------------------------------------------------
// Cross / F2L

MethodResult solveCrossStage(const Cube& start) {
    MethodResult res;
    if (crossOk(start)) {
        res.ok = true;
        res.note = "cross already solved";
        return res;
    }
    if (!crossTable().solve(start, res.moves)) {
        res.error = "cross search failed";
        return res;
    }
    Cube after = applyMoves(start, res.moves);
    if (!crossOk(after) || !centersSolved(after)) {
        res.error = "cross verification failed";
        return res;
    }
    res.ok = true;
    res.note = "exact 4-edge cross table";
    return res;
}

namespace {
std::vector<int> extractSlot(int slot) {
    static const char* algs[4] = {"R U R'", "L' U L", "L U L'", "R' U R"};
    std::vector<int> mv;
    parseAlg(algs[slot & 3], mv, nullptr);
    return mv;
}
} // namespace

MethodResult solveF2LStage(const Cube& start, const std::vector<int>& order, bool zzMode) {
    MethodResult res;
    Cube cur = start;
    std::vector<int> allMoves;
    std::string notes;
    if (!centersSolved(cur)) {
        res.error = "F2L requires solved centres";
        return res;
    }
    if (zzMode) {
        if (!allEo(cur)) {
            res.error = "ZZ F2L requires all edges oriented";
            return res;
        }
        if (!eoLineSolved(cur) && !crossOk(cur)) {
            res.error = "ZZ F2L requires EOLine or EOCross";
            return res;
        }
        // EOLine leaves DR/DL cross edges; place them with EO-preserving
        // U/R/L moves if EOCross has not been solved explicitly.
        if (!crossOk(cur)) {
            std::vector<int> zzCross;
            if (!zzCrossEdgeTable().solve(cur, zzCross)) {
                res.error = "ZZ F2L could not place DR/DL cross edges";
                return res;
            }
            cur = applyMoves(cur, zzCross);
            allMoves.insert(allMoves.end(), zzCross.begin(), zzCross.end());
            notes += "ZZ cross edges; ";
        }
    } else if (!crossOk(cur)) {
        res.error = "F2L requires solved cross";
        return res;
    }
    if (!crossOk(cur)) {
        res.error = "F2L cross precondition failed";
        return res;
    }
    for (int slot : order) {
        if (slot < 0 || slot > 3) {
            res.error = "bad F2L slot";
            return res;
        }
        int cid = 4 + slot, eid = 8 + slot;
        int guard = 0;
        while (++guard < 8) {
            int cpos = cornerPosOf(cur, cid);
            int epos = edgePosOf(cur, eid);
            int wrongSlot = -1;
            if (cpos >= 4 && cpos != cid) wrongSlot = cpos - 4;
            else if (epos >= 8 && epos != eid) wrongSlot = epos - 8;
            if (wrongSlot < 0) break;
            auto ex = extractSlot(wrongSlot);
            cur = applyMoves(cur, ex);
            allMoves.insert(allMoves.end(), ex.begin(), ex.end());
            if (!zzMode) notes += "extract" + std::to_string(wrongSlot + 1) + "; ";
        }
        AlgMatch m = zzMode ? lookupZZF2L(cur, slot) : lookupF2LPairSlot(cur, slot);
        if (!m.found) {
            res.error = std::string(zzMode ? "ZZ " : "") + "F2L lookup missed for slot " + std::to_string(slot);
            return res;
        }
        if (!m.skipped && m.moves.empty()) {
            res.error = "F2L empty algorithm";
            return res;
        }
        cur = applyMoves(cur, m.moves);
        allMoves.insert(allMoves.end(), m.moves.begin(), m.moves.end());
        if (!m.caseName.empty()) notes += m.caseName + "; ";
        // Verify the just-solved slot and cross; previous slots are preserved
        // by the slot-local algorithms and will be checked at the end.
        if (cur.cp[cid] != cid || cur.co[cid] != 0 || cur.ep[eid] != eid || cur.eo[eid] != 0 ||
            !crossOk(cur) || !centersSolved(cur)) {
            res.error = "F2L slot verification failed for slot " + std::to_string(slot);
            return res;
        }
    }
    for (int slot : order) {
        int cid = 4 + slot, eid = 8 + slot;
        if (cur.cp[cid] != cid || cur.co[cid] != 0 || cur.ep[eid] != eid || cur.eo[eid] != 0) {
            res.error = "F2L final verification failed";
            return res;
        }
    }
    if (!crossOk(cur) || !centersSolved(cur) || (zzMode && !allEo(cur))) {
        res.error = "F2L final verification failed";
        return res;
    }
    res.ok = true;
    res.moves = allMoves;
    res.note = notes;
    if (!res.note.empty() && res.note.size() >= 2) res.note.resize(res.note.size() - 2);
    return res;
}

// ---------------------------------------------------------------------------
// Roux

MethodResult solveFBStage(const Cube& start) {
    MethodResult res;
    if (fbSolved(start)) {
        res.ok = true;
        res.note = "FB already solved";
        return res;
    }
    IdaContext ctx;
    std::function<bool(const Cube&)> goal = [](const Cube& c) { return fbSolved(c); };
    ctx.goal = &goal;
    ctx.proj = {&fbCornerTable(), &fbEdgeTable()};
    ctx.moves = allFaceTokens();
    ctx.nodeLimit = 4000000;
    ctx.maxDepth = 20;
    if (!runIda(ctx, start)) {
        res.error = ctx.limitHit ? "FB search hit node limit" : "FB search failed";
        res.nodes = ctx.nodes;
        return res;
    }
    res.moves = ctx.path;
    Cube after = applyMoves(start, res.moves);
    if (!fbSolved(after) || !centersSolved(after)) {
        res.error = "FB verification failed";
        return res;
    }
    res.ok = true;
    res.nodes = ctx.nodes;
    res.note = "projected corner/edge IDA*";
    return res;
}

MethodResult solveSBStage(const Cube& start) {
    MethodResult res;
    if (!fbSolved(start) || !centersSolved(start)) {
        res.error = "SB requires solved FB";
        return res;
    }
    if (sbSolved(start) && fbSolved(start)) {
        res.ok = true;
        res.note = "SB already solved";
        return res;
    }
    IdaContext ctx;
    std::function<bool(const Cube&)> goal = [](const Cube& c) { return fbSolved(c) && sbSolved(c); };
    ctx.goal = &goal;
    ctx.proj = {&sbCornerTable(), &sbEdgeTable()};
    ctx.moves = tokensForBases({0, 1, 10});
    ctx.nodeLimit = 4000000;
    ctx.maxDepth = 24;
    if (!runIda(ctx, start)) {
        res.error = ctx.limitHit ? "SB search hit node limit" : "SB search failed";
        res.nodes = ctx.nodes;
        return res;
    }
    res.moves = ctx.path;
    Cube after = applyMoves(start, res.moves);
    if (!fbSolved(after) || !sbSolved(after)) {
        res.error = "SB verification failed";
        return res;
    }
    res.ok = true;
    res.nodes = ctx.nodes;
    res.note = "<U,R,r> projected search";
    return res;
}

MethodResult solveCMLLStage(const Cube& start) {
    MethodResult res;
    if (!blocksSolved(start)) {
        res.error = "CMLL requires solved Roux blocks";
        return res;
    }
    AlgMatch m = lookupCMLL(start);
    if (!m.found) {
        res.error = "CMLL lookup missed";
        return res;
    }
    Cube after = applyMoves(start, m.moves);
    if (!allCornersSolved(after) || !fbSolved(after) || !sbSolved(after)) {
        res.error = "CMLL verification failed";
        return res;
    }
    res.ok = true;
    res.moves = m.moves;
    res.note = m.caseName.empty() ? "CMLL" : ("CMLL " + m.caseName);
    return res;
}

bool lseStageGoal(const Cube& c, const std::string& variant) {
    if (variant == "eo") {
        if (!allCornersSolved(c)) return false;
        for (int pos : {0, 1, 2, 3, 5, 7})
            if (c.eo[pos] != 0) return false;
        return true;
    }
    if (variant == "ulur") {
        if (!allCornersSolved(c)) return false;
        for (int pos : {0, 1, 2, 3, 5, 7})
            if (c.eo[pos] != 0) return false;
        // UR piece 0 at UR position 0, UL piece 2 at UL position 2.
        return c.ep[0] == 0 && c.ep[2] == 2;
    }
    return c.isSolved();
}

MethodResult solveLSEStage(const Cube& start, const std::string& variant) {
    MethodResult res;
    if (!allCornersSolved(start)) {
        res.error = "LSE requires solved corners";
        return res;
    }
    int which = (variant == "eo") ? 1 : ((variant == "ulur" || variant == "eolr") ? 2 : 0);
    if (!lseTables().solve(start, which, res.moves)) {
        res.error = "LSE search failed";
        return res;
    }
    Cube after = applyMoves(start, res.moves);
    bool goalOk = (which == 0) ? after.isSolved() : lseStageGoal(after, which == 1 ? "eo" : "ulur");
    if (!goalOk) {
        res.error = "LSE verification failed";
        return res;
    }
    res.ok = true;
    res.note = which == 0 ? "exact <M,U> LSE table" : (which == 1 ? "4a EO" : "4b UL/UR (EOLR goal)");
    return res;
}

// ---------------------------------------------------------------------------
// ZZ

MethodResult solveEOLineStage(const Cube& start) {
    MethodResult res;
    if (eoLineSolved(start)) {
        res.ok = true;
        res.note = "EOLine already solved";
        return res;
    }
    if (!eoLineTable().solve(start, res.moves)) {
        res.error = "EOLine search failed";
        return res;
    }
    Cube after = applyMoves(start, res.moves);
    if (!eoLineSolved(after) || !centersSolved(after)) {
        res.error = "EOLine verification failed";
        return res;
    }
    res.ok = true;
    res.note = "exact EO + DF/DB line table";
    return res;
}

MethodResult solveEOCrossStage(const Cube& start) {
    MethodResult res;
    Cube cur = start;
    std::vector<int> allMoves;
    if (!eoLineSolved(cur)) {
        MethodResult e = solveEOLineStage(cur);
        if (!e.ok) return e;
        cur = applyMoves(cur, e.moves);
        allMoves.insert(allMoves.end(), e.moves.begin(), e.moves.end());
    }
    if (!eoCrossSolved(cur)) {
        std::vector<int> extra;
        if (!zzCrossEdgeTable().solve(cur, extra)) {
            res.error = "EOCross cross-edge search failed";
            return res;
        }
        cur = applyMoves(cur, extra);
        allMoves.insert(allMoves.end(), extra.begin(), extra.end());
    }
    if (!eoCrossSolved(cur) || !centersSolved(cur)) {
        res.error = "EOCross verification failed";
        return res;
    }
    res.ok = true;
    res.moves = allMoves;
    res.note = "EOLine table + U/R/L cross-edge table";
    return res;
}

// ---------------------------------------------------------------------------
// Petrus

MethodResult solvePetrusBlock222(const Cube& start) {
    MethodResult res;
    std::function<bool(const Cube&)> solved = [](const Cube& c) {
        for (int i : {7})
            if (c.cp[i] != i || c.co[i] != 0) return false;
        for (int i : {4, 7, 11})
            if (c.ep[i] != i || c.eo[i] != 0) return false;
        return true;
    };
    if (solved(start)) { res.ok = true; res.note = "2x2x2 already solved"; return res; }
    IdaContext ctx;
    ctx.goal = &solved;
    ctx.proj = {&petrusCornerTable(), &petrusEdgeTable()};
    ctx.moves = allFaceTokens();
    ctx.nodeLimit = 4000000;
    ctx.maxDepth = 20;
    if (!runIda(ctx, start)) {
        res.error = "Petrus 2x2x2 search failed";
        res.nodes = ctx.nodes;
        return res;
    }
    res.moves = ctx.path;
    Cube after = applyMoves(start, res.moves);
    if (!solved(after) || !centersSolved(after)) {
        res.error = "Petrus 2x2x2 verification failed";
        return res;
    }
    res.ok = true;
    res.nodes = ctx.nodes;
    res.note = "projected 1-corner/3-edge IDA*";
    return res;
}

MethodResult solvePetrusBlock223(const Cube& start) {
    MethodResult res;
    auto fully = [](const Cube& c) {
        if (!(c.cp[7] == 7 && c.co[7] == 0)) return false;
        for (int i : {4, 7, 11}) if (c.ep[i] != i || c.eo[i] != 0) return false;
        return true;
    };
    std::function<bool(const Cube&)> newSolved = [](const Cube& c) {
        if (c.cp[6] != 6 || c.co[6] != 0) return false;
        for (int i : {6, 10}) if (c.ep[i] != i || c.eo[i] != 0) return false;
        return true;
    };
    if (!fully(start)) {
        res.error = "Petrus 2x2x3 requires solved 2x2x2 block";
        return res;
    }
    if (newSolved(start)) { res.ok = true; res.note = "2x2x3 already solved"; return res; }
    IdaContext ctx;
    ctx.goal = &newSolved;
    ctx.proj = {&petrus2CornerTable(), &petrus2EdgeTable()};
    ctx.moves = tokensForBases({0, 2, 4});
    ctx.nodeLimit = 4000000;
    ctx.maxDepth = 24;
    if (!runIda(ctx, start)) {
        res.error = "Petrus 2x2x3 search failed";
        res.nodes = ctx.nodes;
        return res;
    }
    res.moves = ctx.path;
    Cube after = applyMoves(start, res.moves);
    if (!newSolved(after) || !fully(after)) {
        res.error = "Petrus 2x2x3 verification failed";
        return res;
    }
    res.ok = true;
    res.nodes = ctx.nodes;
    res.note = "<U,F,L> projected search";
    return res;
}

MethodResult solvePetrusEO(const Cube& start) {
    MethodResult res;
    if (!petrusBlockFixed(start)) {
        res.error = "Petrus EO requires solved 2x2x3 block";
        return res;
    }
    if (allEo(start)) {
        res.ok = true;
        res.note = "EO already solved";
        return res;
    }
    auto& ms = petrusMacros();
    int mask = 0;
    for (int j = 0; j < 7; ++j)
        mask |= (start.eo[PETRUS_REM_EDGES[j]] & 1) << j;
    if (ms.eoDist[mask] == 255) {
        res.error = "Petrus EO orientation state unreachable";
        return res;
    }
    std::vector<int> out;
    int guard = 0;
    while (ms.eoDist[mask] > 0 && ++guard < 100) {
        int best = -1;
        size_t bestLen = 0;
        for (size_t k = 0; k < ms.all.size(); ++k) {
            int nm = PetrusMacroSet::nextMask(mask, ms.all[k]);
            if (ms.eoDist[nm] + 1 != ms.eoDist[mask]) continue;
            if (best < 0 || ms.all[k].moves.size() < bestLen) {
                best = static_cast<int>(k);
                bestLen = ms.all[k].moves.size();
            }
        }
        if (best < 0) {
            res.error = "Petrus EO macro descent failed";
            return res;
        }
        const auto& mv = ms.all[best].moves;
        out.insert(out.end(), mv.begin(), mv.end());
        mask = PetrusMacroSet::nextMask(mask, ms.all[best]);
    }
    Cube after = applyMoves(start, out);
    if (!allEo(after) || !petrusBlockFixed(after) || !centersSolved(after)) {
        res.error = "Petrus EO verification failed";
        return res;
    }
    res.ok = true;
    res.moves = std::move(out);
    res.note = "block-preserving EO macro table";
    return res;
}

MethodResult solvePetrusCrossEdge(const Cube& start) {
    MethodResult res;
    if (!petrusBlockFixed(start)) {
        res.error = "Petrus cross-edge stage requires solved 2x2x3 block";
        return res;
    }
    if (!allEo(start)) {
        res.error = "Petrus cross-edge stage requires oriented edges";
        return res;
    }
    if (edgePosOf(start, 5) == 5) {
        res.ok = true;
        res.note = "DF cross edge already solved";
        return res;
    }
    const auto& ms = petrusMacros();
    // Which edge positions are present in the remaining (non-block) pieces.
    int posOfPiece5 = edgePosOf(start, 5);
    if (posOfPiece5 < 0) {
        res.error = "Petrus cross-edge stage internal error";
        return res;
    }
    // Build transitions on the position of edge piece 5 using EO-preserving
    // block macros. Each macro is a physical move sequence; nextPos[k][p] is
    // where a piece currently at p ends up after applying macro k.
    std::vector<std::array<int, 12>> nextPos(ms.eoPres.size());
    for (size_t k = 0; k < ms.eoPres.size(); ++k) {
        Cube tr = applyMoves(Cube::solved(), ms.eoPres[k].moves);
        for (int p = 0; p < 12; ++p) nextPos[k][p] = -1;
        for (int q = 0; q < 12; ++q) {
            int piece = tr.ep[q];
            if (piece >= 0 && piece < 12) nextPos[k][piece] = q;
        }
    }
    // Reverse BFS from goal position 5 so distance is in macro applications.
    std::array<int, 12> dist;
    dist.fill(-1);
    dist[5] = 0;
    std::vector<int> q{5};
    for (size_t head = 0; head < q.size(); ++head) {
        int cur = q[head];
        for (size_t k = 0; k < ms.eoPres.size(); ++k) {
            // forward: p -> nextPos[k][p] == cur
            for (int p = 0; p < 12; ++p) {
                if (nextPos[k][p] != cur || dist[p] >= 0) continue;
                dist[p] = dist[cur] + 1;
                q.push_back(p);
            }
        }
    }
    if (dist[posOfPiece5] < 0) {
        res.error = "Petrus cross-edge stage could not place DF edge";
        return res;
    }
    std::vector<int> out;
    int pos = posOfPiece5;
    int guard = 0;
    while (pos != 5 && ++guard < 32) {
        bool moved = false;
        for (size_t k = 0; k < ms.eoPres.size(); ++k) {
            int np = nextPos[k][pos];
            if (np >= 0 && dist[np] >= 0 && dist[np] + 1 == dist[pos]) {
                const auto& mv = ms.eoPres[k].moves;
                out.insert(out.end(), mv.begin(), mv.end());
                pos = np;
                moved = true;
                break;
            }
        }
        if (!moved) {
            res.error = "Petrus cross-edge stage descent failed";
            return res;
        }
    }
    Cube after = applyMoves(start, out);
    if (edgePosOf(after, 5) != 5 || !petrusBlockFixed(after) || !allEo(after) ||
        !centersSolved(after)) {
        res.error = "Petrus cross-edge stage verification failed";
        return res;
    }
    res.ok = true;
    res.moves = std::move(out);
    res.note = "EO-preserving macro table placed DF cross edge";
    return res;
}

MethodResult solvePetrusF2L(const Cube& start) {
    MethodResult res;
    auto goal = [](const Cube& c) {
        for (int i : {4, 5}) if (c.cp[i] != i || c.co[i] != 0) return false;
        for (int i : {5, 8, 9}) if (c.ep[i] != i || c.eo[i] != 0) return false;
        if (!allEo(c)) return false;
        return true;
    };
    if (!petrusBlockFixed(start) || !allEo(start)) {
        res.error = "Petrus F2L requires solved 2x2x3 block and EO";
        return res;
    }
    if (goal(start)) {
        res.ok = true;
        res.note = "F2L already solved";
        return res;
    }
    std::vector<int> out;
    if (!petrusF2LTable().solve(start, out)) {
        res.error = "Petrus F2L exact table descent failed";
        return res;
    }
    Cube after = applyMoves(start, out);
    if (!goal(after) || !petrusBlockFixed(after) || !centersSolved(after)) {
        res.error = "Petrus F2L verification failed";
        return res;
    }
    res.ok = true;
    res.moves = std::move(out);
    res.note = "exact EO-preserving block-macro F2L table";
    return res;
}

// ---------------------------------------------------------------------------
// Multi-solution candidate enumeration for early branching stages

std::vector<MethodResult> enumerateStageCandidates(BranchStage stage, const Cube& start,
                                                   int maxCandidates) {
    if (maxCandidates < 1) maxCandidates = 1;
    std::function<bool(const Cube&)> goal;
    std::function<MethodResult(const Cube&)> solveOne;
    std::vector<int> prefixes;
    bool expensive = false;
    switch (stage) {
    case BranchStage::Cross:
        goal = [](const Cube& c) { return centersSolved(c) && crossSolved(c); };
        solveOne = [](const Cube& c) { return solveCrossStage(c); };
        prefixes = tokensForBases({0, 1, 2, 3, 4, 5});
        break;
    case BranchStage::FB:
        goal = [](const Cube& c) { return centersSolved(c) && fbSolved(c); };
        solveOne = [](const Cube& c) { return solveFBStage(c); };
        prefixes = {makeToken(1, 1), makeToken(1, 3), makeToken(2, 1), makeToken(2, 3),
                    makeToken(3, 1), makeToken(3, 3), makeToken(4, 1), makeToken(4, 3),
                    makeToken(5, 1), makeToken(5, 3), makeToken(0, 1), makeToken(1, 2),
                    makeToken(2, 2), makeToken(4, 2)};
        expensive = true;
        break;
    case BranchStage::EOLine:
        goal = [](const Cube& c) { return centersSolved(c) && eoLineSolved(c); };
        solveOne = [](const Cube& c) { return solveEOLineStage(c); };
        prefixes = tokensForBases({0, 1, 2, 3, 4, 5});
        break;
    case BranchStage::EOCross:
        goal = [](const Cube& c) { return centersSolved(c) && eoCrossSolved(c); };
        solveOne = [](const Cube& c) { return solveEOCrossStage(c); };
        prefixes = tokensForBases({0, 1, 2, 3, 4, 5});
        break;
    case BranchStage::Petrus222:
        goal = [](const Cube& c) {
            if (!centersSolved(c)) return false;
            if (c.cp[7] != 7 || c.co[7] != 0) return false;
            for (int i : {4, 7, 11})
                if (c.ep[i] != i || c.eo[i] != 0) return false;
            return true;
        };
        solveOne = [](const Cube& c) { return solvePetrusBlock222(c); };
        prefixes = {makeToken(1, 1), makeToken(1, 3), makeToken(2, 1), makeToken(2, 3),
                    makeToken(3, 1), makeToken(3, 3), makeToken(5, 1), makeToken(5, 3),
                    makeToken(4, 1), makeToken(1, 2), makeToken(2, 2), makeToken(3, 2)};
        expensive = true;
        break;
    }

    std::vector<MethodResult> gathered;
    std::vector<std::string> seen;
    auto addCandidate = [&](const std::vector<int>& rawMoves, const std::string& note,
                            uint64_t nodes) {
        std::vector<int> moves = simplifyAlg(rawMoves);
        for (int t : moves) {
            if (t < 0 || t >= FACE_TOKENS) return; // physical face moves only
        }
        Cube after = applyMoves(start, moves);
        if (!goal(after)) return;
        std::string key = formatAlg(moves);
        for (const std::string& k : seen)
            if (k == key) return;
        seen.push_back(key);
        MethodResult c;
        c.ok = true;
        c.moves = std::move(moves);
        c.note = note;
        c.nodes = nodes;
        gathered.push_back(std::move(c));
    };

    MethodResult primary = solveOne(start);
    std::string primaryKey;
    if (primary.ok) {
        primary.moves = simplifyAlg(primary.moves);
        Cube after = applyMoves(start, primary.moves);
        if (goal(after)) {
            primaryKey = formatAlg(primary.moves);
            seen.push_back(primaryKey);
            gathered.push_back(primary);
        }
    }

    size_t attempts = prefixes.size();
    if (expensive) attempts = std::min<size_t>(prefixes.size(), std::max(4, maxCandidates + 1));
    for (size_t pi = 0; pi < attempts; ++pi) {
        int tok = prefixes[pi];
        std::vector<int> one{tok};
        Cube altered = applyMoves(start, one);
        MethodResult r = solveOne(altered);
        if (!r.ok) continue;
        std::vector<int> cand;
        cand.reserve(1 + r.moves.size());
        cand.push_back(tok);
        cand.insert(cand.end(), r.moves.begin(), r.moves.end());
        std::string note = "search alternative (intro " + formatAlg(one) + ")";
        addCandidate(cand, note, r.nodes);
    }

    if (gathered.empty()) return {};
    std::vector<MethodResult> selected;
    selected.push_back(gathered.front());
    if (maxCandidates <= 1) return selected;

    std::vector<MethodResult> altOptimal, altLonger;
    for (size_t i = 1; i < gathered.size(); ++i) {
        if (gathered[i].moves.size() < gathered.front().moves.size() ||
            gathered[i].moves.size() == gathered.front().moves.size())
            altOptimal.push_back(gathered[i]);
        else
            altLonger.push_back(gathered[i]);
    }
    auto byLength = [](const MethodResult& a, const MethodResult& b) {
        if (a.moves.size() != b.moves.size()) return a.moves.size() < b.moves.size();
        return formatAlg(a.moves) < formatAlg(b.moves);
    };
    std::sort(altOptimal.begin(), altOptimal.end(), byLength);
    std::sort(altLonger.begin(), altLonger.end(), byLength);

    size_t slots = static_cast<size_t>(maxCandidates - 1);
    size_t reserveLong = altLonger.empty() ? 0 : std::min<size_t>(
        altLonger.size(), std::max<size_t>(1, static_cast<size_t>(maxCandidates) / 4));
    if (reserveLong > slots) reserveLong = slots;
    size_t takeOptimal = std::min(altOptimal.size(), slots - reserveLong);
    for (size_t i = 0; i < takeOptimal; ++i) selected.push_back(std::move(altOptimal[i]));
    for (size_t i = 0; i < reserveLong && selected.size() < static_cast<size_t>(maxCandidates); ++i)
        selected.push_back(std::move(altLonger[i]));
    for (size_t i = takeOptimal; i < altOptimal.size() &&
                                    selected.size() < static_cast<size_t>(maxCandidates);
         ++i)
        selected.push_back(std::move(altOptimal[i]));
    for (size_t i = reserveLong; i < altLonger.size() &&
                                   selected.size() < static_cast<size_t>(maxCandidates);
         ++i)
        selected.push_back(std::move(altLonger[i]));
    return selected;
}

// ---------------------------------------------------------------------------
// Orientation helpers for frame selection

int rotationOrientationX2() {
    static int o = nextOrientation(0, makeToken(ROTATION_BASE + 0, 2));
    return o;
}
int rotationOrientationY2() {
    static int o = nextOrientation(0, makeToken(ROTATION_BASE + 1, 2));
    return o;
}

} // namespace cube
