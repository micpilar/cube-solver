#include "cube/nxn.hpp"

#include "cube/cube.hpp"
#include "cube/nxn_model.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <tuple>

namespace cube::nxn {
namespace {

Vec3 rotate90(Vec3 v, int axis, int dir) {
    if (axis == 0) return dir > 0 ? Vec3{v.x, -v.z, v.y} : Vec3{v.x, v.z, -v.y};
    if (axis == 1) return dir > 0 ? Vec3{v.z, v.y, -v.x} : Vec3{-v.z, v.y, v.x};
    return dir > 0 ? Vec3{-v.y, v.x, v.z} : Vec3{v.y, -v.x, v.z};
}

Vec3 rotateN(Vec3 v, int axis, int q) {
    q = ((q % 4) + 4) % 4;
    if (q == 3) return rotate90(v, axis, -1);
    for (int i = 0; i < q; ++i) v = rotate90(v, axis, 1);
    return v;
}

int coordOf(const Vec3& v, int axis) { return axis == 0 ? v.x : (axis == 1 ? v.y : v.z); }

struct FaceSpec {
    int axis;
    int sign;
    int side;
};
constexpr FaceSpec FACE_SPEC[6] = {
    {1, -1, +1}, // U
    {0, -1, +1}, // R
    {2, -1, +1}, // F
    {1, +1, -1}, // D
    {0, +1, -1}, // L
    {2, +1, -1}, // B
};

void effectiveLayer(const Move& m, int N, int& face, uint32_t& depth, uint32_t& width,
                    uint8_t& power) {
    if (m.kind == Move::Kind::Rotation) {
        int axis = -1;
        if (m.face == 1) axis = 0;      // x behaves like R
        else if (m.face == 0) axis = 1; // y behaves like U
        else if (m.face == 2) axis = 2; // z behaves like F
        face = axis == 0 ? 1 : (axis == 1 ? 0 : 2);
        depth = 1;
        width = static_cast<uint32_t>(N);
    } else {
        face = m.face;
        depth = m.depth;
        width = m.width;
    }
    power = static_cast<uint8_t>((((m.power - 1) % 4 + 4) % 4) + 1);
}

uint64_t geometryKey(const Move& m, int N) {
    int face;
    uint32_t depth, width;
    uint8_t power;
    effectiveLayer(m, N, face, depth, width, power);
    uint64_t k = static_cast<uint64_t>(face & 7);
    k |= static_cast<uint64_t>(depth) << 4;
    k |= static_cast<uint64_t>(width) << 28;
    k |= static_cast<uint64_t>(power & 3) << 52;
    return k;
}

bool validLayerShape(uint64_t N, int face, uint64_t depth, uint64_t width) {
    if (face < 0 || face > 5) return false;
    if (depth < 1 || width < 1) return false;
    if (depth > N || width > N) return false;
    if (depth + width - 1 > N) return false;
    return true;
}

void skipNoise(std::string_view s, size_t& i) {
    while (i < s.size()) {
        unsigned char ch = static_cast<unsigned char>(s[i]);
        if (std::isspace(ch) || ch == '(' || ch == ')' || ch == '[' || ch == ']' || ch == ',' ||
            ch == ';')
            ++i;
        else if (ch == '/' && i + 1 < s.size() && s[i + 1] == '/') {
            while (i < s.size() && s[i] != '\n') ++i;
        } else
            break;
    }
}

bool parseUIntStrict(std::string_view s, uint64_t& out) {
    if (s.empty()) return false;
    uint64_t v = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        uint64_t d = static_cast<uint64_t>(c - '0');
        if (v > (std::numeric_limits<uint64_t>::max() - d) / 10) return false;
        v = v * 10 + d;
    }
    out = v;
    return true;
}

int legacyOrientationMapBase(int ori, int face, uint8_t power) {
    int tok = makeToken(face, power);
    int mapped = orientationMapToken(ori, tok);
    return tokenBase(mapped);
}

int legacyRotationToken(const Move& m) {
    int axis = (m.face == 1) ? 0 : (m.face == 0) ? 1 : 2; // x/y/z as stored
    return makeToken(ROTATION_BASE + axis, m.power);
}

} // namespace

bool validateSize(uint64_t N, std::string* err) {
    if (N < 2) {
        if (err) *err = "cube size must be at least 2";
        return false;
    }
    // Facelets are indexed with int, so the only size limit is arithmetic
    // addressability rather than an arbitrary cube-size cap.
    if (N > static_cast<uint64_t>(std::numeric_limits<int>::max()) / 6ULL) {
        if (err) *err = "cube size is too large to index facelets";
        return false;
    }
    uint64_t sixN = 6ULL * N;
    if (N > static_cast<uint64_t>(std::numeric_limits<int>::max()) / sixN) {
        if (err) *err = "cube size is too large to index facelets";
        return false;
    }
    return true;
}

uint32_t Geometry::stickerIndex(const Vec3& pos, const Vec3& normal) const {
    for (size_t i = 0; i < stickers.size(); ++i)
        if (stickers[i].pos == pos && stickers[i].normal == normal)
            return static_cast<uint32_t>(i);
    return UINT32_MAX;
}

std::vector<uint32_t> Geometry::buildMovePerm(const Move& m) const {
    std::vector<uint32_t> perm(static_cast<size_t>(facelets));
    for (int i = 0; i < facelets; ++i) perm[static_cast<size_t>(i)] = static_cast<uint32_t>(i);
    int face;
    uint32_t depth, width;
    uint8_t power;
    effectiveLayer(m, N, face, depth, width, power);
    if (!validLayerShape(static_cast<uint64_t>(N), face, depth, width)) return perm;
    const FaceSpec& fs = FACE_SPEC[face];
    std::set<int> layerCoords;
    for (uint32_t k = depth; k < depth + width; ++k) {
        int kk = static_cast<int>(k);
        int c = fs.side > 0 ? (N - 1) - 2 * (kk - 1) : -(N - 1) + 2 * (kk - 1);
        layerCoords.insert(c);
    }
    int p = static_cast<int>(power) % 4;
    int q;
    if (p == 1) q = fs.sign;
    else if (p == 2) q = 2;
    else if (p == 3) q = 4 - fs.sign;
    else q = 0;
    q = ((q % 4) + 4) % 4;
    if (q == 0) return perm;

    struct Key {
        int x, y, z, nx, ny, nz;
        bool operator==(const Key& o) const = default;
    };
    struct KeyHash {
        size_t operator()(const Key& k) const {
            uint64_t h = 1469598103934665603ULL;
            auto mix = [&](int v) {
                h ^= static_cast<uint32_t>(v);
                h *= 1099511628211ULL;
            };
            mix(k.x); mix(k.y); mix(k.z); mix(k.nx); mix(k.ny); mix(k.nz);
            return static_cast<size_t>(h);
        }
    };
    std::unordered_map<Key, int, KeyHash> indexOf;
    indexOf.reserve(static_cast<size_t>(facelets) * 2);
    for (int i = 0; i < facelets; ++i) {
        const auto& st = stickers[static_cast<size_t>(i)];
        indexOf[{st.pos.x, st.pos.y, st.pos.z, st.normal.x, st.normal.y, st.normal.z}] = i;
    }
    for (int i = 0; i < facelets; ++i) {
        const StickerGeom& st = stickers[static_cast<size_t>(i)];
        int c = coordOf(st.pos, fs.axis);
        if (!layerCoords.count(c)) continue;
        Vec3 np = rotateN(st.pos, fs.axis, q);
        Vec3 nn = rotateN(st.normal, fs.axis, q);
        auto it = indexOf.find({np.x, np.y, np.z, nn.x, nn.y, nn.z});
        if (it == indexOf.end()) continue;
        perm[static_cast<size_t>(it->second)] = static_cast<uint32_t>(i);
    }
    return perm;
}

const std::vector<uint32_t>& Geometry::movePerm(const Move& m) const {
    uint64_t key = geometryKey(m, N);
    auto it = moveCache.find(key);
    if (it != moveCache.end()) return it->second;
    std::vector<uint32_t> perm = buildMovePerm(m);
    auto res = moveCache.emplace(key, std::move(perm));
    return res.first->second;
}

const Geometry* geometryFor(uint64_t N) {
    if (!validateSize(N, nullptr)) return nullptr;
    static std::map<uint64_t, std::unique_ptr<Geometry>> cache;
    auto it = cache.find(N);
    if (it != cache.end()) return it->second.get();
    auto g = std::make_unique<Geometry>();
    int n = static_cast<int>(N);
    g->N = n;
    g->facelets = 6 * n * n;
    g->stickers.reserve(static_cast<size_t>(g->facelets));
    auto vals = [&](int i) { return (n - 1) - 2 * i; };
    for (int face = 0; face < 6; ++face) {
        for (int r = 0; r < n; ++r) {
            for (int c = 0; c < n; ++c) {
                int v = vals(r);
                int h = vals(c);
                StickerGeom st;
                st.face = static_cast<uint8_t>(face);
                st.row = static_cast<uint32_t>(r);
                st.col = static_cast<uint32_t>(c);
                switch (face) {
                case 0:
                    st.pos = {-h, n - 1, -v};
                    st.normal = {0, 1, 0};
                    break;
                case 1:
                    st.pos = {n - 1, v, h};
                    st.normal = {1, 0, 0};
                    break;
                case 2:
                    st.pos = {-h, v, n - 1};
                    st.normal = {0, 0, 1};
                    break;
                case 3:
                    st.pos = {-h, -(n - 1), v};
                    st.normal = {0, -1, 0};
                    break;
                case 4:
                    st.pos = {-(n - 1), v, -h};
                    st.normal = {-1, 0, 0};
                    break;
                default:
                    st.pos = {h, v, -(n - 1)};
                    st.normal = {0, 0, -1};
                    break;
                }
                g->stickers.push_back(st);
            }
        }
    }
    Geometry* raw = g.get();
    cache.emplace(N, std::move(g));
    return raw;
}

const Geometry& geometry(int N) {
    const Geometry* g = geometryFor(static_cast<uint64_t>(N));
    if (!g) throw std::invalid_argument("invalid cube size");
    return *g;
}

State State::solved(int N) {
    State s;
    s.N = N;
    int n = N;
    s.f.resize(static_cast<size_t>(6LL * n * n));
    for (int face = 0; face < 6; ++face)
        for (int i = 0; i < n * n; ++i)
            s.f[static_cast<size_t>(face * n * n + i)] = static_cast<uint8_t>(face);
    return s;
}

bool State::isSolved() const {
    if (N < 2) return false;
    int n2 = N * N;
    if (static_cast<int64_t>(f.size()) != 6LL * n2) return false;
    for (int face = 0; face < 6; ++face)
        for (int i = 0; i < n2; ++i)
            if (f[static_cast<size_t>(face * n2 + i)] != face) return false;
    return true;
}

bool State::isFaceUniform() const {
    if (N < 2) return false;
    int n2 = N * N;
    if (static_cast<int64_t>(f.size()) != 6LL * n2) return false;
    for (int face = 0; face < 6; ++face) {
        uint8_t c = f[static_cast<size_t>(face * n2)];
        for (int i = 1; i < n2; ++i)
            if (f[static_cast<size_t>(face * n2 + i)] != c) return false;
    }
    return true;
}

State applyMove(const State& s, const Move& m) {
    State out = s;
    applyMoveInPlace(out, m);
    return out;
}

void applyMoveInPlace(State& s, const Move& m) {
    const Geometry& g = geometry(s.N);
    const auto& perm = g.movePerm(m);
    std::vector<uint8_t> old = s.f;
    for (int i = 0; i < g.facelets; ++i)
        s.f[static_cast<size_t>(i)] = old[perm[static_cast<size_t>(i)]];
}

State applyMoves(const State& s, const std::vector<Move>& moves) {
    State out = s;
    for (const auto& m : moves) applyMoveInPlace(out, m);
    return out;
}

std::vector<Move> inverseMoves(const std::vector<Move>& moves) {
    std::vector<Move> out;
    out.reserve(moves.size());
    for (auto it = moves.rbegin(); it != moves.rend(); ++it) {
        Move inv = *it;
        inv.power = static_cast<uint8_t>(inv.power == 2 ? 2 : 4 - inv.power);
        out.push_back(inv);
    }
    return out;
}

bool applyMovesRepeated(State& s, const std::vector<Move>& moves, int count,
                        std::string* err) {
    if (count < 0) {
        if (err) *err = "repeat count must be non-negative";
        return false;
    }
    for (int i = 0; i < count; ++i) {
        for (const Move& m : moves) {
            applyMoveInPlace(s, m);
        }
    }
    return true;
}

std::vector<Move> simplifyMoves(const std::vector<Move>& moves) {
    std::vector<Move> out;
    out.reserve(moves.size());
    for (const auto& m : moves) {
        if (!out.empty()) {
            Move& last = out.back();
            bool sameLayer = last.kind == Move::Kind::Layer && m.kind == Move::Kind::Layer &&
                             last.face == m.face && last.depth == m.depth &&
                             last.width == m.width;
            bool sameRot = last.kind == Move::Kind::Rotation && m.kind == Move::Kind::Rotation &&
                           last.face == m.face;
            if (sameLayer || sameRot) {
                int sum = (static_cast<int>(last.power) + static_cast<int>(m.power)) % 4;
                if (sum == 0) {
                    out.pop_back();
                } else {
                    last.power = static_cast<uint8_t>(sum);
                }
                continue;
            }
        }
        out.push_back(m);
    }
    return out;
}

bool parseMoves(std::string_view text, int N, std::vector<Move>& out, std::string* err) {
    out.clear();
    auto fail = [&](size_t pos, const std::string& msg) {
        if (err) *err = msg + " at position " + std::to_string(pos);
        out.clear();
        return false;
    };
    if (N < 2) return fail(0, "cube size must be at least 2");
    size_t i = 0;
    while (true) {
        skipNoise(text, i);
        if (i >= text.size()) break;
        size_t start = i;
        char ch = text[i];
        if (ch == '/') return fail(i, "unexpected '/' in NxN notation");

        bool isRotation = false;
        bool isLegacySlice = false;
        int face = -1;
        uint64_t depth = 1;
        uint64_t width = 1;

        if (ch == 'M' || ch == 'm' || ch == 'E' || ch == 'e' || ch == 'S' || ch == 's') {
            if (N != 3)
                return fail(i, "M/E/S slice notation is defined for 3x3x3 only; use layer notation such as 2R");
            char u = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
            // On 3x3 the middle slice is the second layer from the opposite face:
            // M = second layer from L, E = second from D, S = second from F.
            face = (u == 'M') ? 4 : (u == 'E') ? 3 : 2;
            depth = 2;
            width = 1;
            isLegacySlice = true;
            ++i;
        } else if (std::isdigit(static_cast<unsigned char>(ch))) {
            size_t j = i;
            while (j < text.size() && std::isdigit(static_cast<unsigned char>(text[j]))) ++j;
            uint64_t num = 0;
            if (!parseUIntStrict(text.substr(i, j - i), num))
                return fail(i, "invalid layer number");
            i = j;
            bool isRange = false;
            uint64_t endNum = num;
            if (i < text.size() && text[i] == '-') {
                isRange = true;
                ++i;
                size_t k = i;
                while (k < text.size() && std::isdigit(static_cast<unsigned char>(text[k]))) ++k;
                if (i == k) return fail(i, "expected layer range end");
                if (!parseUIntStrict(text.substr(i, k - i), endNum))
                    return fail(i, "invalid layer range");
                i = k;
                if (endNum < num) return fail(start, "invalid layer range");
            }
            if (i >= text.size()) return fail(i, "expected face letter after layer number");
            ch = text[i];
            if (ch == 'x' || ch == 'X' || ch == 'y' || ch == 'Y' || ch == 'z' || ch == 'Z')
                return fail(start, "rotations cannot take a layer number");
            int f = faceOf(ch);
            if (f < 0) return fail(i, std::string("unexpected character '") + ch + "'");
            bool lower = std::islower(static_cast<unsigned char>(ch)) != 0;
            ++i;
            bool hasW = false;
            if (i < text.size() && (text[i] == 'w' || text[i] == 'W')) {
                hasW = true;
                ++i;
            }
            face = f;
            if (isRange) {
                if (!(hasW || lower))
                    return fail(start, "layer ranges require a wide suffix (for example 2-3Rw)");
                depth = num;
                width = endNum - num + 1;
            } else if (hasW || lower) {
                depth = 1;
                width = num;
            } else {
                depth = num;
                width = 1;
            }
        } else if (ch == 'x' || ch == 'X' || ch == 'y' || ch == 'Y' || ch == 'z' ||
                   ch == 'Z') {
            char l = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            isRotation = true;
            face = (l == 'x') ? 1 : (l == 'y') ? 0 : 2;
            ++i;
        } else {
            int f = faceOf(ch);
            if (f < 0)
                return fail(i, std::string("unexpected character '") + ch + "'");
            bool lower = std::islower(static_cast<unsigned char>(ch)) != 0;
            ++i;
            bool hasW = false;
            if (i < text.size() && (text[i] == 'w' || text[i] == 'W')) {
                hasW = true;
                ++i;
            }
            face = f;
            if (hasW || lower) {
                depth = 1;
                width = 2;
            } else {
                depth = 1;
                width = 1;
            }
        }

        uint8_t power = 1;
        if (i < text.size() && text[i] == '2') {
            power = 2;
            ++i;
            if (i < text.size() && text[i] == '\'') ++i;
        } else if (i < text.size() && text[i] == '\'') {
            power = 3;
            ++i;
        } else if (i + 2 < text.size() &&
                   static_cast<unsigned char>(text[i]) == 0xE2 &&
                   static_cast<unsigned char>(text[i + 1]) == 0x80 &&
                   static_cast<unsigned char>(text[i + 2]) == 0x99) {
            power = 3;
            i += 3;
        } else if (i + 2 < text.size() &&
                   static_cast<unsigned char>(text[i]) == 0xE2 &&
                   static_cast<unsigned char>(text[i + 1]) == 0x80 &&
                   static_cast<unsigned char>(text[i + 2]) == 0xB2) {
            power = 3;
            i += 3;
        } else if (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i]))) {
            return fail(i, "only '2' is a valid move suffix");
        }

        if (isRotation) {
            Move m;
            m.kind = Move::Kind::Rotation;
            m.face = static_cast<uint8_t>(face);
            m.depth = 1;
            m.width = 1;
            m.power = power;
            out.push_back(m);
        } else {
            (void)isLegacySlice;
            if (!validLayerShape(static_cast<uint64_t>(N), face, depth, width))
                return fail(start, "move layer is out of range for cube size " +
                                      std::to_string(N));
            Move m;
            m.kind = Move::Kind::Layer;
            m.face = static_cast<uint8_t>(face);
            m.depth = static_cast<uint32_t>(depth);
            m.width = static_cast<uint32_t>(width);
            m.power = power;
            out.push_back(m);
        }
    }
    return true;
}
bool normalizeAlg(std::string_view text, int N, std::vector<Move>& out, std::string* err) {
    std::vector<Move> raw;
    if (!parseMoves(text, N, raw, err)) return false;
    int ori = 0;
    out.clear();
    out.reserve(raw.size());
    for (const Move& m : raw) {
        if (m.kind == Move::Kind::Rotation) {
            int tok = legacyRotationToken(m);
            ori = nextOrientation(ori, tok);
            continue;
        }
        int mappedToken = orientationMapToken(ori, makeToken(m.face, m.power));
        Move mapped = m;
        mapped.face = static_cast<uint8_t>(tokenBase(mappedToken));
        mapped.power = static_cast<uint8_t>(tokenPower(mappedToken));
        mapped.kind = Move::Kind::Layer;
        out.push_back(mapped);
    }
    return true;
}

std::string formatMove(const Move& m) {
    static const char* F = "URFDLB";
    static const char* R = "xyz";
    std::string s;
    if (m.kind == Move::Kind::Rotation) {
        int axis = (m.face == 1) ? 0 : (m.face == 0) ? 1 : 2;
        s.push_back(R[axis]);
    } else if (m.depth != 1 && m.width > 1) {
        s = std::to_string(m.depth) + "-" + std::to_string(m.depth + m.width - 1);
        s.push_back(F[m.face % 6]);
        s.push_back('w');
    } else if (m.depth != 1) {
        s = std::to_string(m.depth);
        s.push_back(F[m.face % 6]);
    } else {
        if (m.width == 2) {
            s.push_back(F[m.face % 6]);
            s.push_back('w');
        } else if (m.width > 2) {
            s = std::to_string(m.width);
            s.push_back(F[m.face % 6]);
            s.push_back('w');
        } else {
            s.push_back(F[m.face % 6]);
        }
    }
    if (m.power == 2) s.push_back('2');
    else if (m.power == 3) s.push_back('\'');
    return s;
}
std::string formatMoves(const std::vector<Move>& moves) {
    std::string s;
    for (size_t i = 0; i < moves.size(); ++i) {
        if (i) s.push_back(' ');
        s += formatMove(moves[i]);
    }
    return s;
}

bool parseScramble(std::string_view text, int N, State& out, std::vector<Move>* applied,
                   std::string* err) {
    if (!validateSize(static_cast<uint64_t>(N), err)) return false;
    std::vector<Move> norm;
    if (!normalizeAlg(text, N, norm, err)) return false;
    State s = State::solved(N);
    for (const Move& m : norm) applyMoveInPlace(s, m);
    out = std::move(s);
    if (applied) *applied = norm;
    return true;
}

std::string stateToString(const State& s) {
    static const char* F = "URFDLB";
    std::string out;
    out.resize(s.f.size());
    for (size_t i = 0; i < s.f.size(); ++i) out[i] = F[s.f[i] % 6];
    return out;
}

bool parseState(std::string_view text, int N, State& out, std::string* err) {
    if (!validateSize(static_cast<uint64_t>(N), err)) return false;
    std::string compact;
    compact.reserve(text.size());
    for (char c : text) {
        if (std::isspace(static_cast<unsigned char>(c))) continue;
        char u = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        switch (u) {
        case 'U': case 'R': case 'F': case 'D': case 'L': case 'B':
        case 'W': case 'Y': case 'G': case 'O':
            compact.push_back(u);
            break;
        default:
            if (err) *err = std::string("unexpected facelet character '") + c + "'";
            return false;
        }
    }
    size_t want = static_cast<size_t>(6LL * N * N);
    if (compact.size() != want) {
        if (err)
            *err = "facelet string must contain exactly " + std::to_string(want) +
                   " letters for a " + std::to_string(N) + "x" + std::to_string(N) + "x" +
                   std::to_string(N) + " cube (got " + std::to_string(compact.size()) + ")";
        return false;
    }
    State s;
    s.N = N;
    s.f.resize(want);
    for (size_t i = 0; i < want; ++i) {
        int v = 0;
        switch (compact[i]) {
        case 'U': case 'W': v = 0; break;
        case 'R': v = 1; break;
        case 'F': case 'G': v = 2; break;
        case 'D': case 'Y': v = 3; break;
        case 'L': case 'O': v = 4; break;
        case 'B': v = 5; break;
        default: v = 0; break;
        }
        s.f[i] = static_cast<uint8_t>(v);
    }
    out = std::move(s);
    return true;
}

bool isValidState(const State& s, std::string* err) {
    auto fail = [&](const std::string& msg) {
        if (err) *err = msg;
        return false;
    };
    if (s.N < 2) return fail("invalid cube size");
    int N = s.N;
    int n2 = N * N;
    if (static_cast<int64_t>(s.f.size()) != 6LL * n2)
        return fail("facelet array has wrong length for cube size");
    int counts[6] = {};
    for (uint8_t c : s.f) {
        if (c >= 6) return fail("facelet colour out of range");
        ++counts[c];
    }
    for (int c = 0; c < 6; ++c)
        if (counts[c] != n2)
            return fail("each color must appear exactly " + std::to_string(n2) +
                        " times (color " + std::to_string(c) + " appears " +
                        std::to_string(counts[c]) + " times)");

    const Model& m = modelRef(N);

    // ------------------------------------------------------------------
    // Corners
    // ------------------------------------------------------------------
    int cp[8] = {};
    bool usedCorner[8] = {};
    int coSum = 0;
    for (int i = 0; i < 8; ++i) {
        uint8_t arr[3] = {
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
        if (ori < 0) return fail("corner at position " + std::to_string(i) + " has no U/D color");
        uint8_t a = arr[(ori + 1) % 3];
        uint8_t b = arr[(ori + 2) % 3];
        int found = -1;
        for (int j = 0; j < 8; ++j) {
            uint8_t pc0 = static_cast<uint8_t>(cornerFacelet[j][0] / 9);
            uint8_t pc1 = static_cast<uint8_t>(cornerFacelet[j][1] / 9);
            uint8_t pc2 = static_cast<uint8_t>(cornerFacelet[j][2] / 9);
            if (pc0 == arr[ori] && pc1 == a && pc2 == b) {
                found = j;
                break;
            }
        }
        if (found < 0)
            return fail("corner at position " + std::to_string(i) +
                        " has an impossible color combination");
        if (usedCorner[found]) return fail("duplicate corner piece " + std::to_string(found));
        usedCorner[found] = true;
        cp[i] = found;
        coSum += ori;
    }
    if (coSum % 3 != 0) return fail("corner twist sum is not divisible by 3");

    if (N == 2) return true;

    // ------------------------------------------------------------------
    // Wing / midge orbits
    // ------------------------------------------------------------------
    std::vector<std::vector<int>> wingCur(m.wingOrbits.size());
    int wingEoSum = 0;
    for (size_t oi = 0; oi < m.wingOrbits.size(); ++oi) {
        const WingOrbit& orb = m.wingOrbits[oi];
        const size_t sz = orb.slots.size();
        std::vector<int> homeKey(sz, -1);
        std::vector<std::array<int, 2>> homePair(sz);
        auto pairKey = [](int a, int b) { return a * 6 + b; };
        for (size_t i = 0; i < sz; ++i) {
            const WingSlot& ws = m.wingSlots[static_cast<size_t>(orb.slots[i])];
            homePair[i] = {ws.faceColor[0], ws.faceColor[1]};
            int key = orb.midge ? pairKey(std::min(ws.faceColor[0], ws.faceColor[1]),
                                           std::max(ws.faceColor[0], ws.faceColor[1]))
                                 : pairKey(ws.faceColor[0], ws.faceColor[1]);
            homeKey[i] = key;
        }
        std::vector<int> cur(sz, -1);
        std::vector<bool> used(sz, false);
        for (size_t i = 0; i < sz; ++i) {
            const WingSlot& ws = m.wingSlots[static_cast<size_t>(orb.slots[i])];
            uint8_t c0 = s.f[static_cast<size_t>(ws.sticker[0])];
            uint8_t c1 = s.f[static_cast<size_t>(ws.sticker[1])];
            if (c0 == c1)
                return fail("wing at position " + std::to_string(i) +
                            " has an impossible color combination");
            int key = orb.midge ? pairKey(std::min<int>(c0, c1), std::max<int>(c0, c1))
                                 : pairKey(c0, c1);
            int found = -1;
            for (size_t j = 0; j < sz; ++j)
                if (homeKey[j] == key) {
                    found = static_cast<int>(j);
                    break;
                }
            if (found < 0)
                return fail("wing at position " + std::to_string(i) +
                            " has an impossible color combination");
            if (used[static_cast<size_t>(found)])
                return fail("duplicate wing piece in orbit " + std::to_string(oi));
            used[static_cast<size_t>(found)] = true;
            cur[i] = found;
            if (orb.midge) {
                const auto& hp = homePair[static_cast<size_t>(found)];
                int flipped = !(hp[0] == c0 && hp[1] == c1);
                wingEoSum += flipped;
            }
        }
        wingCur[oi] = std::move(cur);
    }
    if (wingEoSum % 2 != 0) return fail("wing flip sum is not even");

    // ------------------------------------------------------------------
    // Centre orbits
    // ------------------------------------------------------------------
    int fixedColorsAtFace[6] = {-1, -1, -1, -1, -1, -1};
    for (size_t oi = 0; oi < m.centerOrbits.size(); ++oi) {
        const CenterOrbit& orb = m.centerOrbits[oi];
        int orbitCounts[6] = {};
        for (int sl : orb.slots) {
            const CenterSlot& cs = m.centerSlots[static_cast<size_t>(sl)];
            uint8_t color = s.f[static_cast<size_t>(cs.sticker)];
            ++orbitCounts[color];
        }
        for (int c = 0; c < 6; ++c) {
            if (orbitCounts[c] != orb.targetCounts[static_cast<size_t>(c)])
                return fail("centre colour counts are impossible in orbit " +
                            std::to_string(oi));
        }
        if (orb.fixed) {
            // Slots are sorted by solved face colour (0..5).
            for (int f = 0; f < 6; ++f) {
                const CenterSlot& cs =
                    m.centerSlots[static_cast<size_t>(orb.slots[static_cast<size_t>(f)])];
                fixedColorsAtFace[f] = s.f[static_cast<size_t>(cs.sticker)];
            }
            static const int opp[6] = {3, 4, 5, 0, 1, 2};
            for (int f = 0; f < 6; ++f)
                if (fixedColorsAtFace[opp[f]] != opp[fixedColorsAtFace[f]])
                    return fail("fixed centre pieces do not form a cube orientation");
            static const Vec3 fnorm[6] = {{0, 1, 0}, {1, 0, 0}, {0, 0, 1},
                                          {0, -1, 0}, {-1, 0, 0}, {0, 0, -1}};
            int invColor[6] = {};
            for (int f = 0; f < 6; ++f) invColor[fixedColorsAtFace[f]] = f;
            Vec3 vx = fnorm[invColor[1]];
            Vec3 vy = fnorm[invColor[0]];
            Vec3 vz = fnorm[invColor[2]];
            auto crossv = [](const Vec3& a, const Vec3& b) {
                return Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z,
                            a.x * b.y - a.y * b.x};
            };
            auto dotv = [](const Vec3& a, const Vec3& b) {
                return a.x * b.x + a.y * b.y + a.z * b.z;
            };
            int det = dotv(crossv(vx, vy), vz);
            if (det != 1)
                return fail("fixed centre pieces do not form a cube orientation");
        }
    }

    // ------------------------------------------------------------------
    // Permutation parity invariant
    // ------------------------------------------------------------------
    const int bits = m.parityBits;
    std::vector<uint8_t> vec(static_cast<size_t>(bits), 0);
    vec[0] = static_cast<uint8_t>(permParity(cp, 8) & 1);
    for (size_t oi = 0; oi < m.wingOrbits.size(); ++oi)
        vec[1 + oi] = static_cast<uint8_t>(permParity(wingCur[oi]) & 1);
    if (m.fixedCenterOrbit >= 0) {
        std::vector<int> curFace(6);
        for (int f = 0; f < 6; ++f) curFace[static_cast<size_t>(f)] = fixedColorsAtFace[f];
        vec[static_cast<size_t>(bits - 1)] =
            static_cast<uint8_t>(permParity(curFace) & 1);
    }
    for (size_t bi = 0; bi < m.parityBasis.size(); ++bi) {
        int pivot = m.parityPivots[bi];
        if (!vec[static_cast<size_t>(pivot)]) continue;
        for (int k = pivot; k < bits; ++k)
            vec[static_cast<size_t>(k)] ^= m.parityBasis[bi][static_cast<size_t>(k)];
    }
    for (int bit = 0; bit < bits; ++bit)
        if (vec[static_cast<size_t>(bit)])
            return fail("corner/edge/center permutation parity is inconsistent");
    return true;
}
std::string randomScramble(int N, int length, uint64_t seed) {
    if (N < 2) return std::string();
    if (length <= 0) {
        if (N == 2) length = 11;
        else if (N == 3) length = 20;
        else length = 8 * N;
    }
    if (length > 10000) length = 10000;
    auto next = [&]() {
        seed += 0x9e3779b97f4a7c15ULL;
        uint64_t z = seed;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return z ^ (z >> 31);
    };
    std::vector<Move> moves;
    moves.reserve(static_cast<size_t>(length));
    int maxWidth = N / 2;
    if (maxWidth < 1) maxWidth = 1;
    int maxInner = maxWidth;
    if (N % 2 == 1 && maxInner >= (N + 1) / 2) maxInner = (N - 1) / 2;
    for (int i = 0; i < length; ++i) {
        Move m;
        int mode = 0;
        if (N > 2) {
            int r = static_cast<int>(next() % 10);
            if (r < 5) mode = 0;
            else if (r < 9 && maxWidth >= 2) mode = 1;
            else if (maxInner >= 2) mode = 2;
        }
        int face = static_cast<int>(next() % 6);
        m.kind = Move::Kind::Layer;
        m.face = static_cast<uint8_t>(face);
        m.depth = 1;
        m.width = 1;
        if (mode == 1) {
            m.width = static_cast<uint32_t>(2 + next() % static_cast<uint64_t>(maxWidth - 1));
        } else if (mode == 2) {
            uint64_t maxd = static_cast<uint64_t>(std::min(maxInner, N - 1));
            if (maxd < 2) mode = 0;
            else m.depth = static_cast<uint32_t>(2 + next() % (maxd - 1));
        }
        m.power = static_cast<uint8_t>(1 + next() % 3);
        if (!moves.empty()) {
            Move& last = moves.back();
            if (last.face == m.face && last.depth == m.depth && last.width == m.width)
                m.face = static_cast<uint8_t>((m.face + 1 + next() % 5) % 6);
        }
        moves.push_back(m);
    }
    return formatMoves(moves);
}

} // namespace cube::nxn
