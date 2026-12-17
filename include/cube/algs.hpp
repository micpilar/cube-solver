#pragma once

#include "cube/cube.hpp"

#include <string>
#include <vector>

namespace cube {

enum class AlgSet {
    OLL,
    EOLL,
    OCLL,
    PLL,
    OLLCP,
    COLL,
    CMLL,
    ZBLL,
    ELL,
    CPCLL, // corner permutation step (2-look PLL)
    EPLL,
    F2L,
    WVLS,
    ZBLS,
    VHLS,
    ZZF2L,
};

struct AlgMatch {
    bool found = false;
    bool skipped = false; // already at the stage goal; moves is empty
    AlgSet set = AlgSet::OLL;
    std::string caseName;
    std::string alg;        // formatted move sequence, including AUF moves
    std::vector<int> moves; // includes pre/post AUF
};

// Stage predicates (centres must be solved unless noted).
bool f2lSolved(const Cube& c);
bool allCornersSolved(const Cube& c);
bool allEdgesOriented(const Cube& c);
bool allCornersOriented(const Cube& c);
bool blockEdgesSolved(const Cube& c);

// Last-layer / slot algorithm lookups. Each lookup verifies its own result;
// when it misses (should only happen for unsupported slot setups) found=false.
AlgMatch lookupOLL(const Cube& c);
AlgMatch lookupEOLL(const Cube& c);
AlgMatch lookupOCLL(const Cube& c);
AlgMatch lookupPLL(const Cube& c);
AlgMatch lookupOLLCP(const Cube& c);
AlgMatch lookupCOLL(const Cube& c);
AlgMatch lookupCMLL(const Cube& c);
AlgMatch lookupZBLL(const Cube& c);
AlgMatch lookupELL(const Cube& c);
AlgMatch lookupCPLL(const Cube& c);
AlgMatch lookupEPLL(const Cube& c);
AlgMatch lookupWVLS(const Cube& c);
AlgMatch lookupZBLS(const Cube& c);
AlgMatch lookupVHLS(const Cube& c);
AlgMatch lookupZZF2L(const Cube& c, int slot);

// F2L pair lookup in the standard FR slot (corner 4, edge 8). The state must
// have the cross and the other three F2L slots solved.
AlgMatch lookupF2LPair(const Cube& c);
AlgMatch lookupF2LPairSlot(const Cube& c, int slot); // 0=FR,1=FL,2=BL,3=BR
bool f2lPairKeyCovered(const Cube& c); // whether the FR pair configuration is in the table

} // namespace cube
