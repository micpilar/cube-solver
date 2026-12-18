#include "cube/cube.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace cube {

namespace {

struct PieceColors {
    uint8_t corner[8][3];
    uint8_t edge[12][2];
    PieceColors() {
        for (int i = 0; i < 8; ++i)
            for (int s = 0; s < 3; ++s) corner[i][s] = static_cast<uint8_t>(cornerFacelet[i][s] / 9);
        for (int i = 0; i < 12; ++i)
            for (int s = 0; s < 2; ++s) edge[i][s] = static_cast<uint8_t>(edgeFacelet[i][s] / 9);
    }
};

const PieceColors& pieceColors() {
    static const PieceColors pc;
    return pc;
}

int permutationParity(const uint8_t* p, int n) {
    int inversions = 0;
    for (int i = 0; i < n; ++i)
        for (int j = i + 1; j < n; ++j)
            if (p[i] > p[j]) ++inversions;
    return inversions & 1;
}

bool isPermutation(const uint8_t* p, int n) {
    bool seen[16] = {};
    for (int i = 0; i < n; ++i) {
        if (p[i] >= n || seen[p[i]]) return false;
        seen[p[i]] = true;
    }
    return true;
}

} // namespace

Cube Cube::solved() {
    Cube c;
    for (int i = 0; i < N_CORNERS; ++i) c.cp[i] = c.co[i] = static_cast<uint8_t>(i), c.co[i] = 0;
    for (int i = 0; i < N_EDGES; ++i) c.ep[i] = static_cast<uint8_t>(i), c.eo[i] = 0;
    for (int i = 0; i < N_CENTERS; ++i) c.ce[i] = static_cast<uint8_t>(i);
    return c;
}

Facelets toFacelets(const Cube& c) {
    Facelets f{};
    // centers
    for (int face = 0; face < 6; ++face) f[face * 9 + 4] = c.ce[face];
    const auto& pc = pieceColors();
    for (int i = 0; i < N_CORNERS; ++i) {
        const int j = c.cp[i];
        const int o = c.co[i];
        for (int t = 0; t < 3; ++t) {
            const int src = (t - o + 3) % 3;
            f[cornerFacelet[i][t]] = pc.corner[j][src];
        }
    }
    for (int i = 0; i < N_EDGES; ++i) {
        const int j = c.ep[i];
        const int o = c.eo[i];
        for (int t = 0; t < 2; ++t) {
            const int src = t ^ (o & 1);
            f[edgeFacelet[i][t]] = pc.edge[j][src];
        }
    }
    return f;
}

bool fromFacelets(const Facelets& f, Cube& out, std::string* err) {
    auto fail = [&](const std::string& msg) {
        if (err) *err = msg;
        return false;
    };
    int count[6] = {};
    for (int i = 0; i < N_FACELETS; ++i) {
        if (f[i] >= 6) return fail("facelet color out of range at index " + std::to_string(i));
        ++count[f[i]];
    }
    for (int c = 0; c < 6; ++c)
        if (count[c] != 9) return fail("each color must appear exactly 9 times (color " + std::to_string(c) +
                                       " appears " + std::to_string(count[c]) + " times)");

    Cube c{};
    const auto& pc = pieceColors();

    // Corners
    bool usedCorner[8] = {};
    for (int i = 0; i < N_CORNERS; ++i) {
        const uint8_t* cols = &f[0];
        (void)cols;
        uint8_t c0 = f[cornerFacelet[i][0]];
        uint8_t c1 = f[cornerFacelet[i][1]];
        uint8_t c2 = f[cornerFacelet[i][2]];
        uint8_t arr[3] = {c0, c1, c2};
        int ori = -1;
        for (int o = 0; o < 3; ++o) {
            if (arr[o] == 0 || arr[o] == 3) { ori = o; break; }
        }
        if (ori < 0) return fail("corner at position " + std::to_string(i) + " has no U/D color");
        uint8_t a = arr[(ori + 1) % 3];
        uint8_t b = arr[(ori + 2) % 3];
        int found = -1;
        for (int j = 0; j < 8; ++j) {
            if (pc.corner[j][1] == a && pc.corner[j][2] == b) {
                // verify the first color as well
                if (pc.corner[j][0] == arr[ori]) { found = j; break; }
            }
        }
        if (found < 0) return fail("corner at position " + std::to_string(i) + " has an impossible color combination");
        if (usedCorner[found]) return fail("duplicate corner piece " + std::to_string(found));
        usedCorner[found] = true;
        c.cp[i] = static_cast<uint8_t>(found);
        c.co[i] = static_cast<uint8_t>(ori);
    }

    // Edges
    bool usedEdge[12] = {};
    for (int i = 0; i < N_EDGES; ++i) {
        uint8_t a = f[edgeFacelet[i][0]];
        uint8_t b = f[edgeFacelet[i][1]];
        int found = -1, ori = 0;
        for (int j = 0; j < 12; ++j) {
            if (pc.edge[j][0] == a && pc.edge[j][1] == b) { found = j; ori = 0; break; }
            if (pc.edge[j][0] == b && pc.edge[j][1] == a) { found = j; ori = 1; break; }
        }
        if (found < 0) return fail("edge at position " + std::to_string(i) + " has an impossible color combination");
        if (usedEdge[found]) return fail("duplicate edge piece " + std::to_string(found));
        usedEdge[found] = true;
        c.ep[i] = static_cast<uint8_t>(found);
        c.eo[i] = static_cast<uint8_t>(ori);
    }

    // Centers
    for (int face = 0; face < 6; ++face) c.ce[face] = f[face * 9 + 4];
    if (!isPermutation(c.ce.data(), 6)) return fail("center pieces are not a permutation");

    int coSum = 0, eoSum = 0;
    for (int i = 0; i < 8; ++i) coSum += c.co[i];
    for (int i = 0; i < 12; ++i) eoSum += c.eo[i];
    if (coSum % 3 != 0) return fail("corner twist sum is not divisible by 3");
    if (eoSum % 2 != 0) return fail("edge flip sum is not even");
    int p = permutationParity(c.cp.data(), 8) ^ permutationParity(c.ep.data(), 12) ^
            permutationParity(c.ce.data(), 6);
    if (p != 0) return fail("corner/edge/center permutation parity is inconsistent");

    out = c;
    return true;
}

std::string faceletsToString(const Facelets& f) {
    std::string s(N_FACELETS, '?');
    for (int i = 0; i < N_FACELETS; ++i) s[i] = FACE_CHARS[f[i] % 6];
    return s;
}

bool faceletsFromString(std::string_view s, Facelets& out, std::string* err) {
    std::string clean;
    clean.reserve(N_FACELETS);
    for (char ch : s) {
        if (std::isspace(static_cast<unsigned char>(ch))) continue;
        char u = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        switch (u) {
            case 'U': case 'R': case 'F': case 'D': case 'L': case 'B': clean.push_back(u); break;
            case 'W': clean.push_back('U'); break; // white
            case 'Y': clean.push_back('D'); break; // yellow
            case 'G': clean.push_back('F'); break; // green
            case 'O': clean.push_back('L'); break; // orange
            default:
                if (err) *err = std::string("unexpected facelet character '") + ch + "'";
                return false;
        }
    }
    if (clean.size() != N_FACELETS) {
        if (err) *err = "facelet string must contain exactly 54 colors (got " + std::to_string(clean.size()) + ")";
        return false;
    }
    for (int i = 0; i < N_FACELETS; ++i) {
        switch (clean[i]) {
            case 'U': out[i] = 0; break;
            case 'R': out[i] = 1; break;
            case 'F': out[i] = 2; break;
            case 'D': out[i] = 3; break;
            case 'L': out[i] = 4; break;
            case 'B': out[i] = 5; break;
        }
    }
    return true;
}

Cube applyTransform(const Cube& s, const Cube& m) {
    Cube r;
    for (int q = 0; q < N_CORNERS; ++q) {
        const int src = m.cp[q];
        r.cp[q] = s.cp[src];
        r.co[q] = static_cast<uint8_t>((s.co[src] + m.co[q]) % 3);
    }
    for (int q = 0; q < N_EDGES; ++q) {
        const int src = m.ep[q];
        r.ep[q] = s.ep[src];
        r.eo[q] = static_cast<uint8_t>((s.eo[src] + m.eo[q]) & 1);
    }
    for (int q = 0; q < N_CENTERS; ++q) r.ce[q] = s.ce[m.ce[q]];
    return r;
}

Cube invertTransform(const Cube& m) {
    Cube inv{};
    for (int piece = 0; piece < N_CORNERS; ++piece) {
        // find q with m.cp[q] == piece
        for (int q = 0; q < N_CORNERS; ++q) {
            if (m.cp[q] == piece) {
                inv.cp[piece] = static_cast<uint8_t>(q);
                inv.co[piece] = static_cast<uint8_t>((3 - m.co[q]) % 3);
                break;
            }
        }
    }
    for (int piece = 0; piece < N_EDGES; ++piece) {
        for (int q = 0; q < N_EDGES; ++q) {
            if (m.ep[q] == piece) {
                inv.ep[piece] = static_cast<uint8_t>(q);
                inv.eo[piece] = m.eo[q];
                break;
            }
        }
    }
    for (int piece = 0; piece < N_CENTERS; ++piece) {
        for (int q = 0; q < N_CENTERS; ++q) {
            if (m.ce[q] == piece) {
                inv.ce[piece] = static_cast<uint8_t>(q);
                break;
            }
        }
    }
    return inv;
}

bool isValidState(const Cube& c, std::string* err) {
    auto fail = [&](const std::string& msg) {
        if (err) *err = msg;
        return false;
    };
    if (!isPermutation(c.cp.data(), 8)) return fail("corner permutation is invalid");
    if (!isPermutation(c.ep.data(), 12)) return fail("edge permutation is invalid");
    if (!isPermutation(c.ce.data(), 6)) return fail("center permutation is invalid");
    int coSum = 0, eoSum = 0;
    for (int i = 0; i < 8; ++i) {
        if (c.co[i] >= 3) return fail("corner orientation out of range");
        coSum += c.co[i];
    }
    for (int i = 0; i < 12; ++i) {
        if (c.eo[i] >= 2) return fail("edge orientation out of range");
        eoSum += c.eo[i];
    }
    if (coSum % 3 != 0) return fail("corner twist sum is not divisible by 3");
    if (eoSum % 2 != 0) return fail("edge flip sum is not even");
    if ((permutationParity(c.cp.data(), 8) ^ permutationParity(c.ep.data(), 12) ^
         permutationParity(c.ce.data(), 6)) != 0)
        return fail("corner/edge/center parity is inconsistent");
    return true;
}

} // namespace cube
