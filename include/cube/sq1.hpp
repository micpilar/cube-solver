#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cube::sq1 {

// Square-1 engine representation.
//
// Each layer is a cyclic ring of 12 slots (30 degrees each). Top slots are
// 0..11 and bottom slots are 12..23. A corner piece occupies two adjacent slots
// within one layer and appears twice in `slot`; an edge piece occupies one
// slot. Piece ids are 0..15:
//   corners: 0,2,4,6 (top home) and 9,11,13,15 (bottom home)
//   edges:   1,3,5,7 (top home) and 8,10,12,14 (bottom home)
//
// `slice` tracks the 2-state middle-slice orientation. `/` toggles it.
// The solved state has top [0,0,1,2,2,3,4,4,5,6,6,7], bottom
// [8,9,9,10,11,11,12,13,13,14,15,15] and slice = true.
struct Move {
    bool slash = false;
    int8_t x = 0;
    int8_t y = 0;
    bool operator==(const Move&) const = default;
};

struct State {
    std::array<uint8_t, 24> slot{};
    bool slice = true;
    bool operator==(const State&) const = default;

    static State solved();
    bool isSolved() const { return *this == solved(); }
};

// Shape is the corner-start mask of each layer plus the slice bit.
struct Shape {
    uint16_t top = 0;
    uint16_t bot = 0;
    bool slice = true;
    bool operator==(const Shape&) const = default;
};

constexpr Shape solvedShape() { return Shape{0x249, 0x492, true}; }

bool isCornerPiece(uint8_t piece);
bool isEdgePiece(uint8_t piece);

// Validates piece counts, corner adjacency, and slot contents.
bool isValidState(const State& s, std::string* err = nullptr);

// Moves are legal only when the half being sliced contains whole pieces.
bool canApplySlash(const State& s);
void applyTwist(State& s, int x, int y);
void applySlash(State& s);
bool applyMove(State& s, const Move& m, std::string* err = nullptr);
State applyMoves(State s, const std::vector<Move>& moves);
// Reverses a legal sequence and negates each twist (slash is self-inverse).
std::vector<Move> inverseMoves(const std::vector<Move>& moves);
// Applies a sequence `count` times; fails if any intermediate move is illegal.
bool applyMovesRepeated(State& s, const std::vector<Move>& moves, int count,
                        std::string* err = nullptr);

// WCA-style `(x,y)/` notation. Integer values are reduced modulo 12 and
// canonical formatting uses the range -5..6. Whitespace is ignored.
bool parseMoves(std::string_view text, std::vector<Move>& out, std::string* err = nullptr);
std::string formatMove(const Move& m);
std::string formatMoves(const std::vector<Move>& moves);
// Merges adjacent twist tokens modulo 12 and drops zero twists. Slashes are
// preserved because slash legality depends on the exact path.
std::vector<Move> simplifyMoves(const std::vector<Move>& moves);

// Parses a scramble from the solved state and applies it. Empty input means
// solved. Fails on syntax errors or illegal slashes.
bool parseScramble(std::string_view text, State& out, std::vector<Move>* applied = nullptr,
                   std::string* err = nullptr);

// Canonical 25-character state string: 24 hexadecimal slot digits followed by
// '1' (slice solved) or '0' (slice flipped), e.g. solved is
// `001223445667899abbcddeff1`.
std::string stateToString(const State& s);
bool parseState(std::string_view text, State& out, std::string* err = nullptr);

Shape shapeOf(const State& s);
bool isCubicShape(const Shape& sh);
bool isCubicSlice(const State& s);

// Cubic-state coordinates (valid after the cubeshape stage).
std::array<uint8_t, 8> cornerPerm(const State& s);
std::array<uint8_t, 8> edgePerm(const State& s);
bool cornersOriented(const State& s);
bool edgesOriented(const State& s);
bool cornersPermuted(const State& s);
bool edgesPermuted(const State& s);

// Deterministic full random-state scramble: samples a uniform cut-free
// Square-1 state (uniform layer shapes, corner/edge permutations and slice
// bit) and returns a simplified solving sequence inverted into WCA notation.
// `length` is accepted for API compatibility and does not truncate the
// random-state scramble.
std::string randomScramble(int length, uint64_t seed);

} // namespace cube::sq1
