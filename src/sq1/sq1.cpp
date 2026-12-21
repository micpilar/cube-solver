#include "cube/sq1.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <limits>
#include <mutex>
#include <sstream>

namespace cube::sq1 {

namespace {

inline int norm12(int v) {
    v %= 12;
    if (v < 0) v += 12;
    return v;
}

inline int display12(int v) {
    v = norm12(v);
    if (v > 6) v -= 12;
    return v;
}

bool parseSignedInt(std::string_view text, size_t& pos, long long& out) {
    const size_t n = text.size();
    size_t i = pos;
    while (i < n && std::isspace(static_cast<unsigned char>(text[i]))) ++i;
    bool neg = false;
    if (i < n && (text[i] == '+' || text[i] == '-')) {
        neg = text[i] == '-';
        ++i;
    }
    if (i >= n || !std::isdigit(static_cast<unsigned char>(text[i]))) return false;
    long long v = 0;
    while (i < n && std::isdigit(static_cast<unsigned char>(text[i]))) {
        int d = text[i] - '0';
        if (v > (std::numeric_limits<long long>::max() - d) / 10) return false;
        v = v * 10 + d;
        ++i;
    }
    out = neg ? -v : v;
    pos = i;
    return true;
}

void skipSpace(std::string_view text, size_t& pos) {
    while (pos < text.size() && std::isspace(static_cast<unsigned char>(text[pos]))) ++pos;
}

inline uint16_t rotMask(uint16_t m, int k) {
    k = norm12(k);
    if (!k) return static_cast<uint16_t>(m & 0xFFF);
    return static_cast<uint16_t>(((m << k) | (m >> (12 - k))) & 0xFFF);
}

inline int cornerIndex(uint8_t p) {
    return p < 8 ? p / 2 : 4 + (p - 9) / 2;
}

inline int edgeIndex(uint8_t p) {
    return p < 8 ? p / 2 : 4 + (p - 8) / 2;
}

constexpr int CORNER_SLOTS[8] = {0, 3, 6, 9, 13, 16, 19, 22};
constexpr int EDGE_SLOTS[8] = {2, 5, 8, 11, 12, 15, 18, 21};

} // namespace

bool isCornerPiece(uint8_t piece) {
    if (piece >= 16) return false;
    return piece < 8 ? (piece % 2 == 0) : (piece % 2 == 1);
}

bool isEdgePiece(uint8_t piece) { return piece < 16 && !isCornerPiece(piece); }

State State::solved() {
    static constexpr uint8_t top[12] = {0, 0, 1, 2, 2, 3, 4, 4, 5, 6, 6, 7};
    static constexpr uint8_t bot[12] = {8, 9, 9, 10, 11, 11, 12, 13, 13, 14, 15, 15};
    State s;
    for (int i = 0; i < 12; ++i) {
        s.slot[i] = top[i];
        s.slot[12 + i] = bot[i];
    }
    s.slice = true;
    return s;
}

bool isValidState(const State& s, std::string* err) {
    auto fail = [&](const std::string& msg) {
        if (err) *err = msg;
        return false;
    };
    int counts[16] = {0};
    for (int i = 0; i < 24; ++i) {
        if (s.slot[i] >= 16) return fail("slot " + std::to_string(i) + " has invalid piece id");
        counts[s.slot[i]]++;
    }
    for (int p = 0; p < 16; ++p) {
        if (isCornerPiece(static_cast<uint8_t>(p))) {
            if (counts[p] != 2)
                return fail("corner piece " + std::to_string(p) + " must occupy exactly two slots");
        } else if (counts[p] != 1) {
            return fail("edge piece " + std::to_string(p) + " must occupy exactly one slot");
        }
    }
    for (int p = 0; p < 16; ++p) {
        if (!isCornerPiece(static_cast<uint8_t>(p))) continue;
        int pos[2] = {-1, -1};
        int found = 0;
        for (int i = 0; i < 24; ++i)
            if (s.slot[i] == p && found < 2) pos[found++] = i;
        if (found != 2) return fail("corner piece " + std::to_string(p) + " is not a double slot");
        if (pos[0] / 12 != pos[1] / 12)
            return fail("corner piece " + std::to_string(p) + " spans both layers");
        int a = pos[0] % 12, b = pos[1] % 12;
        if ((a + 1) % 12 != b && (b + 1) % 12 != a)
            return fail("corner piece " + std::to_string(p) + " slots are not adjacent");
    }
    return true;
}

bool canApplySlash(const State& s) {
    // A slash cuts between slots 5/6 and 11/0 on both layers. A corner piece
    // crossing either cut would be split, so those four boundaries must not be
    // inside a double-slot corner.
    return s.slot[0] != s.slot[11] && s.slot[5] != s.slot[6] &&
           s.slot[12] != s.slot[23] && s.slot[17] != s.slot[18];
}

void applyTwist(State& s, int x, int y) {
    x = norm12(x);
    y = norm12(y);
    if (x != 0) {
        std::array<uint8_t, 12> top{};
        for (int i = 0; i < 12; ++i) top[i] = s.slot[(i - x + 12) % 12];
        for (int i = 0; i < 12; ++i) s.slot[i] = top[i];
    }
    if (y != 0) {
        std::array<uint8_t, 12> bot{};
        for (int i = 0; i < 12; ++i) bot[i] = s.slot[12 + (i - y + 12) % 12];
        for (int i = 0; i < 12; ++i) s.slot[12 + i] = bot[i];
    }
}

void applySlash(State& s) {
    std::array<uint8_t, 6> topRight{}, bottomLeft{};
    for (int i = 0; i < 6; ++i) {
        topRight[i] = s.slot[6 + i];
        bottomLeft[i] = s.slot[12 + i];
    }
    for (int i = 0; i < 6; ++i) {
        s.slot[6 + i] = bottomLeft[i];
        s.slot[12 + i] = topRight[i];
    }
    s.slice = !s.slice;
}

bool applyMove(State& s, const Move& m, std::string* err) {
    if (m.slash) {
        if (!canApplySlash(s)) {
            if (err) *err = "illegal slash: a corner piece crosses the slice cut";
            return false;
        }
        applySlash(s);
        return true;
    }
    applyTwist(s, m.x, m.y);
    return true;
}

State applyMoves(State s, const std::vector<Move>& moves) {
    for (const Move& m : moves) {
        if (m.slash) {
            if (canApplySlash(s)) applySlash(s);
        } else {
            applyTwist(s, m.x, m.y);
        }
    }
    return s;
}

std::vector<Move> inverseMoves(const std::vector<Move>& moves) {
    std::vector<Move> out;
    out.reserve(moves.size());
    for (auto it = moves.rbegin(); it != moves.rend(); ++it) {
        if (it->slash) {
            out.push_back(Move{true, 0, 0});
        } else {
            out.push_back(Move{false, static_cast<int8_t>(display12(-static_cast<int>(it->x))),
                               static_cast<int8_t>(display12(-static_cast<int>(it->y)))});
        }
    }
    return out;
}

bool applyMovesRepeated(State& s, const std::vector<Move>& moves, int count, std::string* err) {
    if (count < 0) {
        if (err) *err = "repeat count must be non-negative";
        return false;
    }
    State cur = s;
    for (int i = 0; i < count; ++i) {
        for (const Move& m : moves) {
            if (!applyMove(cur, m, err)) return false;
        }
    }
    s = cur;
    return true;
}

bool parseMoves(std::string_view text, std::vector<Move>& out, std::string* err) {
    out.clear();
    size_t pos = 0;
    const size_t n = text.size();
    while (pos < n) {
        unsigned char ch = static_cast<unsigned char>(text[pos]);
        if (std::isspace(ch)) {
            ++pos;
            continue;
        }
        if (text[pos] == '/') {
            out.push_back(Move{true, 0, 0});
            ++pos;
            continue;
        }
        if (text[pos] == '(') {
            ++pos;
            long long x = 0, y = 0;
            if (!parseSignedInt(text, pos, x)) {
                if (err) *err = "expected integer for top rotation inside '(x,y)'";
                return false;
            }
            skipSpace(text, pos);
            if (pos >= n || text[pos] != ',') {
                if (err) *err = "expected ',' between top and bottom rotation";
                return false;
            }
            ++pos;
            if (!parseSignedInt(text, pos, y)) {
                if (err) *err = "expected integer for bottom rotation inside '(x,y)'";
                return false;
            }
            skipSpace(text, pos);
            if (pos >= n || text[pos] != ')') {
                if (err) *err = "expected ')' to close '(x,y)'";
                return false;
            }
            ++pos;
            out.push_back(Move{false, static_cast<int8_t>(display12(static_cast<int>(x))),
                               static_cast<int8_t>(display12(static_cast<int>(y)))});
            continue;
        }
        if (err) {
            std::string bad(text.substr(pos, 1));
            *err = "unexpected character '" + bad + "' in Square-1 notation";
        }
        return false;
    }
    return true;
}

std::string formatMove(const Move& m) {
    if (m.slash) return "/";
    return "(" + std::to_string(display12(m.x)) + "," + std::to_string(display12(m.y)) + ")";
}

std::string formatMoves(const std::vector<Move>& moves) {
    std::string out;
    for (const Move& m : moves) out += formatMove(m);
    return out;
}

std::vector<Move> simplifyMoves(const std::vector<Move>& moves) {
    std::vector<Move> out;
    out.reserve(moves.size());
    int pendingX = 0, pendingY = 0;
    bool hasTwist = false;
    auto flush = [&]() {
        if (hasTwist) {
            pendingX = display12(pendingX);
            pendingY = display12(pendingY);
            if (pendingX != 0 || pendingY != 0)
                out.push_back(Move{false, static_cast<int8_t>(pendingX),
                                   static_cast<int8_t>(pendingY)});
            pendingX = pendingY = 0;
            hasTwist = false;
        }
    };
    for (const Move& m : moves) {
        if (m.slash) {
            flush();
            out.push_back(m);
        } else {
            pendingX += norm12(m.x);
            pendingY += norm12(m.y);
            hasTwist = true;
        }
    }
    flush();
    return out;
}

bool parseScramble(std::string_view text, State& out, std::vector<Move>* applied,
                   std::string* err) {
    std::vector<Move> moves;
    if (!parseMoves(text, moves, err)) return false;
    State s = State::solved();
    for (size_t i = 0; i < moves.size(); ++i) {
        std::string merr;
        if (!applyMove(s, moves[i], &merr)) {
            if (err)
                *err = merr + " at token " + std::to_string(i + 1) + " (" +
                       formatMove(moves[i]) + ")";
            return false;
        }
    }
    if (applied) *applied = std::move(moves);
    out = s;
    return true;
}

std::string stateToString(const State& s) {
    static constexpr char HEX[] = "0123456789abcdef";
    std::string out;
    out.resize(25);
    for (int i = 0; i < 24; ++i) out[i] = HEX[s.slot[i] & 0xF];
    out[24] = s.slice ? '1' : '0';
    return out;
}

bool parseState(std::string_view text, State& out, std::string* err) {
    auto fail = [&](const std::string& msg) {
        if (err) *err = msg;
        return false;
    };
    std::string compact;
    compact.reserve(text.size());
    for (char ch : text)
        if (!std::isspace(static_cast<unsigned char>(ch))) compact.push_back(ch);
    if (compact.size() != 25)
        return fail("Square-1 state must be exactly 25 characters (24 hex slots + slice bit)");
    if (compact[24] != '0' && compact[24] != '1')
        return fail("Square-1 slice bit must be '0' or '1'");
    State s;
    for (int i = 0; i < 24; ++i) {
        char c = compact[i];
        int v = -1;
        if (c >= '0' && c <= '9') v = c - '0';
        else if (c >= 'a' && c <= 'f') v = 10 + (c - 'a');
        else if (c >= 'A' && c <= 'F') v = 10 + (c - 'A');
        else return fail("Square-1 state slot " + std::to_string(i) + " is not a hex digit");
        s.slot[i] = static_cast<uint8_t>(v);
    }
    s.slice = compact[24] == '1';
    std::string verr;
    if (!isValidState(s, &verr)) return fail("invalid Square-1 state: " + verr);
    out = s;
    return true;
}

Shape shapeOf(const State& s) {
    Shape sh{0, 0, s.slice};
    for (int i = 0; i < 12; ++i) {
        uint8_t p = s.slot[i];
        if (isCornerPiece(p) && s.slot[(i + 11) % 12] != p) sh.top |= static_cast<uint16_t>(1u << i);
        uint8_t q = s.slot[12 + i];
        if (isCornerPiece(q) && s.slot[12 + (i + 11) % 12] != q)
            sh.bot |= static_cast<uint16_t>(1u << i);
    }
    return sh;
}

bool isCubicShape(const Shape& sh) {
    return sh.top == solvedShape().top && sh.bot == solvedShape().bot && sh.slice;
}

bool isCubicSlice(const State& s) { return isCubicShape(shapeOf(s)); }

std::array<uint8_t, 8> cornerPerm(const State& s) {
    std::array<uint8_t, 8> out{};
    for (int i = 0; i < 8; ++i) out[i] = static_cast<uint8_t>(cornerIndex(s.slot[CORNER_SLOTS[i]]));
    return out;
}

std::array<uint8_t, 8> edgePerm(const State& s) {
    std::array<uint8_t, 8> out{};
    for (int i = 0; i < 8; ++i) out[i] = static_cast<uint8_t>(edgeIndex(s.slot[EDGE_SLOTS[i]]));
    return out;
}

bool cornersOriented(const State& s) {
    if (!isCubicSlice(s)) return false;
    auto cp = cornerPerm(s);
    for (int i = 0; i < 8; ++i)
        if ((i < 4) != (cp[i] < 4)) return false;
    return true;
}

bool edgesOriented(const State& s) {
    if (!isCubicSlice(s)) return false;
    auto ep = edgePerm(s);
    for (int i = 0; i < 8; ++i)
        if ((i < 4) != (ep[i] < 4)) return false;
    return true;
}

bool cornersPermuted(const State& s) {
    if (!isCubicSlice(s)) return false;
    auto cp = cornerPerm(s);
    for (int i = 0; i < 8; ++i)
        if (cp[i] != i) return false;
    return true;
}

bool edgesPermuted(const State& s) {
    if (!isCubicSlice(s)) return false;
    auto ep = edgePerm(s);
    for (int i = 0; i < 8; ++i)
        if (ep[i] != i) return false;
    return true;
}

namespace {

constexpr int kPermCount = 40320;
constexpr int kFact[9] = {1, 1, 2, 6, 24, 120, 720, 5040, 40320};
using Perm = std::array<uint8_t, 8>;

int rankPerm(const Perm& p) {
    int r = 0;
    for (int i = 0; i < 8; ++i) {
        int c = 0;
        for (int j = i + 1; j < 8; ++j)
            if (p[j] < p[i]) ++c;
        r += c * kFact[7 - i];
    }
    return r;
}

int rankPermParity(const Perm& p, int& par) {
    int r = 0, pr = 0;
    for (int i = 0; i < 8; ++i) {
        int c = 0;
        for (int j = i + 1; j < 8; ++j)
            if (p[j] < p[i]) ++c;
        r += c * kFact[7 - i];
        pr ^= c & 1;
    }
    par = pr;
    return r;
}

Perm unrankPerm(int r) {
    std::array<uint8_t, 8> av = {0, 1, 2, 3, 4, 5, 6, 7};
    Perm p{};
    for (int i = 0; i < 8; ++i) {
        int f = kFact[7 - i];
        int idx = r / f;
        r %= f;
        p[i] = av[static_cast<size_t>(idx)];
        for (int j = idx; j + 1 < 8 - i; ++j)
            av[static_cast<size_t>(j)] = av[static_cast<size_t>(j + 1)];
    }
    return p;
}

int permParity(const Perm& p) {
    int x = 0;
    for (int i = 0; i < 8; ++i)
        for (int j = i + 1; j < 8; ++j)
            if (p[i] > p[j]) x ^= 1;
    return x;
}

inline int normShift(int s) {
    s %= 4;
    if (s < 0) s += 4;
    return s;
}

inline int cornerShift(int p, int x) {
    int pn = (p + x) % 3;
    return (p + x - pn) / 3;
}

inline int edgeShift(int p, int x) {
    int pn = (p + x) % 3;
    int cf = p >= 1 ? 1 : 0;
    int cfn = pn >= 1 ? 1 : 0;
    return cornerShift(p, x) + cfn - cf;
}

uint64_t splitmix64(uint64_t& x) {
    uint64_t z = (x += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

struct PermTables {
    std::array<std::array<uint16_t, kPermCount>, 4> topRot{};
    std::array<std::array<uint16_t, kPermCount>, 4> botRot{};
    std::array<uint16_t, kPermCount> slash{};

    PermTables() {
        auto rot = [](const Perm& p, int base, int q) {
            Perm r = p;
            for (int k = 0; k < 4; ++k)
                r[static_cast<size_t>(base + (k + q) % 4)] =
                    p[static_cast<size_t>(base + k)];
            return r;
        };
        for (int r = 0; r < kPermCount; ++r) {
            Perm p = unrankPerm(r);
            for (int q = 0; q < 4; ++q) {
                topRot[q][static_cast<size_t>(r)] =
                    static_cast<uint16_t>(rankPerm(rot(p, 0, q)));
                botRot[q][static_cast<size_t>(r)] =
                    static_cast<uint16_t>(rankPerm(rot(p, 4, q)));
            }
            Perm s = p;
            s[2] = p[4];
            s[3] = p[5];
            s[4] = p[2];
            s[5] = p[3];
            slash[static_cast<size_t>(r)] = static_cast<uint16_t>(rankPerm(s));
        }
    }
};

struct DistTable {
    static constexpr int kSize = kPermCount * 2 * 2 * 2;
    std::array<uint8_t, kSize> dist{};

    static int idx(int ptop, int pbot, int slice, int rank) {
        return ((((ptop * 2 + pbot) * 2 + slice) * kPermCount) + rank);
    }

    void build(const PermTables& pt, bool corners) {
        dist.fill(255);
        auto rotTop = [&](int rank, int p, int x) {
            int q = corners ? cornerShift(p, x) : edgeShift(p, x);
            return pt.topRot[static_cast<size_t>(normShift(q))][static_cast<size_t>(rank)];
        };
        auto rotBot = [&](int rank, int p, int y) {
            int q = corners ? cornerShift(p, y) : edgeShift(p, y);
            return pt.botRot[static_cast<size_t>(normShift(q))][static_cast<size_t>(rank)];
        };
        std::vector<int> queue;
        queue.reserve(kSize);
        int goal = idx(0, 1, 1, 0);
        dist[static_cast<size_t>(goal)] = 0;
        queue.push_back(goal);
        for (size_t qi = 0; qi < queue.size(); ++qi) {
            int st = queue[qi];
            int rank = st % kPermCount;
            int t = st / kPermCount;
            int sl = t % 2;
            t /= 2;
            int pbot = t % 2;
            int ptop = t / 2;
            uint8_t d = dist[static_cast<size_t>(st)];
            for (int x = 1; x < 12; ++x) {
                int np = (ptop + x) % 3;
                if (np >= 2) continue;
                int nr = rotTop(rank, ptop, x);
                int ni = idx(np, pbot, sl, nr);
                if (dist[static_cast<size_t>(ni)] == 255) {
                    dist[static_cast<size_t>(ni)] = static_cast<uint8_t>(d + 1);
                    queue.push_back(ni);
                }
            }
            for (int y = 1; y < 12; ++y) {
                int np = (pbot + y) % 3;
                if (np >= 2) continue;
                int nr = rotBot(rank, pbot, y);
                int ni = idx(ptop, np, sl, nr);
                if (dist[static_cast<size_t>(ni)] == 255) {
                    dist[static_cast<size_t>(ni)] = static_cast<uint8_t>(d + 1);
                    queue.push_back(ni);
                }
            }
            if (ptop == pbot) {
                int nr = pt.slash[static_cast<size_t>(rank)];
                int ni = idx(ptop, pbot, 1 - sl, nr);
                if (dist[static_cast<size_t>(ni)] == 255) {
                    dist[static_cast<size_t>(ni)] = static_cast<uint8_t>(d + 1);
                    queue.push_back(ni);
                }
            }
        }
    }
};

struct UniformState {
    int ptop = 0;
    int pbot = 0;
    bool slice = false;
    Perm cp{};
    Perm ep{};
};

int phase2Parity(const UniformState& u) {
    return permParity(u.cp) ^ permParity(u.ep) ^ (u.ptop >= 1 ? 1 : 0) ^
           (u.pbot >= 1 ? 1 : 0);
}

bool extractUniform(const State& s, UniformState& u) {
    Shape sh = shapeOf(s);
    auto phaseOf = [](uint16_t m) -> int {
        if (m == 0x249) return 0;
        if (m == 0x492) return 1;
        return -1;
    };
    int tp = phaseOf(sh.top), bp = phaseOf(sh.bot);
    if (tp < 0 || bp < 0) return false;
    u.ptop = tp;
    u.pbot = bp;
    u.slice = s.slice;
    for (int layer = 0; layer < 2; ++layer) {
        int p = layer == 0 ? tp : bp;
        int base = layer * 12;
        for (int k = 0; k < 4; ++k) {
            int slot = base + (p + 3 * k) % 12;
            uint8_t pc = s.slot[static_cast<size_t>(slot)];
            if (!isCornerPiece(pc)) return false;
            u.cp[static_cast<size_t>(layer * 4 + k)] =
                static_cast<uint8_t>(cornerIndex(pc));
            int eslot = base + (((p + 2) % 3) + 3 * k) % 12;
            uint8_t ec = s.slot[static_cast<size_t>(eslot)];
            if (!isEdgePiece(ec)) return false;
            u.ep[static_cast<size_t>(layer * 4 + k)] =
                static_cast<uint8_t>(edgeIndex(ec));
        }
    }
    return true;
}

const uint8_t kCornerPiece[8] = {0, 2, 4, 6, 9, 11, 13, 15};
const uint8_t kEdgePiece[8] = {1, 3, 5, 7, 8, 10, 12, 14};

State makeRefState(uint16_t topMask, uint16_t botMask, bool slice) {
    State s;
    s.slot.fill(0xff);
    s.slice = slice;
    int nc = 0, ne = 0;
    for (int layer = 0; layer < 2; ++layer) {
        int base = layer * 12;
        uint16_t m = layer == 0 ? topMask : botMask;
        int starts[12];
        int ns = 0;
        for (int i = 0; i < 12; ++i)
            if ((m >> i) & 1) starts[ns++] = i;
        for (int k = 0; k < ns; ++k) {
            int p = starts[k];
            uint8_t piece = kCornerPiece[nc++];
            s.slot[static_cast<size_t>(base + p)] = piece;
            s.slot[static_cast<size_t>(base + (p + 1) % 12)] = piece;
        }
        for (int i = 0; i < 12; ++i) {
            if (s.slot[static_cast<size_t>(base + i)] == 0xff)
                s.slot[static_cast<size_t>(base + i)] = kEdgePiece[ne++];
        }
    }
    return s;
}

int stateParityQ(const State& s) {
    Perm c{}, e{};
    int nc = 0, ne = 0;
    for (int i = 0; i < 24; ++i) {
        if (i > 0 && s.slot[static_cast<size_t>(i)] == s.slot[static_cast<size_t>(i - 1)])
            continue;
        uint8_t pc = s.slot[static_cast<size_t>(i)];
        if (isCornerPiece(pc))
            c[static_cast<size_t>(nc++)] = static_cast<uint8_t>(cornerIndex(pc));
        else
            e[static_cast<size_t>(ne++)] = static_cast<uint8_t>(edgeIndex(pc));
    }
    return permParity(c) ^ permParity(e);
}

struct Phase2Move {
    uint8_t kind; // 0 slash, 1 top, 2 bottom
    uint8_t x;
};

struct Phase2State {
    uint16_t cr;
    uint16_t er;
    uint8_t ptop;
    uint8_t pbot;
    uint8_t slice;
    uint8_t lm;
};

class Phase2Solver {
public:
    Phase2Solver(const PermTables& p, const DistTable& c, const DistTable& e)
        : pt_(p), dc_(c), de_(e), tt_(kTableSize, 0) {
        for (int ph = 0; ph < 3; ++ph) {
            for (int x = 1; x < 12; ++x) {
                int qc = normShift(cornerShift(ph, x));
                int qe = normShift(edgeShift(ph, x));
                for (int r = 0; r < kPermCount; ++r) {
                    topCr_[ph][x][static_cast<size_t>(r)] =
                        p.topRot[static_cast<size_t>(qc)][static_cast<size_t>(r)];
                    topEr_[ph][x][static_cast<size_t>(r)] =
                        p.topRot[static_cast<size_t>(qe)][static_cast<size_t>(r)];
                    botCr_[ph][x][static_cast<size_t>(r)] =
                        p.botRot[static_cast<size_t>(qc)][static_cast<size_t>(r)];
                    botEr_[ph][x][static_cast<size_t>(r)] =
                        p.botRot[static_cast<size_t>(qe)][static_cast<size_t>(r)];
                }
            }
        }
        path_.reserve(24);
        sol_.reserve(24);
    }

    int heuristic(uint16_t cr, uint16_t er, int ptop, int pbot, int slice) const {
        int a = dc_.dist[static_cast<size_t>(DistTable::idx(ptop, pbot, slice, cr))];
        int b = de_.dist[static_cast<size_t>(DistTable::idx(ptop, pbot, slice, er))];
        return a > b ? a : b;
    }

    bool solveRanks(int cr, int er, int ptop, int pbot, int slice, int maxDepth,
                    uint64_t nodeCap) {
        Phase2State s{};
        s.cr = static_cast<uint16_t>(cr);
        s.er = static_cast<uint16_t>(er);
        s.ptop = static_cast<uint8_t>(ptop);
        s.pbot = static_cast<uint8_t>(pbot);
        s.slice = static_cast<uint8_t>(slice);
        s.lm = 3;
        int h = heuristic(s.cr, s.er, s.ptop, s.pbot, s.slice);
        if (h > maxDepth) return false;
        nextGeneration();
        path_.clear();
        sol_.clear();
        cap_ = nodeCap ? nodeCap : UINT64_MAX;
        nodes_ = 0;
        for (int lim = h; lim <= maxDepth; ++lim) {
            if (dfs(s, lim)) return true;
            if (nodes_ >= cap_) return false;
        }
        return false;
    }

    std::vector<Phase2Move> sol_;
    uint64_t nodes_ = 0;

private:
    static constexpr uint32_t kGenBits = 19;
    static constexpr uint32_t kGenMask = (1u << kGenBits) - 1;
    static constexpr uint32_t kTableBits = 20;
    static constexpr uint32_t kTableSize = 1u << kTableBits;

    const PermTables& pt_;
    const DistTable& dc_;
    const DistTable& de_;
    std::array<std::array<std::array<uint16_t, kPermCount>, 12>, 3> topCr_{};
    std::array<std::array<std::array<uint16_t, kPermCount>, 12>, 3> topEr_{};
    std::array<std::array<std::array<uint16_t, kPermCount>, 12>, 3> botCr_{};
    std::array<std::array<std::array<uint16_t, kPermCount>, 12>, 3> botEr_{};
    std::vector<uint64_t> tt_;
    uint32_t gen_ = 0;
    std::vector<Phase2Move> path_;
    uint64_t cap_ = 0;

    void nextGeneration() {
        ++gen_;
        if (gen_ > kGenMask) {
            std::fill(tt_.begin(), tt_.end(), 0);
            gen_ = 1;
        }
    }

    static uint64_t packKey(const Phase2State& s) {
        return static_cast<uint64_t>(s.cr) | (static_cast<uint64_t>(s.er) << 16) |
               (static_cast<uint64_t>(s.ptop) << 32) |
               (static_cast<uint64_t>(s.pbot) << 34) |
               (static_cast<uint64_t>(s.slice) << 36) |
               (static_cast<uint64_t>(s.lm) << 37);
    }

    static uint64_t hashKey(uint64_t k) {
        k ^= 0x9e3779b97f4a7c15ULL;
        k = (k ^ (k >> 30)) * 0xbf58476d1ce4e5b9ULL;
        k = (k ^ (k >> 27)) * 0x94d049bb133111ebULL;
        return k ^ (k >> 31);
    }

    bool dfs(const Phase2State& s, int rem) {
        if (++nodes_ > cap_) return false;
        if (s.cr == 0 && s.er == 0 && s.ptop == 0 && s.pbot == 1 && s.slice == 1) {
            sol_ = path_;
            return true;
        }
        int h = heuristic(s.cr, s.er, s.ptop, s.pbot, s.slice);
        if (h > rem) return false;
        if (rem == 0) return false;
        uint64_t key = packKey(s);
        uint32_t slot = static_cast<uint32_t>(hashKey(key)) & (kTableSize - 1);
        uint64_t ent = tt_[slot];
        if ((ent >> 45) == gen_ && ((ent >> 6) & ((1ULL << 39) - 1)) == key &&
            (ent & 63) >= static_cast<uint64_t>(rem))
            return false;
        struct Cand {
            Phase2Move m;
            Phase2State s;
            uint8_t h;
        };
        Cand cand[24];
        int nc = 0;
        if (s.lm != 0 && s.ptop == s.pbot) {
            Phase2State ns = s;
            ns.cr = pt_.slash[s.cr];
            ns.er = pt_.slash[s.er];
            ns.slice ^= 1;
            ns.lm = 0;
            int nh = heuristic(ns.cr, ns.er, ns.ptop, ns.pbot, ns.slice);
            if (nh <= rem - 1) cand[nc++] = {{0, 0}, ns, static_cast<uint8_t>(nh)};
        }
        if (s.lm != 1 && s.lm != 2) {
            for (int x = 1; x < 12; ++x) {
                int np = (s.ptop + x) % 3;
                if (np >= 2) continue;
                Phase2State ns = s;
                ns.ptop = static_cast<uint8_t>(np);
                ns.cr = topCr_[s.ptop][x][s.cr];
                ns.er = topEr_[s.ptop][x][s.er];
                ns.lm = 1;
                int nh = heuristic(ns.cr, ns.er, ns.ptop, ns.pbot, ns.slice);
                if (nh <= rem - 1) cand[nc++] = {{1, static_cast<uint8_t>(x)}, ns,
                                                 static_cast<uint8_t>(nh)};
            }
        }
        if (s.lm != 2) {
            for (int y = 1; y < 12; ++y) {
                int np = (s.pbot + y) % 3;
                if (np >= 2) continue;
                if (rem > 6 && y <= 6) continue;
                Phase2State ns = s;
                ns.pbot = static_cast<uint8_t>(np);
                ns.cr = botCr_[s.pbot][y][s.cr];
                ns.er = botEr_[s.pbot][y][s.er];
                ns.lm = 2;
                int nh = heuristic(ns.cr, ns.er, ns.ptop, ns.pbot, ns.slice);
                if (nh <= rem - 1) cand[nc++] = {{2, static_cast<uint8_t>(y)}, ns,
                                                 static_cast<uint8_t>(nh)};
            }
        }
        for (int i = 1; i < nc; ++i) {
            Cand v = cand[i];
            int j = i - 1;
            while (j >= 0 && cand[j].h > v.h) {
                cand[j + 1] = cand[j];
                --j;
            }
            cand[j + 1] = v;
        }
        for (int i = 0; i < nc; ++i) {
            path_.push_back(cand[i].m);
            if (dfs(cand[i].s, rem - 1)) return true;
            path_.pop_back();
            if (nodes_ > cap_) return false;
        }
        uint64_t old = tt_[slot];
        uint64_t newEnt = (static_cast<uint64_t>(gen_) << 45) | (key << 6) |
                          static_cast<uint64_t>(rem);
        if ((old >> 45) != gen_ || ((old >> 6) & ((1ULL << 39) - 1)) != key ||
            (old & 63) < static_cast<uint64_t>(rem))
            tt_[slot] = newEnt;
        return false;
    }

};

struct ShapeMove {
    uint8_t x = 0;
    uint8_t to = 0;
    uint8_t toggle = 0;
};

int popcount12(uint16_t v) {
    int c = 0;
    while (v) {
        c += static_cast<int>(v & 1u);
        v = static_cast<uint16_t>(v >> 1);
    }
    return c;
}

class CutShapeSpace {
public:
    static constexpr int kMasks = 169;
    static constexpr int kPairs = kMasks * kMasks;

    std::vector<uint16_t> masks;
    std::vector<int> maskCorners;
    std::array<int, 4096> maskId{};
    std::vector<ShapeMove> topMoves[kMasks];
    std::vector<ShapeMove> botMoves[kMasks];
    std::vector<uint8_t> slashToggle;
    std::vector<uint16_t> slashNext;
    std::vector<uint8_t> dist;
    int qReq[2][2] = {};

    CutShapeSpace() {
        maskId.fill(-1);
        masks.reserve(kMasks);
        maskCorners.reserve(kMasks);
        for (int m = 0; m < 4096; ++m) {
            if (m & 0x820) continue;
            if (m & (m << 1)) continue;
            maskId[static_cast<size_t>(m)] = static_cast<int>(masks.size());
            masks.push_back(static_cast<uint16_t>(m));
            maskCorners.push_back(popcount12(static_cast<uint16_t>(m)));
        }
        for (int i = 0; i < kMasks; ++i) {
            for (int x = 11; x >= 1; --x) {
                int tm = maskId[rotMask(masks[static_cast<size_t>(i)], x)];
                if (tm >= 0) {
                    topMoves[i].push_back(ShapeMove{static_cast<uint8_t>(x),
                                                    static_cast<uint8_t>(tm), 0});
                }
            }
            botMoves[i] = topMoves[i];
        }
        std::vector<int> comp(kMasks, -1);
        for (int i = 0; i < kMasks; ++i) {
            for (int j = 0; j < kMasks; ++j) {
                if (maskCorners[static_cast<size_t>(i)] +
                        maskCorners[static_cast<size_t>(j)] == 8) {
                    comp[static_cast<size_t>(i)] = j;
                    break;
                }
            }
        }
        for (int i = 0; i < kMasks; ++i) {
            int cj = comp[static_cast<size_t>(i)];
            if (cj < 0) continue;
            for (auto& tm : topMoves[i]) {
                State ref = makeRefState(masks[static_cast<size_t>(i)],
                                         masks[static_cast<size_t>(cj)], false);
                applyTwist(ref, tm.x, 0);
                tm.toggle = static_cast<uint8_t>(stateParityQ(ref));
            }
        }
        for (int i = 0; i < kMasks; ++i) {
            int cj = comp[static_cast<size_t>(i)];
            if (cj < 0) continue;
            for (auto& bm : botMoves[i]) {
                State ref = makeRefState(masks[static_cast<size_t>(cj)],
                                         masks[static_cast<size_t>(i)], false);
                applyTwist(ref, 0, bm.x);
                bm.toggle = static_cast<uint8_t>(stateParityQ(ref));
            }
        }
        slashToggle.assign(kPairs, 0);
        slashNext.assign(kPairs, 0);
        for (int a = 0; a < kMasks; ++a) {
            for (int b = 0; b < kMasks; ++b) {
                if (maskCorners[static_cast<size_t>(a)] +
                        maskCorners[static_cast<size_t>(b)] != 8)
                    continue;
                State ref = makeRefState(masks[static_cast<size_t>(a)],
                                         masks[static_cast<size_t>(b)], false);
                applySlash(ref);
                size_t pair = static_cast<size_t>(a * kMasks + b);
                slashToggle[pair] = static_cast<uint8_t>(stateParityQ(ref));
                uint16_t top = masks[static_cast<size_t>(a)];
                uint16_t bot = masks[static_cast<size_t>(b)];
                int na = maskId[static_cast<size_t>((top & 0x3F) | ((bot & 0x3F) << 6))];
                int nb =
                    maskId[static_cast<size_t>(((top >> 6) & 0x3F) | (bot & 0xFC0))];
                slashNext[pair] = static_cast<uint16_t>(na * kMasks + nb);
            }
        }
        for (int ta = 0; ta < 2; ++ta) {
            for (int tb = 0; tb < 2; ++tb) {
                int gtop = maskId[ta == 0 ? 0x249 : 0x492];
                int gbot = maskId[tb == 0 ? 0x249 : 0x492];
                State ref = makeRefState(masks[static_cast<size_t>(gtop)],
                                         masks[static_cast<size_t>(gbot)], true);
                UniformState us;
                if (!extractUniform(ref, us)) continue;
                int pref = phase2Parity(us);
                qReq[ta][tb] = stateParityQ(ref) ^ pref ^ 1;
            }
        }
        dist.assign(static_cast<size_t>(kPairs * 2), 255);
        std::vector<int> queue;
        queue.reserve(7356);
        for (int ta = 0; ta < 2; ++ta) {
            for (int tb = 0; tb < 2; ++tb) {
                int gtop = maskId[ta == 0 ? 0x249 : 0x492];
                int gbot = maskId[tb == 0 ? 0x249 : 0x492];
                int g = ((gtop * kMasks + gbot) << 1) | qReq[ta][tb];
                if (dist[static_cast<size_t>(g)] == 255) {
                    dist[static_cast<size_t>(g)] = 0;
                    queue.push_back(g);
                }
            }
        }
        for (size_t qi = 0; qi < queue.size(); ++qi) {
            int st = queue[qi];
            int qq = st & 1;
            int t = st >> 1;
            int b = t % kMasks;
            int a = t / kMasks;
            uint8_t d = dist[static_cast<size_t>(st)];
            for (const auto& m : topMoves[a]) {
                int ni = ((m.to * kMasks + b) << 1) | (qq ^ m.toggle);
                if (dist[static_cast<size_t>(ni)] == 255) {
                    dist[static_cast<size_t>(ni)] = static_cast<uint8_t>(d + 1);
                    queue.push_back(ni);
                }
            }
            for (const auto& m : botMoves[b]) {
                int ni = ((a * kMasks + m.to) << 1) | (qq ^ m.toggle);
                if (dist[static_cast<size_t>(ni)] == 255) {
                    dist[static_cast<size_t>(ni)] = static_cast<uint8_t>(d + 1);
                    queue.push_back(ni);
                }
            }
            int ni = (slashNext[static_cast<size_t>(a * kMasks + b)] << 1) |
                     (qq ^ slashToggle[static_cast<size_t>(a * kMasks + b)]);
            if (dist[static_cast<size_t>(ni)] == 255) {
                dist[static_cast<size_t>(ni)] = static_cast<uint8_t>(d + 1);
                queue.push_back(ni);
            }
        }
    }
};

const std::vector<std::pair<uint16_t, int>>& layerMasks() {
    static const std::vector<std::pair<uint16_t, int>> v = []() {
        std::vector<std::pair<uint16_t, int>> out;
        for (int low = 0; low < 32; ++low) {
            if (low & (low << 1)) continue;
            for (int high = 0; high < 32; ++high) {
                if (high & (high << 1)) continue;
                uint16_t m = static_cast<uint16_t>(low | (high << 6));
                out.push_back({m, popcount12(static_cast<uint16_t>(low)) +
                                      popcount12(static_cast<uint16_t>(high))});
            }
        }
        return out;
    }();
    return v;
}

const std::vector<std::pair<uint8_t, uint8_t>>& cutFreeShapes() {
    static const std::vector<std::pair<uint8_t, uint8_t>> v = []() {
        std::vector<std::pair<uint8_t, uint8_t>> out;
        const auto& lm = layerMasks();
        for (size_t i = 0; i < lm.size(); ++i) {
            for (size_t j = 0; j < lm.size(); ++j) {
                if (lm[i].second + lm[j].second == 8)
                    out.push_back({static_cast<uint8_t>(i), static_cast<uint8_t>(j)});
            }
        }
        return out;
    }();
    return v;
}

class RandomStateGenerator {
public:
    static RandomStateGenerator& instance() {
        static RandomStateGenerator generator;
        return generator;
    }

    std::string scramble(uint64_t seed) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<Move> solution;
        if (!generate(seed, solution)) return {};
        std::vector<Move> inverse = inverseMoves(solution);
        return formatMoves(simplifyMoves(inverse));
    }

private:
    static constexpr int kMasks = CutShapeSpace::kMasks;
    static constexpr uint64_t kLeafBudget = 20000;
    static constexpr uint64_t kPhase1NodeBudget = 4000000;
    static constexpr uint64_t kPhase2NodeCap = 500000;

    RandomStateGenerator() : p2_(pt_, dc_, de_) {
        dc_.build(pt_, true);
        de_.build(pt_, false);
        slashTo_.assign(static_cast<size_t>(kMasks * kMasks), 0);
        for (int a = 0; a < kMasks; ++a) {
            for (int b = 0; b < kMasks; ++b) {
                if (cs_.maskCorners[static_cast<size_t>(a)] +
                        cs_.maskCorners[static_cast<size_t>(b)] != 8)
                    continue;
                slashTo_[static_cast<size_t>(a * kMasks + b)] =
                    cs_.slashNext[static_cast<size_t>(a * kMasks + b)];
            }
        }
        pathMoves_.reserve(32);
        solution_.reserve(40);
    }

    State randomState(uint64_t& rng) {
        const auto& shapes = cutFreeShapes();
        const auto& lm = layerMasks();
        auto sh = shapes[static_cast<size_t>(splitmix64(rng) % shapes.size())];
        uint16_t masks[2] = {lm[sh.first].first, lm[sh.second].first};
        std::array<int, 8> cs{}, es{};
        int nc = 0, ne = 0;
        for (int layer = 0; layer < 2; ++layer) {
            int base = layer * 12;
            uint16_t m = masks[layer];
            for (int i = 0; i < 12; ++i) {
                if ((m >> i) & 1) {
                    cs[static_cast<size_t>(nc++)] = base + i;
                } else if (!((m >> ((i + 11) % 12)) & 1)) {
                    es[static_cast<size_t>(ne++)] = base + i;
                }
            }
        }
        Perm cp = {0, 2, 4, 6, 9, 11, 13, 15};
        Perm ep = {1, 3, 5, 7, 8, 10, 12, 14};
        for (int i = 7; i > 0; --i) {
            int j = static_cast<int>(splitmix64(rng) % static_cast<uint64_t>(i + 1));
            std::swap(cp[static_cast<size_t>(i)], cp[static_cast<size_t>(j)]);
            j = static_cast<int>(splitmix64(rng) % static_cast<uint64_t>(i + 1));
            std::swap(ep[static_cast<size_t>(i)], ep[static_cast<size_t>(j)]);
        }
        State s;
        s.slot.fill(0);
        s.slice = (splitmix64(rng) & 1) != 0;
        for (int i = 0; i < 8; ++i) {
            int slot = cs[static_cast<size_t>(i)];
            int base = slot >= 12 ? 12 : 0;
            int loc = slot - base;
            s.slot[static_cast<size_t>(slot)] = cp[static_cast<size_t>(i)];
            s.slot[static_cast<size_t>(base + (loc + 1) % 12)] = cp[static_cast<size_t>(i)];
        }
        for (int i = 0; i < 8; ++i)
            s.slot[static_cast<size_t>(es[static_cast<size_t>(i)])] = ep[static_cast<size_t>(i)];
        return s;
    }

    bool processLeaf(const State& cur, int topId, int botId) {
        if (++leavesTried_ > kLeafBudget) {
            aborted_ = true;
            return false;
        }
        int ptop = cs_.masks[static_cast<size_t>(topId)] == 0x492 ? 1 : 0;
        int pbot = cs_.masks[static_cast<size_t>(botId)] == 0x492 ? 1 : 0;
        bool slice = cur.slice;
        Perm cp{}, ep{};
        for (int layer = 0; layer < 2; ++layer) {
            int p = layer ? pbot : ptop;
            int base = layer * 12;
            for (int k = 0; k < 4; ++k) {
                uint8_t pc = cur.slot[static_cast<size_t>(base + (p + 3 * k) % 12)];
                if (!isCornerPiece(pc)) return false;
                cp[static_cast<size_t>(layer * 4 + k)] =
                    static_cast<uint8_t>(cornerIndex(pc));
                uint8_t ec =
                    cur.slot[static_cast<size_t>(base + (((p + 2) % 3) + 3 * k) % 12)];
                if (!isEdgePiece(ec)) return false;
                ep[static_cast<size_t>(layer * 4 + k)] =
                    static_cast<uint8_t>(edgeIndex(ec));
            }
        }
        int cpar = 0, epar = 0;
        int cr = rankPermParity(cp, cpar);
        int er = rankPermParity(ep, epar);
        if ((cpar ^ epar ^ ptop ^ pbot) != 1) return false;
        int max2 = 16;
        int h = p2_.heuristic(static_cast<uint16_t>(cr), static_cast<uint16_t>(er), ptop,
                              pbot, slice ? 1 : 0);
        if (h > max2) return false;
        if (p2_.solveRanks(cr, er, ptop, pbot, slice ? 1 : 0, max2, kPhase2NodeCap)) {
            solution_ = pathMoves_;
            for (const auto& m : p2_.sol_) {
                if (m.kind == 0) {
                    solution_.push_back(Move{true, 0, 0});
                } else if (m.kind == 1) {
                    solution_.push_back(
                        Move{false, static_cast<int8_t>(display12(m.x)), 0});
                } else {
                    solution_.push_back(
                        Move{false, 0, static_cast<int8_t>(display12(m.x))});
                }
            }
            return true;
        }
        return false;
    }

    bool dfsPhase1(int topId, int botId, int q, const State& cur, int rem, int lm) {
        if (aborted_) return false;
        if (++phase1Nodes_ > kPhase1NodeBudget) {
            aborted_ = true;
            return false;
        }
        int d = cs_.dist[static_cast<size_t>(((topId * kMasks + botId) << 1) | q)];
        if (d > rem) return false;
        if (d == 0 && rem < 4 && rem != 0) return false;
        if (rem == 0) return processLeaf(cur, topId, botId);
        if (lm != 0) {
            int pair = topId * kMasks + botId;
            int packed = slashTo_[static_cast<size_t>(pair)];
            int nai = packed / kMasks;
            int nbi = packed % kMasks;
            int nq = q ^ cs_.slashToggle[static_cast<size_t>(pair)];
            int nd = cs_.dist[static_cast<size_t>(((nai * kMasks + nbi) << 1) | nq)];
            if (nd < rem) {
                State ns = cur;
                applySlash(ns);
                pathMoves_.push_back(Move{true, 0, 0});
                if (dfsPhase1(nai, nbi, nq, ns, rem - 1, 0)) return true;
                pathMoves_.pop_back();
                if (aborted_) return false;
            }
        }
        if (lm != 1 && lm != 2) {
            for (const auto& tm : cs_.topMoves[topId]) {
                int nq = q ^ tm.toggle;
                int nd =
                    cs_.dist[static_cast<size_t>(((tm.to * kMasks + botId) << 1) | nq)];
                if (nd > rem) break;
                if (nd >= rem) continue;
                State ns = cur;
                applyTwist(ns, tm.x, 0);
                pathMoves_.push_back(
                    Move{false, static_cast<int8_t>(display12(tm.x)), 0});
                if (dfsPhase1(tm.to, botId, nq, ns, rem - 1, 1)) return true;
                pathMoves_.pop_back();
                if (aborted_) return false;
            }
        }
        if (lm != 2) {
            for (const auto& bm : cs_.botMoves[botId]) {
                if (bm.x <= 6) break;
                int nq = q ^ bm.toggle;
                int nd =
                    cs_.dist[static_cast<size_t>(((topId * kMasks + bm.to) << 1) | nq)];
                if (nd > rem) break;
                if (nd >= rem) continue;
                State ns = cur;
                applyTwist(ns, 0, bm.x);
                pathMoves_.push_back(
                    Move{false, 0, static_cast<int8_t>(display12(bm.x))});
                if (dfsPhase1(topId, bm.to, nq, ns, rem - 1, 2)) return true;
                pathMoves_.pop_back();
                if (aborted_) return false;
            }
        }
        return false;
    }

    bool generate(uint64_t seed, std::vector<Move>& solution) {
        uint64_t rng = seed ? seed : 0x5a17c0deULL;
        for (int attempt = 0; attempt < 64; ++attempt) {
            State target = randomState(rng);
            Shape sh0 = shapeOf(target);
            int ti = cs_.maskId[sh0.top];
            int bi = cs_.maskId[sh0.bot];
            if (ti < 0 || bi < 0) continue;
            int q0 = stateParityQ(target);
            int d0 = cs_.dist[static_cast<size_t>(((ti * kMasks + bi) << 1) | q0)];
            if (d0 == 255) continue;
            aborted_ = false;
            leavesTried_ = 0;
            phase1Nodes_ = 0;
            for (int l1 = d0; l1 <= 30; ++l1) {
                pathMoves_.clear();
                solution_.clear();
                if (dfsPhase1(ti, bi, q0, target, l1, 3)) {
                    solution = solution_;
                    return true;
                }
                if (aborted_) break;
            }
        }
        return false;
    }

    std::mutex mutex_;
    CutShapeSpace cs_;
    PermTables pt_;
    DistTable dc_;
    DistTable de_;
    Phase2Solver p2_;
    std::vector<uint16_t> slashTo_;
    std::vector<Move> pathMoves_;
    std::vector<Move> solution_;
    uint64_t leavesTried_ = 0;
    uint64_t phase1Nodes_ = 0;
    bool aborted_ = false;
};

} // namespace

std::string randomScramble(int length, uint64_t seed) {
    (void)length;
    return RandomStateGenerator::instance().scramble(seed);
}

} // namespace cube::sq1
