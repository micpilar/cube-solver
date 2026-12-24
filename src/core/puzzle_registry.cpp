#include "cube/puzzle.hpp"

#include "cube/report.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <sstream>

namespace cube {

namespace {

PuzzleStageDescriptor st(std::string id, std::string name) {
    return PuzzleStageDescriptor{std::move(id), std::move(name)};
}

PuzzleMethodDescriptor method(std::string id, std::string name, std::string description,
                              std::vector<std::string> aliases, bool beta, bool implemented,
                              std::vector<PuzzleStageDescriptor> stages,
                              std::vector<std::string> stopAfter,
                              std::vector<std::string> options) {
    PuzzleMethodDescriptor m;
    m.id = std::move(id);
    m.name = std::move(name);
    m.description = std::move(description);
    m.aliases = std::move(aliases);
    m.beta = beta;
    m.implemented = implemented;
    m.stages = std::move(stages);
    m.stopAfter = std::move(stopAfter);
    m.options = std::move(options);
    return m;
}

PuzzleDescriptor cube3() {
    PuzzleDescriptor p;
    p.id = "3x3";
    p.name = "3x3x3";
    p.aliases = {"3x3x3", "3", "cube", "rubiks-cube", "rubik", "333"};
    p.implemented = true;
    p.fixedSize = 3;
    p.notation = "WCA face turns, wide moves, slices and rotations (U R F D L B, M E S, x y z)";
    p.stateFormat = "54 facelets in URFDLB order";
    p.inputModes = {"scramble", "facelets", "state"};
    p.renderer = "cube3d";
    p.methods = {
        method("optimal", "Optimal",
               "Two-phase Kociemba solver with Fast and Proven-optimal modes.", {},
               false, true, {st("optimal", "Optimal")}, {"optimal"},
               {"metric", "optimalMode"}),
        method("cfop", "CFOP",
               "Cross, F2L and customisable last layer (OLL/PLL, COLL, OLLCP, ZBLS/ZBLL, WV, VHLS).",
               {}, false, true,
               {st("cross", "Cross"), st("f2l", "F2L"), st("f2l3", "F2L-1"),
                st("eoll", "EOLL"), st("ocll", "OCLL"), st("oll", "OLL"),
                st("cpll", "CPLL"), st("epll", "EPLL"), st("pll", "PLL"),
                st("wv", "WV"), st("zbls", "ZBLS"), st("zbll", "ZBLL"),
                st("coll", "COLL"), st("ollcp", "OLLCP"), st("vhls", "VHLS")},
               {"cross", "f2l", "f2l3", "f2l_last", "eoll", "ocll", "oll", "cpll", "epll",
                "pll", "wv", "zbls", "zbll", "coll", "ollcp", "vhls"},
               {"neutrality", "searchDepth", "llPlan", "ollLooks", "pllLooks", "customChain"}),
        method("roux", "Roux",
               "First block, second block, CMLL and <M,U> LSE (split 4a/4b/4c or EOLR).", {},
               false, true,
               {st("fb", "First block"), st("sb", "Second block"), st("cmll", "CMLL"),
                st("lse_eo", "LSE 4a EO"), st("lse_ulur", "LSE 4b UL/UR"),
                st("eolr", "EOLR"), st("lse_l4e", "LSE L4E")},
               {"fb", "sb", "cmll", "lse_eo", "lse_ulur", "eolr", "lse_l4e", "lse"},
               {"neutrality", "searchDepth", "rouxRightBlock", "rouxEolr"}),
        method("zz", "ZZ",
               "EOLine or EOCross, EO-preserving F2L and last-layer options.", {},
               false, true,
               {st("eoline", "EOLine"), st("eocross", "EOCross"), st("f2l", "F2L"),
                st("f2l3", "F2L-1"), st("f2l_last", "F2L last pair"), st("eoll", "EOLL"),
                st("ocll", "OCLL"), st("oll", "OLL"), st("cpll", "CPLL"), st("epll", "EPLL"),
                st("pll", "PLL"), st("wv", "WV"), st("zbls", "ZBLS"), st("zbll", "ZBLL"),
                st("coll", "COLL"), st("ollcp", "OLLCP"), st("vhls", "VHLS")},
               {"eoline", "eocross", "f2l", "f2l3", "f2l_last", "eoll", "ocll", "oll",
                "cpll", "epll", "pll", "wv", "zbls", "zbll", "coll", "ollcp", "vhls"},
               {"neutrality", "searchDepth", "zzCross", "llPlan", "ollLooks", "pllLooks",
                "customChain"}),
        method("petrus", "Petrus",
               "2x2x2 block, 2x2x3 block, EO, F2L and last-layer options.", {},
               false, true,
               {st("p222", "2x2x2 block"), st("p223", "2x2x3 block"), st("eo", "EO"),
                st("cross_edge", "Cross edge (DF)"), st("f2l", "F2L"), st("f2l3", "F2L-1"),
                st("f2l_last", "F2L last pair"), st("eoll", "EOLL"), st("ocll", "OCLL"),
                st("oll", "OLL"), st("cpll", "CPLL"), st("epll", "EPLL"), st("pll", "PLL"),
                st("wv", "WV"), st("zbls", "ZBLS"), st("zbll", "ZBLL"), st("coll", "COLL"),
                st("ollcp", "OLLCP"), st("vhls", "VHLS")},
               {"p222", "p223", "eo", "cross_edge", "f2l", "f2l3", "f2l_last", "eoll",
                "ocll", "oll", "cpll", "epll", "pll", "wv", "zbls", "zbll", "coll",
                "ollcp", "vhls"},
               {"neutrality", "searchDepth", "llPlan", "ollLooks", "pllLooks", "customChain"}),
        method("bld", "Blindfolded",
               "Old Pochmann or M2 edges + OP corners with Speffz memo and grouped execution.",
               {"blindfolded"}, false, true, {st("bld", "Blindfolded")}, {"bld"},
               {"bldM2Edges"}),
    };
    return p;
}

PuzzleDescriptor cube2() {
    PuzzleDescriptor p;
    p.id = "2x2";
    p.name = "2x2x2";
    p.aliases = {"2x2x2", "2", "pocket-cube", "222"};
    p.implemented = true;
    p.fixedSize = 2;
    p.notation = "WCA face turns (U R F D L B) and whole-cube rotations";
    p.stateFormat = "24 facelets in URFDLB order (6 faces x 2x2 stickers)";
    p.inputModes = {"scramble", "state"};
    p.renderer = "cube3d";
    p.methods = {
        method("optimal", "Optimal", "Shortest 2x2x2 solution in face-turn or quarter-turn metric.",
               {}, false, true, {st("optimal", "Optimal")}, {"optimal"}, {"metric", "optimalMode"}),
        method("ortega", "Ortega",
               "Solve one face, orient the last layer, then permute both layers.", {}, false,
               true,
               {st("face", "First face"), st("oll", "OLL"), st("pbl", "PBL")},
               {"face", "oll", "pbl"}, {"llPlan"}),
        method("lbl", "Layer-by-layer",
               "Build the first layer, orient the last layer, then permute the last layer.", {},
               false, true,
               {st("first_layer", "First layer"), st("oll", "Orient last layer"),
                st("pll", "Permute last layer")},
               {"first_layer", "oll", "pll"}, {"llPlan"}),
    };
    return p;
}

PuzzleDescriptor cube4() {
    PuzzleDescriptor p;
    p.id = "4x4";
    p.name = "4x4x4";
    p.aliases = {"4x4x4", "4", "revenge", "444"};
    p.implemented = true;
    p.fixedSize = 4;
    p.notation = "WCA face turns, wide moves and inner slices (Rw, 2R, ...)";
    p.stateFormat = "96 facelets in URFDLB order (6 faces x 4x4 stickers)";
    p.inputModes = {"scramble", "state"};
    p.renderer = "cube3d";
    p.methods = {
        method("reduction", "Reduction",
               "Pair centres, pair wings, then solve as a 3x3x3 with parity handling.", {},
               false, true,
               {st("centers", "Centres"), st("edge_pairing", "Edge pairing"),
                st("three_by_three", "3x3x3 stage")},
               {"centers", "edge_pairing", "three_by_three"},
               {"parity", "metric", "optimalMode"}),
        method("yau", "Yau",
               "Build two opposite centres, cross edges, remaining centres and pair edges.", {},
               true, true,
               {st("first_centers", "First two centres"), st("cross_edges", "Cross edges"),
                st("remaining_centers", "Remaining centres"),
                st("edge_pairing", "Edge pairing"), st("three_by_three", "3x3x3 stage")},
               {"first_centers", "cross_edges", "remaining_centers", "edge_pairing",
                "three_by_three"},
               {"parity"}),
    };
    return p;
}

PuzzleDescriptor cubeN() {
    PuzzleDescriptor p;
    p.id = "nxn";
    p.name = "NxNxN";
    p.aliases = {"nxnxn", "big-cubes", "big", "arbitrary", "nx"};
    p.implemented = true;
    p.arbitrarySize = true;
    p.fixedSize = 0;
    p.notation = "WCA face turns, wide moves and inner slices for arbitrary N >= 2";
    p.stateFormat = "6*N*N facelets in URFDLB order (6 faces x NxN stickers)";
    p.inputModes = {"scramble", "state", "size"};
    p.renderer = "cube3d";
    p.methods = {
        method("reduction", "Reduction",
               "Build centres, pair all wings, then reduce to the 3x3x3 stage.", {}, false,
               true,
               {st("centers", "Centres"), st("edge_pairing", "Edge pairing"),
                st("reduce_to_3x3", "Reduced 3x3x3 stage")},
               {"centers", "edge_pairing", "reduce_to_3x3"},
               {"size", "parity", "metric", "optimalMode"}),
        method("yau", "Yau",
               "Opposite centres, cross edges, remaining centres, edge pairing, 3x3x3.", {},
               true, true,
               {st("first_centers", "First two centres"), st("cross_edges", "Cross edges"),
                st("remaining_centers", "Remaining centres"),
                st("edge_pairing", "Edge pairing"), st("three_by_three", "3x3x3 stage")},
               {"first_centers", "cross_edges", "remaining_centers", "edge_pairing",
                "three_by_three"},
               {"size", "parity"}),
        method("beginner", "Beginner reduction",
               "Layer-by-layer centre and edge pairing for any cube size.", {}, false, true,
               {st("centers", "Centres"), st("edge_pairing", "Edge pairing"),
                st("three_by_three", "3x3x3 stage")},
               {"centers", "edge_pairing", "three_by_three"}, {"size"}),
    };
    return p;
}

PuzzleDescriptor sq1() {
    PuzzleDescriptor p;
    p.id = "sq1";
    p.name = "Square-1";
    p.aliases = {"square-1", "square1", "sq-1", "square one"};
    p.implemented = true;
    p.notation = "WCA (x,y)/ with 30-degree rotations and slice turns";
    p.stateFormat =
        "25-char canonical slot string: 24 hex slot digits + slice bit (00..ff + 0/1)";
    p.inputModes = {"scramble", "state"};
    p.renderer = "sq1";
    p.methods = {
        method("vandenbergh", "Vandenbergh",
               "Cubeshape, orient corners and edges, permute corners and edges.", {"vdb", "v"},
               false, true,
               {st("cubeshape", "Cubeshape"), st("co", "Corner Orientation (CO)"),
                st("eo", "Edge Orientation (EO)"), st("cp", "Corner Permutation (CP)"),
                st("ep", "Edge Permutation (EP)")},
               {"cubeshape", "co", "eo", "cp", "ep"}, {"metric", "nodes"}),
        method("lin", "Lin",
               "Cubeshape, Orient Both Layers (OBL), Permute Both Layers (PBL).", {}, false,
               true,
               {st("cubeshape", "Cubeshape"), st("obl", "Orient Both Layers (OBL)"),
                st("pbl", "Permute Both Layers (PBL)")},
               {"cubeshape", "obl", "pbl"}, {"metric", "nodes"}),
    };
    return p;
}

PuzzleDescriptor skewb() {
    PuzzleDescriptor p;
    p.id = "skewb";
    p.name = "Skewb";
    p.aliases = {"skewb"};
    p.implemented = false;
    p.notation = "WCA Skewb notation (R U L B and wide moves)";
    p.stateFormat = "Skewb corner/centre state";
    p.inputModes = {"scramble", "state"};
    p.renderer = "skewb";
    p.methods = {
        method("optimal", "Optimal", "Shortest Skewb solution (God's algorithm table).", {},
               false, false, {st("optimal", "Optimal")}, {"optimal"},
               {"metric", "optimalMode"}),
        method("sarah", "Sarah's Advanced", "Sarah's advanced Skewb last-layer method.", {},
               true, false,
               {st("first_layer", "First layer"), st("sarah_advanced", "Sarah's Advanced")},
               {"first_layer", "sarah_advanced"}, {"llPlan"}),
        method("lbl", "Layer-by-layer", "Build the first layer and finish the last layer.", {},
               false, false,
               {st("first_layer", "First layer"), st("last_layer", "Last layer")},
               {"first_layer", "last_layer"}, {"llPlan"}),
    };
    return p;
}

PuzzleDescriptor clock() {
    PuzzleDescriptor p;
    p.id = "clock";
    p.name = "Rubik's Clock";
    p.aliases = {"rubiks-clock", "clock", "rubik-clock"};
    p.implemented = false;
    p.notation = "WCA clock pin and dial notation (UR, DR, DL, UL, U, R, D, L, ALL)";
    p.stateFormat = "14 dial values + 4 pins";
    p.inputModes = {"scramble", "state"};
    p.renderer = "clock";
    p.methods = {
        method("standard", "Standard/Flip",
               "Standard clock solve with pin flips and dial turns.", {"standard-flip"},
               false, false,
               {st("crosses", "Crosses"), st("corners", "Corners")}, {"crosses", "corners"},
               {"llPlan"}),
        method("7simul", "7-Simul No-Flip",
               "Seven-simul simultaneous no-flip clock solving method.", {"7-simul"},
               true, false, {st("simul", "7-Simul No-Flip")}, {"simul"}, {"llPlan"}),
    };
    return p;
}

PuzzleDescriptor megaminx() {
    PuzzleDescriptor p;
    p.id = "megaminx";
    p.name = "Megaminx";
    p.aliases = {"megaminx", "mega"};
    p.implemented = false;
    p.notation = "WCA Megaminx notation (R U F L D B, wide moves, rotations)";
    p.stateFormat = "dodecahedral facelet state";
    p.inputModes = {"scramble", "state"};
    p.renderer = "megaminx";
    p.methods = {
        method("beginner", "Beginner layer-by-layer",
               "Star, S2L pairs and last-layer steps for Megaminx.", {}, false, false,
               {st("star", "Star"), st("f2l_s2l", "F2L / S2L"), st("last_layer", "Last layer")},
               {"star", "f2l_s2l", "last_layer"}, {"llPlan"}),
        method("westlund", "Westlund S2L + 4LLL",
               "Westlund S2L followed by four-look last layer.", {}, true, false,
               {st("star", "Star"), st("s2l", "Westlund S2L"), st("4lll", "4LLL")},
               {"star", "s2l", "4lll"}, {"llPlan"}),
    };
    return p;
}

PuzzleDescriptor pyraminx() {
    PuzzleDescriptor p;
    p.id = "pyraminx";
    p.name = "Pyraminx";
    p.aliases = {"pyraminx", "pyra"};
    p.implemented = false;
    p.notation = "WCA Pyraminx notation (U L R B and tips)";
    p.stateFormat = "Pyraminx tips/centres/edges state";
    p.inputModes = {"scramble", "state"};
    p.renderer = "pyraminx";
    p.methods = {
        method("optimal", "Optimal", "Shortest Pyraminx solution.", {}, false, false,
               {st("optimal", "Optimal")}, {"optimal"}, {"metric", "optimalMode"}),
        method("lbl", "Layer-by-layer", "Tips, centres, first layer and last layer.", {},
               false, false,
               {st("tips", "Tips"), st("centers", "Centres"), st("first_layer", "First layer"),
                st("last_layer", "Last layer")},
               {"tips", "centers", "first_layer", "last_layer"}, {"llPlan"}),
        method("vfirst", "V-first/1-Flip", "V-first with one-flip last layer.", {"v-first"},
               true, false,
               {st("v", "V"), st("last_layer", "Last layer")}, {"v", "last_layer"},
               {"llPlan"}),
    };
    return p;
}

PuzzleDescriptor fto() {
    PuzzleDescriptor p;
    p.id = "fto";
    p.name = "Face-Turning Octahedron";
    p.aliases = {"face-turning-octahedron", "fto", "octahedron"};
    p.implemented = false;
    p.notation = "Face-turn Octahedron notation (U F R L B D, ...)";
    p.stateFormat = "octahedral facelet state";
    p.inputModes = {"scramble", "state"};
    p.renderer = "fto";
    p.methods = {
        method("beginner", "Beginner", "Beginner layer-by-layer FTO reduction.", {}, false,
               false,
               {st("first_face", "First face"), st("s2l", "S2L"), st("last_layer", "Last layer")},
               {"first_face", "s2l", "last_layer"}, {"llPlan"}),
        method("bencisco", "Bencisco", "Bencisco advanced FTO method.", {}, true, false,
               {st("bencisco", "Bencisco blocks"), st("last_layer", "Last layer")},
               {"bencisco", "last_layer"}, {"llPlan"}),
    };
    return p;
}

std::string lowerCopy(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    return out;
}

std::string trimLower(std::string_view s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return lowerCopy(s.substr(a, b - a));
}

bool parseSizeNumber(std::string_view s, uint64_t& out) {
    if (s.empty()) return false;
    uint64_t v = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        uint64_t d = static_cast<uint64_t>(c - '0');
        if (v > (UINT64_MAX - d) / 10) return false;
        v = v * 10 + d;
    }
    out = v;
    return true;
}

bool parseNumericAlias(const std::string& low, uint64_t& n, uint64_t& variant) {
    // Accept NxN, NxNxN and N (for 2/3/4) style aliases.
    variant = 0;
    if (low.size() == 1 && low[0] >= '2' && low[0] <= '4') {
        n = static_cast<uint64_t>(low[0] - '0');
        return true;
    }
    size_t x1 = low.find('x');
    if (x1 == std::string::npos || x1 == 0) return false;
    if (!parseSizeNumber(low.substr(0, x1), n)) return false;
    size_t pos = x1 + 1;
    if (pos >= low.size()) return false;
    uint64_t second = 0, third = 0;
    size_t x2 = low.find('x', pos);
    if (x2 == std::string::npos) {
        if (!parseSizeNumber(low.substr(pos), second)) return false;
        if (second != n) return false;
        variant = 2;
        return true;
    }
    if (x2 == pos || !parseSizeNumber(low.substr(pos, x2 - pos), second) || second != n)
        return false;
    if (!parseSizeNumber(low.substr(x2 + 1), third) || third != n) return false;
    variant = 3;
    return true;
}

void appendStringArray(std::ostringstream& o, const std::vector<std::string>& v) {
    o << "[";
    for (size_t i = 0; i < v.size(); ++i) {
        if (i) o << ",";
        o << jsonString(v[i]);
    }
    o << "]";
}

} // namespace

const std::vector<PuzzleDescriptor>& puzzleDescriptors() {
    static const std::vector<PuzzleDescriptor> list = {
        cube3(), cube2(), cube4(), cubeN(), sq1(), skewb(), clock(), megaminx(), pyraminx(), fto(),
    };
    return list;
}

const PuzzleDescriptor* findPuzzleDescriptor(std::string_view id) {
    std::string low = lowerCopy(id);
    for (const auto& p : puzzleDescriptors())
        if (p.id == low) return &p;
    return nullptr;
}

const PuzzleMethodDescriptor* findMethodDescriptor(const PuzzleDescriptor& puzzle,
                                                   std::string_view methodId) {
    std::string low = trimLower(methodId);
    for (const auto& m : puzzle.methods) {
        if (m.id == low) return &m;
        for (const auto& a : m.aliases)
            if (lowerCopy(a) == low) return &m;
    }
    return nullptr;
}

const PuzzleMethodDescriptor* findMethodDescriptor(const std::string& puzzleId,
                                                   std::string_view methodId) {
    const PuzzleDescriptor* p = findPuzzleDescriptor(puzzleId);
    return p ? findMethodDescriptor(*p, methodId) : nullptr;
}

bool resolvePuzzle(std::string_view name, uint64_t explicitSize, PuzzleResolution& out,
                   std::string* err) {
    auto fail = [&](const std::string& msg) {
        if (err) *err = msg;
        return false;
    };
    std::string low = trimLower(name);
    if (low.empty()) low = "3x3";
    const auto& list = puzzleDescriptors();
    const PuzzleDescriptor* picked = nullptr;
    uint64_t sizeFromName = 0;
    uint64_t variant = 0;
    bool numeric = parseNumericAlias(low, sizeFromName, variant);
    if (numeric) {
        if (sizeFromName < 2) return fail("cube size must be at least 2");
        if (sizeFromName == 2) picked = findPuzzleDescriptor("2x2");
        else if (sizeFromName == 3) picked = findPuzzleDescriptor("3x3");
        else if (sizeFromName == 4) picked = findPuzzleDescriptor("4x4");
        else picked = findPuzzleDescriptor("nxn");
    } else {
        for (const auto& p : list) {
            if (p.id == low) {
                picked = &p;
                break;
            }
            for (const auto& a : p.aliases)
                if (lowerCopy(a) == low) {
                    picked = &p;
                    break;
                }
            if (picked) break;
        }
    }
    if (!picked) {
        std::string names;
        for (const auto& p : list) {
            if (!names.empty()) names += ", ";
            names += p.id;
        }
        return fail("unknown puzzle '" + std::string(name) + "' (available: " + names + ")");
    }
    uint64_t size = 0;
    if (picked->fixedSize > 0) {
        size = picked->fixedSize;
        if (explicitSize != 0 && explicitSize != size)
            return fail("size " + std::to_string(explicitSize) + " conflicts with puzzle '" +
                        picked->id + "' (" + std::to_string(size) + "x" + std::to_string(size) +
                        "x" + std::to_string(size) + ")");
    } else if (picked->arbitrarySize) {
        if (explicitSize != 0) size = explicitSize;
        else if (sizeFromName != 0) size = sizeFromName;
        else
            return fail("puzzle '" + picked->id + "' requires --size N / size=N (N >= 2)");
        if (size < 2) return fail("cube size must be at least 2");
    } else {
        size = 0;
        if (explicitSize != 0)
            return fail("puzzle '" + picked->id + "' does not take --size");
    }
    out.descriptor = picked;
    out.size = size;
    return true;
}

std::string puzzlesJson() {
    std::ostringstream o;
    o << "{\"version\":\"1.0\",\"puzzles\":[";
    const auto& list = puzzleDescriptors();
    for (size_t pi = 0; pi < list.size(); ++pi) {
        const auto& p = list[pi];
        if (pi) o << ",";
        o << "{";
        o << "\"id\":" << jsonString(p.id);
        o << ",\"name\":" << jsonString(p.name);
        o << ",\"aliases\":";
        appendStringArray(o, p.aliases);
        o << ",\"implemented\":" << (p.implemented ? "true" : "false");
        o << ",\"status\":" << jsonString(p.implemented ? "implemented" : "planned");
        o << ",\"arbitrarySize\":" << (p.arbitrarySize ? "true" : "false");
        if (p.fixedSize) o << ",\"fixedSize\":" << p.fixedSize;
        o << ",\"notation\":" << jsonString(p.notation);
        o << ",\"stateFormat\":" << jsonString(p.stateFormat);
        o << ",\"inputModes\":";
        appendStringArray(o, p.inputModes);
        o << ",\"renderer\":" << jsonString(p.renderer);
        o << ",\"methods\":[";
        for (size_t mi = 0; mi < p.methods.size(); ++mi) {
            const auto& m = p.methods[mi];
            if (mi) o << ",";
            o << "{";
            o << "\"id\":" << jsonString(m.id);
            o << ",\"name\":" << jsonString(m.name);
            o << ",\"description\":" << jsonString(m.description);
            o << ",\"aliases\":";
            appendStringArray(o, m.aliases);
            o << ",\"beta\":" << (m.beta ? "true" : "false");
            o << ",\"implemented\":" << (m.implemented ? "true" : "false");
            o << ",\"stages\":[";
            for (size_t si = 0; si < m.stages.size(); ++si) {
                if (si) o << ",";
                o << "{\"id\":" << jsonString(m.stages[si].id)
                  << ",\"name\":" << jsonString(m.stages[si].name) << "}";
            }
            o << "],\"stopAfter\":";
            appendStringArray(o, m.stopAfter);
            o << ",\"options\":";
            appendStringArray(o, m.options);
            o << "}";
        }
        o << "]}";
    }
    o << "]}";
    return o.str();
}

} // namespace cube
