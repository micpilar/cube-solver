#include "cube/nxn_model.hpp"

#include "cube/cube.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <map>
#include <memory>
#include <numeric>
#include <stdexcept>

namespace cube::nxn {
namespace {

int faceOfSticker(int facelet, int N) { return facelet / (N * N); }

int edgeIndexFromFaces(int a, int b) {
    for (int e = 0; e < 12; ++e) {
        int p0 = edgeFacelet[e][0] / 9;
        int p1 = edgeFacelet[e][1] / 9;
        if ((p0 == a && p1 == b) || (p0 == b && p1 == a)) return e;
    }
    return -1;
}

int cornerFaceletIndex(int legacy, int N) {
    int face = legacy / 9;
    int rem = legacy % 9;
    int r = rem / 3, c = rem % 3;
    int rr = (r == 0) ? 0 : (N - 1);
    int cc = (c == 0) ? 0 : (N - 1);
    return face * N * N + rr * N + cc;
}

int edgeMidFaceletIndex(int legacy, int N) {
    int face = legacy / 9;
    int rem = legacy % 9;
    int r = rem / 3, c = rem % 3;
    int mid = (N - 1) / 2;
    int rr = (r == 1) ? mid : ((r == 0) ? 0 : (N - 1));
    int cc = (c == 1) ? mid : ((c == 0) ? 0 : (N - 1));
    return face * N * N + rr * N + cc;
}

Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
int dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

struct UnionFind {
    std::vector<int> p;
    explicit UnionFind(int n) : p(static_cast<size_t>(n)) {
        std::iota(p.begin(), p.end(), 0);
    }
    int find(int x) {
        while (p[static_cast<size_t>(x)] != x) {
            p[static_cast<size_t>(x)] = p[static_cast<size_t>(p[static_cast<size_t>(x)])];
            x = p[static_cast<size_t>(x)];
        }
        return x;
    }
    void unite(int a, int b) {
        a = find(a);
        b = find(b);
        if (a != b) p[static_cast<size_t>(a)] = b;
    }
};

int parityOfLocalPerm(const std::vector<int>& p) { return permParity(p); }

Model buildModel(int N) {
    if (!validateSize(static_cast<uint64_t>(N), nullptr))
        throw std::invalid_argument("invalid cube size for model");
    Model m;
    m.N = N;
    const Geometry& g = geometry(N);
    m.facelets = g.facelets;
    int n2 = N * N;

    for (int i = 0; i < 8; ++i)
        for (int t = 0; t < 3; ++t)
            m.cornerSticker[static_cast<size_t>(i)][static_cast<size_t>(t)] =
                cornerFaceletIndex(cornerFacelet[i][t], N);

    std::map<Vec3, std::vector<int>> byPos;
    for (int fi = 0; fi < g.facelets; ++fi)
        byPos[g.stickers[static_cast<size_t>(fi)].pos].push_back(fi);

    std::array<std::vector<int>, 12> mappedEdge;
    if (N % 2 == 1) {
        for (int e = 0; e < 12; ++e) {
            mappedEdge[static_cast<size_t>(e)] = {
                edgeMidFaceletIndex(edgeFacelet[e][0], N),
                edgeMidFaceletIndex(edgeFacelet[e][1], N)};
        }
    }

    // ------------------------------------------------------------------
    // Edge/wing slots
    // ------------------------------------------------------------------
    m.wingStickerToSlot.assign(static_cast<size_t>(g.facelets), -1);
    for (const auto& kv : byPos) {
        const Vec3& pos = kv.first;
        const auto& idxs = kv.second;
        if (idxs.size() != 2) continue;
        WingSlot ws;
        int axis = -1, q = 0;
        for (int ax = 0; ax < 3; ++ax) {
            int c = ax == 0 ? pos.x : (ax == 1 ? pos.y : pos.z);
            if (std::abs(c) != N - 1) {
                axis = ax;
                q = c;
                break;
            }
        }
        ws.axis = axis;
        ws.q = q;
        bool midge = (q == 0);
        ws.midge = midge;
        if (midge) {
            int foundE = -1;
            bool order0 = false;
            for (int e = 0; e < 12; ++e) {
                int a = mappedEdge[static_cast<size_t>(e)][0];
                int b = mappedEdge[static_cast<size_t>(e)][1];
                if ((idxs[0] == a && idxs[1] == b)) {
                    foundE = e;
                    order0 = true;
                    break;
                }
                if ((idxs[0] == b && idxs[1] == a)) {
                    foundE = e;
                    order0 = false;
                    break;
                }
            }
            if (foundE < 0)
                throw std::runtime_error("NxN model: midge slot did not match legacy edge map");
            ws.legacyEdge = foundE;
            ws.edgeLoc = foundE;
            if (order0) {
                ws.sticker[0] = mappedEdge[static_cast<size_t>(foundE)][0];
                ws.sticker[1] = mappedEdge[static_cast<size_t>(foundE)][1];
            } else {
                // Legacy edge facelet order always defines the canonical order;
                // the slot stickers are the same two facelets so just use them.
                ws.sticker[0] = mappedEdge[static_cast<size_t>(foundE)][0];
                ws.sticker[1] = mappedEdge[static_cast<size_t>(foundE)][1];
            }
        } else {
            int s0 = idxs[0], s1 = idxs[1];
            const Vec3& n0 = g.stickers[static_cast<size_t>(s0)].normal;
            const Vec3& n1 = g.stickers[static_cast<size_t>(s1)].normal;
            Vec3 T{0, 0, 0};
            if (axis == 0) T.x = q;
            else if (axis == 1) T.y = q;
            else T.z = q;
            if (dot(cross(n0, n1), T) > 0) {
                ws.sticker[0] = s0;
                ws.sticker[1] = s1;
            } else {
                ws.sticker[0] = s1;
                ws.sticker[1] = s0;
            }
            int f0 = faceOfSticker(ws.sticker[0], N);
            int f1 = faceOfSticker(ws.sticker[1], N);
            ws.edgeLoc = edgeIndexFromFaces(f0, f1);
        }
        ws.faceColor[0] = faceOfSticker(ws.sticker[0], N);
        ws.faceColor[1] = faceOfSticker(ws.sticker[1], N);
        int gi = static_cast<int>(m.wingSlots.size());
        m.wingSlots.push_back(ws);
        m.wingStickerToSlot[static_cast<size_t>(ws.sticker[0])] = gi;
        m.wingStickerToSlot[static_cast<size_t>(ws.sticker[1])] = gi;
    }

    // ------------------------------------------------------------------
    // Centre slots
    // ------------------------------------------------------------------
    m.centerStickerToSlot.assign(static_cast<size_t>(g.facelets), -1);
    for (const auto& kv : byPos) {
        const auto& idxs = kv.second;
        if (idxs.size() != 1) continue;
        CenterSlot cs;
        cs.sticker = idxs[0];
        cs.faceColor = faceOfSticker(cs.sticker, N);
        int gi = static_cast<int>(m.centerSlots.size());
        m.centerSlots.push_back(cs);
        m.centerStickerToSlot[static_cast<size_t>(cs.sticker)] = gi;
    }

    // ------------------------------------------------------------------
    // Generators
    // ------------------------------------------------------------------
    const int genFaces[3] = {1, 0, 2}; // R (x), U (y), F (z)
    for (int ax = 0; ax < 3; ++ax) {
        for (int depth = 1; depth <= N; ++depth) {
            for (int power = 1; power <= 3; ++power) {
                Move mv;
                mv.kind = Move::Kind::Layer;
                mv.face = static_cast<uint8_t>(genFaces[ax]);
                mv.depth = static_cast<uint32_t>(depth);
                mv.width = 1;
                mv.power = static_cast<uint8_t>(power);
                m.generators.push_back(mv);
            }
        }
    }
    const int G = static_cast<int>(m.generators.size());
    m.wingGenPerm.assign(static_cast<size_t>(G), {});
    m.centerGenPerm.assign(static_cast<size_t>(G), {});
    m.cornerGenPerm.assign(static_cast<size_t>(G), {});

    int nWing = static_cast<int>(m.wingSlots.size());
    int nCenter = static_cast<int>(m.centerSlots.size());

    // Corner sticker -> corner slot map.
    std::array<int, 3> cornerStickerSlot; // not needed; build per facelet array
    std::vector<int> cornerFaceletSlot(static_cast<size_t>(g.facelets), -1);
    for (int i = 0; i < 8; ++i)
        for (int t = 0; t < 3; ++t)
            cornerFaceletSlot[static_cast<size_t>(
                m.cornerSticker[static_cast<size_t>(i)][static_cast<size_t>(t)])] = i;
    (void)cornerStickerSlot;

    for (int gi = 0; gi < G; ++gi) {
        const auto& fp = g.movePerm(m.generators[static_cast<size_t>(gi)]);
        // corners
        for (int i = 0; i < 8; ++i) {
            int oldSlot = -1;
            for (int t = 0; t < 3; ++t) {
                int src = static_cast<int>(
                    fp[static_cast<size_t>(m.cornerSticker[static_cast<size_t>(i)][static_cast<size_t>(t)])]);
                int os = cornerFaceletSlot[static_cast<size_t>(src)];
                if (t == 0) oldSlot = os;
                else if (oldSlot != os)
                    throw std::runtime_error("NxN model: corner sticker transport split");
            }
            m.cornerGenPerm[static_cast<size_t>(gi)][static_cast<size_t>(i)] = oldSlot;
        }
        // wings
        m.wingGenPerm[static_cast<size_t>(gi)].resize(static_cast<size_t>(nWing));
        for (int i = 0; i < nWing; ++i) {
            const WingSlot& ws = m.wingSlots[static_cast<size_t>(i)];
            int src0 = static_cast<int>(fp[static_cast<size_t>(ws.sticker[0])]);
            int src1 = static_cast<int>(fp[static_cast<size_t>(ws.sticker[1])]);
            int o0 = m.wingStickerToSlot[static_cast<size_t>(src0)];
            int o1 = m.wingStickerToSlot[static_cast<size_t>(src1)];
            if (o0 != o1 || o0 < 0)
                throw std::runtime_error("NxN model: wing sticker transport split");
            if (!ws.midge) {
                const WingSlot& old = m.wingSlots[static_cast<size_t>(o0)];
                if (old.sticker[0] != src0)
                    throw std::runtime_error("NxN model: wing canonical order is not invariant");
            }
            m.wingGenPerm[static_cast<size_t>(gi)][static_cast<size_t>(i)] = o0;
        }
        // centres
        m.centerGenPerm[static_cast<size_t>(gi)].resize(static_cast<size_t>(nCenter));
        for (int i = 0; i < nCenter; ++i) {
            int src = static_cast<int>(
                fp[static_cast<size_t>(m.centerSlots[static_cast<size_t>(i)].sticker)]);
            int os = m.centerStickerToSlot[static_cast<size_t>(src)];
            if (os < 0)
                throw std::runtime_error("NxN model: centre sticker transport split");
            m.centerGenPerm[static_cast<size_t>(gi)][static_cast<size_t>(i)] = os;
        }
    }

    // ------------------------------------------------------------------
    // Orbits
    // ------------------------------------------------------------------
    {
        UnionFind uf(nWing);
        for (int gi = 0; gi < G; ++gi) {
            for (int i = 0; i < nWing; ++i)
                uf.unite(i, m.wingGenPerm[static_cast<size_t>(gi)][static_cast<size_t>(i)]);
        }
        std::map<int, std::vector<int>> groups;
        for (int i = 0; i < nWing; ++i) groups[uf.find(i)].push_back(i);
        // Deterministic order: sort orbits by minimum member, non-midge first
        // is not required; keep min-member order.
        for (auto& kv : groups) {
            WingOrbit wo;
            wo.slots = kv.second;
            wo.midge = m.wingSlots[static_cast<size_t>(wo.slots[0])].midge;
            m.wingOrbits.push_back(wo);
        }
        std::sort(m.wingOrbits.begin(), m.wingOrbits.end(),
                  [](const WingOrbit& a, const WingOrbit& b) {
                      return a.slots.front() < b.slots.front();
                  });
        for (size_t oi = 0; oi < m.wingOrbits.size(); ++oi) {
            const auto& slots = m.wingOrbits[oi].slots;
            for (size_t k = 0; k < slots.size(); ++k) {
                WingSlot& ws = m.wingSlots[static_cast<size_t>(slots[k])];
                ws.orbit = static_cast<int>(oi);
                ws.orbitPos = static_cast<int>(k);
            }
        }
    }
    {
        UnionFind uf(nCenter);
        for (int gi = 0; gi < G; ++gi) {
            for (int i = 0; i < nCenter; ++i)
                uf.unite(i, m.centerGenPerm[static_cast<size_t>(gi)][static_cast<size_t>(i)]);
        }
        std::map<int, std::vector<int>> groups;
        for (int i = 0; i < nCenter; ++i) groups[uf.find(i)].push_back(i);
        for (auto& kv : groups) {
            CenterOrbit co;
            co.slots = kv.second;
            co.fixed = (N % 2 == 1 && co.slots.size() == 6);
            if (co.fixed) {
                std::sort(co.slots.begin(), co.slots.end(), [&](int a, int b) {
                    return m.centerSlots[static_cast<size_t>(a)].faceColor <
                           m.centerSlots[static_cast<size_t>(b)].faceColor;
                });
            }
            for (int sl : co.slots) {
                int fc = m.centerSlots[static_cast<size_t>(sl)].faceColor;
                co.targetCounts[static_cast<size_t>(fc)]++;
            }
            if (co.fixed) m.fixedCenterOrbit = static_cast<int>(m.centerOrbits.size());
            m.centerOrbits.push_back(std::move(co));
        }
        for (size_t oi = 0; oi < m.centerOrbits.size(); ++oi) {
            const auto& slots = m.centerOrbits[oi].slots;
            for (size_t k = 0; k < slots.size(); ++k) {
                CenterSlot& cs = m.centerSlots[static_cast<size_t>(slots[k])];
                cs.orbit = static_cast<int>(oi);
                cs.orbitPos = static_cast<int>(k);
            }
        }
    }

    // ------------------------------------------------------------------
    // Parity invariant basis
    // ------------------------------------------------------------------
    const int bits = 1 + static_cast<int>(m.wingOrbits.size()) +
                     (m.fixedCenterOrbit >= 0 ? 1 : 0);
    m.parityBits = bits;
    std::vector<std::vector<uint8_t>> basis(static_cast<size_t>(bits));
    for (int gi = 0; gi < G; ++gi) {
        std::vector<uint8_t> vec(static_cast<size_t>(bits), 0);
        // corners
        {
            std::vector<int> p(8);
            for (int i = 0; i < 8; ++i)
                p[static_cast<size_t>(i)] =
                    m.cornerGenPerm[static_cast<size_t>(gi)][static_cast<size_t>(i)];
            vec[0] = static_cast<uint8_t>(permParity(p) & 1);
        }
        // wing orbits
        for (size_t oi = 0; oi < m.wingOrbits.size(); ++oi) {
            const auto& slots = m.wingOrbits[oi].slots;
            std::vector<int> p(slots.size());
            for (size_t i = 0; i < slots.size(); ++i) {
                int oldGlobal = m.wingGenPerm[static_cast<size_t>(gi)]
                                                  [static_cast<size_t>(slots[i])];
                const WingSlot& oldSlot = m.wingSlots[static_cast<size_t>(oldGlobal)];
                p[i] = oldSlot.orbitPos;
            }
            vec[1 + oi] = static_cast<uint8_t>(permParity(p) & 1);
        }
        // fixed centres
        if (m.fixedCenterOrbit >= 0) {
            const auto& slots = m.centerOrbits[static_cast<size_t>(m.fixedCenterOrbit)].slots;
            std::vector<int> p(slots.size());
            for (size_t i = 0; i < slots.size(); ++i) {
                int oldGlobal = m.centerGenPerm[static_cast<size_t>(gi)]
                                                [static_cast<size_t>(slots[i])];
                p[i] = m.centerSlots[static_cast<size_t>(oldGlobal)].orbitPos;
            }
            vec[static_cast<size_t>(bits - 1)] = static_cast<uint8_t>(permParity(p) & 1);
        }
        // insert into GF(2) basis
        for (int bit = 0; bit < bits; ++bit) {
            if (!vec[static_cast<size_t>(bit)]) continue;
            if (basis[static_cast<size_t>(bit)].empty()) {
                basis[static_cast<size_t>(bit)] = std::move(vec);
                break;
            }
            for (int k = 0; k < bits; ++k)
                vec[static_cast<size_t>(k)] ^= basis[static_cast<size_t>(bit)][static_cast<size_t>(k)];
        }
    }
    for (int bit = 0; bit < bits; ++bit) {
        if (!basis[static_cast<size_t>(bit)].empty()) {
            m.parityPivots.push_back(bit);
            m.parityBasis.push_back(std::move(basis[static_cast<size_t>(bit)]));
        }
    }

    return m;
}

std::map<int, std::unique_ptr<Model>>& modelCache() {
    static std::map<int, std::unique_ptr<Model>> cache;
    return cache;
}

} // namespace

int permParity(const std::vector<int>& p) { return permParity(p.data(), static_cast<int>(p.size())); }

int permParity(const int* p, int n) {
    int inv = 0;
    for (int i = 0; i < n; ++i)
        for (int j = i + 1; j < n; ++j)
            if (p[i] > p[j]) ++inv;
    return inv & 1;
}

int Model::generatorIndex(const Move& m) const {
    if (m.kind != Move::Kind::Layer) return -1;
    if (m.width != 1) return -1;
    if (m.depth < 1 || m.depth > static_cast<uint32_t>(N)) return -1;
    int axis = -1;
    uint32_t depth = m.depth;
    int power = static_cast<int>((m.power - 1) % 4) + 1;
    switch (m.face) {
    case 1: axis = 0; break; // R
    case 4: axis = 0; depth = static_cast<uint32_t>(N + 1 - static_cast<int>(depth));
            power = (power == 2) ? 2 : 4 - power; break; // L
    case 0: axis = 1; break; // U
    case 3: axis = 1; depth = static_cast<uint32_t>(N + 1 - static_cast<int>(depth));
            power = (power == 2) ? 2 : 4 - power; break; // D
    case 2: axis = 2; break; // F
    case 5: axis = 2; depth = static_cast<uint32_t>(N + 1 - static_cast<int>(depth));
            power = (power == 2) ? 2 : 4 - power; break; // B
    default: return -1;
    }
    if (depth < 1 || depth > static_cast<uint32_t>(N)) return -1;
    return axis * N * 3 + (static_cast<int>(depth) - 1) * 3 + (power - 1);
}

const Model* modelFor(int N) {
    if (N < 2) return nullptr;
    if (!validateSize(static_cast<uint64_t>(N), nullptr)) return nullptr;
    auto& cache = modelCache();
    auto it = cache.find(N);
    if (it != cache.end()) return it->second.get();
    auto m = std::make_unique<Model>(buildModel(N));
    const Model* raw = m.get();
    cache.emplace(N, std::move(m));
    return raw;
}

const Model& modelRef(int N) {
    const Model* m = modelFor(N);
    if (!m) throw std::invalid_argument("invalid cube size for model");
    return *m;
}

std::vector<int> wingOrbitPerm(const Model& m, int orbitId, const Move& mv) {
    const auto& slots = m.wingOrbits[static_cast<size_t>(orbitId)].slots;
    std::vector<int> out(slots.size());
    if (mv.kind == Move::Kind::Layer && mv.width == 1) {
        int gi = m.generatorIndex(mv);
        if (gi >= 0) {
            const auto& gp = m.wingGenPerm[static_cast<size_t>(gi)];
            for (size_t i = 0; i < slots.size(); ++i) {
                int oldGlobal = gp[static_cast<size_t>(slots[i])];
                out[i] = m.wingSlots[static_cast<size_t>(oldGlobal)].orbitPos;
            }
            return out;
        }
    }
    // Fallback through geometry.
    const Geometry& g = geometry(m.N);
    const auto& fp = g.movePerm(mv);
    for (size_t i = 0; i < slots.size(); ++i) {
        const WingSlot& ws = m.wingSlots[static_cast<size_t>(slots[i])];
        int src0 = static_cast<int>(fp[static_cast<size_t>(ws.sticker[0])]);
        int o0 = m.wingStickerToSlot[static_cast<size_t>(src0)];
        if (o0 < 0) throw std::runtime_error("wingOrbitPerm: invalid move mapping");
        out[i] = m.wingSlots[static_cast<size_t>(o0)].orbitPos;
    }
    return out;
}

std::vector<int> centerOrbitPerm(const Model& m, int orbitId, const Move& mv) {
    const auto& slots = m.centerOrbits[static_cast<size_t>(orbitId)].slots;
    std::vector<int> out(slots.size());
    if (mv.kind == Move::Kind::Layer && mv.width == 1) {
        int gi = m.generatorIndex(mv);
        if (gi >= 0) {
            const auto& gp = m.centerGenPerm[static_cast<size_t>(gi)];
            for (size_t i = 0; i < slots.size(); ++i) {
                int oldGlobal = gp[static_cast<size_t>(slots[i])];
                out[i] = m.centerSlots[static_cast<size_t>(oldGlobal)].orbitPos;
            }
            return out;
        }
    }
    const Geometry& g = geometry(m.N);
    const auto& fp = g.movePerm(mv);
    for (size_t i = 0; i < slots.size(); ++i) {
        const CenterSlot& cs = m.centerSlots[static_cast<size_t>(slots[i])];
        int src = static_cast<int>(fp[static_cast<size_t>(cs.sticker)]);
        int o = m.centerStickerToSlot[static_cast<size_t>(src)];
        if (o < 0) throw std::runtime_error("centerOrbitPerm: invalid move mapping");
        out[i] = m.centerSlots[static_cast<size_t>(o)].orbitPos;
    }
    return out;
}

bool modelMoveToGenerator(const Model& m, const Move& mv, Move& genMove, int& genIdx) {
    int gi = m.generatorIndex(mv);
    if (gi < 0) return false;
    genIdx = gi;
    genMove = m.generators[static_cast<size_t>(gi)];
    return true;
}

} // namespace cube::nxn
