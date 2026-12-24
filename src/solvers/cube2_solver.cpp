#include "cube/cube2_solver.hpp"

#include "cube/cube.hpp"
#include "cube/nxn_model.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <numeric>
#include <stdexcept>
#include <string>
#include <vector>

namespace cube::nxn {
namespace {

constexpr int TOTAL_STATES = 5040 * 729; // 7! * 3^6 = 3,674,160
constexpr int FACT[8] = {1, 1, 2, 6, 24, 120, 720, 5040};

// Local positions in the 2x2 corner representation with the DBL corner (slot 6)
// fixed at home and untwisted.
constexpr int POS[7] = {0, 1, 2, 3, 4, 5, 7};

int posIndex(int p) {
    if (p == 6) return -1;
    return p < 6 ? p : 6;
}

int pieceToLocal(int p) { return p == 7 ? 6 : p; }
int localToPiece(int p) { return p == 6 ? 7 : p; }

int rankPerm(const std::array<uint8_t, 7>& p) {
    int r = 0;
    for (int i = 0; i < 7; ++i) {
        int c = 0;
        for (int j = i + 1; j < 7; ++j)
            if (p[static_cast<size_t>(j)] < p[static_cast<size_t>(i)]) ++c;
        r += c * FACT[6 - i];
    }
    return r;
}

std::array<uint8_t, 7> unrankPerm(int r) {
    std::array<uint8_t, 7> avail = {0, 1, 2, 3, 4, 5, 6};
    std::array<uint8_t, 7> p{};
    int rem = 7;
    for (int i = 0; i < 7; ++i) {
        int f = FACT[6 - i];
        int idx = r / f;
        r %= f;
        p[static_cast<size_t>(i)] = avail[static_cast<size_t>(idx)];
        for (int j = idx; j + 1 < rem; ++j)
            avail[static_cast<size_t>(j)] = avail[static_cast<size_t>(j + 1)];
        --rem;
    }
    return p;
}

int encodeOri(const std::array<uint8_t, 7>& co) {
    int code = 0;
    for (int i = 5; i >= 0; --i) code = code * 3 + co[static_cast<size_t>(i)];
    return code;
}

std::array<uint8_t, 7> decodeOri(int code) {
    std::array<uint8_t, 7> co{};
    int sum = 0;
    for (int i = 0; i < 6; ++i) {
        co[static_cast<size_t>(i)] = static_cast<uint8_t>(code % 3);
        sum += code % 3;
        code /= 3;
    }
    co[6] = static_cast<uint8_t>((3 - (sum % 3)) % 3);
    return co;
}

bool chooseOri(const std::array<uint8_t, 7>& co) {
    int sum = 0;
    for (int i = 0; i < 7; ++i) sum += co[static_cast<size_t>(i)];
    return sum % 3 == 0;
}

struct MoveCoord {
    int token = 0;
    int base = 0;
    int power = 1;
    std::array<int, 7> srcIndex{}; // new local position i takes old local srcIndex[i]
    std::array<int, 7> oriAdd{};   // orientation added at local position i
};

struct CoordTables {
    std::vector<MoveCoord> moves; // 9 HTM tokens U,U2,U',R,R2,R',F,F2,F'
    std::array<std::vector<uint16_t>, 9> permNext;
    std::array<std::vector<uint16_t>, 9> oriNext;
    bool ready = false;

    void build() {
        if (ready) return;
        moves.clear();
        for (int base = 0; base < 3; ++base) {
            for (int power = 1; power <= 3; ++power) {
                MoveCoord mc;
                mc.token = makeToken(base, power);
                mc.base = base;
                mc.power = power;
                const Cube& m = tokenMove(mc.token);
                for (int i = 0; i < 7; ++i) {
                    int srcPos = m.cp[static_cast<size_t>(POS[i])];
                    int si = posIndex(srcPos);
                    if (si < 0) throw std::runtime_error("2x2 table move does not fix DBL");
                    mc.srcIndex[static_cast<size_t>(i)] = si;
                    mc.oriAdd[static_cast<size_t>(i)] = m.co[static_cast<size_t>(POS[i])];
                }
                moves.push_back(mc);
            }
        }
        for (size_t mi = 0; mi < moves.size(); ++mi) {
            const MoveCoord& mc = moves[mi];
            permNext[mi].resize(5040);
            for (int rank = 0; rank < 5040; ++rank) {
                auto a = unrankPerm(rank);
                std::array<uint8_t, 7> b{};
                for (int i = 0; i < 7; ++i)
                    b[static_cast<size_t>(i)] = a[static_cast<size_t>(mc.srcIndex[static_cast<size_t>(i)])];
                permNext[mi][static_cast<size_t>(rank)] =
                    static_cast<uint16_t>(rankPerm(b));
            }
            oriNext[mi].resize(729);
            for (int code = 0; code < 729; ++code) {
                auto a = decodeOri(code);
                std::array<uint8_t, 7> b{};
                for (int i = 0; i < 7; ++i)
                    b[static_cast<size_t>(i)] = static_cast<uint8_t>(
                        (a[static_cast<size_t>(mc.srcIndex[static_cast<size_t>(i)])] +
                         mc.oriAdd[static_cast<size_t>(i)]) %
                        3);
                if (!chooseOri(b)) throw std::runtime_error("2x2 orientation transition invalid");
                oriNext[mi][static_cast<size_t>(code)] =
                    static_cast<uint16_t>(encodeOri(b));
            }
        }
        ready = true;
    }

    int next(int stateIndex, int moveIndex) const {
        int pp = stateIndex / 729;
        int oo = stateIndex % 729;
        return static_cast<int>(permNext[static_cast<size_t>(moveIndex)][static_cast<size_t>(pp)]) *
                   729 +
               static_cast<int>(oriNext[static_cast<size_t>(moveIndex)][static_cast<size_t>(oo)]);
    }
};

const CoordTables& coordTables() {
    static CoordTables t;
    static bool built = false;
    if (!built) {
        t.build();
        built = true;
    }
    return t;
}

struct DistTable {
    std::vector<uint8_t> dist;
    int maxDepth = 0;
};

DistTable buildTable(const std::vector<int>& goals, const std::vector<int>& moveIdxs) {
    const CoordTables& ct = coordTables();
    DistTable t;
    t.dist.assign(TOTAL_STATES, 0xFF);
    std::vector<int> queue;
    queue.reserve(TOTAL_STATES);
    for (int g : goals) {
        if (g < 0 || g >= TOTAL_STATES || t.dist[static_cast<size_t>(g)] == 0)
            continue;
        t.dist[static_cast<size_t>(g)] = 0;
        queue.push_back(g);
    }
    for (size_t head = 0; head < queue.size(); ++head) {
        int s = queue[head];
        uint8_t d = t.dist[static_cast<size_t>(s)];
        if (d > t.maxDepth) t.maxDepth = d;
        for (int mi : moveIdxs) {
            int ns = ct.next(s, mi);
            if (t.dist[static_cast<size_t>(ns)] != 0xFF) continue;
            t.dist[static_cast<size_t>(ns)] = static_cast<uint8_t>(d + 1);
            queue.push_back(ns);
        }
    }
    if (queue.size() != static_cast<size_t>(TOTAL_STATES))
        throw std::runtime_error("2x2 table BFS did not cover all states");
    return t;
}

std::vector<int> htmMoveIdxs() {
    return {0, 1, 2, 3, 4, 5, 6, 7, 8};
}

std::vector<int> qtmMoveIdxs() {
    // U, U', R, R', F, F' (skip the half turns at indices 1,4,7).
    return {0, 2, 3, 5, 6, 8};
}

int makePermIndex(const std::array<uint8_t, 7>& perm,
                  const std::array<uint8_t, 7>& co) {
    if (!chooseOri(co)) return -1;
    return rankPerm(perm) * 729 + encodeOri(co);
}

std::vector<int> enumerateFaceGoals() {
    // Bottom face solved: the three movable bottom pieces are on the bottom
    // slots untwisted (the fourth bottom corner, DBL, is fixed); the top
    // pieces may be in any top permutation with any legal twist assignment.
    std::vector<int> out;
    std::array<uint8_t, 4> top = {0, 1, 2, 3};
    std::array<uint8_t, 3> bot = {4, 5, 6};
    do {
        do {
            for (int code = 0; code < 27; ++code) {
                std::array<uint8_t, 7> perm{};
                for (int i = 0; i < 4; ++i)
                    perm[static_cast<size_t>(i)] = top[static_cast<size_t>(i)];
                for (int i = 0; i < 3; ++i)
                    perm[static_cast<size_t>(4 + i)] = bot[static_cast<size_t>(i)];
                std::array<uint8_t, 7> co{};
                int v = code;
                int sum = 0;
                for (int i = 0; i < 3; ++i) {
                    co[static_cast<size_t>(i)] = static_cast<uint8_t>(v % 3);
                    sum += v % 3;
                    v /= 3;
                }
                co[3] = static_cast<uint8_t>((3 - (sum % 3)) % 3);
                int idx = makePermIndex(perm, co);
                if (idx >= 0) out.push_back(idx);
            }
        } while (std::next_permutation(bot.begin(), bot.end()));
    } while (std::next_permutation(top.begin(), top.end()));
    return out;
}

std::vector<int> enumerateOllGoals() {
    std::vector<int> out;
    std::array<uint8_t, 4> top = {0, 1, 2, 3};
    std::array<uint8_t, 3> bot = {4, 5, 6};
    do {
        do {
            std::array<uint8_t, 7> perm{};
            for (int i = 0; i < 4; ++i)
                perm[static_cast<size_t>(i)] = top[static_cast<size_t>(i)];
            for (int i = 0; i < 3; ++i)
                perm[static_cast<size_t>(4 + i)] = bot[static_cast<size_t>(i)];
            std::array<uint8_t, 7> co{};
            int idx = makePermIndex(perm, co);
            if (idx >= 0) out.push_back(idx);
        } while (std::next_permutation(bot.begin(), bot.end()));
    } while (std::next_permutation(top.begin(), top.end()));
    return out;
}

std::vector<int> enumerateFirstLayerGoals(bool orientTop) {
    // First layer solved: the three movable bottom pieces are home and
    // untwisted. With orientTop the four U-layer corners are also oriented.
    std::vector<int> out;
    std::array<uint8_t, 4> top = {0, 1, 2, 3};
    do {
        int maxCode = orientTop ? 1 : 27;
        for (int code = 0; code < maxCode; ++code) {
            std::array<uint8_t, 7> perm{};
            for (int i = 0; i < 4; ++i)
                perm[static_cast<size_t>(i)] = top[static_cast<size_t>(i)];
            perm[4] = 4;
            perm[5] = 5;
            perm[6] = 6;
            std::array<uint8_t, 7> co{};
            if (!orientTop) {
                int v = code;
                int sum = 0;
                for (int i = 0; i < 3; ++i) {
                    co[static_cast<size_t>(i)] = static_cast<uint8_t>(v % 3);
                    sum += v % 3;
                    v /= 3;
                }
                co[3] = static_cast<uint8_t>((3 - (sum % 3)) % 3);
            }
            int idx = makePermIndex(perm, co);
            if (idx >= 0) out.push_back(idx);
        }
    } while (std::next_permutation(top.begin(), top.end()));
    return out;
}

const DistTable& optimalTableHtm() {
    static const DistTable t = buildTable({0}, htmMoveIdxs());
    return t;
}

const DistTable& optimalTableQtm() {
    static const DistTable t = buildTable({0}, qtmMoveIdxs());
    return t;
}

const DistTable& faceTable() {
    static const DistTable t = buildTable(enumerateFaceGoals(), htmMoveIdxs());
    return t;
}

const DistTable& ollTable() {
    static const DistTable t = buildTable(enumerateOllGoals(), htmMoveIdxs());
    return t;
}

const DistTable& firstLayerTable() {
    static const DistTable t = buildTable(enumerateFirstLayerGoals(false), htmMoveIdxs());
    return t;
}

const DistTable& lblOllTable() {
    static const DistTable t = buildTable(enumerateFirstLayerGoals(true), htmMoveIdxs());
    return t;
}

struct DecodedState {
    std::array<uint8_t, 7> perm{}; // local piece ids 0..6
    std::array<uint8_t, 7> co{};   // local orientation digits
};

DecodedState decodeStateIndex(int idx) {
    DecodedState d;
    d.perm = unrankPerm(idx / 729);
    d.co = decodeOri(idx % 729);
    return d;
}

int encodeCorners(const Cube& c) {
    std::array<uint8_t, 7> perm{};
    std::array<uint8_t, 7> co{};
    for (int i = 0; i < 7; ++i) {
        int p = POS[i];
        if (c.cp[static_cast<size_t>(p)] == 6) return -1;
        perm[static_cast<size_t>(i)] = static_cast<uint8_t>(pieceToLocal(c.cp[static_cast<size_t>(p)]));
        co[static_cast<size_t>(i)] = c.co[static_cast<size_t>(p)];
    }
    return makePermIndex(perm, co);
}

bool extractCorners(const State& s, Cube& out, std::string* err) {
    const Model& m = modelRef(2);
    Cube c = Cube::solved();
    for (int i = 0; i < 8; ++i) {
        int arr[3] = {
            s.f[static_cast<size_t>(m.cornerSticker[static_cast<size_t>(i)][0])],
            s.f[static_cast<size_t>(m.cornerSticker[static_cast<size_t>(i)][1])],
            s.f[static_cast<size_t>(m.cornerSticker[static_cast<size_t>(i)][2])],
        };
        int ori = -1;
        for (int o = 0; o < 3; ++o)
            if (arr[o] == 0 || arr[o] == 3) {
                ori = o;
                break;
            }
        if (ori < 0) {
            if (err) *err = "2x2 corner has no U/D colour";
            return false;
        }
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
        if (found < 0) {
            if (err) *err = "2x2 corner has an impossible colour combination";
            return false;
        }
        c.cp[static_cast<size_t>(i)] = static_cast<uint8_t>(found);
        c.co[static_cast<size_t>(i)] = static_cast<uint8_t>(ori);
    }
    out = c;
    return true;
}

struct Normalized {
    Cube cube;
    int orientation = 0;
    int stateIndex = -1;
};

bool normalizeCorners(const Cube& corners, Normalized& out, std::string* err) {
    for (int o = 0; o < 24; ++o) {
        Cube n = applyTransform(corners, rotationTransform(o));
        if (n.cp[6] != 6 || n.co[6] != 0) continue;
        int idx = encodeCorners(n);
        if (idx < 0) continue;
        out.cube = n;
        out.orientation = o;
        out.stateIndex = idx;
        return true;
    }
    if (err) *err = "could not normalise 2x2 state to a fixed DBL corner";
    return false;
}

std::vector<int> reconstruct(int startIndex, const DistTable& table,
                             const std::vector<int>& moveIdxs, std::string* err) {
    const CoordTables& ct = coordTables();
    std::vector<int> tokens;
    int s = startIndex;
    for (int guard = 0; guard < 200; ++guard) {
        uint8_t d = table.dist[static_cast<size_t>(s)];
        if (d == 0) return tokens;
        if (d == 0xFF) {
            if (err) *err = "2x2 state is not reachable from this goal table";
            return {};
        }
        bool moved = false;
        for (int mi : moveIdxs) {
            int ns = ct.next(s, mi);
            if (table.dist[static_cast<size_t>(ns)] == static_cast<uint8_t>(d - 1)) {
                tokens.push_back(ct.moves[static_cast<size_t>(mi)].token);
                s = ns;
                moved = true;
                break;
            }
        }
        if (!moved) {
            if (err) *err = "2x2 table reconstruction failed";
            return {};
        }
    }
    if (err) *err = "2x2 table reconstruction exceeded move guard";
    return {};
}

std::vector<int> simplifyTokens(const std::vector<int>& tokens) {
    std::vector<int> out;
    for (int t : tokens) {
        int base = tokenBase(t);
        int power = tokenPower(t);
        if (!out.empty() && tokenBase(out.back()) == base) {
            int p = (tokenPower(out.back()) + power) % 4;
            out.pop_back();
            if (p != 0) out.push_back(makeToken(base, p));
        } else {
            out.push_back(t);
        }
    }
    return out;
}

bool isFaceUniformColor(const State& s, int face, int* colorOut = nullptr) {
    int base = face * 4;
    int c = s.f[static_cast<size_t>(base)];
    for (int i = 1; i < 4; ++i)
        if (s.f[static_cast<size_t>(base + i)] != c) return false;
    if (colorOut) *colorOut = c;
    return true;
}

bool localGoal(const DecodedState& d, const std::string& stageId) {
    if (stageId == "optimal") {
        for (int i = 0; i < 7; ++i)
            if (d.perm[static_cast<size_t>(i)] != i || d.co[static_cast<size_t>(i)] != 0)
                return false;
        return true;
    }
    bool face = true;
    for (int i = 4; i < 7; ++i) {
        if (d.perm[static_cast<size_t>(i)] < 4) face = false;
        if (d.co[static_cast<size_t>(i)] != 0) face = false;
    }
    for (int i = 0; i < 4; ++i)
        if (d.perm[static_cast<size_t>(i)] >= 4) face = false;
    if (stageId == "face") return face;
    bool orientedTop = true;
    for (int i = 0; i < 4; ++i)
        if (d.co[static_cast<size_t>(i)] != 0) orientedTop = false;
    if (stageId == "oll") return face && orientedTop;
    if (stageId == "lbl_oll") {
        if (!(d.perm[4] == 4 && d.perm[5] == 5 && d.perm[6] == 6)) return false;
        for (int i = 4; i < 7; ++i)
            if (d.co[static_cast<size_t>(i)] != 0) return false;
        return orientedTop;
    }
    if (stageId == "first_layer") {
        if (!(d.perm[4] == 4 && d.perm[5] == 5 && d.perm[6] == 6)) return false;
        for (int i = 4; i < 7; ++i)
            if (d.co[static_cast<size_t>(i)] != 0) return false;
        return true;
    }
    return false;
}

std::string stageNameFor(const std::string& method, const std::string& id) {
    if (id == "optimal") return "Optimal";
    if (id == "face") return "First face";
    if (id == "oll") return "OLL";
    if (id == "pbl") return "PBL";
    if (id == "first_layer") return "First layer";
    if (id == "pll") return "PLL";
    (void)method;
    return id;
}

} // namespace

bool cube2StageGoal(const State& state, const std::string& stageId, std::string* err) {
    if (state.N != 2) {
        if (err) *err = "2x2 stage goal requires a size-2 state";
        return false;
    }
    if (!isValidState(state, err)) return false;
    Cube corners;
    if (!extractCorners(state, corners, err)) return false;
    Normalized norm;
    if (!normalizeCorners(corners, norm, err)) return false;
    DecodedState d = decodeStateIndex(norm.stateIndex);
    if (stageId == "pbl" || stageId == "pll") return state.isFaceUniform();
    if (stageId == "face") {
        for (int f = 0; f < 6; ++f)
            if (isFaceUniformColor(state, f)) return true;
        return false;
    }
    if (stageId == "oll") {
        for (int f = 0; f < 6; ++f)
            if (isFaceUniformColor(state, f) && isFaceUniformColor(state, (f + 3) % 6))
                return true;
        return false;
    }
    if (stageId == "first_layer" || stageId == "lbl_oll") {
        if (stageId == "lbl_oll") return localGoal(d, "lbl_oll");
        return localGoal(d, "first_layer");
    }
    return localGoal(d, stageId);
}

Cube2Result solveCube2Sync(const State& state, const Cube2Options& opt) {
    Cube2Result result;
    auto fail = [&](const std::string& msg) {
        result.ok = false;
        result.error = msg;
        return result;
    };
    if (state.N != 2) return fail("2x2 solver requires size 2");
    std::string err;
    if (!isValidState(state, &err)) return fail("invalid 2x2 state: " + err);
    const std::string method = opt.method.empty() ? "optimal" : opt.method;
    if (method != "optimal" && method != "ortega" && method != "lbl")
        return fail("unknown 2x2 method '" + method + "'");
    std::string metric = opt.metric.empty() ? "htm" : opt.metric;
    for (char& c : metric) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (metric != "htm" && metric != "qtm") return fail("unknown metric '" + opt.metric + "'");

    Cube corners;
    if (!extractCorners(state, corners, &err)) return fail(err);
    Normalized norm;
    if (!normalizeCorners(corners, norm, &err)) return fail(err);

    const CoordTables& ct = coordTables();
    const std::vector<int> htm = htmMoveIdxs();
    auto cancelled = [&]() { return opt.cancelled && opt.cancelled(); };

    struct StageSpec {
        std::string id;
        std::vector<int> tokens;
    };
    std::vector<StageSpec> specs;
    auto addStage = [&](const std::string& id, const std::vector<int>& tokens) {
        specs.push_back(StageSpec{id, tokens});
    };

    if (method == "optimal") {
        if (cancelled()) {
            result.cancelled = true;
            result.error = "cancelled";
            return result;
        }
        if (metric == "qtm") {
            const DistTable& table = optimalTableQtm();
            auto tokens = reconstruct(norm.stateIndex, table, qtmMoveIdxs(), &err);
            if (table.dist[static_cast<size_t>(norm.stateIndex)] == 0xFF) return fail(err);
            tokens = simplifyTokens(tokens);
            addStage("optimal", tokens);
        } else {
            const DistTable& table = optimalTableHtm();
            auto tokens = reconstruct(norm.stateIndex, table, htm, &err);
            if (table.dist[static_cast<size_t>(norm.stateIndex)] == 0xFF) return fail(err);
            addStage("optimal", tokens);
        }
    } else if (method == "ortega") {
        int s = norm.stateIndex;
        auto runTable = [&](const DistTable& table, const char* stageId) -> bool {
            if (cancelled()) {
                result.cancelled = true;
                result.error = "cancelled";
                return false;
            }
            auto tokens = reconstruct(s, table, htm, &err);
            if (table.dist[static_cast<size_t>(s)] == 0xFF) {
                fail(err);
                return false;
            }
            for (int t : tokens) {
                int mi = -1;
                for (int i = 0; i < 9; ++i)
                    if (ct.moves[static_cast<size_t>(i)].token == t) {
                        mi = i;
                        break;
                    }
                if (mi < 0) {
                    fail("internal 2x2 move token");
                    return false;
                }
                s = ct.next(s, mi);
            }
            if (!localGoal(decodeStateIndex(s), stageId)) {
                fail("2x2 stage goal verification failed: " + std::string(stageId));
                return false;
            }
            addStage(stageId, tokens);
            return true;
        };
        if (!runTable(faceTable(), "face")) return result;
        if (!runTable(ollTable(), "oll")) return result;
        {
            const DistTable& table = metric == "qtm" ? optimalTableQtm() : optimalTableHtm();
            const auto& mids = metric == "qtm" ? qtmMoveIdxs() : htm;
            if (cancelled()) {
                result.cancelled = true;
                result.error = "cancelled";
                return result;
            }
            auto tokens = reconstruct(s, table, mids, &err);
            if (table.dist[static_cast<size_t>(s)] == 0xFF) return fail(err);
            tokens = simplifyTokens(tokens);
            addStage("pbl", tokens);
        }
    } else { // lbl
        int s = norm.stateIndex;
        auto runTable = [&](const DistTable& table, const std::vector<int>& mids,
                            const char* stageId, bool simplifyResult) -> bool {
            if (cancelled()) {
                result.cancelled = true;
                result.error = "cancelled";
                return false;
            }
            auto tokens = reconstruct(s, table, mids, &err);
            if (table.dist[static_cast<size_t>(s)] == 0xFF) {
                fail(err);
                return false;
            }
            if (simplifyResult) tokens = simplifyTokens(tokens);
            for (int t : tokens) {
                int mi = -1;
                for (int i = 0; i < 9; ++i)
                    if (ct.moves[static_cast<size_t>(i)].token == t) {
                        mi = i;
                        break;
                    }
                if (mi < 0) {
                    fail("internal 2x2 move token");
                    return false;
                }
                s = ct.next(s, mi);
            }
            if (!localGoal(decodeStateIndex(s), stageId)) {
                fail("2x2 stage goal verification failed: " + std::string(stageId));
                return false;
            }
            addStage(stageId, tokens);
            return true;
        };
        if (!runTable(firstLayerTable(), htm, "first_layer", false)) return result;
        if (!runTable(lblOllTable(), htm, "lbl_oll", false)) return result;
        if (metric == "qtm") {
            if (!runTable(optimalTableQtm(), qtmMoveIdxs(), "optimal", true)) return result;
        } else {
            if (!runTable(optimalTableHtm(), htm, "optimal", false)) return result;
        }
    }

    // Report names and map moves from the normalised frame back to the input
    // frame via the orientation conjugation table.
    result.stages.clear();
    result.moves.clear();
    int htmCount = 0, qtmCount = 0;
    for (auto& sp : specs) {
        Cube2StageResult st;
        if (method == "lbl" && sp.id == "optimal") {
            st.id = "pll";
        } else if (method == "lbl" && sp.id == "lbl_oll") {
            st.id = "oll";
        } else {
            st.id = sp.id;
        }
        st.name = stageNameFor(method, st.id);
        for (int t : sp.tokens) {
            int mapped = orientationMapToken(norm.orientation, t);
            int base = tokenBase(mapped);
            int power = tokenPower(mapped);
            if (base < 0 || base >= 6) return fail("mapped 2x2 move is not a face turn");
            Move mv;
            mv.kind = Move::Kind::Layer;
            mv.face = static_cast<uint8_t>(base);
            mv.depth = 1;
            mv.width = 1;
            mv.power = static_cast<uint8_t>(power);
            st.moves.push_back(mv);
            st.htm += 1;
            st.qtm += power == 2 ? 2 : 1;
            result.moves.push_back(mv);
        }
        htmCount += st.htm;
        qtmCount += st.qtm;
        result.stages.push_back(std::move(st));
    }
    result.htm = htmCount;
    result.qtm = qtmCount;
    State replay = applyMoves(state, result.moves);
    if (!replay.isFaceUniform()) return fail("2x2 solution failed verification");
    result.ok = true;
    return result;
}

} // namespace cube::nxn
