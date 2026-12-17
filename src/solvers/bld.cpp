#include "cube/methods.hpp"

#include <array>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace cube {
namespace {

// Speffz sticker letters A..X for corners and edges (face order U L F R B D).
// Home facelet -> letter index. Both tables contain every letter exactly once.
struct LetterTables {
    std::array<int, N_FACELETS> corner{};
    std::array<int, N_FACELETS> edge{};
    std::array<int, 24> edgePos{};
    std::array<int, 24> edgeSide{};
    std::array<int, 24> cornerPos{};
    std::array<int, 24> cornerSide{};
    LetterTables() {
        corner.fill(-1);
        edge.fill(-1);
        edgePos.fill(-1);
        edgeSide.fill(-1);
        cornerPos.fill(-1);
        cornerSide.fill(-1);
        // Corner stickers. Each facelet index here is (position, side) in the
        // cubie facelet tables below:
        //   ULB {0=A,36=E,47=R}, UBR {2=B,45=Q,11=N}, UFR {8=C,9=M,20=J},
        //   UFL {6=D,38=F,18=I}, DFR {29=V,15=P,26=K}, DLF {27=U,44=G,24=L},
        //   DBL {33=X,53=S,42=H}, DRB {35=W,17=O,51=T}.
        struct Item { int facelet; char letter; };
        static constexpr Item cornerItems[] = {
            {0, 'A'}, {36, 'E'}, {47, 'R'}, {2, 'B'}, {45, 'Q'}, {11, 'N'},
            {8, 'C'}, {9, 'M'}, {20, 'J'}, {6, 'D'}, {38, 'F'}, {18, 'I'},
            {29, 'V'}, {15, 'P'}, {26, 'K'}, {27, 'U'}, {44, 'G'}, {24, 'L'},
            {33, 'X'}, {53, 'S'}, {42, 'H'}, {35, 'W'}, {17, 'O'}, {51, 'T'},
        };
        for (const auto& it : cornerItems)
            corner[it.facelet] = it.letter - 'A';
        for (int p = 0; p < N_CORNERS; ++p)
            for (int s = 0; s < 3; ++s) {
                int l = corner[cornerFacelet[p][s]];
                cornerPos[l] = p;
                cornerSide[l] = s;
            }
        // Edge stickers:
        // UR {5=B,10=M}, UF {7=C,19=I}, UL {3=D,37=E}, UB {1=A,46=Q},
        // DR {32=V,16=O}, DF {28=U,25=K}, DL {30=X,43=G}, DB {34=W,52=S},
        // FR {23=J,12=P}, FL {21=L,41=F}, BL {50=R,39=H}, BR {48=T,14=N}.
        static constexpr Item edgeItems[] = {
            {5, 'B'}, {10, 'M'}, {7, 'C'}, {19, 'I'}, {3, 'D'}, {37, 'E'},
            {1, 'A'}, {46, 'Q'}, {32, 'V'}, {16, 'O'}, {28, 'U'}, {25, 'K'},
            {30, 'X'}, {43, 'G'}, {34, 'W'}, {52, 'S'}, {23, 'J'}, {12, 'P'},
            {21, 'L'}, {41, 'F'}, {50, 'R'}, {39, 'H'}, {48, 'T'}, {14, 'N'},
        };
        for (const auto& it : edgeItems)
            edge[it.facelet] = it.letter - 'A';
        for (int p = 0; p < N_EDGES; ++p)
            for (int s = 0; s < 2; ++s) {
                int l = edge[edgeFacelet[p][s]];
                edgePos[l] = p;
                edgeSide[l] = s;
            }
        // Sanity: every letter appears once per piece type.
        for (int l = 0; l < 24; ++l) {
            if (edgePos[l] < 0 || cornerPos[l] < 0)
                throw std::runtime_error("Speffz letter table incomplete");
        }
    }
};

const LetterTables& letters() {
    static const LetterTables t;
    return t;
}

Cube transformOfString(const std::string& s) {
    std::vector<int> tokens;
    std::string err;
    if (!normalizeAlg(s, tokens, &err))
        throw std::runtime_error("invalid built-in BLD algorithm: " + s + ": " + err);
    Cube c = Cube::solved();
    for (int t : tokens) c = applyTransform(c, tokenMove(t));
    return c;
}

std::vector<int> parseTokens(const std::string& s, bool normalize) {
    std::vector<int> tokens;
    std::string err;
    bool ok = normalize ? normalizeAlg(s, tokens, &err) : parseAlg(s, tokens, &err);
    if (!ok) throw std::runtime_error("invalid built-in BLD algorithm: " + s + ": " + err);
    return tokens;
}

std::vector<int> inverseTokens(const std::vector<int>& tokens) {
    std::vector<int> out;
    out.reserve(tokens.size());
    for (auto it = tokens.rbegin(); it != tokens.rend(); ++it)
        out.push_back(inverseToken(*it));
    return out;
}

struct BldTables {
    static constexpr const char* T_PERM = "R U R' U' R' F R2 U' R' U' R U R' F'";
    static constexpr const char* Y_PERM = "R U' R' U' R U R' F' R U R' U' R' F R";
    static constexpr const char* RA_PERM = "R U' R' U' R U R D R' U' R D' R' U2 R' U'";
    static constexpr const char* M2_PARITY = "M2 L' U' L U M2 U' L' U L M2";

    Cube tPerm, yPerm, raPerm, m2Parity;
    std::array<Cube, 24> edgeOp;   // S T S^-1
    std::array<Cube, 24> cornerOp; // S Y S^-1
    std::map<char, std::string> edgeSetup;
    std::map<char, std::string> cornerSetup;
    std::array<Cube, 24> m2Op; // static target algorithm per letter
    std::array<bool, 24> m2Has{};
    std::array<std::string, 24> m2Setup;
    std::array<std::string, 24> m2Core;
    std::array<std::string, 24> m2CoreName;

    BldTables() {
        tPerm = transformOfString(T_PERM);
        yPerm = transformOfString(Y_PERM);
        raPerm = transformOfString(RA_PERM);
        m2Parity = transformOfString(M2_PARITY);

        // Old Pochmann edge setups (buffer UR, target UL, T perm). Every sticker
        // except the buffer stickers B and M has a setup bringing it to D/UL.
        edgeSetup = {
            {'A', "l2 D' L2"}, {'C', "l2 D L2"}, {'D', ""}, {'E', "L d' L"},
            {'F', "d' L"}, {'G', "L' d' L"}, {'H', "d L'"}, {'I', "l D' L2"},
            {'J', "d2 L"}, {'K', "l D L2"}, {'L', "L'"}, {'N', "d L"},
            {'O', "D' l D L2"}, {'P', "d' L'"}, {'Q', "l' D L2"}, {'R', "L"},
            {'S', "l' D' L2"}, {'T', "d2 L'"}, {'U', "D' L2"}, {'V', "D2 L2"},
            {'W', "D L2"}, {'X', "L2"},
        };
        // Old Pochmann corner setups (buffer ULB, target DFR/P, modified Y perm).
        cornerSetup = {
            {'B', "R D'"}, {'C', "F"}, {'D', "F R'"}, {'F', "F2"}, {'G', "D2 R"},
            {'H', "D2"}, {'I', "F' D"}, {'J', "R2 D'"}, {'K', "F D"}, {'L', "D"},
            {'M', "R'"}, {'N', "R2"}, {'O', "R"}, {'P', ""}, {'Q', "R' F"},
            {'S', "D' R"}, {'T', "D'"}, {'U', "F'"}, {'V', "F' R'"}, {'W', "R2 F"},
            {'X', "D F'"},
        };
        for (const auto& [ch, setup] : edgeSetup) {
            Cube s = transformOfString(setup);
            edgeOp[ch - 'A'] = compose(compose(s, tPerm), invertTransform(s));
        }
        for (const auto& [ch, setup] : cornerSetup) {
            Cube s = transformOfString(setup);
            cornerOp[ch - 'A'] = compose(compose(s, yPerm), invertTransform(s));
        }

        // M2 edge targets: setup + core + inverse(setup). Special M-slice
        // stickers C/W/I/S use dedicated self-contained core algorithms. The
        // rotated setups (leading x') map the R/L frame to the buffer frame and
        // their inverse cancels the rotation exactly.
        auto addM2 = [&](char ch, const char* setup, const char* core, const char* coreName) {
            int idx = ch - 'A';
            m2Setup[idx] = setup;
            m2Core[idx] = core;
            m2CoreName[idx] = coreName;
            auto st = parseTokens(setup, false);
            auto ct = parseTokens(core, true);
            auto inv = inverseTokens(st);
            std::string full = std::string(setup) + " " + core;
            for (int t : inv) full += " " + tokenName(t);
            m2Op[idx] = transformOfString(full);
            m2Has[idx] = true;
        };
        // U-layer and side-slot targets.
        addM2('A', "", "M2", "M2");
        addM2('B', "R' U R U'", "M2", "M2");
        addM2('D', "L U' L' U", "M2", "M2");
        addM2('J', "U R U'", "M2", "M2");
        addM2('L', "U' L' U", "M2", "M2");
        addM2('T', "U R' U'", "M2", "M2");
        addM2('R', "U' L U", "M2", "M2");
        addM2('V', "U R2 U'", "M2", "M2");
        addM2('X', "U' L2 U", "M2", "M2");
        addM2('Q', "U B' R U' B", "M2", "M2");
        // R/L-frame targets (rotated setups).
        addM2('M', "x' U' R U", "M2", "M2");
        addM2('E', "x' U L' U'", "M2", "M2");
        addM2('P', "x' U' R2 U", "M2", "M2");
        addM2('F', "x' U L2 U'", "M2", "M2");
        addM2('O', "x' U' R' U", "M2", "M2");
        addM2('G', "x' U L U'", "M2", "M2");
        addM2('N', "x' R' U' R U", "M2", "M2");
        addM2('H', "x' L U L' U'", "M2", "M2");
        // Buffer stickers U (DF D facelet) and K (DF F facelet): never executed
        // directly; the memo loop breaks cycles before reaching them.
        addM2('U', "", "M2", "M2");
        addM2('K', "", "M2", "M2");
        // Special M-slice targets.
        addM2('C', "", "M U2 M U2", "M-slice C");
        addM2('W', "", "U2 M' U2 M'", "M-slice W");
        addM2('I', "", "M2 B' U' R' U M' U' R U M B", "M-slice I");
        addM2('S', "", "D M' U R2 U' M U R2 U' D' M2", "M-slice S");
    }
};

const BldTables& bldTables() {
    static const BldTables t;
    return t;
}

int edgeStickerLetter(const Cube& c, int pos, int side) {
    int piece = c.ep[pos];
    int ori = c.eo[pos];
    int facelet = edgeFacelet[piece][side ^ ori];
    return letters().edge[facelet];
}

int cornerStickerLetter(const Cube& c, int pos, int side) {
    int piece = c.cp[pos];
    int ori = c.co[pos];
    int facelet = cornerFacelet[piece][(side - ori + 3) % 3];
    return letters().corner[facelet];
}

bool edgesSolved(const Cube& c) {
    for (int i = 0; i < N_EDGES; ++i)
        if (c.ep[i] != i || c.eo[i] != 0) return false;
    return true;
}

bool cornersSolved(const Cube& c) {
    for (int i = 0; i < N_CORNERS; ++i)
        if (c.cp[i] != i || c.co[i] != 0) return false;
    return true;
}

std::string spacedPairs(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (i && i % 2 == 0) out += ' ';
        out += s[i];
    }
    return out;
}

void appendGroupMoves(std::vector<int>& moves, const std::vector<int>& tokens) {
    moves.insert(moves.end(), tokens.begin(), tokens.end());
}

struct GroupBuilder {
    std::vector<int>& moves;
    Cube& cur;

    void apply(const std::vector<int>& tokens) {
        appendGroupMoves(moves, tokens);
        for (int t : tokens) cur = applyTransform(cur, tokenMove(t));
    }
};

// Ideal transposition used while deriving the memo sequence for M2. It sends
// the buffer reference sticker U to the target sticker home slot, and ignores
// the M2 side effect (which execution handles via the odd/even letter rule).
Cube m2IdealSwap(int letter) {
    const auto& lt = letters();
    int p = lt.edgePos[letter];
    int s = lt.edgeSide[letter];
    Cube m = Cube::solved();
    m.ep[5] = static_cast<uint8_t>(p);
    m.ep[p] = 5;
    m.eo[5] = static_cast<uint8_t>(s);
    m.eo[p] = static_cast<uint8_t>(s);
    return m;
}

bool runOpEdges(Cube& cur, std::vector<int>& moves, std::string& memo,
                std::vector<std::string>& groups, std::string& err) {
    const auto& bt = bldTables();
    const auto& lt = letters();
    GroupBuilder gb{moves, cur};
    int guard = 0;
    while (!edgesSolved(cur)) {
        if (++guard > 256) { err = "Old Pochmann edge execution did not converge"; return false; }
        int t = edgeStickerLetter(cur, 0, 0); // UR U facelet, buffer sticker B
        if (t < 0) { err = "internal Speffz edge lookup failure"; return false; }
        char ch = static_cast<char>('A' + t);
        bool cycleBreak = false;
        if (ch == 'B' || ch == 'M') {
            int pick = -1;
            for (int p = 1; p < N_EDGES; ++p)
                if (cur.ep[p] != p || cur.eo[p] != 0) { pick = p; break; }
            if (pick < 0) { err = "edge cycle break failed"; return false; }
            t = lt.edge[edgeFacelet[pick][0]];
            ch = static_cast<char>('A' + t);
            cycleBreak = true;
        }
        const std::string& setup = bt.edgeSetup.at(ch);
        memo += ch;
        auto setupTokens = parseTokens(setup, false);
        auto algTokens = parseTokens(bt.T_PERM, false);
        auto undoTokens = inverseTokens(setupTokens);
        std::vector<int> groupTokens;
        groupTokens.insert(groupTokens.end(), setupTokens.begin(), setupTokens.end());
        groupTokens.insert(groupTokens.end(), algTokens.begin(), algTokens.end());
        groupTokens.insert(groupTokens.end(), undoTokens.begin(), undoTokens.end());
        gb.apply(groupTokens);
        std::string label = "Edges " + std::string(1, ch) + (cycleBreak ? " (cycle break)" : "");
        std::string desc = label + ": ";
        if (!setup.empty()) desc += "setup " + setup + " | ";
        desc += "T-perm";
        if (!setup.empty()) desc += " | undo " + formatAlg(undoTokens);
        groups.push_back(desc);
    }
    return true;
}

bool runOpCorners(Cube& cur, std::vector<int>& moves, std::string& memo,
                  std::vector<std::string>& groups, std::string& err) {
    const auto& bt = bldTables();
    const auto& lt = letters();
    GroupBuilder gb{moves, cur};
    int guard = 0;
    while (!cornersSolved(cur)) {
        if (++guard > 256) { err = "Old Pochmann corner execution did not converge"; return false; }
        int t = cornerStickerLetter(cur, 2, 0); // ULB U facelet, buffer sticker A
        if (t < 0) { err = "internal Speffz corner lookup failure"; return false; }
        char ch = static_cast<char>('A' + t);
        bool cycleBreak = false;
        if (ch == 'A' || ch == 'E' || ch == 'R') {
            int pick = -1;
            for (int p = 0; p < N_CORNERS; ++p)
                if (p != 2 && (cur.cp[p] != p || cur.co[p] != 0)) { pick = p; break; }
            if (pick < 0) { err = "corner cycle break failed"; return false; }
            t = lt.corner[cornerFacelet[pick][0]];
            ch = static_cast<char>('A' + t);
            cycleBreak = true;
        }
        const std::string& setup = bt.cornerSetup.at(ch);
        memo += ch;
        auto setupTokens = parseTokens(setup, false);
        auto algTokens = parseTokens(bt.Y_PERM, false);
        auto undo = inverseTokens(setupTokens);
        std::vector<int> groupTokens;
        groupTokens.insert(groupTokens.end(), setupTokens.begin(), setupTokens.end());
        groupTokens.insert(groupTokens.end(), algTokens.begin(), algTokens.end());
        groupTokens.insert(groupTokens.end(), undo.begin(), undo.end());
        gb.apply(groupTokens);
        std::string desc = "Corners " + std::string(1, ch) + (cycleBreak ? " (cycle break)" : "") + ": ";
        if (!setup.empty()) desc += "setup " + setup + " | ";
        desc += "modified Y-perm";
        if (!setup.empty()) desc += " | undo " + formatAlg(undo);
        groups.push_back(desc);
    }
    return true;
}

std::string buildMemoText(const Cube& initial, bool m2, const std::string& edgeMemo,
                          const std::string& cornerMemo, bool parity) {
    int flipped = 0;
    for (int i = 0; i < N_EDGES; ++i) flipped += initial.eo[i];
    int twisted = 0;
    for (int i = 0; i < N_CORNERS; ++i) twisted += (initial.co[i] != 0);
    std::string s;
    s += "Edges (" + std::string(m2 ? "M2" : "OP") + ", " + std::to_string(edgeMemo.size()) + "): " +
         (edgeMemo.empty() ? "(none)" : spacedPairs(edgeMemo)) + "\n";
    s += "Corners (OP, " + std::to_string(cornerMemo.size()) + "): " +
         (cornerMemo.empty() ? "(none)" : spacedPairs(cornerMemo)) + "\n";
    s += "Parity: ";
    if (parity) s += "yes (Ra perm)" + std::string(m2 ? "; M-slice parity algorithm" : "");
    else s += "no";
    if (flipped || twisted) {
        s += "\nOrientation: " + std::to_string(flipped) + " flipped edge(s), " +
             std::to_string(twisted) + " twisted corner(s) handled by sticker cycles";
    }
    return s;
}

} // namespace

BldResult solveBlindfolded(const Cube& start, bool m2Edges) {
    BldResult res;
    res.method = m2Edges ? "M2/OP" : "Old Pochmann";
    if (!centersSolved(start)) {
        res.error = "Blindfolded solver requires solved centres";
        return res;
    }
    if (!isValidState(start)) {
        res.error = "Blindfolded solver received an invalid cube state";
        return res;
    }
    if (start.isSolved()) {
        res.ok = true;
        res.memo = buildMemoText(start, m2Edges, "", "", false);
        return res;
    }
    const auto& bt = bldTables();
    const auto& lt = letters();
    Cube cur = start;
    std::vector<int> moves;
    std::vector<std::string> groups;
    std::string edgeMemo, cornerMemo, err;
    bool parity = false;

    if (!m2Edges) {
        if (!runOpEdges(cur, moves, edgeMemo, groups, err)) { res.error = err; return res; }
        parity = (edgeMemo.size() % 2 == 1);
        if (parity) {
            GroupBuilder gb{moves, cur};
            auto algTokens = parseTokens(bt.RA_PERM, false);
            gb.apply(algTokens);
            groups.push_back("Parity: Ra-perm (swaps UL/UB edges and UFR/UBR corners)");
        }
        if (!runOpCorners(cur, moves, cornerMemo, groups, err)) { res.error = err; return res; }
    } else {
        // Derive the memo sequence on a virtual cube with ideal transpositions.
        Cube virt = start;
        int guard = 0;
        while (!edgesSolved(virt)) {
            if (++guard > 256) { res.error = "M2 memo generation did not converge"; return res; }
            int t = edgeStickerLetter(virt, 5, 0); // DF D facelet, sticker U
            if (t < 0) { res.error = "internal Speffz edge lookup failure"; return res; }
            char ch = static_cast<char>('A' + t);
            if (ch == 'U' || ch == 'K') {
                int pick = -1;
                for (int p = 0; p < N_EDGES; ++p)
                    if (p != 5 && (virt.ep[p] != p || virt.eo[p] != 0)) { pick = p; break; }
                if (pick < 0) { res.error = "M2 cycle break failed"; return res; }
                t = lt.edge[edgeFacelet[pick][0]];
            }
            edgeMemo += static_cast<char>('A' + t);
            virt = applyTransform(virt, m2IdealSwap(t));
        }
        GroupBuilder gb{moves, cur};
        for (size_t k = 0; k < edgeMemo.size(); ++k) {
            char memoCh = edgeMemo[k];
            int use = memoCh - 'A';
            // Static M2 target algorithms need the special M-slice stickers
            // swapped at odd positions (1st, 3rd, ...).
            if (k % 2 == 0) {
                if (use == 'C' - 'A') use = 'W' - 'A';
                else if (use == 'W' - 'A') use = 'C' - 'A';
                else if (use == 'I' - 'A') use = 'S' - 'A';
                else if (use == 'S' - 'A') use = 'I' - 'A';
            }
            if (!bt.m2Has[use]) { res.error = "missing M2 target algorithm"; return res; }
            std::vector<int> groupTokens;
            auto setupTokens = parseTokens(bt.m2Setup[use], false);
            auto coreTokens = parseTokens(bt.m2Core[use], true);
            auto undo = inverseTokens(setupTokens);
            groupTokens.insert(groupTokens.end(), setupTokens.begin(), setupTokens.end());
            groupTokens.insert(groupTokens.end(), coreTokens.begin(), coreTokens.end());
            groupTokens.insert(groupTokens.end(), undo.begin(), undo.end());
            gb.apply(groupTokens);
            std::string desc = "Edges " + std::string(1, memoCh) + " (M2): ";
            const std::string& setup = bt.m2Setup[use];
            if (!setup.empty()) desc += "setup " + setup + " | ";
            desc += (bt.m2Core[use] == "M2") ? "M2" : bt.m2CoreName[use];
            if (!setup.empty()) desc += " | undo " + formatAlg(undo);
            if (use != memoCh - 'A') desc += " [odd-position M-slice pairing]";
            groups.push_back(desc);
        }
        parity = (edgeMemo.size() % 2 == 1);
        if (parity) {
            auto algTokens = parseTokens(bt.M2_PARITY, false);
            gb.apply(algTokens);
            groups.push_back("Parity: M2 L' U' L U M2 U' L' U L M2 (fixes centres + swap leftover)");
        }
        // M2 edge algorithms leave the corners untouched; parity also leaves
        // corners untouched and restores edges/centres to solved. Run OP corners
        // on the actual post-edge cube so the final verification is end-to-end.
        if (!runOpCorners(cur, moves, cornerMemo, groups, err)) {
            res.error = err;
            return res;
        }
    }

    if (!cur.isSolved()) {
        res.error = "blindfolded verification failed (internal error)";
        return res;
    }
    res.ok = true;
    res.moves = simplifyAlg(moves);
    res.groups = std::move(groups);
    res.edgeMemo = edgeMemo;
    res.cornerMemo = cornerMemo;
    res.edgeLetters = static_cast<int>(edgeMemo.size());
    res.cornerLetters = static_cast<int>(cornerMemo.size());
    res.parity = parity;
    res.memo = buildMemoText(start, m2Edges, edgeMemo, cornerMemo, parity);
    return res;
}

} // namespace cube
