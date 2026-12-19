#include "cube/sq1.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <limits>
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

uint64_t splitmix64(uint64_t& x) {
    uint64_t z = (x += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

} // namespace

std::string randomScramble(int length, uint64_t seed) {
    if (length <= 0) length = 16;
    if (length > 10000) length = 10000;
    uint64_t rng = seed ? seed : 0x5a17c0deULL;
    State s = State::solved();
    std::vector<Move> out;
    int twists = 0;
    int guard = 0;
    while (twists < length && guard++ < length * 20 + 100) {
        int x = display12(static_cast<int>(splitmix64(rng) % 12));
        int y = display12(static_cast<int>(splitmix64(rng) % 12));
        if (x == 0 && y == 0) x = (splitmix64(rng) & 1) ? 3 : -3;
        // Avoid pointless identity twists and long runs without a slash, while
        // still allowing arbitrary intermediate shapes.
        applyTwist(s, x, y);
        out.push_back(Move{false, static_cast<int8_t>(x), static_cast<int8_t>(y)});
        ++twists;
        bool wantSlash = (splitmix64(rng) % 100) < 75;
        if (wantSlash && canApplySlash(s)) {
            applySlash(s);
            out.push_back(Move{true, 0, 0});
        } else if (!canApplySlash(s)) {
            // Try a small random twist on the next loop; a slash is inserted as
            // soon as the cuts become free.
            int tries = 0;
            while (!canApplySlash(s) && tries++ < 8) {
                int ax = display12(static_cast<int>(splitmix64(rng) % 12));
                int ay = display12(static_cast<int>(splitmix64(rng) % 12));
                if (ax == 0 && ay == 0) ax = 3;
                applyTwist(s, ax, ay);
                out.push_back(Move{false, static_cast<int8_t>(ax), static_cast<int8_t>(ay)});
                ++twists;
            }
            if (canApplySlash(s)) {
                applySlash(s);
                out.push_back(Move{true, 0, 0});
            }
        }
    }
    return formatMoves(simplifyMoves(out));
}

} // namespace cube::sq1
