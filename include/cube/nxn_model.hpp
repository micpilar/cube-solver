#pragma once

// Cached structural model for the parameterised NxN engine: piece slots,
// orbits, canonical sticker ordering, generator permutations and the parity
// invariant space. Shared by state validation and the reduction solver.

#include "cube/nxn.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace cube::nxn {

struct WingSlot {
    int sticker[2] = {-1, -1};   // canonical sticker order
    int faceColor[2] = {-1, -1}; // solved face colours on those stickers
    int edgeLoc = -1;            // 0..11 physical edge location
    bool midge = false;          // central edge slot on odd cubes
    int orbit = -1;
    int orbitPos = -1;
    int legacyEdge = -1;         // midge-only legacy edge id
    int axis = -1;               // intermediate coordinate axis
    int q = 0;                   // intermediate coordinate
};

struct WingOrbit {
    bool midge = false;
    std::vector<int> slots; // global wing-slot indices
};

struct CenterSlot {
    int sticker = -1;
    int faceColor = -1; // solved colour / target face colour
    int orbit = -1;
    int orbitPos = -1;
};

struct CenterOrbit {
    bool fixed = false; // 6 fixed face centres on odd cubes
    int numColors = 6;
    std::vector<int> slots; // global centre-slot indices
    std::array<int, 6> targetCounts{};
};

struct Model {
    int N = 0;
    int facelets = 0;

    std::array<std::array<int, 3>, 8> cornerSticker{};

    std::vector<WingSlot> wingSlots;
    std::vector<WingOrbit> wingOrbits;
    std::vector<int> wingStickerToSlot; // facelet -> wing slot or -1

    std::vector<CenterSlot> centerSlots;
    std::vector<CenterOrbit> centerOrbits;
    std::vector<int> centerStickerToSlot; // facelet -> centre slot or -1

    // Unique single-layer generators: axes x/y/z from positive faces
    // R(1), U(0), F(2), each depth 1..N and powers 1..3.
    std::vector<Move> generators;

    // Generator slot permutations in dst->src form, indexed globally by slot.
    std::vector<std::vector<int>> wingGenPerm;   // [gen][global wing slot]
    std::vector<std::vector<int>> centerGenPerm; // [gen][global centre slot]
    std::vector<std::array<int, 8>> cornerGenPerm;

    // Parity basis over {corner, wing orbits..., fixed centre orbit?}.
    int parityBits = 0;
    std::vector<std::vector<uint8_t>> parityBasis;
    std::vector<int> parityPivots; // pivot bit for each parityBasis vector

    // Index of the fixed-centre orbit, or -1 on even cubes.
    int fixedCenterOrbit = -1;

    // Maps a single-layer move (width 1) to a generator index [0,9N), or -1.
    int generatorIndex(const Move& m) const;
};

const Model* modelFor(int N);
const Model& modelRef(int N);

// Helpers extracting orbit-local permutations for a generator or arbitrary
// single-layer move. Returned vectors use dst->src local-index form.
std::vector<int> wingOrbitPerm(const Model& m, int orbitId, const Move& mv);
std::vector<int> centerOrbitPerm(const Model& m, int orbitId, const Move& mv);
bool modelMoveToGenerator(const Model& m, const Move& mv, Move& genMove, int& genIdx);

// Parity of a permutation given in dst->src array form (array of old indices).
int permParity(const std::vector<int>& p);
int permParity(const int* p, int n);

} // namespace cube::nxn
