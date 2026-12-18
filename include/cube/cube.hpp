#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cube {

// Corner order: URF, UFL, ULB, UBR, DFR, DLF, DBL, DRB
// Edge order:   UR, UF, UL, UB, DR, DF, DL, DB, FR, FL, BL, BR
// Faces/colors: U, R, F, D, L, B
constexpr int N_CORNERS = 8;
constexpr int N_EDGES = 12;
constexpr int N_CENTERS = 6;
constexpr int N_FACELETS = 54;

// Move token layout: every base has 3 tokens (normal, double, inverse).
// Bases 0-5:  U R F D L B
// Bases 6-8:  M E S
// Bases 9-14: u r f d l b   (wide moves; input also accepts Uw, Rw, ...)
// Bases 15-17: x y z        (whole-cube rotations)
constexpr int NUM_MOVE_TOKENS = 54;
constexpr int FACE_TOKENS = 18;  // 0..17: six faces x {1,2,'}
constexpr int ROTATION_BASE = 15;

// Facelet layout: 0..8 U, 9..17 R, 18..26 F, 27..35 D, 36..44 L, 45..53 B
// (row-major as seen from outside, matching the standard cubie facelet maps).
inline constexpr int cornerFacelet[8][3] = {
    {8, 9, 20},   // URF
    {6, 18, 38},  // UFL
    {0, 36, 47},  // ULB
    {2, 45, 11},  // UBR
    {29, 26, 15}, // DFR
    {27, 44, 24}, // DLF
    {33, 53, 42}, // DBL
    {35, 17, 51}, // DRB
};
inline constexpr int edgeFacelet[12][2] = {
    {5, 10},  // UR
    {7, 19},  // UF
    {3, 37},  // UL
    {1, 46},  // UB
    {32, 16}, // DR
    {28, 25}, // DF
    {30, 43}, // DL
    {34, 52}, // DB
    {23, 12}, // FR
    {21, 41}, // FL
    {50, 39}, // BL
    {48, 14}, // BR
};

struct Cube {
    std::array<uint8_t, N_CORNERS> cp{};
    std::array<uint8_t, N_CORNERS> co{};
    std::array<uint8_t, N_EDGES> ep{};
    std::array<uint8_t, N_EDGES> eo{};
    std::array<uint8_t, N_CENTERS> ce{}; // center piece at face slot (piece id = color)
    bool operator==(const Cube&) const = default;

    static Cube solved();
    bool isSolved() const { return *this == solved(); }
};

// Facelet colors: 0..5 = U, R, F, D, L, B.
using Facelets = std::array<uint8_t, N_FACELETS>;

Facelets toFacelets(const Cube& c);
// Returns false and sets *err if the facelet state is not a legal 3x3 state.
bool fromFacelets(const Facelets& f, Cube& out, std::string* err = nullptr);
std::string faceletsToString(const Facelets& f);
// Accepts 54 chars using letters U R F D L B (and commonly used color aliases
// W=white->U, Y=yellow->D, G=green->F, O=orange->L; 'B' is blue).
bool faceletsFromString(std::string_view s, Facelets& out, std::string* err = nullptr);

// Apply transform m to state s: result[q] = s[m[q]] with orientations added.
Cube applyTransform(const Cube& s, const Cube& m);
// Apply a to-solved transform a then b.
inline Cube compose(const Cube& a, const Cube& b) { return applyTransform(a, b); }
Cube invertTransform(const Cube& m);
bool isValidState(const Cube& c, std::string* err = nullptr);

// ---- Move tables (initialized lazily) ----

struct TokenInfo {
    const char* name;
    int base;   // 0..17
    int power;  // 1, 2, 3
    bool rotation;
};

const TokenInfo& tokenInfo(int tokenId);
inline bool isRotationToken(int t) { return t >= ROTATION_BASE * 3; }
inline int tokenBase(int t) { return t / 3; }
inline int tokenPower(int t) { return t % 3 + 1; } // 1, 2, 3 (3 = prime)
inline int makeToken(int base, int power) { return base * 3 + ((power % 4) - 1); }
inline int inverseToken(int t) { return tokenBase(t) * 3 + (2 - (t % 3)); }
const Cube& tokenMove(int tokenId);

// Parses WCA-style notation. Accepts face turns, wide moves (Rw/r), slices
// (M/E/S), whole-cube rotations (x/y/z), primes (' or ’), half turns, and
// ignores whitespace and parentheses.
bool parseAlg(std::string_view alg, std::vector<int>& tokens, std::string* err = nullptr);

// Parses and rewrites the algorithm into fixed-frame physical moves with all
// whole-cube rotations removed (standard for executing algorithms on a cube
// without physically reorienting it).
bool normalizeAlg(std::string_view alg, std::vector<int>& tokens, std::string* err = nullptr);

std::string tokenName(int t);
std::string formatAlg(const std::vector<int>& tokens);

// Merge consecutive moves on the same base layer (U U -> U2, R R' -> nothing).
std::vector<int> simplifyAlg(const std::vector<int>& tokens);

// Move counts. Rotations are ignored. HTM/STM count each token as one move.
// QTM counts quarter turns (half turns = 2). "faceOnly" counts only face moves?
// No: slice/wide tokens are counted as one in HTM/STM, which is the usual
// convention for method move counts.
int countHTM(const std::vector<int>& tokens);
int countQTM(const std::vector<int>& tokens);
inline int countSTM(const std::vector<int>& tokens) { return countHTM(tokens); }

// Face helpers: 0=U,1=R,2=F,3=D,4=L,5=B.
inline constexpr char FACE_CHARS[6] = {'U', 'R', 'F', 'D', 'L', 'B'};
inline constexpr int OPPOSITE_FACE[6] = {3, 4, 5, 0, 1, 2};

// ---- Whole-cube rotation group (24 orientations) ----
int numRotations();
const Cube& rotationTransform(int orientation);
// Token in the physical frame equivalent to token `t` in a frame relabelled
// by a virtual rotation `orientation` (conjugation). Physical moves and
// whole-cube rotation tokens (x/y/z) are supported.
int orientationMapToken(int orientation, int t);
// Relabel state s by conjugation r^-1 * s * r. Centers of a solved-centre
// state stay solved. Solving the relabelled state with m'_i and mapping each
// move back with orientationMapToken(orientation, m'_i) solves s.
Cube relabelState(const Cube& s, int orientation);
// Compose virtual orientations (apply rotation token r after orientation o).
int nextOrientation(int orientation, int rotationToken);
// Find the orientation index for a whole-cube rotation state (or -1).
int findOrientation(const Cube& rotationCube);
// True if every face centre is on its home face (ce[i] == i).
bool centersSolved(const Cube& c);

} // namespace cube
