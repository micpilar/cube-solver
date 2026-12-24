#pragma once

// Parameterised NxNxN cube engine (N >= 2, no fixed size cap).
//
// Facelet ordering is identical to the 3x3x3 engine for N = 3:
// face * N * N + row * N + col with faces U, R, F, D, L, B in that order.
// Colours are 0..5 = U, R, F, D, L, B.
//
// Moves are physical layer turns plus whole-cube rotations represented as
// virtual frame changes. Notation supports WCA face turns (U R F D L B), wide
// moves (Rw, 3Rw, or lowercase r for two layers), inner single-layer slices
// (2R, 3U, ...), and rotations (x y z). A move token is independent of N;
// parsing/validation checks layer bounds for the requested size.

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace cube::nxn {

struct Move {
    enum class Kind : uint8_t { Layer = 0, Rotation = 1 };
    Kind kind = Kind::Layer;
    // Layer/face: 0 U, 1 R, 2 F, 3 D, 4 L, 5 B.
    // Rotation: axis face used for geometry: 1 (x/R), 0 (y/U), 2 (z/F).
    uint8_t face = 0;
    uint32_t depth = 1; // 1-based layer from `face` side
    uint32_t width = 1; // number of consecutive layers
    uint8_t power = 1;  // 1, 2, 3
    bool operator==(const Move&) const = default;
};

struct Vec3 {
    int x = 0, y = 0, z = 0;
    bool operator==(const Vec3&) const = default;
    bool operator<(const Vec3& o) const {
        if (x != o.x) return x < o.x;
        if (y != o.y) return y < o.y;
        return z < o.z;
    }
};

struct StickerGeom {
    Vec3 pos;
    Vec3 normal;
    uint8_t face = 0;
    uint32_t row = 0;
    uint32_t col = 0;
};

struct Geometry {
    int N = 0;
    int facelets = 0;
    std::vector<StickerGeom> stickers;
    // Move permutation in srcForDst form: result[dst] = old[srcForDst[dst]].
    mutable std::unordered_map<uint64_t, std::vector<uint32_t>> moveCache;

    uint32_t stickerIndex(const Vec3& pos, const Vec3& normal) const;
    std::vector<uint32_t> buildMovePerm(const Move& m) const;
    const std::vector<uint32_t>& movePerm(const Move& m) const;
};

// Returns nullptr when N is not representable in the engine (size < 2 or
// indexing overflow); arbitrary practical sizes have no fixed maximum.
const Geometry* geometryFor(uint64_t N);
const Geometry& geometry(int N);
bool validateSize(uint64_t N, std::string* err = nullptr);

struct State {
    int N = 0;
    std::vector<uint8_t> f; // facelet colours 0..5, size 6*N*N
    bool operator==(const State&) const = default;

    static State solved(int N);
    bool isSolved() const;          // exact solved colour frame
    bool isFaceUniform() const;     // each face has one colour (2x2 solved up to rotation)
    bool isSolvedForSize() const { return N == 2 ? isFaceUniform() : isSolved(); }
};

State applyMove(const State& s, const Move& m);
void applyMoveInPlace(State& s, const Move& m);
State applyMoves(const State& s, const std::vector<Move>& moves);
std::vector<Move> inverseMoves(const std::vector<Move>& moves);
bool applyMovesRepeated(State& s, const std::vector<Move>& moves, int count,
                        std::string* err = nullptr);

// Parser/formatter. parseMoves accepts rotations as rotation tokens; use
// normalizeAlg to obtain fixed-frame physical moves with rotations removed.
bool parseMoves(std::string_view text, int N, std::vector<Move>& out,
                std::string* err = nullptr);
bool normalizeAlg(std::string_view text, int N, std::vector<Move>& out,
                  std::string* err = nullptr);
std::string formatMove(const Move& m);
std::string formatMoves(const std::vector<Move>& moves);
std::vector<Move> simplifyMoves(const std::vector<Move>& moves);

// Parses a scramble (empty = solved) in NxN notation and applies its
// normalized physical moves to solved.
bool parseScramble(std::string_view text, int N, State& out,
                   std::vector<Move>* applied = nullptr, std::string* err = nullptr);

// Canonical state string: 6*N*N letters from URFDLB.
std::string stateToString(const State& s);
bool parseState(std::string_view text, int N, State& out, std::string* err = nullptr);
bool isValidState(const State& s, std::string* err = nullptr);

// Random valid-state scramble using face turns, wide moves and inner slices.
std::string randomScramble(int N, int length, uint64_t seed);

inline int faceOf(char c) {
    switch (c) {
    case 'U': case 'u': return 0;
    case 'R': case 'r': return 1;
    case 'F': case 'f': return 2;
    case 'D': case 'd': return 3;
    case 'L': case 'l': return 4;
    case 'B': case 'b': return 5;
    default: return -1;
    }
}

} // namespace cube::nxn
