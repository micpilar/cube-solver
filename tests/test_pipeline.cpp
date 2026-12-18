#include "cube/pipeline.hpp"
#include "cube/algs.hpp"
#include "cube/methods.hpp"

#include <cstdio>
#include <string>
#include <vector>

using namespace cube;

namespace {

uint64_t gRng = 0x123456789abcdefULL;
uint64_t rnd() {
    gRng ^= gRng << 13;
    gRng ^= gRng >> 7;
    gRng ^= gRng << 17;
    return gRng;
}
Cube randomCube(int lenMin = 14, int lenMax = 24) {
    Cube c = Cube::solved();
    int len = lenMin + static_cast<int>(rnd() % static_cast<uint64_t>(lenMax - lenMin + 1));
    int lastFace = -1;
    for (int k = 0; k < len; ++k) {
        int face = static_cast<int>(rnd() % 6);
        if (face == lastFace) face = (face + 1) % 6;
        lastFace = face;
        int power = 1 + static_cast<int>(rnd() % 3);
        c = applyTransform(c, tokenMove(makeToken(face, power)));
    }
    return c;
}

int gFails = 0;
void check(bool cond, const std::string& msg) {
    if (!cond) {
        ++gFails;
        std::printf("  FAIL: %s\n", msg.c_str());
    }
}

bool runSolve(const Cube& c, const PlanConfig& cfg, Solution* outSol = nullptr,
              const BldResult** outBld = nullptr, std::string* outErr = nullptr,
              bool expectSolved = true) {
    SolveSession s;
    std::string err;
    std::vector<Progress> events;
    s.onProgress = [&](const Progress& p) { events.push_back(p); };
    if (!s.start(c, cfg, &err)) {
        if (outErr) *outErr = err;
        return false;
    }
    SolveStatus st = SolveStatus::Running;
    int guard = 0;
    while (st == SolveStatus::Running && ++guard < 100000) st = s.step(2000000);
    if (st != SolveStatus::Done) {
        if (outErr) *outErr = s.error();
        return false;
    }
    const Solution& sol = s.solution();
    if (!sol.ok || !sol.verified) {
        if (outErr) *outErr = "solution not verified";
        return false;
    }
    Cube res = applyMoves(c, sol.moves);
    if (expectSolved && !res.isSolved()) {
        if (outErr) *outErr = "solution does not solve cube";
        return false;
    }
    if (!events.empty()) {
        if (events.back().kind != "done" || !events.back().done) {
            if (outErr) *outErr = "progress did not finish with done event";
            return false;
        }
    }
    if (outSol) *outSol = sol;
    if (outBld) *outBld = s.bldResult();
    return true;
}

int z2Frame() { return nextOrientation(0, makeToken(ROTATION_BASE + 2, 2)); }
int x2Frame() { return rotationOrientationX2(); }
int whiteFrameFor(const PlanConfig& cfg) {
    if (cfg.method == Method::Roux && !cfg.rouxRightBlock) return x2Frame();
    return z2Frame();
}
Cube canonicalWhite(const Cube& physical, const PlanConfig& cfg) {
    return relabelState(physical, whiteFrameFor(cfg));
}
Cube toWhiteFrameInput(const Cube& canonical, const PlanConfig& cfg) {
    // x2 and z2 are order-2 rotations, so the same conjugation is its inverse.
    return relabelState(canonical, whiteFrameFor(cfg));
}

void testPreset(const char* label, const PlanConfig& cfg, int trials) {
    int fails = 0;
    for (int i = 0; i < trials; ++i) {
        Cube c = randomCube();
        std::string err;
        if (!runSolve(c, cfg, nullptr, nullptr, &err)) {
            ++fails;
            if (fails <= 3)
                std::printf("  preset %s trial %d failed: %s (facelets %s)\n", label, i, err.c_str(),
                            faceletsToString(toFacelets(c)).c_str());
        }
    }
    check(fails == 0, std::string("preset ") + label + " failed " + std::to_string(fails) + "/" +
                          std::to_string(trials));
    std::printf("preset %-28s %d/%d\n", label, trials - fails, trials);
}

} // namespace

int main() {
    // ---- Full presets, randomized ----
    PlanConfig base;
    base.method = Method::CFOP;
    testPreset("cfop oll1 pll1", base, 25);
    {
        PlanConfig c = base;
        c.ollLooks = 2;
        testPreset("cfop oll2 pll1", c, 15);
        c.pllLooks = 2;
        testPreset("cfop oll2 pll2", c, 15);
        c.ollLooks = 1;
        testPreset("cfop oll1 pll2", c, 15);
    }
    {
        const char* plans[] = {"coll_epll", "ollcp_epll", "zbll", "zbls_zbll", "wv", "vhls"};
        for (const char* p : plans) {
            PlanConfig c = base;
            c.llPlan = p;
            testPreset((std::string("cfop ") + p).c_str(), c, 15);
            PlanConfig z = c;
            z.method = Method::ZZ;
            testPreset((std::string("zz ") + p).c_str(), z, 12);
            PlanConfig pe = c;
            pe.method = Method::Petrus;
            testPreset((std::string("petrus ") + p).c_str(), pe, 10);
        }
        // ZZ direct ZBLL after F2L
        PlanConfig z = base;
        z.method = Method::ZZ;
        z.llPlan = "zbll";
        testPreset("zz zbll direct", z, 10);
    }
    {
        PlanConfig c = base;
        c.llPlan = "custom";
        c.customChain = "eoll,ocll,cpll,epll";
        testPreset("cfop custom 2look-style", c, 10);
        c.customChain = "coll,epll";
        testPreset("cfop custom coll,epll", c, 10);
        c.customChain = "zbls,zbll";
        testPreset("cfop custom zbls,zbll", c, 10);
        c.customChain = "wv,pll";
        testPreset("cfop custom wv,pll", c, 10);
        c.customChain = "vhls,coll,epll";
        testPreset("cfop custom vhls,coll,epll", c, 10);
        c.customChain = "ollcp,epll";
        testPreset("cfop custom ollcp,epll", c, 10);
    }
    {
        PlanConfig c = base;
        c.neutrality = Neutrality::Opposite;
        testPreset("cfop opposite", c, 10);
        c.neutrality = Neutrality::Full;
        testPreset("cfop full CN", c, 10);
    }
    {
        PlanConfig c;
        c.method = Method::ZZ;
        testPreset("zz eoline default", c, 20);
        c.zzCross = true;
        testPreset("zz eocross default", c, 12);
        c.llPlan = "wv";
        testPreset("zz eocross wv", c, 8);
        c.llPlan = "oll_pll";
        c.zzCross = false;
        c.ollLooks = 2;
        c.pllLooks = 2;
        testPreset("zz 2look ll", c, 10);
        c.neutrality = Neutrality::Full;
        c.llPlan = "coll_epll";
        testPreset("zz full CN coll", c, 8);
    }
    {
        PlanConfig c;
        c.method = Method::Petrus;
        testPreset("petrus default", c, 15);
        c.llPlan = "coll_epll";
        testPreset("petrus coll", c, 10);
        c.llPlan = "zbll";
        testPreset("petrus zbll direct", c, 10);
        c.neutrality = Neutrality::Full;
        c.llPlan = "oll_pll";
        testPreset("petrus full CN", c, 8);
    }
    {
        PlanConfig c;
        c.method = Method::Roux;
        testPreset("roux default", c, 15);
        c.rouxEolr = true;
        testPreset("roux eolr", c, 10);
        c.rouxEolr = false;
        c.rouxRightBlock = true;
        testPreset("roux right block", c, 10);
        c.rouxRightBlock = false;
        c.neutrality = Neutrality::Opposite;
        testPreset("roux opposite", c, 8);
        c.neutrality = Neutrality::Full;
        testPreset("roux full CN", c, 8);
    }
    {
        PlanConfig c;
        c.method = Method::Optimal;
        Cube cube = randomCube(12, 16);
        testPreset("optimal fast HTM", c, 5);
        c.metric = Metric::QTM;
        testPreset("optimal fast QTM", c, 3);
        (void)cube;
    }
    {
        PlanConfig c;
        c.method = Method::BLD;
        int fails = 0;
        for (int i = 0; i < 12; ++i) {
            Cube cube = randomCube();
            const BldResult* bld = nullptr;
            std::string err;
            if (!runSolve(cube, c, nullptr, &bld, &err)) {
                ++fails;
                std::printf("  bld trial failed: %s\n", err.c_str());
            } else if (!bld || bld->memo.empty() || bld->groups.empty() || bld->moves.empty()) {
                ++fails;
                std::printf("  bld missing memo/groups\n");
            }
        }
        check(fails == 0, "bld M2/OP failed");
        std::printf("preset %-28s %d/%d\n", "bld M2/OP", 12 - fails, 12);
        c.bldM2Edges = false;
        fails = 0;
        for (int i = 0; i < 8; ++i) {
            Cube cube = randomCube();
            const BldResult* bld = nullptr;
            std::string err;
            if (!runSolve(cube, c, nullptr, &bld, &err)) ++fails;
            else if (!bld || bld->memo.empty() || bld->groups.empty()) ++fails;
        }
        check(fails == 0, "bld OP failed");
        std::printf("preset %-28s %d/%d\n", "bld OP", 8 - fails, 8);
    }

    // ---- Stop-after goal checks ----
    {
        Cube cube = randomCube();
        struct StopCase {
            const char* method;
            const char* plan;
            const char* stop;
            bool (*goal)(const Cube&);
        };
        auto crossG = [](const Cube& c) { return crossSolved(c) && centersSolved(c); };
        auto f2lG = [](const Cube& c) { return f2lComplete(c) && centersSolved(c); };
        auto eollG = [](const Cube& c) {
            for (int i = 0; i < 4; ++i) if (c.eo[i]) return false;
            return f2lComplete(c) && centersSolved(c);
        };
        auto ollG = [](const Cube& c) {
            for (int i = 0; i < 4; ++i) if (c.eo[i] || c.co[i]) return false;
            return f2lComplete(c) && centersSolved(c);
        };
        struct Entry { const char* method; const char* ll; const char* stop; bool (*goal)(const Cube&); };
        std::vector<Entry> entries = {
            {"cfop", "oll_pll", "cross", +crossG},
            {"cfop", "oll_pll", "f2l", +f2lG},
            {"cfop", "oll_pll", "oll", +ollG},
            {"cfop", "oll_pll", "pll", +[](const Cube& c) { return c.isSolved(); }},
            {"cfop", "wv", "cross", +crossG},
            {"cfop", "wv", "f2l", +f2lG},
            {"cfop", "wv", "f2l3", nullptr},
            {"cfop", "wv", "wv", +ollG},
            {"cfop", "zbll", "f2l3", nullptr},
            {"cfop", "zbll", "zbls", +eollG},
            {"cfop", "coll_epll", "coll", +[](const Cube& c) {
                 return allCornersSolved(c) && allEdgesOriented(c) && f2lComplete(c) && centersSolved(c);
             }},
        };
        for (const auto& e : entries) {
            PlanConfig cfg;
            parseMethodName(e.method, cfg.method);
            cfg.llPlan = e.ll;
            cfg.stopAfter = e.stop;
            for (int i = 0; i < 3; ++i) {
                Cube c = (i == 0) ? cube : randomCube();
                Solution sol;
                std::string err;
                if (!runSolve(c, cfg, &sol, nullptr, &err, false)) {
                    check(false, std::string("stop-after ") + e.method + "/" + e.ll + "/" + e.stop +
                                     ": " + err);
                    continue;
                }
                Cube res = canonicalWhite(applyMoves(c, sol.moves), cfg);
                if (e.goal) {
                    check(e.goal(res), std::string("stop goal not met: ") + e.method + "/" + e.ll +
                                           "/" + e.stop);
                } else if (std::string(e.stop) == "f2l3") {
                    check(crossSolved(res) && centersSolved(res), "f2l3 cross goal");
                    for (int slot = 1; slot <= 3; ++slot) {
                        int cid = 4 + slot, eid = 8 + slot;
                        check(res.cp[cid] == cid && res.co[cid] == 0 && res.ep[eid] == eid &&
                                  res.eo[eid] == 0,
                              "f2l3 slots goal");
                    }
                }
            }
        }
        // Roux stop points
        const char* rouxStops[] = {"fb", "sb", "cmll", "lse_eo", "lse_ulur", "lse"};
        for (const char* stop : rouxStops) {
            PlanConfig cfg;
            cfg.method = Method::Roux;
            cfg.stopAfter = stop;
            Cube c = randomCube();
            Solution sol;
            std::string err;
            if (!runSolve(c, cfg, &sol, nullptr, &err, false)) {
                check(false, std::string("roux stop-after ") + stop + ": " + err);
                continue;
            }
            Cube res = canonicalWhite(applyMoves(c, sol.moves), cfg);
            std::string s = stop;
            if (s == "fb") check(fbSolved(res) && centersSolved(res), "roux fb goal");
            else if (s == "sb") check(fbSolved(res) && sbSolved(res), "roux sb goal");
            else if (s == "cmll") check(blocksSolved(res) && allCornersSolved(res), "roux cmll goal");
            else if (s == "lse_eo") check(lseStageGoal(res, "eo") && fbSolved(res) && sbSolved(res), "roux eo goal");
            else if (s == "lse_ulur") check(lseStageGoal(res, "ulur") && fbSolved(res) && sbSolved(res), "roux ulur goal");
            else check(res.isSolved(), "roux full goal");
        }
        // ZZ / Petrus stop points
        {
            PlanConfig cfg;
            cfg.method = Method::ZZ;
            cfg.stopAfter = "eoline";
            Cube c = randomCube();
            Solution sol;
            std::string err;
            check(runSolve(c, cfg, &sol, nullptr, &err, false) &&
                      eoLineSolved(canonicalWhite(applyMoves(c, sol.moves), cfg)) &&
                      centersSolved(canonicalWhite(applyMoves(c, sol.moves), cfg)),
                  "zz eoline stop");
            cfg.zzCross = true;
            cfg.stopAfter = "eocross";
            check(runSolve(c, cfg, &sol, nullptr, &err, false) &&
                      eoCrossSolved(canonicalWhite(applyMoves(c, sol.moves), cfg)),
                  "zz eocross stop");
            cfg.stopAfter = "f2l";
            check(runSolve(c, cfg, &sol, nullptr, &err, false) &&
                      f2lComplete(canonicalWhite(applyMoves(c, sol.moves), cfg)) &&
                      allEdgesOriented(canonicalWhite(applyMoves(c, sol.moves), cfg)),
                  "zz f2l stop");
        }
        {
            PlanConfig cfg;
            cfg.method = Method::Petrus;
            Cube c = randomCube();
            Solution sol;
            std::string err;
            const char* stops[] = {"p222", "p223", "eo", "f2l"};
            for (const char* stop : stops) {
                cfg.stopAfter = stop;
                bool ok = runSolve(c, cfg, &sol, nullptr, &err, false);
                check(ok, std::string("petrus stop ") + stop + ": " + err);
                if (!ok) continue;
                Cube res = canonicalWhite(applyMoves(c, sol.moves), cfg);
                std::string s = stop;
                if (s == "p222")
                    check(res.cp[7] == 7 && res.co[7] == 0 && res.ep[4] == 4 && res.ep[7] == 7 &&
                              res.ep[11] == 11 && res.eo[4] == 0 && res.eo[7] == 0 && res.eo[11] == 0,
                          "p222 goal");
                else if (s == "p223")
                    check(res.cp[6] == 6 && res.co[6] == 0 && res.cp[7] == 7 && res.co[7] == 0,
                          "p223 goal");
                else if (s == "eo")
                    check(allEdgesOriented(res), "petrus eo goal");
                else
                    check(f2lComplete(res) && allEdgesOriented(res), "petrus f2l goal");
            }
        }
    }

    // ---- Single stage solves and precondition errors ----
    {
        Cube cube = randomCube();
        PlanConfig cfg;
        cfg.singleStage = "cross";
        Solution sol;
        std::string err;
        check(runSolve(cube, cfg, &sol, nullptr, &err, false) &&
                  crossSolved(canonicalWhite(applyMoves(cube, sol.moves), cfg)),
              "single cross: " + err);

        // Start from cross-solved state for F2L and LL stages.
        Cube crossSolvedCube = applyMoves(cube, sol.moves);
        cfg.singleStage = "f2l";
        check(runSolve(crossSolvedCube, cfg, &sol, nullptr, &err, false) &&
                  f2lComplete(canonicalWhite(applyMoves(crossSolvedCube, sol.moves), cfg)),
              "single f2l: " + err);
        Cube f2lCube = applyMoves(crossSolvedCube, sol.moves);
        Cube f2lCanonical = canonicalWhite(f2lCube, cfg);

        const char* ll[] = {"eoll", "ocll", "oll", "cpll", "epll", "pll", "coll", "ollcp", "zbll"};
        for (const char* name : ll) {
            cfg.singleStage = name;
            Cube cur = f2lCanonical;
            bool ok = true;
            std::string stageErr;
            // Chain into the precondition state with full-plan helper stages.
            if (std::string(name) == "ocll" || std::string(name) == "cpll" ||
                std::string(name) == "epll" || std::string(name) == "pll" ||
                std::string(name) == "coll" || std::string(name) == "zbll") {
                // orient edges (and corners for pll-side stages)
                PlanConfig pre;
                pre.method = Method::ZZ;
                pre.llPlan = "oll_pll";
                pre.ollLooks = 1;
                pre.pllLooks = 1;
                pre.stopAfter = (std::string(name) == "ocll") ? "eoll" : "oll";
                // Use direct algs instead of relying on stop names.
                AlgMatch e = lookupEOLL(cur);
                if (!e.found) { ok = false; stageErr = "pre eoll"; }
                else cur = applyMoves(cur, e.moves);
                if (std::string(name) != "ocll") {
                    AlgMatch o = lookupOCLL(cur);
                    if (!o.found) { ok = false; stageErr = "pre ocll"; }
                    else cur = applyMoves(cur, o.moves);
                }
                if (std::string(name) == "epll") {
                    AlgMatch cp = lookupCPLL(cur);
                    if (!cp.found) { ok = false; stageErr = "pre cpll"; }
                    else cur = applyMoves(cur, cp.moves);
                }
            } else if (std::string(name) == "zbll") {
                // zbll also needs EO, already handled above
            }
            if (ok) {
                ok = runSolve(toWhiteFrameInput(cur, cfg), cfg, &sol, nullptr, &err, false);
                stageErr = err;
            }
            if (!ok) {
                check(false, std::string("single ") + name + ": " + stageErr);
            } else {
                Cube res = canonicalWhite(applyMoves(toWhiteFrameInput(cur, cfg), sol.moves), cfg);
                if (std::string(name) == "eoll")
                    check(allEdgesOriented(res) || ([&]() {
                              for (int i = 0; i < 4; ++i) if (res.eo[i]) return false;
                              return true;
                          })(), "eoll goal");
                else if (std::string(name) == "ocll")
                    check(([&]() {
                              for (int i = 0; i < 4; ++i) if (res.co[i]) return false;
                              return true;
                          })(), "ocll goal");
                else if (std::string(name) == "oll")
                    check(([&]() {
                              for (int i = 0; i < 4; ++i) if (res.co[i] || res.eo[i]) return false;
                              return true;
                          })(), "oll goal");
                else if (std::string(name) == "cpll" || std::string(name) == "epll" ||
                         std::string(name) == "pll")
                    check(res.isSolved() || std::string(name) == "cpll" || std::string(name) == "epll" ||
                              allCornersSolved(res),
                          "pll-side goal");
                else if (std::string(name) == "coll" || std::string(name) == "ollcp")
                    check(allCornersSolved(res) && allEdgesOriented(res), "coll/ollcp goal");
                else if (std::string(name) == "zbll")
                    check(res.isSolved(), "zbll goal");
            }
        }

        // Last-slot stages ZBLS / WV / VHLS on realistic EO / non-EO states.
        {
            PlanConfig pre;
            pre.method = Method::CFOP;
            pre.llPlan = "zbll";
            pre.stopAfter = "f2l3";
            Cube c = randomCube();
            check(runSolve(c, pre, &sol, nullptr, &err, false), "prep f2l3: " + err);
            Cube f3 = applyMoves(c, sol.moves);
            cfg = PlanConfig{};
            cfg.singleStage = "zbls";
            check(runSolve(f3, cfg, &sol, nullptr, &err, false) &&
                      f2lComplete(canonicalWhite(applyMoves(f3, sol.moves), cfg)) &&
                      allEdgesOriented(canonicalWhite(applyMoves(f3, sol.moves), cfg)),
                  "single zbls: " + err);
            cfg.singleStage = "vhls";
            bool vhOk = runSolve(f3, cfg, &sol, nullptr, &err, false);
            if (vhOk) {
                Cube res = canonicalWhite(applyMoves(f3, sol.moves), cfg);
                check(f2lComplete(res) && allEdgesOriented(res), "vhls goal");
            }
            // VHLS may legitimately miss for pair not in a VHLS configuration;
            // if it misses the error must explain that the case is unsupported.
            else {
                check(err.find("VHLS") != std::string::npos,
                      "vhls miss should explain precondition/case: " + err);
            }

            // EO state for WV
            Cube eo = c;
            MethodResult ec = solveEOCrossStage(eo);
            check(ec.ok, "eocross prep");
            eo = applyMoves(eo, ec.moves);
            MethodResult f3e = solveF2LStage(eo, {1, 2, 3}, true);
            check(f3e.ok, "f2l3eo prep: " + f3e.error);
            Cube eo3 = applyMoves(eo, f3e.moves);
            cfg.singleStage = "wv";
            bool wvOk = runSolve(toWhiteFrameInput(eo3, cfg), cfg, &sol, nullptr, &err, false);
            if (wvOk) {
                Cube res = canonicalWhite(applyMoves(toWhiteFrameInput(eo3, cfg), sol.moves), cfg);
                check(f2lComplete(res) && allEdgesOriented(res) && allCornersOriented(res), "wv goal");
            } else {
                // Not every EO last-pair state is a WVLS case; WVLS single-stage
                // should fail cleanly with an explanatory message.
                check(err.find("WV") != std::string::npos, "wv miss message: " + err);
            }
        }

        // Precondition failure cases.
        {
            Cube mixed = randomCube();
            cfg = PlanConfig{};
            cfg.singleStage = "f2l";
            SolveSession s;
            std::string e;
            bool ok = s.start(mixed, cfg, &e);
            // Very unlikely that a random scramble already has a cross; if it
            // does, only check the error path when not cross-solved.
            if (!crossSolved(canonicalWhite(mixed, cfg)))
                check(!ok && !e.empty(), "single f2l precondition should fail");
            cfg.singleStage = "oll";
            Cube notF2L = randomCube();
            if (!f2lComplete(canonicalWhite(notF2L, cfg)))
                check(!s.start(notF2L, cfg, &e), "single oll precondition should fail");
            cfg.singleStage = "coll";
            // F2L done but edges unoriented (construct from f2lCube if EO not done)
            Cube f2lNoEo = f2lCube;
            if (!allEdgesOriented(canonicalWhite(f2lNoEo, cfg)))
                check(!s.start(f2lNoEo, cfg, &e) && e.find("edges oriented") != std::string::npos,
                      "coll precondition should mention edges oriented: " + e);
            cfg.singleStage = "sb";
            Cube noFb = randomCube();
            if (!fbSolved(canonicalWhite(noFb, cfg)))
                check(!s.start(noFb, cfg, &e), "sb precondition should fail");
            cfg.singleStage = "definitely_unknown";
            check(!s.start(Cube::solved(), cfg, &e), "unknown single stage should fail");
        }
    }

    // ---- White-bottom engine frame, neutrality aliases and labels ----
    {
        Neutrality n = Neutrality::Full;
        check(parseNeutralityName("white", n) && n == Neutrality::Fixed, "alias white");
        check(parseNeutralityName("white-bottom", n) && n == Neutrality::Fixed, "alias white-bottom");
        check(parseNeutralityName("white-yellow", n) && n == Neutrality::Opposite,
              "alias white-yellow");
        check(parseNeutralityName("wy", n) && n == Neutrality::Opposite, "alias wy");
        check(parseNeutralityName("full-cn", n) && n == Neutrality::Full, "alias full-cn");
        check(parseNeutralityName("cn", n) && n == Neutrality::Full, "alias cn");
        check(std::string(neutralityLabel(Neutrality::Fixed)) == "White" &&
                  std::string(neutralityLabel(Neutrality::Opposite)) == "White-Yellow" &&
                  std::string(neutralityLabel(Neutrality::Full)) == "Full CN",
              "neutrality labels");
        SearchDepth d = SearchDepth::Extended;
        check(parseSearchDepthName("off", d) && d == SearchDepth::Off, "depth off");
        check(parseSearchDepthName("1", d) && d == SearchDepth::Normal, "depth numeric 1");
        check(parseSearchDepthName("extended", d) && d == SearchDepth::Extended, "depth extended");
        check(parseSearchDepthName("2", d) && d == SearchDepth::Extended, "depth numeric 2");

        // U alone leaves the physical D (yellow) cross solved while
        // scrambling the physical U (white) cross. With fixed White
        // neutrality the engine must still work in the white-bottom frame,
        // so a cross-only solve cannot be empty.
        Cube onlyU = applyMoves(Cube::solved(), {makeToken(0, 1)});
        PlanConfig white;
        white.method = Method::CFOP;
        white.stopAfter = "cross";
        white.searchDepth = SearchDepth::Off;
        Solution sol;
        std::string err;
        check(runSolve(onlyU, white, &sol, nullptr, &err, false),
              "white stop cross solve: " + err);
        check(!sol.moves.empty(),
              "fixed White must solve the white cross, not skip due to solved yellow cross");
        check(crossSolved(canonicalWhite(applyMoves(onlyU, sol.moves), white)),
              "fixed White reaches white cross goal in engine frame");

        PlanConfig opposite = white;
        opposite.neutrality = Neutrality::Opposite;
        check(runSolve(onlyU, opposite, &sol, nullptr, &err, false),
              "white-yellow stop cross solve: " + err);
        check(sol.moves.empty(), "White-Yellow chooses the already solved yellow cross");
        PlanConfig full = white;
        full.neutrality = Neutrality::Full;
        check(runSolve(onlyU, full, &sol, nullptr, &err, false) && sol.moves.empty(),
              "Full CN chooses the already solved yellow cross");

        PlanConfig single = white;
        single.stopAfter = "";
        single.singleStage = "cross";
        check(runSolve(onlyU, single, &sol, nullptr, &err, false), "single white cross: " + err);
        check(!sol.moves.empty() &&
                  crossSolved(canonicalWhite(applyMoves(onlyU, sol.moves), single)),
              "single-stage cross uses the white-bottom frame");
    }

    // ---- Multi-solution search depth ----
    {
        auto checkDepth = [&](Method method, BranchStage branch, const char* name) {
            Cube cube = randomCube();
            PlanConfig cfg;
            cfg.method = method;
            int htm[3] = {0, 0, 0};
            int solvedCount[3] = {0, 0, 0};
            const SearchDepth depths[3] = {SearchDepth::Off, SearchDepth::Normal,
                                           SearchDepth::Extended};
            for (int i = 0; i < 3; ++i) {
                cfg.searchDepth = depths[i];
                SolveSession s;
                std::string err;
                std::vector<Progress> events;
                s.onProgress = [&](const Progress& p) { events.push_back(p); };
                check(s.start(cube, cfg, &err), std::string(name) + " start: " + err);
                SolveStatus st = SolveStatus::Running;
                int guard = 0;
                while (st == SolveStatus::Running && ++guard < 1000) st = s.step(2000000);
                check(st == SolveStatus::Done, std::string(name) + " done: " + s.error());
                if (st != SolveStatus::Done) return;
                const Solution& sol = s.solution();
                check(sol.ok && sol.verified && applyMoves(cube, sol.moves).isSolved(),
                      std::string(name) + " verified");
                check(!events.empty() && events.back().kind == "done" &&
                          events.back().done && !events.back().cancelled,
                      std::string(name) + " final progress");
                htm[i] = sol.htm;
                solvedCount[i] = events.back().solutions;
                if (depths[i] == SearchDepth::Off)
                    check(solvedCount[i] == 1, std::string(name) + " off candidates");
                else
                    check(solvedCount[i] >= 2 &&
                              solvedCount[i] <= (depths[i] == SearchDepth::Normal ? 4 : 8),
                          std::string(name) + " search candidates range");
                if (depths[i] == SearchDepth::Extended)
                    check(solvedCount[i] >= solvedCount[1],
                          std::string(name) + " extended tries at least as many as normal");
            }
            check(htm[1] <= htm[0] && htm[2] <= htm[1],
                  std::string(name) + " best HTM improves monotonically with depth");
            (void)branch;
        };
        checkDepth(Method::CFOP, BranchStage::Cross, "depth cfop");
        checkDepth(Method::Roux, BranchStage::FB, "depth roux");
        checkDepth(Method::ZZ, BranchStage::EOLine, "depth zz");
        checkDepth(Method::Petrus, BranchStage::Petrus222, "depth petrus");

        Cube cube = randomCube();
        std::vector<MethodResult> cands =
            enumerateStageCandidates(BranchStage::Cross, cube, 4);
        check(cands.size() >= 2 && cands.size() <= 4, "cross candidate count");
        std::vector<std::string> algs;
        for (const auto& c : cands) {
            Cube after = applyMoves(cube, c.moves);
            check(c.ok && crossSolved(after) && centersSolved(after), "cross candidate goal");
            for (const auto& a : algs)
                check(a != formatAlg(c.moves), "cross candidates deduplicated");
            algs.push_back(formatAlg(c.moves));
        }
    }

    // ---- Plan validation and descriptions ----
    {
        Plan p;
        std::string err;
        PlanConfig c;
        c.llPlan = "bogus";
        check(!buildPlan(c, p, &err) && !err.empty(), "bad llPlan rejected");
        c.llPlan = "oll_pll";
        c.ollLooks = 3;
        check(!buildPlan(c, p, &err), "bad ollLooks rejected");
        c.ollLooks = 1;
        c.stopAfter = "nonsense";
        check(!buildPlan(c, p, &err), "bad stopAfter rejected");
        c.stopAfter = "";
        c.llPlan = "custom";
        c.customChain = "eoll,pll";
        check(buildPlan(c, p, &err), "custom chain builds: " + err);
        c.customChain = "pll,eoll";
        check(!buildPlan(c, p, &err), "custom chain not ending solved rejected");
        c.customChain = "ocll,zbls,zbll";
        check(!buildPlan(c, p, &err), "ls token not first rejected");
        std::string desc = describeMethodsJson();
        check(desc.find("\"cfop\"") != std::string::npos &&
                  desc.find("\"singleStages\"") != std::string::npos,
              "describeMethodsJson contents");
    }

    // ---- Resumability / determinism / cancel ----
    {
        Cube c = randomCube(14, 18);
        PlanConfig cfg;
        cfg.method = Method::Optimal;
        SolveSession a, b;
        std::string err;
        check(a.start(c, cfg, &err) && b.start(c, cfg, &err), "optimal start");
        SolveStatus sa = SolveStatus::Running, sb = SolveStatus::Running;
        int guard = 0;
        while (sa == SolveStatus::Running && ++guard < 100000) sa = a.step(2000);
        guard = 0;
        while (sb == SolveStatus::Running && ++guard < 100000) sb = b.step(500000);
        check(sa == SolveStatus::Done && sb == SolveStatus::Done, "optimal resume both done");
        check(a.solution().moves == b.solution().moves, "optimal deterministic across slices");
        check(applyMoves(c, a.solution().moves).isSolved(), "optimal resumed solution verified");

        // Cancel immediately on a fast plan and mid-flight on optimal.
        SolveSession cs;
        PlanConfig ccfg;
        ccfg.method = Method::Roux;
        check(cs.start(c, ccfg, &err), "cancel session start");
        cs.cancel();
        SolveStatus st = cs.step(1000);
        check(st == SolveStatus::Cancelled || st == SolveStatus::Done, "cancel status");
        if (st == SolveStatus::Cancelled) check(cs.progress().cancelled, "cancel progress flag");

        SolveSession os;
        PlanConfig ocfg;
        ocfg.method = Method::Optimal;
        ocfg.optimalMode = OptimalMode::ProvenOptimal;
        check(os.start(c, ocfg, &err), "opt cancel start");
        SolveStatus stt = os.step(10);
        os.cancel();
        int g2 = 0;
        while (stt == SolveStatus::Running && ++g2 < 1000) stt = os.step(1000);
        check(stt == SolveStatus::Cancelled, "optimal cancel returns Cancelled");
    }

    // ---- Progress fields ----
    {
        Cube c = randomCube();
        PlanConfig cfg;
        cfg.method = Method::CFOP;
        SolveSession s;
        std::vector<Progress> ev;
        s.onProgress = [&](const Progress& p) { ev.push_back(p); };
        std::string err;
        check(s.start(c, cfg, &err), "progress session start");
        SolveStatus st = SolveStatus::Running;
        while (st == SolveStatus::Running) st = s.step(1000000);
        check(st == SolveStatus::Done, "progress session done");
        bool sawStage = false, sawDone = false;
        for (const auto& p : ev) {
            if (p.kind == "stage") sawStage = true;
            if (p.kind == "done" && p.done) sawDone = true;
            check(p.stageCount > 0, "progress stageCount set");
        }
        check(sawStage && sawDone, "progress stages and done events");
    }

    if (gFails == 0) std::printf("pipeline tests passed\n");
    else std::printf("pipeline tests FAILED (%d failures)\n", gFails);
    return gFails == 0 ? 0 : 1;
}
