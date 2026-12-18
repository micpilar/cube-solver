#include "cube/cube.hpp"

#include <array>
#include <cassert>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <stdexcept>
#include <tuple>

namespace cube {

namespace {

constexpr const char* BASE_NAMES[18] = {"U", "R", "F", "D", "L", "B", "M", "E", "S",
                                         "u", "r", "f", "d", "l", "b", "x", "y", "z"};

struct Vec3 {
    int x, y, z;
    bool operator==(const Vec3&) const = default;
    bool operator<(const Vec3& o) const { return std::tie(x, y, z) < std::tie(o.x, o.y, o.z); }
};

Vec3 rotate90(Vec3 v, int axis, int dir) {
    // dir=+1: +90 degrees around the positive axis (right-hand rule).
    if (axis == 0) { // x: +90 => (x, -z, y)
        return dir > 0 ? Vec3{v.x, -v.z, v.y} : Vec3{v.x, v.z, -v.y};
    }
    if (axis == 1) { // y: +90 => (z, y, -x)
        return dir > 0 ? Vec3{v.z, v.y, -v.x} : Vec3{-v.z, v.y, v.x};
    }
    // z: +90 => (-y, x, z)
    return dir > 0 ? Vec3{-v.y, v.x, v.z} : Vec3{v.y, -v.x, v.z};
}

Vec3 rotateN(Vec3 v, int axis, int quarterTurns) {
    int n = ((quarterTurns % 4) + 4) % 4;
    int dir = (n == 3) ? -1 : 1;
    int steps = (n == 3) ? 1 : n;
    for (int i = 0; i < steps; ++i) v = rotate90(v, axis, dir);
    return v;
}

struct MoveSpec {
    int axis;       // 0=x, 1=y, 2=z
    int angleSign;  // +1 => +90 deg around +axis for a normal turn, -1 => -90
    int layerCount; // 1 or 2 layers, or -1 for all layers
    int layers[2];
};

MoveSpec baseSpec(int base) {
    switch (base) {
        // Faces
        case 0: return {1, -1, 1, {1, 0}};  // U
        case 1: return {0, -1, 1, {1, 0}};  // R
        case 2: return {2, -1, 1, {1, 0}};  // F
        case 3: return {1, +1, 1, {-1, 0}}; // D
        case 4: return {0, +1, 1, {-1, 0}}; // L
        case 5: return {2, +1, 1, {-1, 0}}; // B
        // Slices (M like L, E like D, S like F)
        case 6: return {0, +1, 1, {0, 0}};  // M
        case 7: return {1, +1, 1, {0, 0}};  // E
        case 8: return {2, -1, 1, {0, 0}};  // S
        // Wide moves
        case 9: return {1, -1, 2, {1, 0}};  // u
        case 10: return {0, -1, 2, {1, 0}}; // r
        case 11: return {2, -1, 2, {1, 0}}; // f
        case 12: return {1, +1, 2, {-1, 0}};// d
        case 13: return {0, +1, 2, {-1, 0}};// l
        case 14: return {2, +1, 2, {-1, 0}};// b
        // Whole-cube rotations (like R, U, F)
        case 15: return {0, -1, -1, {0, 0}}; // x
        case 16: return {1, -1, -1, {0, 0}}; // y
        case 17: return {2, -1, -1, {0, 0}}; // z
    }
    return {0, 1, 0, {0, 0}};
}

int coordinate(const Vec3& v, int axis) { return axis == 0 ? v.x : (axis == 1 ? v.y : v.z); }

struct MoveTables {
    std::array<Cube, NUM_MOVE_TOKENS> moves{};
    std::array<std::string, NUM_MOVE_TOKENS> names{};
    std::array<TokenInfo, NUM_MOVE_TOKENS> infos{};
    // 24 whole-cube orientations. Index 0 = identity.
    std::vector<Cube> orientations;
    // orientMap[o][t] = token equivalent to t when the virtual frame is rotated by o.
    // Physical moves and whole-cube rotation tokens (x/y/z) are both covered.
    std::array<std::array<int, NUM_MOVE_TOKENS>, 24> orientMap{};
    // rotNext[o][r] = orientation index after also rotating virtually by rotation token (45+r).
    std::array<std::array<int, 9>, 24> rotNext{};

    MoveTables() {
        buildNames();
        buildMoves();
        buildOrientations();
    }

    void buildNames() {
        for (int base = 0; base < 18; ++base) {
            for (int p = 0; p < 3; ++p) {
                int id = base * 3 + p;
                names[id] = BASE_NAMES[base];
                if (p == 1) names[id] += "2";
                else if (p == 2) names[id] += "'";
                infos[id] = TokenInfo{names[id].c_str(), base, p + 1, base >= ROTATION_BASE};
            }
        }
    }

    void buildMoves() {
        // Sticker geometry.
        static const Vec3 cornerPos[8] = {
            {1, 1, 1}, {-1, 1, 1}, {-1, 1, -1}, {1, 1, -1},
            {1, -1, 1}, {-1, -1, 1}, {-1, -1, -1}, {1, -1, -1}};
        static const Vec3 edgePos[12] = {
            {1, 1, 0}, {0, 1, 1}, {-1, 1, 0}, {0, 1, -1},
            {1, -1, 0}, {0, -1, 1}, {-1, -1, 0}, {0, -1, -1},
            {1, 0, 1}, {-1, 0, 1}, {-1, 0, -1}, {1, 0, -1}};
        static const Vec3 faceNormal[6] = {
            {0, 1, 0}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}, {-1, 0, 0}, {0, 0, -1}};

        std::array<Vec3, N_FACELETS> spos{}, snrm{};
        std::array<bool, N_FACELETS> filled{};
        auto setSticker = [&](int fidx, const Vec3& p, const Vec3& n) {
            spos[fidx] = p;
            snrm[fidx] = n;
            filled[fidx] = true;
        };
        for (int i = 0; i < 8; ++i)
            for (int s = 0; s < 3; ++s) {
                int fidx = cornerFacelet[i][s];
                setSticker(fidx, cornerPos[i], faceNormal[fidx / 9]);
            }
        for (int i = 0; i < 12; ++i)
            for (int s = 0; s < 2; ++s) {
                int fidx = edgeFacelet[i][s];
                setSticker(fidx, edgePos[i], faceNormal[fidx / 9]);
            }
        for (int f = 0; f < 6; ++f) {
            int fidx = f * 9 + 4;
            setSticker(fidx, faceNormal[f], faceNormal[f]);
        }
        for (int i = 0; i < N_FACELETS; ++i) {
            if (!filled[i]) throw std::runtime_error("sticker geometry incomplete");
        }
        std::map<std::pair<Vec3, Vec3>, int> indexOf;
        for (int i = 0; i < N_FACELETS; ++i) {
            auto key = std::make_pair(spos[i], snrm[i]);
            if (indexOf.count(key)) throw std::runtime_error("duplicate sticker geometry");
            indexOf[key] = i;
        }

        // Build each token transform (physical moves and whole-cube rotations).
        for (int base = 0; base < 18; ++base) {
            MoveSpec spec = baseSpec(base);
            for (int p = 1; p <= 3; ++p) {
                int quarterTurns = (p == 1) ? spec.angleSign : (p == 2 ? 2 : -spec.angleSign);
                Facelets newF{};
                for (int s = 0; s < N_FACELETS; ++s) {
                    Vec3 pnt = spos[s], nrm = snrm[s];
                    bool inLayer = spec.layerCount < 0;
                    if (!inLayer) {
                        int c = coordinate(pnt, spec.axis);
                        for (int l = 0; l < spec.layerCount; ++l)
                            if (c == spec.layers[l]) inLayer = true;
                    }
                    if (inLayer) {
                        pnt = rotateN(pnt, spec.axis, quarterTurns);
                        nrm = rotateN(nrm, spec.axis, quarterTurns);
                    }
                    auto it = indexOf.find({pnt, nrm});
                    if (it == indexOf.end()) throw std::runtime_error("sticker rotation invalid");
                    newF[it->second] = static_cast<uint8_t>(s / 9);
                }
                Cube m;
                std::string err;
                if (!fromFacelets(newF, m, &err))
                    throw std::runtime_error("move geometry produced invalid cube: " + err);
                moves[base * 3 + (p - 1)] = m;
            }
            // sanity: a quarter turn applied 4 times is identity.
            int t = base * 3;
            Cube acc = Cube::solved();
            for (int i = 0; i < 4; ++i) acc = applyTransform(acc, moves[t]);
            if (!acc.isSolved()) throw std::runtime_error("move order check failed");
        }
    }

    void buildOrientations() {
        // Generate the rotation group from x, y, z moves.
        Cube id = Cube::solved();
        orientations.push_back(id);
        auto findOri = [&](const Cube& c) -> int {
            for (size_t i = 0; i < orientations.size(); ++i)
                if (orientations[i] == c) return static_cast<int>(i);
            return -1;
        };
        for (size_t i = 0; i < orientations.size(); ++i) {
            for (int r = 0; r < 3; ++r) {
                Cube nxt = applyTransform(orientations[i], moves[(ROTATION_BASE + r) * 3]);
                if (findOri(nxt) < 0) orientations.push_back(nxt);
            }
        }
        if (orientations.size() != 24) throw std::runtime_error("rotation group is not 24 elements");

        for (int o = 0; o < 24; ++o) {
            const Cube& v = orientations[o];
            Cube vinv = invertTransform(v);
            for (int t = 0; t < ROTATION_BASE * 3; ++t) {
                Cube conj = compose(compose(v, moves[t]), vinv);
                int found = -1;
                for (int k = 0; k < ROTATION_BASE * 3; ++k) {
                    if (moves[k] == conj) { found = k; break; }
                }
                if (found < 0)
                    throw std::runtime_error("conjugation did not map to a physical token");
                // verify that moving the virtual rotation to the end is consistent
                if (!(compose(v, moves[t]) == compose(moves[found], v)))
                    throw std::runtime_error("orientation conjugation consistency failed");
                orientMap[o][t] = found;
            }
            // Whole-cube rotations conjugate to whole-cube rotations (a 90
            // degree face-axis rotation maps to another face-axis rotation).
            for (int t = ROTATION_BASE * 3; t < NUM_MOVE_TOKENS; ++t) {
                Cube conj = compose(compose(v, moves[t]), vinv);
                int found = -1;
                for (int k = ROTATION_BASE * 3; k < NUM_MOVE_TOKENS; ++k) {
                    if (moves[k] == conj) { found = k; break; }
                }
                if (found < 0)
                    throw std::runtime_error("rotation conjugation did not map to a rotation token");
                if (!(compose(v, moves[t]) == compose(moves[found], v)))
                    throw std::runtime_error("rotation orientation conjugation consistency failed");
                orientMap[o][t] = found;
            }
            for (int r = 0; r < 9; ++r) {
                Cube nxt = compose(v, moves[ROTATION_BASE * 3 + r]);
                int idx = findOri(nxt);
                if (idx < 0) throw std::runtime_error("rotation transition invalid");
                rotNext[o][r] = idx;
            }
        }
    }
};

const MoveTables& tables() {
    static const MoveTables t;
    return t;
}

void skipNoise(std::string_view s, size_t& i) {
    while (i < s.size()) {
        unsigned char ch = static_cast<unsigned char>(s[i]);
        if (std::isspace(ch) || ch == '(' || ch == ')' || ch == '[' || ch == ']' || ch == ',' || ch == ';')
            ++i;
        else if (ch == '/' && i + 1 < s.size() && s[i + 1] == '/') {
            while (i < s.size() && s[i] != '\n') ++i;
        } else
            break;
    }
}

} // namespace

const TokenInfo& tokenInfo(int tokenId) {
    return tables().infos.at(static_cast<size_t>(tokenId));
}

const Cube& tokenMove(int tokenId) {
    return tables().moves.at(static_cast<size_t>(tokenId));
}

std::string tokenName(int t) {
    return tables().names.at(static_cast<size_t>(t));
}

bool parseAlg(std::string_view alg, std::vector<int>& tokens, std::string* err) {
    tokens.clear();
    const auto& T = tables();
    (void)T;
    size_t i = 0;
    auto fail = [&](const std::string& msg) {
        if (err) *err = msg + " at position " + std::to_string(i);
        tokens.clear();
        return false;
    };
    while (true) {
        skipNoise(alg, i);
        if (i >= alg.size()) break;
        char ch = alg[i];
        unsigned char uch = static_cast<unsigned char>(ch);
        if (ch == '/') return fail("unexpected '/' (alternatives must be split before parsing)");
        int base = -1;
        bool consumed = false;
        if (ch == 'U' || ch == 'R' || ch == 'F' || ch == 'D' || ch == 'L' || ch == 'B') {
            int faceIdx = (ch == 'U') ? 0 : (ch == 'R') ? 1 : (ch == 'F') ? 2 : (ch == 'D') ? 3 : (ch == 'L') ? 4 : 5;
            ++i;
            if (i < alg.size() && (alg[i] == 'w' || alg[i] == 'W')) {
                base = 9 + faceIdx;
                ++i;
            } else {
                base = faceIdx;
            }
            consumed = true;
        } else if (ch == 'u' || ch == 'r' || ch == 'f' || ch == 'd' || ch == 'l' || ch == 'b') {
            int faceIdx = (ch == 'u') ? 0 : (ch == 'r') ? 1 : (ch == 'f') ? 2 : (ch == 'd') ? 3 : (ch == 'l') ? 4 : 5;
            base = 9 + faceIdx;
            ++i;
            consumed = true;
        } else if (ch == 'M' || ch == 'm' || ch == 'E' || ch == 'e' || ch == 'S' || ch == 's') {
            char u = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
            base = (u == 'M') ? 6 : (u == 'E') ? 7 : 8;
            ++i;
            consumed = true;
        } else if (ch == 'x' || ch == 'X' || ch == 'y' || ch == 'Y' || ch == 'z' || ch == 'Z') {
            char l = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            base = (l == 'x') ? 15 : (l == 'y') ? 16 : 17;
            ++i;
            consumed = true;
        } else {
            return fail(std::string("unexpected character '") + ch + "'");
        }
        (void)consumed;
        int power = 1;
        if (i < alg.size() && alg[i] == '2') {
            power = 2;
            ++i;
            // tolerate non-standard 2'
            if (i < alg.size() && alg[i] == '\'') ++i;
        } else if (i < alg.size() && alg[i] == '\'') {
            power = 3;
            ++i;
        } else if (i + 2 < alg.size() && static_cast<unsigned char>(alg[i]) == 0xE2 &&
                   static_cast<unsigned char>(alg[i + 1]) == 0x80 &&
                   static_cast<unsigned char>(alg[i + 2]) == 0x99) {
            power = 3;
            i += 3;
        } else if (i + 2 < alg.size() && static_cast<unsigned char>(alg[i]) == 0xE2 &&
                   static_cast<unsigned char>(alg[i + 1]) == 0x80 &&
                   static_cast<unsigned char>(alg[i + 2]) == 0xB2) {
            power = 3;
            i += 3;
        } else if (i < alg.size() && std::isdigit(static_cast<unsigned char>(alg[i]))) {
            return fail("only '2' is a valid move suffix");
        }
        tokens.push_back(base * 3 + (power - 1));
    }
    return true;
}

bool normalizeAlg(std::string_view alg, std::vector<int>& tokens, std::string* err) {
    std::vector<int> raw;
    if (!parseAlg(alg, raw, err)) return false;
    const auto& T = tables();
    int ori = 0; // identity
    tokens.clear();
    tokens.reserve(raw.size());
    for (int t : raw) {
        if (isRotationToken(t)) {
            ori = T.rotNext[ori][t - ROTATION_BASE * 3];
        } else {
            tokens.push_back(T.orientMap[ori][t]);
        }
    }
    return true;
}

std::vector<int> simplifyAlg(const std::vector<int>& tokens) {
    std::vector<int> out;
    out.reserve(tokens.size());
    for (int t : tokens) {
        if (!out.empty() && tokenBase(out.back()) == tokenBase(t)) {
            int p = (tokenPower(out.back()) + tokenPower(t)) % 4;
            if (p == 0) {
                out.pop_back();
            } else {
                out.back() = tokenBase(t) * 3 + (p - 1);
            }
        } else {
            out.push_back(t);
        }
    }
    return out;
}

std::string formatAlg(const std::vector<int>& tokens) {
    std::string s;
    for (size_t i = 0; i < tokens.size(); ++i) {
        if (i) s += ' ';
        s += tokenName(tokens[i]);
    }
    return s;
}

int countHTM(const std::vector<int>& tokens) {
    int n = 0;
    for (int t : tokens)
        if (!isRotationToken(t)) ++n;
    return n;
}

int countQTM(const std::vector<int>& tokens) {
    int n = 0;
    for (int t : tokens) {
        if (isRotationToken(t)) continue;
        n += (tokenPower(t) == 2) ? 2 : 1;
    }
    return n;
}

int numRotations() { return static_cast<int>(tables().orientations.size()); }

const Cube& rotationTransform(int orientation) {
    const auto& v = tables().orientations;
    if (orientation < 0 || orientation >= static_cast<int>(v.size()))
        throw std::out_of_range("rotation orientation out of range");
    return v[orientation];
}

int orientationMapToken(int orientation, int t) {
    if (orientation < 0 || orientation >= numRotations() || t < 0 || t >= NUM_MOVE_TOKENS)
        throw std::out_of_range("orientationMapToken out of range");
    return tables().orientMap[orientation][t];
}

int nextOrientation(int orientation, int rotationToken) {
    if (orientation < 0 || orientation >= numRotations() || rotationToken < ROTATION_BASE * 3 ||
        rotationToken >= NUM_MOVE_TOKENS)
        throw std::out_of_range("nextOrientation out of range");
    return tables().rotNext[orientation][rotationToken - ROTATION_BASE * 3];
}

int findOrientation(const Cube& rotationCube) {
    const auto& v = tables().orientations;
    for (int i = 0; i < static_cast<int>(v.size()); ++i)
        if (v[i] == rotationCube) return i;
    return -1;
}

Cube relabelState(const Cube& s, int orientation) {
    const Cube& v = rotationTransform(orientation);
    Cube vinv = invertTransform(v);
    return compose(compose(vinv, s), v);
}

bool centersSolved(const Cube& c) {
    for (int i = 0; i < N_CENTERS; ++i)
        if (c.ce[i] != i) return false;
    return true;
}

} // namespace cube
