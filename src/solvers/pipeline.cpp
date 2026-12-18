#include "cube/pipeline.hpp"

#include "cube/algs.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <sstream>
#include <utility>

namespace cube {

namespace {

enum StageKind {
    SK_Optimal = 1,
    SK_BLD,
    SK_Cross,
    SK_F2L,
    SK_F2L3,
    SK_F2L3EO,
    SK_F2L_Last,
    SK_F2L_LastEO,
    SK_EOLine,
    SK_EOCross,
    SK_ZZF2L,
    SK_EOLL,
    SK_OCLL,
    SK_OLL,
    SK_CPLL,
    SK_EPLL,
    SK_PLL,
    SK_COLL,
    SK_OLLCP,
    SK_ZBLL,
    SK_ZBLS,
    SK_WV,
    SK_VHLS,
    SK_FB,
    SK_SB,
    SK_CMLL,
    SK_LSE_EO,
    SK_LSE_ULUR,
    SK_LSE_L4E,
    SK_P222,
    SK_P223,
    SK_PetrusEO,
    SK_PetrusCrossEdge,
    SK_PetrusF2L,
};

// ---------------------------------------------------------------------------
// Cube predicates

bool topCornersOriented(const Cube& c) {
    for (int i = 0; i < 4; ++i)
        if (c.co[i] != 0) return false;
    return true;
}
bool topEdgesOriented(const Cube& c) {
    for (int i = 0; i < 4; ++i)
        if (c.eo[i] != 0) return false;
    return true;
}
bool allEo(const Cube& c) {
    for (int i = 0; i < 12; ++i)
        if (c.eo[i] != 0) return false;
    return true;
}
bool slots123Solved(const Cube& c) {
    for (int slot = 1; slot <= 3; ++slot) {
        int cid = 4 + slot, eid = 8 + slot;
        if (c.cp[cid] != cid || c.co[cid] != 0) return false;
        if (c.ep[eid] != eid || c.eo[eid] != 0) return false;
    }
    return true;
}
bool petrusBlockFixedLocal(const Cube& c) {
    for (int i : {6, 7})
        if (c.cp[i] != i || c.co[i] != 0) return false;
    for (int i : {4, 6, 7, 10, 11})
        if (c.ep[i] != i || c.eo[i] != 0) return false;
    return true;
}
bool petrus222Goal(const Cube& c) {
    if (c.cp[7] != 7 || c.co[7] != 0) return false;
    for (int i : {4, 7, 11})
        if (c.ep[i] != i || c.eo[i] != 0) return false;
    return true;
}
bool cornersSolvedUpToU(const Cube& c) {
    for (int t = 0; t < 4; ++t) {
        Cube x = c;
        for (int k = 0; k < t; ++k) x = applyTransform(x, tokenMove(makeToken(0, 3)));
        bool ok = true;
        for (int q = 0; q < 8; ++q)
            if (x.cp[q] != q || x.co[q] != 0) {
                ok = false;
                break;
            }
        if (ok) return true;
    }
    return false;
}
bool f2lMinus1(const Cube& c) {
    return centersSolved(c) && crossSolved(c) && slots123Solved(c);
}
bool stageGoal(const PlanStage& st, const Cube& c) {
    switch (st.kind) {
    case SK_Optimal:
    case SK_BLD:
    case SK_EPLL:
    case SK_PLL:
    case SK_ZBLL:
    case SK_LSE_L4E:
        return c.isSolved();
    case SK_Cross:
        return centersSolved(c) && crossSolved(c);
    case SK_F2L:
    case SK_F2L_Last:
        return centersSolved(c) && f2lComplete(c);
    case SK_F2L3:
        return f2lMinus1(c);
    case SK_F2L3EO:
        return f2lMinus1(c) && allEo(c);
    case SK_F2L_LastEO:
        return centersSolved(c) && f2lComplete(c) && allEo(c);
    case SK_EOLine:
        return centersSolved(c) && eoLineSolved(c);
    case SK_EOCross:
        return centersSolved(c) && eoCrossSolved(c);
    case SK_ZZF2L:
        return centersSolved(c) && f2lComplete(c) && allEo(c);
    case SK_EOLL:
        return centersSolved(c) && f2lComplete(c) && topEdgesOriented(c);
    case SK_OCLL:
    case SK_OLL:
        return centersSolved(c) && f2lComplete(c) && topEdgesOriented(c) &&
               topCornersOriented(c);
    case SK_CPLL:
        return centersSolved(c) && f2lComplete(c) && cornersSolvedUpToU(c) && topEdgesOriented(c) &&
               allCornersSolved(c);
    case SK_COLL:
    case SK_OLLCP:
        return centersSolved(c) && f2lComplete(c) && allCornersSolved(c) && allEo(c);
    case SK_ZBLS:
    case SK_VHLS:
        return centersSolved(c) && f2lComplete(c) && allEo(c);
    case SK_WV:
        return centersSolved(c) && f2lComplete(c) && allEo(c) && allCornersOriented(c);
    case SK_FB:
        return centersSolved(c) && fbSolved(c);
    case SK_SB:
        return fbSolved(c) && sbSolved(c);
    case SK_CMLL:
        return blocksSolved(c) && allCornersSolved(c);
    case SK_LSE_EO:
        return lseStageGoal(c, "eo") && fbSolved(c) && sbSolved(c) &&
               cornersSolvedUpToU(c);
    case SK_LSE_ULUR:
        return lseStageGoal(c, "ulur") && fbSolved(c) && sbSolved(c) &&
               cornersSolvedUpToU(c);
    case SK_P222:
        return centersSolved(c) && petrus222Goal(c);
    case SK_P223:
        return centersSolved(c) && petrusBlockFixedLocal(c);
    case SK_PetrusEO:
        return centersSolved(c) && petrusBlockFixedLocal(c) && allEo(c);
    case SK_PetrusCrossEdge:
        return centersSolved(c) && petrusBlockFixedLocal(c) && allEo(c) && c.ep[5] == 5;
    case SK_PetrusF2L:
        return centersSolved(c) && f2lComplete(c) && allEo(c);
    default:
        return false;
    }
}

// ---------------------------------------------------------------------------
// Plan construction helpers

PlanStage mk(int kind, const char* id, const char* name) {
    PlanStage s;
    s.kind = kind;
    s.id = id;
    s.name = name;
    return s;
}

PlanStage makeZbls(bool eoMode) {
    PlanStage s = mk(SK_ZBLS, "zbls", "ZBLS (last slot + EO)");
    if (eoMode) {
        s.fallback.push_back(mk(SK_F2L_LastEO, "f2l_last", "F2L last pair (EO-preserving)"));
    } else {
        s.fallback.push_back(mk(SK_F2L_Last, "f2l_last", "F2L last pair"));
        s.fallback.push_back(mk(SK_EOLL, "eoll", "EOLL"));
    }
    return s;
}
PlanStage makeVhls(bool eoMode) {
    PlanStage s = mk(SK_VHLS, "vhls", "VHLS (last slot)");
    if (eoMode) {
        s.fallback.push_back(mk(SK_F2L_LastEO, "f2l_last", "F2L last pair (EO-preserving)"));
    } else {
        s.fallback.push_back(mk(SK_F2L_Last, "f2l_last", "F2L last pair"));
        s.fallback.push_back(mk(SK_EOLL, "eoll", "EOLL"));
    }
    return s;
}
PlanStage makeWv() {
    PlanStage s = mk(SK_WV, "wv", "WVLS (Winter Variation)");
    s.fallback.push_back(mk(SK_F2L_LastEO, "f2l_last", "F2L last pair (EO-preserving)"));
    s.fallback.push_back(mk(SK_OCLL, "ocll", "OCLL"));
    return s;
}

bool parseCustomChain(const std::string& text, std::vector<std::string>& tokens, std::string& err) {
    tokens.clear();
    std::string norm = text;
    for (char& ch : norm) {
        if (ch == ',' || ch == '>' || ch == '+' || ch == ' ') ch = ' ';
    }
    std::istringstream in(norm);
    std::string tok;
    static const char* valid[] = {"eoll", "ocll", "oll", "cpll", "epll", "pll",
                                  "coll", "ollcp", "zbls", "zbll", "wv", "vhls"};
    while (in >> tok) {
        std::string low;
        for (char ch : tok) low.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
        if (low == "wvls") low = "wv";
        bool ok = false;
        for (const char* v : valid)
            if (low == v) ok = true;
        if (!ok) {
            err = "unknown custom chain stage '" + tok +
                  "' (valid: eoll, ocll, oll, cpll, epll, pll, coll, ollcp, zbls, zbll, wv, vhls)";
            return false;
        }
        tokens.push_back(low);
    }
    if (tokens.empty()) {
        err = "custom chain is empty";
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Single-stage table

struct SingleStageDef {
    const char* id;
    const char* name;
    int kind;
};
const SingleStageDef SINGLE_STAGES[] = {
    {"cross", "Cross", SK_Cross},
    {"f2l", "F2L", SK_F2L},
    {"f2l3", "F2L-1 (three slots)", SK_F2L3},
    {"f2l_last", "F2L last pair", SK_F2L_Last},
    {"f2l_last_eo", "F2L last pair (EO-preserving)", SK_F2L_LastEO},
    {"eoll", "EOLL (edge orientation)", SK_EOLL},
    {"ocll", "OCLL (corner orientation)", SK_OCLL},
    {"oll", "OLL (1-look)", SK_OLL},
    {"cpll", "CPLL (corner permutation)", SK_CPLL},
    {"epll", "EPLL (edge permutation)", SK_EPLL},
    {"pll", "PLL (1-look)", SK_PLL},
    {"coll", "COLL", SK_COLL},
    {"ollcp", "OLLCP", SK_OLLCP},
    {"zbls", "ZBLS", SK_ZBLS},
    {"vhls", "VHLS", SK_VHLS},
    {"wv", "WVLS (Winter Variation)", SK_WV},
    {"zbll", "ZBLL", SK_ZBLL},
    {"eoline", "EOLine", SK_EOLine},
    {"eocross", "EOCross", SK_EOCross},
    {"zzf2l", "ZZ F2L (EO-preserving)", SK_ZZF2L},
    {"fb", "FB (first block)", SK_FB},
    {"sb", "SB (second block)", SK_SB},
    {"cmll", "CMLL", SK_CMLL},
    {"lse_eo", "LSE 4a EO", SK_LSE_EO},
    {"lse_ulur", "LSE 4b UL/UR", SK_LSE_ULUR},
    {"lse_l4e", "LSE solve (L4E)", SK_LSE_L4E},
    {"p222", "Petrus 2x2x2 block", SK_P222},
    {"p223", "Petrus 2x2x3 block", SK_P223},
    {"petrus_eo", "Petrus EO", SK_PetrusEO},
    {"petrus_crossedge", "Petrus cross edge (DF)", SK_PetrusCrossEdge},
    {"petrus_f2l", "Petrus F2L", SK_PetrusF2L},
    {"optimal", "Optimal", SK_Optimal},
    {"bld", "Blindfolded", SK_BLD},
};

bool findSingleStage(const std::string& raw, const SingleStageDef*& out) {
    std::string s;
    for (char ch : raw) s.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    if (s == "wvls") s = "wv";
    if (s == "f2l-1" || s == "f2l_minus1" || s == "f2l1") s = "f2l3";
    if (s == "lse" || s == "lse_full" || s == "l4e") s = "lse_l4e";
    if (s == "ulur" || s == "eolr") s = "lse_ulur";
    if (s == "petrus222" || s == "2x2x2") s = "p222";
    if (s == "petrus223" || s == "2x2x3") s = "p223";
    if (s == "petrus_eo") s = "petrus_eo";
    if (s == "blindfolded") s = "bld";
    for (const auto& d : SINGLE_STAGES)
        if (s == d.id) {
            out = &d;
            return true;
        }
    return false;
}

// Build the LL route for CFOP/ZZ/Petrus. Returns prefix stages and LL stages.
struct RouteBuild {
    std::vector<PlanStage> prefix;
    std::vector<PlanStage> ll;
};

bool buildLastLayerRoute(Method method, const PlanConfig& cfg, RouteBuild& rb, std::string& err) {
    const bool eoMethod = (method == Method::ZZ || method == Method::Petrus);
    std::string plan = cfg.llPlan;
    for (char& ch : plan) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    if (plan == "zblls") plan = "zbll";

    auto pushMethodPrefix = [&](bool lastSlot, bool eoPreserving, bool cfopWvEoCross) {
        rb.prefix.clear();
        if (method == Method::CFOP) {
            if (lastSlot && cfopWvEoCross) {
                rb.prefix.push_back(mk(SK_EOCross, "eocross", "EOCross (cross + EO)"));
                rb.prefix.push_back(mk(SK_F2L3EO, "f2l3", "F2L-1 (EO-preserving)"));
            } else {
                rb.prefix.push_back(mk(SK_Cross, "cross", "Cross"));
                if (lastSlot)
                    rb.prefix.push_back(mk(eoPreserving ? SK_F2L3EO : SK_F2L3, "f2l3",
                                           eoPreserving ? "F2L-1 (EO-preserving)" : "F2L-1"));
                else
                    rb.prefix.push_back(mk(SK_F2L, "f2l", "F2L"));
            }
        } else if (method == Method::ZZ) {
            if (cfg.zzCross)
                rb.prefix.push_back(mk(SK_EOCross, "eocross", "EOCross"));
            else
                rb.prefix.push_back(mk(SK_EOLine, "eoline", "EOLine"));
            if (lastSlot)
                rb.prefix.push_back(mk(SK_F2L3EO, "f2l3", "F2L-1 (EO-preserving)"));
            else
                rb.prefix.push_back(mk(SK_ZZF2L, "f2l", "F2L (EO-preserving)"));
        } else if (method == Method::Petrus) {
            rb.prefix.push_back(mk(SK_P222, "p222", "2x2x2 block"));
            rb.prefix.push_back(mk(SK_P223, "p223", "2x2x3 block"));
            rb.prefix.push_back(mk(SK_PetrusEO, "eo", "EO (edge orientation)"));
            if (lastSlot) {
                rb.prefix.push_back(mk(SK_PetrusCrossEdge, "cross_edge", "Cross edge (DF)"));
                rb.prefix.push_back(mk(SK_F2L3EO, "f2l3", "F2L-1 (EO-preserving)"));
            } else {
                rb.prefix.push_back(mk(SK_PetrusF2L, "f2l", "F2L"));
            }
        } else {
            err = "last-layer route requires CFOP, ZZ or Petrus method";
            return false;
        }
        return true;
    };

    rb.ll.clear();
    if (plan == "oll_pll") {
        if (cfg.ollLooks != 1 && cfg.ollLooks != 2) {
            err = "oll-looks must be 1 or 2";
            return false;
        }
        if (cfg.pllLooks != 1 && cfg.pllLooks != 2) {
            err = "pll-looks must be 1 or 2";
            return false;
        }
        if (!pushMethodPrefix(false, eoMethod, false)) return false;
        if (cfg.ollLooks == 1) {
            rb.ll.push_back(mk(SK_OLL, "oll", "OLL"));
        } else {
            rb.ll.push_back(mk(SK_EOLL, "eoll", "EOLL"));
            rb.ll.push_back(mk(SK_OCLL, "ocll", "OCLL"));
        }
        if (cfg.pllLooks == 1) {
            rb.ll.push_back(mk(SK_PLL, "pll", "PLL"));
        } else {
            rb.ll.push_back(mk(SK_CPLL, "cpll", "CPLL"));
            rb.ll.push_back(mk(SK_EPLL, "epll", "EPLL"));
        }
        return true;
    }
    if (plan == "coll_epll") {
        if (!pushMethodPrefix(false, eoMethod, false)) return false;
        if (!eoMethod) rb.ll.push_back(mk(SK_EOLL, "eoll", "EOLL (auto EO for COLL)"));
        rb.ll.push_back(mk(SK_COLL, "coll", "COLL"));
        rb.ll.push_back(mk(SK_EPLL, "epll", "EPLL"));
        return true;
    }
    if (plan == "ollcp_epll") {
        if (!pushMethodPrefix(false, eoMethod, false)) return false;
        rb.ll.push_back(mk(SK_OLLCP, "ollcp", "OLLCP"));
        rb.ll.push_back(mk(SK_EPLL, "epll", "EPLL"));
        return true;
    }
    if (plan == "zbll" || plan == "zbls_zbll") {
        if (plan == "zbll" && eoMethod) {
            if (!pushMethodPrefix(false, true, false)) return false;
            rb.ll.push_back(mk(SK_ZBLL, "zbll", "ZBLL"));
            return true;
        }
        bool eoMode = eoMethod;
        if (!pushMethodPrefix(true, eoMode, false)) return false;
        rb.ll.push_back(makeZbls(eoMode));
        rb.ll.push_back(mk(SK_ZBLL, "zbll", "ZBLL"));
        return true;
    }
    if (plan == "wv") {
        if (!pushMethodPrefix(true, true, true)) return false;
        rb.ll.push_back(makeWv());
        rb.ll.push_back(mk(SK_PLL, "pll", "PLL"));
        return true;
    }
    if (plan == "vhls") {
        bool eoMode = eoMethod;
        if (!pushMethodPrefix(true, eoMode, false)) return false;
        rb.ll.push_back(makeVhls(eoMode));
        rb.ll.push_back(mk(SK_COLL, "coll", "COLL"));
        rb.ll.push_back(mk(SK_EPLL, "epll", "EPLL"));
        return true;
    }
    if (plan == "custom") {
        std::vector<std::string> tokens;
        if (!parseCustomChain(cfg.customChain, tokens, err)) return false;
        auto isLsToken = [](const std::string& t) {
            return t == "zbls" || t == "wv" || t == "vhls";
        };
        bool hasLs = isLsToken(tokens[0]);
        std::string lsToken = hasLs ? tokens[0] : "";
        for (size_t i = 0; i < tokens.size(); ++i) {
            if (!isLsToken(tokens[i])) continue;
            if (i != 0) {
                err = "last-slot stage '" + tokens[i] +
                      "' must be the first and only last-slot token in a custom chain";
                return false;
            }
        }
        const std::string& last = tokens.back();
        if (last != "pll" && last != "epll" && last != "zbll") {
            err = "custom chain must end with pll, epll or zbll to complete the cube";
            return false;
        }
        bool eoPreserving = eoMethod || lsToken == "wv";
        bool cfopWv = (method == Method::CFOP && lsToken == "wv");
        if (!pushMethodPrefix(hasLs, eoPreserving, cfopWv)) return false;
        bool eoGuaranteed = eoMethod || cfopWv;
        auto addAutoEoll = [&](const char* reason) {
            rb.ll.push_back(mk(SK_EOLL, "eoll", reason));
            eoGuaranteed = true;
        };
        for (size_t i = 0; i < tokens.size(); ++i) {
            const std::string& t = tokens[i];
            if (t == "eoll") {
                rb.ll.push_back(mk(SK_EOLL, "eoll", "EOLL"));
                eoGuaranteed = true;
            } else if (t == "oll") {
                rb.ll.push_back(mk(SK_OLL, "oll", "OLL"));
                eoGuaranteed = true;
            } else if (t == "ocll") {
                if (!eoGuaranteed) addAutoEoll("EOLL (auto EO for OCLL)");
                rb.ll.push_back(mk(SK_OCLL, "ocll", "OCLL"));
            } else if (t == "cpll") {
                rb.ll.push_back(mk(SK_CPLL, "cpll", "CPLL"));
            } else if (t == "epll") {
                rb.ll.push_back(mk(SK_EPLL, "epll", "EPLL"));
            } else if (t == "pll") {
                rb.ll.push_back(mk(SK_PLL, "pll", "PLL"));
            } else if (t == "coll") {
                if (!eoGuaranteed) addAutoEoll("EOLL (auto EO for COLL)");
                rb.ll.push_back(mk(SK_COLL, "coll", "COLL"));
            } else if (t == "ollcp") {
                rb.ll.push_back(mk(SK_OLLCP, "ollcp", "OLLCP"));
                eoGuaranteed = true;
            } else if (t == "zbls") {
                rb.ll.push_back(makeZbls(eoGuaranteed));
                eoGuaranteed = true;
            } else if (t == "wv") {
                rb.ll.push_back(makeWv());
                eoGuaranteed = true;
            } else if (t == "vhls") {
                rb.ll.push_back(makeVhls(eoGuaranteed));
                eoGuaranteed = true;
            } else if (t == "zbll") {
                if (!eoGuaranteed) addAutoEoll("EOLL (auto EO for ZBLL)");
                rb.ll.push_back(mk(SK_ZBLL, "zbll", "ZBLL"));
            }
        }
        return true;
    }
    err = "unknown ll-plan '" + cfg.llPlan +
          "' (valid: oll_pll, coll_epll, ollcp_epll, zbll, zbls_zbll, wv, vhls, custom)";
    return false;
}

// Applies stopAfter to the built plan. Returns false on invalid stop point.
bool applyStopAfter(PlanConfig& cfg, Plan& plan, std::string& err) {
    if (plan.stages.empty()) {
        err = "internal error: empty plan";
        return false;
    }
    std::string target = cfg.stopAfter;
    std::string low;
    for (char ch : target) low.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    while (!low.empty() && std::isspace(static_cast<unsigned char>(low.front()))) low.erase(low.begin());
    while (!low.empty() && std::isspace(static_cast<unsigned char>(low.back()))) low.pop_back();
    if (low.empty()) return true;
    if (low == "wvls") low = "wv";
    if (low == "f2l-1" || low == "f2l_minus1" || low == "f2l1") low = "f2l3";
    if (low == "f2l_last" || low == "f2l_last_eo" || low == "last_pair") low = "f2l";
    if (low == "lse" || low == "l4e" || low == "lse_full") low = "lse_l4e";
    if (low == "blindfolded") low = "bld";
    if (low == "2x2x2" || low == "petrus222") low = "p222";
    if (low == "2x2x3" || low == "petrus223") low = "p223";

    const size_t originalCount = plan.stages.size();

    // CFOP "stop after cross" always means the plain cross stage, even when the
    // selected LL route starts with an EOCross stage.
    if (cfg.method == Method::CFOP && low == "cross" && plan.stages[0].id != "cross") {
        plan.stages.clear();
        plan.stages.push_back(mk(SK_Cross, "cross", "Cross"));
        plan.truncated = true;
        plan.requestedStop = "cross";
        return true;
    }

    // Special: stop after complete F2L in a plan whose prefix stops at F2L-1.
    if (low == "f2l") {
        bool hasF2l = false;
        size_t f2lIdx = 0;
        for (size_t i = 0; i < plan.stages.size(); ++i)
            if (plan.stages[i].id == "f2l") {
                hasF2l = true;
                f2lIdx = i;
                break;
            }
        if (hasF2l) {
            plan.stages.resize(f2lIdx + 1);
            plan.truncated = (f2lIdx + 1 < originalCount);
            plan.requestedStop = "f2l";
            return true;
        }
        for (size_t i = 0; i < plan.stages.size(); ++i) {
            if (plan.stages[i].id == "f2l3") {
                int kind = (plan.stages[i].kind == SK_F2L3EO) ? SK_F2L_LastEO : SK_F2L_Last;
                PlanStage last;
                last.id = "f2l";
                last.name = "F2L (last pair)";
                last.kind = kind;
                plan.stages.resize(i + 1);
                plan.stages.push_back(last);
                plan.truncated = true;
                plan.requestedStop = "f2l";
                return true;
            }
        }
    }

    // Roux alias handling between split 4b and combined EOLR stage ids.
    if (low == "eolr" || low == "lse_ulur" || low == "ulur") {
        bool hasLiteral = false;
        for (const auto& st : plan.stages)
            if (st.id == low) hasLiteral = true;
        if (!hasLiteral) {
            for (const auto& st : plan.stages)
                if (st.id == "lse_ulur" || st.id == "eolr") {
                    low = st.id;
                    break;
                }
        }
    }
    if (low == "wvls") low = "wv";
    if (low == "zblls") low = "zbll";

    int idx = -1;
    for (size_t i = 0; i < plan.stages.size(); ++i)
        if (plan.stages[i].id == low) {
            idx = static_cast<int>(i);
            break;
        }
    if (idx < 0) {
        std::string available;
        for (size_t i = 0; i < plan.stages.size(); ++i) {
            if (i) available += ", ";
            available += plan.stages[i].id;
        }
        err = "unknown stop-after stage '" + cfg.stopAfter + "' for this plan; available: " +
              available;
        return false;
    }
    plan.stages.resize(static_cast<size_t>(idx) + 1);
    plan.truncated = (static_cast<size_t>(idx) + 1 < originalCount);
    plan.requestedStop = low;
    return true;
}

// ---------------------------------------------------------------------------
// Preconditions and stage execution

bool stagePrecondition(const PlanStage& st, const Cube& c, std::string& err) {
    int k = st.kind;
    auto needCenters = [&]() {
        if (!centersSolved(c)) {
            err = "cube centres must be solved in the U/R/F/D/L/B frame";
            return false;
        }
        return true;
    };
    switch (k) {
    case SK_Optimal:
    case SK_BLD:
    case SK_Cross:
    case SK_EOLine:
    case SK_EOCross:
    case SK_P222:
        return needCenters();
    case SK_F2L:
    case SK_F2L3:
        if (!needCenters()) return false;
        if (!crossSolved(c)) {
            err = "F2L requires a solved cross";
            return false;
        }
        return true;
    case SK_F2L3EO:
    case SK_ZZF2L:
        if (!needCenters()) return false;
        if (!allEo(c)) {
            err = "EO-preserving F2L requires all edges oriented";
            return false;
        }
        if (!eoLineSolved(c) && !crossSolved(c)) {
            err = "EO-preserving F2L requires EOLine or a solved cross";
            return false;
        }
        return true;
    case SK_F2L_Last:
    case SK_F2L_LastEO:
        if (!needCenters()) return false;
        if (!crossSolved(c)) {
            err = std::string(st.name) + " requires a solved cross";
            return false;
        }
        if (!slots123Solved(c)) {
            err = std::string(st.name) + " requires the other three F2L slots solved";
            return false;
        }
        if (k == SK_F2L_LastEO && !allEo(c)) {
            err = "EO-preserving last-pair insertion requires all edges oriented";
            return false;
        }
        return true;
    case SK_EOLL:
        if (!needCenters()) return false;
        if (!f2lComplete(c)) {
            err = "EOLL requires F2L solved";
            return false;
        }
        return true;
    case SK_OCLL:
        if (!needCenters()) return false;
        if (!f2lComplete(c)) {
            err = "OCLL requires F2L solved";
            return false;
        }
        if (!topEdgesOriented(c)) {
            err = "OCLL requires all top-layer edges oriented (use EOLL or OLL first)";
            return false;
        }
        return true;
    case SK_OLL:
        if (!needCenters()) return false;
        if (!f2lComplete(c)) {
            err = "OLL requires F2L solved";
            return false;
        }
        return true;
    case SK_CPLL:
        if (!needCenters()) return false;
        if (!f2lComplete(c)) {
            err = "CPLL requires F2L solved";
            return false;
        }
        if (!topEdgesOriented(c) || !topCornersOriented(c)) {
            err = "CPLL requires all last-layer pieces oriented (use OLL/OCLL first)";
            return false;
        }
        return true;
    case SK_EPLL:
        if (!needCenters()) return false;
        if (!f2lComplete(c)) {
            err = "EPLL requires F2L solved";
            return false;
        }
        if (!allCornersSolved(c) || !topEdgesOriented(c)) {
            err = "EPLL requires all corners solved and top edges oriented (use CPLL first)";
            return false;
        }
        return true;
    case SK_PLL:
        if (!needCenters()) return false;
        if (!f2lComplete(c)) {
            err = "PLL requires F2L solved";
            return false;
        }
        if (!topEdgesOriented(c) || !topCornersOriented(c)) {
            err = "PLL requires all last-layer pieces oriented (use OLL first)";
            return false;
        }
        return true;
    case SK_COLL:
        if (!needCenters()) return false;
        if (!f2lComplete(c)) {
            err = "COLL requires F2L solved";
            return false;
        }
        if (!allEo(c)) {
            err = "COLL requires all edges oriented (use EOLL first or the coll_epll plan)";
            return false;
        }
        return true;
    case SK_OLLCP:
        if (!needCenters()) return false;
        if (!f2lComplete(c)) {
            err = "OLLCP requires F2L solved";
            return false;
        }
        return true;
    case SK_ZBLL:
        if (!needCenters()) return false;
        if (!f2lComplete(c)) {
            err = "ZBLL requires F2L solved";
            return false;
        }
        if (!allEo(c)) {
            err = "ZBLL requires all edges oriented (use EOLL first or the zbll/zbls_zbll route)";
            return false;
        }
        return true;
    case SK_ZBLS:
        if (!needCenters()) return false;
        if (!f2lMinus1(c)) {
            err = "ZBLS requires F2L-1: cross and the other three slots solved";
            return false;
        }
        return true;
    case SK_VHLS:
        if (!needCenters()) return false;
        if (!f2lMinus1(c)) {
            err = "VHLS requires F2L-1: cross and the other three slots solved";
            return false;
        }
        return true;
    case SK_WV:
        if (!needCenters()) return false;
        if (!f2lMinus1(c)) {
            err = "WV requires F2L-1: cross and the other three slots solved";
            return false;
        }
        if (!allEo(c)) {
            err = "WV requires all edges oriented (use EOCross/ZZ/Petrus EO first)";
            return false;
        }
        return true;
    case SK_FB:
        return needCenters();
    case SK_SB:
        if (!needCenters()) return false;
        if (!fbSolved(c)) {
            err = "SB requires a solved first block (FB)";
            return false;
        }
        return true;
    case SK_CMLL:
        if (!blocksSolved(c)) {
            err = "CMLL requires solved Roux blocks (FB + SB)";
            return false;
        }
        return true;
    case SK_LSE_EO:
    case SK_LSE_ULUR:
    case SK_LSE_L4E:
        if (!allCornersSolved(c)) {
            err = "LSE requires solved corners (finish CMLL first)";
            return false;
        }
        if (!fbSolved(c) || !sbSolved(c)) {
            err = "LSE requires solved Roux blocks (FB + SB)";
            return false;
        }
        return true;
    case SK_P223:
        if (!needCenters()) return false;
        if (!petrus222Goal(c)) {
            err = "Petrus 2x2x3 requires a solved 2x2x2 block";
            return false;
        }
        return true;
    case SK_PetrusEO:
        if (!needCenters()) return false;
        if (!petrusBlockFixedLocal(c)) {
            err = "Petrus EO requires a solved 2x2x3 block";
            return false;
        }
        return true;
    case SK_PetrusCrossEdge:
        if (!needCenters()) return false;
        if (!petrusBlockFixedLocal(c)) {
            err = "Petrus cross edge requires a solved 2x2x3 block";
            return false;
        }
        if (!allEo(c)) {
            err = "Petrus cross edge requires oriented edges";
            return false;
        }
        return true;
    case SK_PetrusF2L:
        if (!needCenters()) return false;
        if (!petrusBlockFixedLocal(c)) {
            err = "Petrus F2L requires a solved 2x2x3 block";
            return false;
        }
        if (!allEo(c)) {
            err = "Petrus F2L requires oriented edges";
            return false;
        }
        return true;
    default:
        err = "internal error: unknown stage kind";
        return false;
    }
}

struct StageOutcome {
    bool ok = false;
    bool needsFallback = false;
    bool skipped = false;
    bool hasBld = false;
    BldResult bld;
    std::vector<int> moves;
    std::string caseName;
    std::string note;
    uint64_t nodes = 0;
    std::string error;
};

AlgMatch runLookup(const PlanStage& st, const Cube& c) {
    switch (st.kind) {
    case SK_EOLL: return lookupEOLL(c);
    case SK_OCLL: return lookupOCLL(c);
    case SK_OLL: return lookupOLL(c);
    case SK_CPLL: return lookupCPLL(c);
    case SK_EPLL: return lookupEPLL(c);
    case SK_PLL: return lookupPLL(c);
    case SK_COLL: return lookupCOLL(c);
    case SK_OLLCP: return lookupOLLCP(c);
    case SK_ZBLL: return lookupZBLL(c);
    case SK_ZBLS: return lookupZBLS(c);
    case SK_WV: return lookupWVLS(c);
    case SK_VHLS: return lookupVHLS(c);
    case SK_F2L_Last: return lookupF2LPairSlot(c, 0);
    case SK_F2L_LastEO: return lookupZZF2L(c, 0);
    default: return {};
    }
}

StageOutcome executeStage(const PlanStage& st, const Cube& start, const PlanConfig& cfg) {
    StageOutcome out;
    const int k = st.kind;
    if (k == SK_Optimal) {
        out.ok = true;
        return out; // handled by SolveSession::step
    }
    if (k == SK_BLD) {
        BldResult r = solveBlindfolded(start, cfg.bldM2Edges);
        if (!r.ok) {
            out.error = r.error.empty() ? "blindfolded solver failed" : r.error;
            return out;
        }
        out.ok = true;
        out.moves = r.moves;
        out.caseName = r.method;
        out.note = "Speffz memo and grouped execution generated";
        out.hasBld = true;
        out.bld = std::move(r);
        return out;
    }

    auto methodOutcome = [&](const MethodResult& r) {
        StageOutcome o;
        if (!r.ok) {
            o.error = r.error.empty() ? (std::string(st.name) + " failed") : r.error;
            return o;
        }
        o.ok = true;
        o.moves = simplifyAlg(r.moves);
        o.note = r.note;
        o.nodes = r.nodes;
        return o;
    };

    switch (k) {
    case SK_Cross:
        return methodOutcome(solveCrossStage(start));
    case SK_F2L:
        return methodOutcome(solveF2LStage(start, {0, 1, 2, 3}, false));
    case SK_F2L3:
        return methodOutcome(solveF2LStage(start, {1, 2, 3}, false));
    case SK_F2L3EO:
        return methodOutcome(solveF2LStage(start, {1, 2, 3}, true));
    case SK_ZZF2L:
        return methodOutcome(solveF2LStage(start, {0, 1, 2, 3}, true));
    case SK_EOLine:
        return methodOutcome(solveEOLineStage(start));
    case SK_EOCross:
        return methodOutcome(solveEOCrossStage(start));
    case SK_FB:
        return methodOutcome(solveFBStage(start));
    case SK_SB:
        return methodOutcome(solveSBStage(start));
    case SK_CMLL:
        return methodOutcome(solveCMLLStage(start));
    case SK_LSE_EO:
        return methodOutcome(solveLSEStage(start, "eo"));
    case SK_LSE_ULUR:
        return methodOutcome(solveLSEStage(start, "ulur"));
    case SK_LSE_L4E:
        return methodOutcome(solveLSEStage(start, "full"));
    case SK_P222:
        return methodOutcome(solvePetrusBlock222(start));
    case SK_P223:
        return methodOutcome(solvePetrusBlock223(start));
    case SK_PetrusEO:
        return methodOutcome(solvePetrusEO(start));
    case SK_PetrusCrossEdge:
        return methodOutcome(solvePetrusCrossEdge(start));
    case SK_PetrusF2L:
        return methodOutcome(solvePetrusF2L(start));
    default:
        break;
    }

    // Algorithm-table lookups.
    bool optionalLookup = (k == SK_ZBLS || k == SK_WV || k == SK_VHLS) && !st.fallback.empty();
    AlgMatch m = runLookup(st, start);
    if (!m.found) {
        if (optionalLookup) {
            out.needsFallback = true;
            out.error = st.name + std::string(" case not available; using fallback");
            return out;
        }
        if (k == SK_ZBLS || k == SK_WV || k == SK_VHLS) {
            out.error = std::string(st.name) +
                        " does not apply to this last-slot state (precondition is F2L-1 with "
                        "the pair in a supported last-slot configuration)";
        } else {
            out.error = std::string(st.name) + " lookup missed for this state";
        }
        return out;
    }
    out.ok = true;
    out.moves = simplifyAlg(m.moves);
    out.caseName = m.caseName;
    out.skipped = m.skipped;
    if (m.skipped && m.moves.empty())
        out.note = "already at stage goal (skip)";
    else if (!m.caseName.empty())
        out.note = "case " + m.caseName;
    return out;
}

std::string stageReportNote(const StageOutcome& out) {
    if (!out.note.empty()) return out.note;
    if (out.moves.empty()) return "already at stage goal (skip)";
    return "";
}

// Frame selection -----------------------------------------------------------

int relabeledDFace(int orientation) {
    return tokenBase(orientationMapToken(orientation, makeToken(3, 1)));
}

} // namespace

// ---------------------------------------------------------------------------
// Public helpers

const char* methodName(Method method) {
    switch (method) {
    case Method::Optimal: return "optimal";
    case Method::CFOP: return "cfop";
    case Method::Roux: return "roux";
    case Method::ZZ: return "zz";
    case Method::Petrus: return "petrus";
    case Method::BLD: return "bld";
    }
    return "cfop";
}
bool parseMethodName(const std::string& s, Method& out) {
    std::string low;
    for (char ch : s) low.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    if (low == "optimal" || low == "optimal-2phase" || low == "kociemba") out = Method::Optimal;
    else if (low == "cfop" || low == "fridrich") out = Method::CFOP;
    else if (low == "roux") out = Method::Roux;
    else if (low == "zz") out = Method::ZZ;
    else if (low == "petrus") out = Method::Petrus;
    else if (low == "bld" || low == "blindfolded" || low == "op" || low == "m2op") out = Method::BLD;
    else return false;
    return true;
}
const char* neutralityName(Neutrality n) {
    switch (n) {
    case Neutrality::Fixed: return "fixed";
    case Neutrality::Opposite: return "opposite";
    case Neutrality::Full: return "full";
    }
    return "fixed";
}
const char* neutralityLabel(Neutrality n) {
    switch (n) {
    case Neutrality::Fixed: return "White";
    case Neutrality::Opposite: return "White-Yellow";
    case Neutrality::Full: return "Full CN";
    }
    return "White";
}
bool parseNeutralityName(const std::string& s, Neutrality& out) {
    std::string low;
    for (char ch : s) low.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    if (low == "fixed" || low == "none" || low == "off" || low == "white" ||
        low == "white-only" || low == "white_bottom" || low == "white-bottom")
        out = Neutrality::Fixed;
    else if (low == "opposite" || low == "opp" || low == "half" || low == "white-yellow" ||
             low == "white/yellow" || low == "whiteyellow" || low == "white_yellow" || low == "wy")
        out = Neutrality::Opposite;
    else if (low == "full" || low == "cn" || low == "colour-neutral" ||
             low == "color-neutral" || low == "full-cn" || low == "fullcn")
        out = Neutrality::Full;
    else return false;
    return true;
}
const char* searchDepthName(SearchDepth d) {
    switch (d) {
    case SearchDepth::Off: return "off";
    case SearchDepth::Normal: return "normal";
    case SearchDepth::Extended: return "extended";
    }
    return "off";
}
bool parseSearchDepthName(const std::string& s, SearchDepth& out) {
    std::string low;
    for (char ch : s) low.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    if (low == "off" || low == "none" || low == "0" || low == "single") out = SearchDepth::Off;
    else if (low == "normal" || low == "1" || low == "standard" || low == "quick")
        out = SearchDepth::Normal;
    else if (low == "extended" || low == "2" || low == "deep" || low == "thorough" ||
             low == "max")
        out = SearchDepth::Extended;
    else return false;
    return true;
}

// ---------------------------------------------------------------------------
// Plan builder

bool buildPlan(const PlanConfig& config, Plan& out, std::string* errOut) {
    std::string err;
    out = Plan{};
    PlanConfig cfg = config;
    if (!cfg.singleStage.empty()) {
        if (!cfg.stopAfter.empty()) {
            err = "stop-after cannot be combined with single-stage solving";
            if (errOut) *errOut = err;
            return false;
        }
        const SingleStageDef* def = nullptr;
        if (!findSingleStage(cfg.singleStage, def)) {
            err = "unknown single stage '" + cfg.singleStage + "'";
            if (errOut) *errOut = err;
            return false;
        }
        PlanStage st;
        st.id = def->id;
        st.name = def->name;
        st.kind = def->kind;
        out.stages.push_back(st);
        out.singleStage = true;
        return true;
    }

    switch (cfg.method) {
    case Method::Optimal: {
        out.stages.push_back(mk(SK_Optimal, "optimal", "Optimal (two-phase)"));
        break;
    }
    case Method::BLD: {
        out.stages.push_back(mk(SK_BLD, "bld", "Blindfolded"));
        break;
    }
    case Method::Roux: {
        out.stages.push_back(mk(SK_FB, "fb", "FB (first block)"));
        out.stages.push_back(mk(SK_SB, "sb", "SB (second block)"));
        out.stages.push_back(mk(SK_CMLL, "cmll", "CMLL"));
        if (cfg.rouxEolr) {
            out.stages.push_back(mk(SK_LSE_ULUR, "eolr", "LSE 4b EOLR (EO + UL/UR)"));
        } else {
            out.stages.push_back(mk(SK_LSE_EO, "lse_eo", "LSE 4a EO"));
            out.stages.push_back(mk(SK_LSE_ULUR, "lse_ulur", "LSE 4b UL/UR"));
        }
        out.stages.push_back(mk(SK_LSE_L4E, "lse_l4e", "LSE 4c L4E"));
        break;
    }
    case Method::CFOP:
    case Method::ZZ:
    case Method::Petrus: {
        RouteBuild rb;
        if (!buildLastLayerRoute(cfg.method, cfg, rb, err)) {
            if (errOut) *errOut = err;
            return false;
        }
        out.stages = rb.prefix;
        out.stages.insert(out.stages.end(), rb.ll.begin(), rb.ll.end());
        break;
    }
    }

    if (!cfg.stopAfter.empty() && !applyStopAfter(cfg, out, err)) {
        if (errOut) *errOut = err;
        return false;
    }
    return true;
}

std::string describeMethodsJson() {
    std::ostringstream o;
    o << "{\n";
    o << "  \"version\": \"1.0\",\n";
    o << "  \"neutrality\": [\"fixed\", \"opposite\", \"full\"],\n";
    o << "  \"neutralityLabels\": {\"fixed\":\"White\",\"opposite\":\"White-Yellow\",\"full\":\"Full CN\"},\n";
    o << "  \"searchDepths\": [\"off\", \"normal\", \"extended\"],\n";
    o << "  \"llPlans\": [\"oll_pll\", \"coll_epll\", \"ollcp_epll\", \"zbll\", \"zbls_zbll\", \"wv\", \"vhls\", \"custom\"],\n";
    o << "  \"customTokens\": [\"eoll\", \"ocll\", \"oll\", \"cpll\", \"epll\", \"pll\", \"coll\", \"ollcp\", \"zbls\", \"zbll\", \"wv\", \"vhls\"],\n";
    o << "  \"methods\": [\n";
    o << "    {\"id\":\"optimal\",\"name\":\"Optimal\",\"description\":\"Two-phase Kociemba solver with Fast and Proven-optimal modes.\","
         "\"stages\":[\"optimal\"],\"stopAfter\":[\"optimal\"],\"options\":[\"metric\",\"optimalMode\"]},\n";
    o << "    {\"id\":\"cfop\",\"name\":\"CFOP\",\"description\":\"Cross, F2L and customisable last layer (OLL/PLL, COLL, OLLCP, ZBLS/ZBLL, WV, VHLS).\","
         "\"stages\":[\"cross\",\"f2l\",\"f2l3\",\"eoll\",\"ocll\",\"oll\",\"cpll\",\"epll\",\"pll\",\"wv\",\"zbls\",\"zbll\",\"coll\",\"ollcp\",\"vhls\"],"
         "\"stopAfter\":[\"cross\",\"f2l\",\"f2l3\",\"f2l_last\",\"eoll\",\"ocll\",\"oll\",\"cpll\",\"epll\",\"pll\",\"wv\",\"zbls\",\"zbll\",\"coll\",\"ollcp\",\"vhls\"],"
         "\"options\":[\"neutrality\",\"searchDepth\",\"llPlan\",\"ollLooks\",\"pllLooks\",\"customChain\"]},\n";
    o << "    {\"id\":\"roux\",\"name\":\"Roux\",\"description\":\"First block, second block, CMLL and <M,U> LSE (with split 4a/4b/4c or EOLR).\","
         "\"stages\":[\"fb\",\"sb\",\"cmll\",\"lse_eo\",\"lse_ulur\",\"eolr\",\"lse_l4e\"],"
         "\"stopAfter\":[\"fb\",\"sb\",\"cmll\",\"lse_eo\",\"lse_ulur\",\"eolr\",\"lse_l4e\",\"lse\"],"
         "\"options\":[\"neutrality\",\"searchDepth\",\"rouxRightBlock\",\"rouxEolr\"]},\n";
    o << "    {\"id\":\"zz\",\"name\":\"ZZ\",\"description\":\"EOLine or EOCross, EO-preserving F2L and last-layer options (OLL/PLL, COLL, OLLCP, ZBLL, WV, ZBLS).\","
         "\"stages\":[\"eoline\",\"eocross\",\"f2l\",\"f2l3\",\"f2l_last\",\"eoll\",\"ocll\",\"oll\",\"cpll\",\"epll\",\"pll\",\"wv\",\"zbls\",\"zbll\",\"coll\",\"ollcp\",\"vhls\"],"
         "\"stopAfter\":[\"eoline\",\"eocross\",\"f2l\",\"f2l3\",\"f2l_last\",\"eoll\",\"ocll\",\"oll\",\"cpll\",\"epll\",\"pll\",\"wv\",\"zbls\",\"zbll\",\"coll\",\"ollcp\",\"vhls\"],"
         "\"options\":[\"neutrality\",\"searchDepth\",\"zzCross\",\"llPlan\",\"ollLooks\",\"pllLooks\",\"customChain\"]},\n";
    o << "    {\"id\":\"petrus\",\"name\":\"Petrus\",\"description\":\"2x2x2 block, 2x2x3 block, EO, F2L and last-layer options.\","
         "\"stages\":[\"p222\",\"p223\",\"eo\",\"cross_edge\",\"f2l\",\"f2l3\",\"f2l_last\",\"eoll\",\"ocll\",\"oll\",\"cpll\",\"epll\",\"pll\",\"wv\",\"zbls\",\"zbll\",\"coll\",\"ollcp\",\"vhls\"],"
         "\"stopAfter\":[\"p222\",\"p223\",\"eo\",\"cross_edge\",\"f2l\",\"f2l3\",\"f2l_last\",\"eoll\",\"ocll\",\"oll\",\"cpll\",\"epll\",\"pll\",\"wv\",\"zbls\",\"zbll\",\"coll\",\"ollcp\",\"vhls\"],"
         "\"options\":[\"neutrality\",\"searchDepth\",\"llPlan\",\"ollLooks\",\"pllLooks\",\"customChain\"]},\n";
    o << "    {\"id\":\"bld\",\"name\":\"Blindfolded\",\"description\":\"Old Pochmann or M2 edges + OP corners with Speffz memo and grouped execution.\","
         "\"stages\":[\"bld\"],\"stopAfter\":[\"bld\"],\"options\":[\"bldM2Edges\"]}\n";
    o << "  ],\n";
    o << "  \"singleStages\": [";
    bool first = true;
    for (const auto& d : SINGLE_STAGES) {
        if (!first) o << ", ";
        first = false;
        o << "{\"id\":\"" << d.id << "\",\"name\":\"" << d.name << "\"}";
    }
    o << "],\n";
    o << "  \"metrics\": [\"HTM\", \"QTM\"],\n";
    o << "  \"optimalModes\": [\"fast\", \"optimal\"]\n";
    o << "}\n";
    return o.str();
}

// ---------------------------------------------------------------------------
// Solve session

struct SolveSession::Impl {
    SolveSession* owner = nullptr;
    PlanConfig cfg;
    Plan plan;
    Cube startOriginal;
    Cube cur;
    int frame = 0;
    size_t nextStage = 0;
    std::vector<StageReport> reports;
    std::vector<int> physicalMoves;
    uint64_t totalNodes = 0;
    Timer timer;
    Progress progress;
    Solution solution;
    BldResult bld;
    bool hasBld = false;
    bool started = false;
    bool finished = false;
    bool cancelled = false;
    bool failed = false;
    SolveStatus finalStatus = SolveStatus::Running;
    std::string error;
    std::unique_ptr<KociembaSession> kociemba;

    // Multi-solution search state.
    struct BranchCandidate {
        std::vector<int> moves;
        std::string note;
        uint64_t nodes = 0;
    };
    Cube canonicalStart;
    bool branchInitialized = false;
    bool branchActive = false;
    std::vector<BranchCandidate> branchCandidates;
    size_t branchIndex = 0;
    size_t verifiedSolutions = 0;
    bool haveBest = false;
    std::vector<StageReport> bestReports;
    std::vector<int> bestPhysicalMoves;
    BldResult bestBld;
    bool bestHasBld = false;
    int bestHtm = 0;
    int bestQtm = 0;
    size_t bestMoves = 0;
    uint64_t bestNodes = 0;
    std::string lastBranchError;

    void emit() {
        progress.elapsedMs = timer.ms();
        if (progress.elapsedMs > 0 && progress.nodes > 0)
            progress.nodesPerSec = static_cast<double>(progress.nodes) * 1000.0 / progress.elapsedMs;
        else
            progress.nodesPerSec = 0.0;
        if (owner && owner->onProgress) owner->onProgress(progress);
    }

    SolveStatus fail(const std::string& msg) {
        error = msg;
        failed = true;
        finished = true;
        finalStatus = SolveStatus::Error;
        progress.kind = "error";
        progress.phase = "error";
        progress.message = msg;
        progress.done = true;
        progress.cancelled = false;
        progress.nodes = std::max(progress.nodes, totalNodes);
        emit();
        return SolveStatus::Error;
    }

    SolveStatus finishCancel() {
        cancelled = true;
        finished = true;
        error = "cancelled";
        finalStatus = SolveStatus::Cancelled;
        progress.kind = "error";
        progress.phase = "cancelled";
        progress.message = "cancelled";
        progress.done = true;
        progress.cancelled = true;
        emit();
        return SolveStatus::Cancelled;
    }

    void appendStageReport(const PlanStage& st, const StageOutcome& out, double elapsed, bool fallback,
                           std::string noteOverride = std::string()) {
        StageReport rep;
        rep.id = st.id;
        rep.name = st.name;
        rep.fallback = fallback;
        rep.caseName = out.caseName;
        rep.note = noteOverride.empty() ? stageReportNote(out) : noteOverride;
        rep.nodes = out.nodes;
        rep.elapsedMs = elapsed;
        for (int t : out.moves) {
            int phys = (frame == 0) ? t : orientationMapToken(frame, t);
            rep.moves.push_back(phys);
            physicalMoves.push_back(phys);
        }
        rep.alg = formatAlg(rep.moves);
        rep.htm = countHTM(rep.moves);
        rep.qtm = countQTM(rep.moves);
        totalNodes += out.nodes;
        reports.push_back(std::move(rep));
    }

    SolveStatus finishSuccess() {
        if (!reports.empty()) {
            // The last *main* stage is the final element in the plan; fallback
            // reports may follow it, so resolve the final plan stage directly.
            const PlanStage& last = plan.stages.back();
            Cube physicalResult = applyMoves(startOriginal, physicalMoves);
            Cube canonicalResult = relabelState(physicalResult, frame);
            bool ok = stageGoal(last, canonicalResult);
            if (!ok) return fail("verification failed for final stage '" + last.id + "'");
            if (!stageGoal(last, cur))
                return fail("verification failed for internal state at stage '" + last.id + "'");
            // If the final stage goal is the solved cube, make sure we verify
            // the physical cube itself as well.
            bool solvedGoal = last.kind == SK_Optimal || last.kind == SK_BLD || last.kind == SK_EPLL ||
                              last.kind == SK_PLL || last.kind == SK_ZBLL || last.kind == SK_LSE_L4E;
            if (solvedGoal && !physicalResult.isSolved())
                return fail("final solution did not solve the cube");
        }
        solution = Solution{};
        solution.ok = true;
        solution.stages = reports;
        solution.moves = physicalMoves;
        solution.htm = countHTM(physicalMoves);
        solution.qtm = countQTM(physicalMoves);
        solution.verified = true;
        solution.nodes = totalNodes;
        solution.elapsedMs = timer.ms();
        finished = true;
        finalStatus = SolveStatus::Done;
        const PlanStage& last = plan.stages.back();
        progress.kind = "done";
        progress.stageId = last.id;
        progress.stageName = last.name;
        progress.phase = "complete";
        progress.message = "verified";
        progress.stageIndex = static_cast<int>(plan.stages.size());
        progress.stageCount = static_cast<int>(plan.stages.size());
        progress.nodes = totalNodes;
        progress.solutions = 1;
        progress.done = true;
        progress.cancelled = false;
        progress.elapsedMs = solution.elapsedMs;
        emit();
        return SolveStatus::Done;
    }

    bool shouldBranch() const {
        if (cfg.searchDepth == SearchDepth::Off || plan.stages.empty()) return false;
        switch (plan.stages.front().kind) {
        case SK_Cross:
        case SK_FB:
        case SK_EOLine:
        case SK_EOCross:
        case SK_P222:
            return true;
        default:
            return false;
        }
    }

    static bool branchStageForKind(int kind, BranchStage& out) {
        switch (kind) {
        case SK_Cross: out = BranchStage::Cross; return true;
        case SK_FB: out = BranchStage::FB; return true;
        case SK_EOLine: out = BranchStage::EOLine; return true;
        case SK_EOCross: out = BranchStage::EOCross; return true;
        case SK_P222: out = BranchStage::Petrus222; return true;
        default: return false;
        }
    }

    void loadBranchCandidate(size_t idx) {
        branchIndex = idx;
        const BranchCandidate& bc = branchCandidates[idx];
        cur = applyMoves(canonicalStart, bc.moves);
        reports.clear();
        physicalMoves.clear();
        nextStage = 1;
        StageOutcome out;
        out.ok = true;
        out.moves = bc.moves;
        out.note = bc.note;
        out.nodes = bc.nodes;
        appendStageReport(plan.stages[0], out, 0.0, false);
    }

    SolveStatus branchCandidateFailed(const std::string& msg) {
        if (!branchActive) return fail(msg);
        lastBranchError = msg;
        size_t failedIdx = branchIndex;
        if (branchIndex + 1 < branchCandidates.size()) {
            loadBranchCandidate(branchIndex + 1);
            progress.kind = "stage";
            progress.stageId = plan.stages[0].id;
            progress.stageName = plan.stages[0].name;
            progress.phase = "done";
            progress.message = "candidate " + std::to_string(failedIdx + 1) + "/" +
                               std::to_string(branchCandidates.size()) +
                               " failed; trying candidate " + std::to_string(branchIndex + 1) +
                               "/" + std::to_string(branchCandidates.size());
            progress.stageIndex = 1;
            progress.stageCount = static_cast<int>(plan.stages.size());
            progress.nodes = totalNodes;
            progress.solutions = static_cast<int>(verifiedSolutions);
            progress.done = false;
            progress.cancelled = false;
            emit();
            return SolveStatus::Running;
        }
        if (haveBest) return finishBranchBest();
        return fail(msg);
    }

    SolveStatus finishBranchBest() {
        reports = bestReports;
        physicalMoves = bestPhysicalMoves;
        bld = bestBld;
        hasBld = bestHasBld;
        solution = Solution{};
        solution.ok = true;
        solution.stages = reports;
        solution.moves = physicalMoves;
        solution.htm = bestHtm;
        solution.qtm = bestQtm;
        solution.verified = true;
        solution.nodes = bestNodes;
        solution.elapsedMs = timer.ms();
        finished = true;
        finalStatus = SolveStatus::Done;
        const PlanStage& last = plan.stages.back();
        progress.kind = "done";
        progress.stageId = last.id;
        progress.stageName = last.name;
        progress.phase = "complete";
        progress.message = "verified; best of " + std::to_string(branchCandidates.size()) +
                           " searched candidates (" + std::to_string(verifiedSolutions) +
                           " solved)";
        progress.stageIndex = static_cast<int>(plan.stages.size());
        progress.stageCount = static_cast<int>(plan.stages.size());
        progress.nodes = totalNodes;
        progress.solutions = static_cast<int>(verifiedSolutions);
        progress.done = true;
        progress.cancelled = false;
        progress.elapsedMs = solution.elapsedMs;
        emit();
        return SolveStatus::Done;
    }

    std::string verifyCurrentTrajectory() const {
        if (reports.empty()) return "internal error: empty stage report";
        const PlanStage& last = plan.stages.back();
        Cube physicalResult = applyMoves(startOriginal, physicalMoves);
        Cube canonicalResult = relabelState(physicalResult, frame);
        if (!stageGoal(last, canonicalResult))
            return "verification failed for final stage '" + last.id + "'";
        if (!stageGoal(last, cur))
            return "verification failed for internal state at stage '" + last.id + "'";
        bool solvedGoal = last.kind == SK_Optimal || last.kind == SK_BLD || last.kind == SK_EPLL ||
                          last.kind == SK_PLL || last.kind == SK_ZBLL || last.kind == SK_LSE_L4E;
        if (solvedGoal && !physicalResult.isSolved())
            return "final solution did not solve the cube";
        return {};
    }

    SolveStatus evaluateBranchCandidate() {
        if (cancelled) return finishCancel();
        std::string verr = verifyCurrentTrajectory();
        if (!verr.empty()) return branchCandidateFailed(verr);
        int htm = countHTM(physicalMoves);
        int qtm = countQTM(physicalMoves);
        uint64_t nodes = 0;
        for (const auto& r : reports) nodes += r.nodes;
        ++verifiedSolutions;
        bool better = !haveBest || htm < bestHtm ||
                      (htm == bestHtm &&
                       (qtm < bestQtm ||
                        (qtm == bestQtm && physicalMoves.size() < bestMoves)));
        if (better) {
            haveBest = true;
            bestReports = reports;
            bestPhysicalMoves = physicalMoves;
            bestBld = bld;
            bestHasBld = hasBld;
            bestHtm = htm;
            bestQtm = qtm;
            bestMoves = physicalMoves.size();
            bestNodes = nodes;
        }
        size_t verifiedIdx = branchIndex;
        if (branchIndex + 1 < branchCandidates.size()) {
            loadBranchCandidate(branchIndex + 1);
            progress.kind = "stage";
            progress.stageId = plan.stages[0].id;
            progress.stageName = plan.stages[0].name;
            progress.phase = "done";
            progress.message = "verified candidate " + std::to_string(verifiedIdx + 1) + "/" +
                               std::to_string(branchCandidates.size()) +
                               " (best " + std::to_string(bestHtm) + " HTM); trying candidate " +
                               std::to_string(branchIndex + 1) + "/" +
                               std::to_string(branchCandidates.size());
            progress.stageIndex = 1;
            progress.stageCount = static_cast<int>(plan.stages.size());
            progress.nodes = totalNodes;
            progress.solutions = static_cast<int>(verifiedSolutions);
            progress.done = false;
            progress.cancelled = false;
            emit();
            return SolveStatus::Running;
        }
        if (!haveBest)
            return fail(lastBranchError.empty() ? "all search candidates failed" : lastBranchError);
        return finishBranchBest();
    }

    SolveStatus runNonOptimalStage() {
        if (cancelled) return finishCancel();
        if (cfg.timeLimitMs > 0 && timer.ms() > static_cast<double>(cfg.timeLimitMs))
            return fail("time limit exceeded");
        if (cfg.nodeLimit > 0 && totalNodes >= cfg.nodeLimit)
            return fail("node limit exceeded");

        if (!branchInitialized && shouldBranch()) {
            branchInitialized = true;
            BranchStage bs = BranchStage::Cross;
            if (branchStageForKind(plan.stages.front().kind, bs)) {
                int maxCandidates = cfg.searchDepth == SearchDepth::Extended ? 8 : 4;
                std::vector<MethodResult> cands =
                    enumerateStageCandidates(bs, canonicalStart, maxCandidates);
                if (!cands.empty()) {
                    branchActive = true;
                    branchCandidates.clear();
                    for (auto& c : cands) {
                        BranchCandidate bc;
                        bc.moves = std::move(c.moves);
                        bc.note = c.note;
                        bc.nodes = c.nodes;
                        branchCandidates.push_back(std::move(bc));
                    }
                    loadBranchCandidate(0);
                    progress.kind = "stage";
                    progress.stageId = plan.stages[0].id;
                    progress.stageName = plan.stages[0].name;
                    progress.phase = "done";
                    progress.message = "candidate 1/" +
                                       std::to_string(branchCandidates.size()) +
                                       ": completed " + plan.stages[0].name;
                    progress.stageIndex = 1;
                    progress.stageCount = static_cast<int>(plan.stages.size());
                    progress.nodes = totalNodes;
                    progress.solutions = 0;
                    progress.done = false;
                    progress.cancelled = false;
                    emit();
                    if (plan.stages.size() <= 1) return evaluateBranchCandidate();
                    return SolveStatus::Running;
                }
            }
        }
        if (branchActive && nextStage >= plan.stages.size()) return evaluateBranchCandidate();
        if (nextStage >= plan.stages.size()) return finishSuccess();

        PlanStage st = plan.stages[nextStage];
        std::string candPrefix;
        if (branchActive)
            candPrefix = "candidate " + std::to_string(branchIndex + 1) + "/" +
                         std::to_string(branchCandidates.size()) + ": ";
        progress.kind = "stage";
        progress.stageId = st.id;
        progress.stageName = st.name;
        progress.phase = "solving";
        progress.message = candPrefix + "running " + st.name;
        progress.stageIndex = static_cast<int>(nextStage) + 1;
        progress.stageCount = static_cast<int>(plan.stages.size());
        progress.nodes = totalNodes;
        progress.solutions = 0;
        progress.done = false;
        progress.cancelled = false;
        progress.depth = 0;
        progress.bound = 0;
        emit();

        auto stageFail = [&](const std::string& msg) -> SolveStatus {
            return branchActive ? branchCandidateFailed(msg) : fail(msg);
        };
        std::string preErr;
        if (!stagePrecondition(st, cur, preErr)) {
            return stageFail("precondition failed for stage '" + st.id + "' (" + st.name +
                             "): " + preErr);
        }

        Timer stageTimer;
        StageOutcome out = executeStage(st, cur, cfg);
        double stageMs = stageTimer.ms();

        if (out.needsFallback) {
            if (st.fallback.empty()) {
                return stageFail(out.error.empty() ? ("stage '" + st.id + "' case not available")
                                                   : out.error);
            }
            // Record the missed main stage, then execute the fallback chain.
            StageOutcome missed;
            missed.note = "case not available in table; using fallback";
            appendStageReport(st, missed, stageMs, true,
                              "case not available in table; using fallback");
            for (const PlanStage& fb : st.fallback) {
                if (cancelled) return finishCancel();
                std::string fbPreErr;
                if (!stagePrecondition(fb, cur, fbPreErr))
                    return stageFail("fallback precondition failed for '" + fb.id + "': " +
                                     fbPreErr);
                Timer fbTimer;
                StageOutcome fo = executeStage(fb, cur, cfg);
                double fbMs = fbTimer.ms();
                if (!fo.ok) {
                    return stageFail(fo.error.empty()
                                         ? ("fallback stage '" + fb.id + "' failed")
                                         : fo.error);
                }
                Cube after = applyMoves(cur, fo.moves);
                if (!stageGoal(fb, after))
                    return stageFail("verification failed for fallback stage '" + fb.id + "'");
                cur = after;
                appendStageReport(fb, fo, fbMs, true);
            }
            if (!stageGoal(st, cur))
                return stageFail("fallback did not reach goal of stage '" + st.id + "'");
            if (out.hasBld && !hasBld) {
                bld = out.bld;
                hasBld = true;
            }
        } else {
            if (!out.ok) {
                return stageFail(out.error.empty() ? ("stage '" + st.id + "' failed") : out.error);
            }
            Cube after = applyMoves(cur, out.moves);
            if (!stageGoal(st, after))
                return stageFail("verification failed for stage '" + st.id + "' (" + st.name +
                                 ")");
            cur = after;
            appendStageReport(st, out, stageMs, false);
            if (out.hasBld) {
                bld = out.bld;
                hasBld = true;
            }
        }

        ++nextStage;
        progress.kind = "stage";
        progress.stageId = st.id;
        progress.stageName = st.name;
        progress.phase = "done";
        progress.message = candPrefix + "completed " + st.name;
        progress.stageIndex = static_cast<int>(nextStage);
        progress.stageCount = static_cast<int>(plan.stages.size());
        progress.nodes = totalNodes;
        progress.done = false;
        emit();

        if (cfg.timeLimitMs > 0 && timer.ms() > static_cast<double>(cfg.timeLimitMs))
            return fail("time limit exceeded");
        if (cfg.nodeLimit > 0 && totalNodes >= cfg.nodeLimit && nextStage < plan.stages.size())
            return fail("node limit exceeded");

        if (nextStage >= plan.stages.size())
            return branchActive ? evaluateBranchCandidate() : finishSuccess();
        return SolveStatus::Running;
    }

    SolveStatus stepOptimal(uint64_t workBudget) {
        if (cancelled) return finishCancel();
        if (cfg.timeLimitMs > 0 && timer.ms() > static_cast<double>(cfg.timeLimitMs))
            return fail("time limit exceeded");
        if (!kociemba) {
            kociemba = std::make_unique<KociembaSession>();
            KociembaOption opt;
            opt.metric = cfg.metric;
            opt.mode = cfg.optimalMode;
            kociemba->start(cur, opt);
        }
        if (cfg.nodeLimit > 0 && kociemba->progress().nodes >= cfg.nodeLimit) {
            kociemba->cancel();
            return fail("node limit exceeded");
        }
        uint64_t budget = workBudget;
        if (cfg.nodeLimit > 0) {
            uint64_t used = kociemba->progress().nodes;
            uint64_t remain = used < cfg.nodeLimit ? cfg.nodeLimit - used : 0;
            if (remain == 0) {
                kociemba->cancel();
                return fail("node limit exceeded");
            }
            budget = std::min(budget, remain);
        }
        if (budget == 0) budget = 1;
        SolveStatus st = kociemba->step(budget);
        const Progress& kp = kociemba->progress();
        progress.kind = kp.kind;
        progress.stageId = "optimal";
        progress.stageName = kp.stageName.empty() ? "Optimal" : kp.stageName;
        progress.phase = kp.phase.empty() ? (kp.kind == "table" ? "table generation" : "search")
                                          : kp.phase;
        progress.message = kp.message;
        progress.stageIndex = 1;
        progress.stageCount = 1;
        progress.depth = kp.depth;
        progress.bound = kp.bound;
        progress.nodes = kp.nodes;
        totalNodes = kp.nodes;
        progress.tableDone = kp.tableDone;
        progress.tableTotal = kp.tableTotal;
        progress.solutions = kp.solutions;
        progress.done = kp.done;
        progress.cancelled = kp.cancelled;
        progress.elapsedMs = timer.ms();
        if (st == SolveStatus::Running) {
            if (st == SolveStatus::Running) emit();
            if (cfg.timeLimitMs > 0 && timer.ms() > static_cast<double>(cfg.timeLimitMs)) {
                kociemba->cancel();
                return fail("time limit exceeded");
            }
            if (cfg.nodeLimit > 0 && kp.nodes >= cfg.nodeLimit) {
                kociemba->cancel();
                return fail("node limit exceeded");
            }
            return SolveStatus::Running;
        }
        if (st == SolveStatus::Done) {
            Solution ks = kociemba->solution();
            if (!ks.ok || !ks.verified)
                return fail(kociemba->error().empty() ? "optimal solver failed" : kociemba->error());
            if (frame != 0) {
                // Optimal always runs in the fixed frame; this should not happen.
                return fail("internal error: optimal solver frame mismatch");
            }
            solution = std::move(ks);
            for (const auto& rep : solution.stages) {
                reports.push_back(rep);
                physicalMoves.insert(physicalMoves.end(), rep.moves.begin(), rep.moves.end());
                totalNodes += rep.nodes;
            }
            Cube physicalResult = applyMoves(startOriginal, physicalMoves);
            solution.verified = physicalResult.isSolved();
            if (!solution.verified) return fail("final solution did not solve the cube");
            finished = true;
            finalStatus = SolveStatus::Done;
            progress.kind = "done";
            progress.stageId = "optimal";
            progress.stageName = "Optimal";
            progress.phase = "complete";
            progress.message = "verified";
            progress.stageIndex = 1;
            progress.stageCount = 1;
            progress.nodes = solution.nodes;
            progress.solutions = 1;
            progress.done = true;
            progress.cancelled = false;
            progress.elapsedMs = timer.ms();
            emit();
            return SolveStatus::Done;
        }
        if (st == SolveStatus::Cancelled) return finishCancel();
        return fail(kociemba->error().empty() ? "optimal solver error" : kociemba->error());
    }

    int baseFrame() const {
        int frontKind = plan.stages.empty() ? 0 : plan.stages.front().kind;
        if (frontKind == SK_Optimal || frontKind == SK_BLD) return 0;
        if (cfg.method == Method::Optimal || cfg.method == Method::BLD) return 0;
        // White-bottom bases: CFOP/ZZ/Petrus solve the physical white cross
        // (engine D -> physical U) in the z2 frame; Roux solves white-left in
        // the x2 frame or white-right in z2 when the right-block option is on.
        int z2 = nextOrientation(0, makeToken(ROTATION_BASE + 2, 2));
        if (cfg.method == Method::Roux)
            return cfg.rouxRightBlock ? z2 : rotationOrientationX2();
        return z2;
    }

    int heuristicDistance(const Cube& state, int o) const {
        Cube c = (o == 0) ? state : relabelState(state, o);
        int d = 0;
        switch (cfg.method) {
        case Method::CFOP: d = crossFrameDistance(c); break;
        case Method::Roux: d = fbFrameDistance(c); break;
        case Method::ZZ: d = eoLineFrameDistance(c); break;
        case Method::Petrus: d = petrusFrameDistance(c); break;
        default: d = 0; break;
        }
        return d < 0 ? 9999 : d;
    }

    int chooseFrame(const Cube& state) {
        int base = baseFrame();
        if (plan.stages.empty()) return base;
        int frontKind = plan.stages.front().kind;
        if (frontKind == SK_Optimal || frontKind == SK_BLD) return 0;

        std::vector<int> candidates;
        candidates.push_back(base);
        if (cfg.neutrality != Neutrality::Fixed) {
            int fD = relabeledDFace(base);
            int fOpp = OPPOSITE_FACE[fD];
            for (int o = 0; o < numRotations(); ++o) {
                if (o == base) continue;
                if (cfg.neutrality == Neutrality::Opposite) {
                    int f = relabeledDFace(o);
                    if (f == fD || f == fOpp) candidates.push_back(o);
                } else {
                    candidates.push_back(o);
                }
            }
        }

        if (plan.singleStage) {
            const PlanStage& st = plan.stages[0];
            int best = base;
            int bestD = 9999;
            bool found = false;
            for (int o : candidates) {
                Cube c = (o == 0) ? state : relabelState(state, o);
                std::string preErr;
                if (!stagePrecondition(st, c, preErr)) continue;
                int d = heuristicDistance(state, o);
                if (!found || d < bestD) {
                    found = true;
                    best = o;
                    bestD = d;
                }
            }
            return found ? best : base;
        }

        int best = base;
        int bestD = heuristicDistance(state, base);
        for (size_t i = 1; i < candidates.size(); ++i) {
            int o = candidates[i];
            int d = heuristicDistance(state, o);
            if (d < bestD) {
                bestD = d;
                best = o;
            }
        }
        return best;
    }

};

SolveSession::SolveSession() : impl_(std::make_unique<Impl>()) { impl_->owner = this; }
SolveSession::~SolveSession() = default;
SolveSession::SolveSession(SolveSession&& other) noexcept : impl_(std::move(other.impl_)) {
    if (impl_) impl_->owner = this;
}
SolveSession& SolveSession::operator=(SolveSession&& other) noexcept {
    if (this != &other) {
        impl_ = std::move(other.impl_);
        if (impl_) impl_->owner = this;
    }
    return *this;
}

bool SolveSession::start(const Cube& state, const PlanConfig& config, std::string* errOut) {
    if (!impl_) {
        impl_ = std::make_unique<Impl>();
        impl_->owner = this;
    }
    Impl& I = *impl_;
    // Reset state while preserving the owner pointer and progress callback.
    I.cfg = config;
    I.plan = Plan{};
    I.startOriginal = Cube::solved();
    I.cur = Cube::solved();
    I.canonicalStart = Cube::solved();
    I.frame = 0;
    I.nextStage = 0;
    I.reports.clear();
    I.physicalMoves.clear();
    I.totalNodes = 0;
    I.timer = Timer{};
    I.progress = Progress{};
    I.solution = Solution{};
    I.bld = BldResult{};
    I.hasBld = false;
    I.started = false;
    I.finished = false;
    I.cancelled = false;
    I.failed = false;
    I.finalStatus = SolveStatus::Running;
    I.error.clear();
    I.kociemba.reset();
    I.branchInitialized = false;
    I.branchActive = false;
    I.branchCandidates.clear();
    I.branchIndex = 0;
    I.verifiedSolutions = 0;
    I.haveBest = false;
    I.bestReports.clear();
    I.bestPhysicalMoves.clear();
    I.bestBld = BldResult{};
    I.bestHasBld = false;
    I.bestHtm = 0;
    I.bestQtm = 0;
    I.bestMoves = 0;
    I.bestNodes = 0;
    I.lastBranchError.clear();

    auto failStart = [&](const std::string& msg) {
        I.error = msg;
        I.failed = true;
        I.finished = true;
        I.finalStatus = SolveStatus::Error;
        I.progress.kind = "error";
        I.progress.message = msg;
        I.progress.done = true;
        I.progress.elapsedMs = I.timer.ms();
        if (onProgress) onProgress(I.progress);
        if (errOut) *errOut = msg;
        return false;
    };

    std::string err;
    if (!isValidState(state, &err)) return failStart("invalid cube state: " + err);
    if (!centersSolved(state))
        return failStart("cube centres are not solved; the solver requires the standard fixed colour frame");
    if (!buildPlan(config, I.plan, &err)) return failStart(err);

    I.frame = I.chooseFrame(state);
    I.cur = (I.frame == 0) ? state : relabelState(state, I.frame);
    I.canonicalStart = I.cur;
    I.startOriginal = state;

    if (I.plan.singleStage) {
        std::string preErr;
        if (!stagePrecondition(I.plan.stages[0], I.cur, preErr))
            return failStart("precondition failed for single stage '" + I.plan.stages[0].id + "': " +
                             preErr);
    }
    I.started = true;
    I.progress.kind = "stage";
    I.progress.stageId = I.plan.stages[0].id;
    I.progress.stageName = I.plan.stages[0].name;
    I.progress.stageIndex = 1;
    I.progress.stageCount = static_cast<int>(I.plan.stages.size());
    I.progress.phase = "ready";
    I.progress.message = "ready";
    return true;
}

SolveStatus SolveSession::step(uint64_t workBudget) {
    if (!impl_) return SolveStatus::Error;
    Impl& I = *impl_;
    if (!I.started) {
        if (I.failed) return SolveStatus::Error;
        return SolveStatus::Error;
    }
    if (I.finished) return I.finalStatus;
    if (I.plan.stages.empty()) return I.fail("internal error: empty plan");
    if (I.plan.stages.front().kind == SK_Optimal) return I.stepOptimal(workBudget);
    if (I.cfg.method == Method::Optimal) return I.fail("internal error: optimal plan has no optimal stage");
    return I.runNonOptimalStage();
}

void SolveSession::cancel() {
    if (!impl_) return;
    if (impl_->finished) return;
    impl_->cancelled = true;
    if (impl_->kociemba) impl_->kociemba->cancel();
}

const Progress& SolveSession::progress() const {
    static const Progress empty;
    return impl_ ? impl_->progress : empty;
}
const Solution& SolveSession::solution() const {
    static const Solution empty;
    return impl_ ? impl_->solution : empty;
}
const BldResult* SolveSession::bldResult() const {
    if (!impl_ || !impl_->hasBld) return nullptr;
    return &impl_->bld;
}
const Plan& SolveSession::plan() const {
    static const Plan empty;
    return impl_ ? impl_->plan : empty;
}
const PlanConfig& SolveSession::config() const {
    static const PlanConfig empty;
    return impl_ ? impl_->cfg : empty;
}
const std::string& SolveSession::error() const {
    static const std::string empty;
    return impl_ ? impl_->error : empty;
}
bool SolveSession::isBld() const {
    if (!impl_) return false;
    if (impl_->hasBld) return true;
    if (!impl_->plan.stages.empty()) return impl_->plan.stages.front().kind == SK_BLD;
    return impl_->cfg.method == Method::BLD;
}

} // namespace cube
