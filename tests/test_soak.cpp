// Randomized end-to-end soak test for the unified solver pipeline.
//
// Exercises a weighted mix of all preset families on random 14-24 move
// scrambles, every documented stop-after point on a sample of states, single
// stage precondition checks, and optimal Fast/Proven modes on short random
// states.  Verifies that solutions solve the cube, stop goals hold, stage
// reports/aggregate counters are internally consistent, and final progress
// events are well formed.
//
// Not registered with CTest (it is intentionally longer-running); build it
// with the normal test build and run `./build/soak_tests [--states N]`.
#include "cube/algs.hpp"
#include "cube/cube.hpp"
#include "cube/methods.hpp"
#include "cube/pipeline.hpp"
#include "cube/search.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace cube;

namespace {

uint64_t gRng = 0x9e3779b97f4a7c15ULL;
uint64_t rnd() {
    gRng ^= gRng << 13;
    gRng ^= gRng >> 7;
    gRng ^= gRng << 17;
    return gRng;
}

Cube randomCube(int lenMin, int lenMax) {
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

int soakWhiteFrame(const PlanConfig& cfg) {
    if (cfg.method == Method::Roux && !cfg.rouxRightBlock) return rotationOrientationX2();
    return nextOrientation(0, makeToken(ROTATION_BASE + 2, 2));
}
Cube soakCanonicalWhite(const Cube& physical, const PlanConfig& cfg) {
    if (cfg.method == Method::Optimal || cfg.method == Method::BLD) return physical;
    return relabelState(physical, soakWhiteFrame(cfg));
}

int gFailures = 0;
int gChecks = 0;
void check(bool cond, const std::string& msg) {
    ++gChecks;
    if (!cond) {
        ++gFailures;
        if (gFailures <= 12) std::printf("FAIL: %s\n", msg.c_str());
    }
}

bool verifySolution(const Cube& start, const Plan& plan, const Solution& sol,
                    const Progress* finalProgress, const std::string& context,
                    std::string& err) {
    if (!sol.ok || !sol.verified) {
        err = context + ": solution not ok/verified";
        return false;
    }
    for (int t : sol.moves) {
        if (t < 0 || t >= NUM_MOVE_TOKENS) {
            err = context + ": invalid move token";
            return false;
        }
    }
    if (sol.htm != countHTM(sol.moves) || sol.qtm != countQTM(sol.moves)) {
        err = context + ": aggregate HTM/QTM mismatch";
        return false;
    }
    if (sol.elapsedMs < 0.0) {
        err = context + ": negative elapsed time";
        return false;
    }
    if (sol.stages.size() < plan.stages.size()) {
        err = context + ": fewer stage reports than plan stages";
        return false;
    }

    std::vector<int> concatenated;
    int htm = 0, qtm = 0;
    uint64_t nodes = 0;
    for (const StageReport& st : sol.stages) {
        if (st.id.empty() || st.name.empty()) {
            err = context + ": stage report with empty id/name";
            return false;
        }
        for (int t : st.moves) {
            if (t < 0 || t >= NUM_MOVE_TOKENS) {
                err = context + ": invalid stage move token";
                return false;
            }
        }
        if (st.htm != countHTM(st.moves) || st.qtm != countQTM(st.moves)) {
            err = context + ": stage HTM/QTM mismatch";
            return false;
        }
        if (st.elapsedMs < 0.0) {
            err = context + ": stage negative elapsed time";
            return false;
        }
        if (st.fallback && st.note.empty()) {
            err = context + ": fallback stage without explanation note";
            return false;
        }
        htm += st.htm;
        qtm += st.qtm;
        nodes += st.nodes;
        concatenated.insert(concatenated.end(), st.moves.begin(), st.moves.end());
    }
    if (concatenated != sol.moves) {
        err = context + ": stage moves do not concatenate to solution";
        return false;
    }
    if (htm != sol.htm || qtm != sol.qtm) {
        err = context + ": stage HTM/QTM sums differ from solution";
        return false;
    }
    if (nodes != sol.nodes) {
        err = context + ": stage node sums differ from solution";
        return false;
    }
    if (finalProgress) {
        if (finalProgress->kind != "done" || !finalProgress->done || finalProgress->cancelled) {
            err = context + ": final progress event is not a clean done event";
            return false;
        }
    }
    (void)start;
    return true;
}

struct SolveRun {
    bool ok = false;
    Solution sol;
    Plan plan;
    Progress finalProgress{};
    int progressEvents = 0;
    bool hasBld = false;
    BldResult bld;
    std::string err;
};

SolveRun runSession(const Cube& cube, const PlanConfig& cfg, int maxIterations = 200000) {
    SolveRun out;
    SolveSession s;
    std::string startErr;
    s.onProgress = [&](const Progress& p) {
        ++out.progressEvents;
        out.finalProgress = p;
    };
    if (!s.start(cube, cfg, &startErr)) {
        out.err = "start: " + startErr;
        return out;
    }
    SolveStatus st = SolveStatus::Running;
    int guard = 0;
    while (st == SolveStatus::Running && ++guard < maxIterations) st = s.step(2000000);
    if (st != SolveStatus::Done) {
        out.err = "status=" + std::to_string(static_cast<int>(st)) +
                  (s.error().empty() ? "" : (": " + s.error()));
        return out;
    }
    out.plan = s.plan();
    out.sol = s.solution();
    if (const BldResult* b = s.bldResult()) {
        out.hasBld = true;
        out.bld = *b;
    }
    out.ok = true;
    return out;
}

bool fullSolve(const Cube& cube, const PlanConfig& cfg, const std::string& context,
               bool requireBld = false) {
    SolveRun r = runSession(cube, cfg);
    if (!r.ok) {
        check(false, context + ": " + r.err);
        return false;
    }
    std::string err;
    bool ok = verifySolution(cube, r.plan, r.sol, &r.finalProgress, context, err);
    if (ok && !applyMoves(cube, r.sol.moves).isSolved()) {
        err = context + ": solution does not solve the cube";
        ok = false;
    }
    if (ok && r.sol.nodes > 0 && r.finalProgress.nodes < r.sol.nodes) {
        // Non-optimal progress may report the final aggregate node count;
        // optimal always reports at least its solution node count.
        if (cfg.method == Method::Optimal) {
            err = context + ": final progress nodes below solution nodes";
            ok = false;
        }
    }
    if (ok && requireBld) {
        if (!r.hasBld || !r.bld.ok || r.bld.memo.empty() || r.bld.groups.empty() ||
            r.bld.moves.empty() || r.bld.moves != r.sol.moves) {
            err = context + ": BLD result lacks memo/groups or mismatched moves";
            ok = false;
        }
    }
    if (!ok) check(false, err);
    else check(true, context);
    return ok;
}

struct WeightedPreset {
    const char* name;
    PlanConfig cfg;
    int weight;
};

std::vector<WeightedPreset> makeWeightedPresets() {
    std::vector<WeightedPreset> v;
    auto add = [&](const char* name, PlanConfig c, int weight) {
        v.push_back({name, std::move(c), weight});
    };
    // CFOP variants and subsets
    {
        PlanConfig c;
        c.method = Method::CFOP;
        add("CFOP OLL->PLL", c, 30);
        c.ollLooks = 2;
        add("CFOP 2-look LL", c, 10);
        c = PlanConfig{};
        c.method = Method::CFOP;
        c.llPlan = "coll_epll";
        add("CFOP COLL->EPLL", c, 8);
        c.llPlan = "ollcp_epll";
        add("CFOP OLLCP->EPLL", c, 8);
        c.llPlan = "zbls_zbll";
        add("CFOP ZBLS->ZBLL", c, 8);
        c.llPlan = "wv";
        add("CFOP WV->PLL", c, 8);
        c.llPlan = "vhls";
        add("CFOP VHLS->COLL->EPLL", c, 8);
        c.llPlan = "custom";
        c.customChain = "eoll,ocll,cpll,epll";
        add("CFOP custom chain", c, 5);
        c = PlanConfig{};
        c.method = Method::CFOP;
        c.neutrality = Neutrality::Opposite;
        add("CFOP opposite CN", c, 5);
        c.neutrality = Neutrality::Full;
        add("CFOP full CN", c, 8);
    }
    // Roux variants
    {
        PlanConfig c;
        c.method = Method::Roux;
        add("Roux", c, 18);
        c.rouxEolr = true;
        add("Roux EOLR", c, 9);
        c.rouxEolr = false;
        c.rouxRightBlock = true;
        add("Roux right block", c, 7);
        c.rouxRightBlock = false;
        c.neutrality = Neutrality::Opposite;
        add("Roux opposite CN", c, 6);
        c.neutrality = Neutrality::Full;
        add("Roux full CN", c, 8);
    }
    // ZZ and Petrus variants
    {
        PlanConfig c;
        c.method = Method::ZZ;
        add("ZZ EOLine", c, 10);
        c.zzCross = true;
        add("ZZ EOCross", c, 8);
        c.llPlan = "wv";
        add("ZZ EOCross WV", c, 5);
        c = PlanConfig{};
        c.method = Method::ZZ;
        c.llPlan = "coll_epll";
        add("ZZ COLL->EPLL", c, 5);
        c.neutrality = Neutrality::Full;
        add("ZZ full CN COLL", c, 4);
        c = PlanConfig{};
        c.method = Method::Petrus;
        add("Petrus", c, 10);
        c.llPlan = "coll_epll";
        add("Petrus COLL", c, 4);
        c.llPlan = "zbll";
        add("Petrus ZBLL", c, 4);
        c = PlanConfig{};
        c.method = Method::Petrus;
        c.neutrality = Neutrality::Full;
        add("Petrus full CN", c, 4);
    }
    // Blindfolded methods
    {
        PlanConfig c;
        c.method = Method::BLD;
        add("BLD M2/OP", c, 7);
        c.bldM2Edges = false;
        add("BLD Old Pochmann", c, 5);
    }
    return v;
}

void testWeightedFullSolves(int states) {
    const auto presets = makeWeightedPresets();
    int totalWeight = 0;
    for (const auto& p : presets) totalWeight += p.weight;

    std::vector<int> assignment;
    assignment.reserve(states);
    for (int i = 0; i < states; ++i) {
        int r = static_cast<int>(rnd() % static_cast<uint64_t>(totalWeight));
        int chosen = 0;
        for (size_t k = 0; k < presets.size(); ++k) {
            if (r < presets[k].weight) {
                chosen = static_cast<int>(k);
                break;
            }
            r -= presets[k].weight;
        }
        assignment.push_back(chosen);
    }

    std::vector<int> counts(presets.size(), 0);
    std::vector<int> fails(presets.size(), 0);
    for (int i = 0; i < states; ++i) {
        const WeightedPreset& p = presets[static_cast<size_t>(assignment[i])];
        Cube cube = randomCube(14, 24);
        ++counts[static_cast<size_t>(assignment[i])];
        bool ok = fullSolve(cube, p.cfg, std::string("soak ") + p.name + " state " +
                                             std::to_string(i) +
                                             " (" + faceletsToString(toFacelets(cube)) + ")",
                            p.cfg.method == Method::BLD);
        if (!ok) ++fails[static_cast<size_t>(assignment[i])];
    }
    std::printf("Weighted full solves: %d random states\n", states);
    for (size_t k = 0; k < presets.size(); ++k) {
        std::printf("  %-26s %4d/%4d\n", presets[k].name, counts[k] - fails[k], counts[k]);
    }
}

struct StopCase {
    const char* label;
    PlanConfig cfg;
    bool (*goal)(const Cube&);
};

bool goalCross(const Cube& c) { return centersSolved(c) && crossSolved(c); }
bool goalF2L(const Cube& c) { return centersSolved(c) && f2lComplete(c); }
bool goalOLL(const Cube& c) {
    for (int i = 0; i < 4; ++i)
        if (c.eo[i] != 0 || c.co[i] != 0) return false;
    return f2lComplete(c) && centersSolved(c);
}
bool goalF2L3(const Cube& c) {
    if (!(centersSolved(c) && crossSolved(c))) return false;
    for (int slot = 1; slot <= 3; ++slot) {
        int cid = 4 + slot, eid = 8 + slot;
        if (c.cp[cid] != cid || c.co[cid] != 0 || c.ep[eid] != eid || c.eo[eid] != 0) return false;
    }
    return true;
}
bool goalZbls(const Cube& c) {
    return centersSolved(c) && f2lComplete(c) && allEdgesOriented(c);
}
bool goalColl(const Cube& c) {
    return centersSolved(c) && f2lComplete(c) && allCornersSolved(c) && allEdgesOriented(c);
}
bool goalWv(const Cube& c) {
    return centersSolved(c) && f2lComplete(c) && allEdgesOriented(c) && allCornersOriented(c);
}
bool goalFB(const Cube& c) { return centersSolved(c) && fbSolved(c); }
bool goalSB(const Cube& c) { return fbSolved(c) && sbSolved(c); }
bool goalCMLL(const Cube& c) { return blocksSolved(c) && allCornersSolved(c); }
bool goalLseEo(const Cube& c) {
    return lseStageGoal(c, "eo") && fbSolved(c) && sbSolved(c);
}
bool goalLseUlur(const Cube& c) {
    return lseStageGoal(c, "ulur") && fbSolved(c) && sbSolved(c);
}
bool goalSolved(const Cube& c) { return c.isSolved(); }
bool goalEoLine(const Cube& c) { return centersSolved(c) && eoLineSolved(c); }
bool goalEoCross(const Cube& c) { return centersSolved(c) && eoCrossSolved(c); }
bool goalZZF2L(const Cube& c) { return centersSolved(c) && f2lComplete(c) && allEdgesOriented(c); }
bool goalPetrus222(const Cube& c) {
    return centersSolved(c) && c.cp[7] == 7 && c.co[7] == 0 && c.ep[4] == 4 && c.ep[7] == 7 &&
           c.ep[11] == 11 && c.eo[4] == 0 && c.eo[7] == 0 && c.eo[11] == 0;
}
bool goalPetrus223(const Cube& c) {
    return centersSolved(c) && c.cp[6] == 6 && c.co[6] == 0 && c.cp[7] == 7 && c.co[7] == 0;
}

std::vector<StopCase> makeStopCases() {
    std::vector<StopCase> v;
    auto add = [&](const char* label, PlanConfig c, bool (*goal)(const Cube&)) {
        v.push_back({label, std::move(c), goal});
    };
    // CFOP stops
    {
        PlanConfig c;
        c.method = Method::CFOP;
        PlanConfig q = c; q.stopAfter = "cross"; add("cfop/cross", q, goalCross);
        q = c; q.stopAfter = "f2l"; add("cfop/f2l", q, goalF2L);
        q = c; q.stopAfter = "oll"; add("cfop/oll", q, goalOLL);
        q = c; q.stopAfter = "pll"; add("cfop/pll", q, goalSolved);
        q = c; q.llPlan = "zbll"; q.stopAfter = "f2l3"; add("cfop/zbll/f2l3", q, goalF2L3);
        q = c; q.llPlan = "zbll"; q.stopAfter = "zbls"; add("cfop/zbll/zbls", q, goalZbls);
        q = c; q.llPlan = "zbll"; q.stopAfter = "zbll"; add("cfop/zbll/zbll", q, goalSolved);
        q = c; q.llPlan = "coll_epll"; q.stopAfter = "coll"; add("cfop/coll/coll", q, goalColl);
        q = c; q.llPlan = "wv"; q.stopAfter = "wv"; add("cfop/wv/wv", q, goalWv);
    }
    // Roux stops
    {
        PlanConfig c;
        c.method = Method::Roux;
        PlanConfig q = c; q.stopAfter = "fb"; add("roux/fb", q, goalFB);
        q = c; q.stopAfter = "sb"; add("roux/sb", q, goalSB);
        q = c; q.stopAfter = "cmll"; add("roux/cmll", q, goalCMLL);
        q = c; q.stopAfter = "lse_eo"; add("roux/lse_eo", q, goalLseEo);
        q = c; q.stopAfter = "lse_ulur"; add("roux/lse_ulur", q, goalLseUlur);
        q = c; q.stopAfter = "lse"; add("roux/lse", q, goalSolved);
        q = c; q.rouxEolr = true; q.stopAfter = "eolr"; add("roux/eolr/eolr", q, goalLseUlur);
        q = c; q.rouxEolr = true; q.stopAfter = "lse"; add("roux/eolr/lse", q, goalSolved);
    }
    // ZZ stops
    {
        PlanConfig c;
        c.method = Method::ZZ;
        PlanConfig q = c; q.stopAfter = "eoline"; add("zz/eoline", q, goalEoLine);
        q = c; q.stopAfter = "f2l"; add("zz/f2l", q, goalZZF2L);
        q = c; q.zzCross = true; q.stopAfter = "eocross"; add("zz/eocross", q, goalEoCross);
        q = c; q.zzCross = true; q.stopAfter = "f2l"; add("zz/eocross/f2l", q, goalZZF2L);
    }
    // Petrus stops
    {
        PlanConfig c;
        c.method = Method::Petrus;
        PlanConfig q = c; q.stopAfter = "p222"; add("petrus/p222", q, goalPetrus222);
        q = c; q.stopAfter = "p223"; add("petrus/p223", q, goalPetrus223);
        q = c; q.stopAfter = "eo"; add("petrus/eo", q, [](const Cube& x) {
            return centersSolved(x) && allEdgesOriented(x);
        });
        q = c; q.stopAfter = "f2l"; add("petrus/f2l", q, goalZZF2L);
    }
    return v;
}

void testStopAfter(int trialsPerCase) {
    const auto cases = makeStopCases();
    int pass = 0, total = 0;
    for (const StopCase& sc : cases) {
        for (int i = 0; i < trialsPerCase; ++i) {
            Cube cube = randomCube(14, 24);
            ++total;
            SolveRun r = runSession(cube, sc.cfg);
            std::string ctx = std::string("stop ") + sc.label + " #" + std::to_string(i);
            if (!r.ok) {
                check(false, ctx + ": " + r.err);
                continue;
            }
            std::string err;
            if (!verifySolution(cube, r.plan, r.sol, &r.finalProgress, ctx, err)) {
                check(false, err);
                continue;
            }
            Cube res = soakCanonicalWhite(applyMoves(cube, r.sol.moves), sc.cfg);
            if (!sc.goal(res)) {
                check(false, ctx + ": stop goal not met");
                continue;
            }
            check(true, ctx);
            ++pass;
        }
    }
    std::printf("Stop-after cases: %d/%d across %zu stop points\n", pass, total, cases.size());
}

void testSingleStagePreconditions() {
    // Invalid single-stage start preconditions must fail cleanly.
    int checked = 0;
    for (int i = 0; i < 40; ++i) {
        Cube cube = randomCube(14, 24);
        PlanConfig cfg;
        Cube cw = soakCanonicalWhite(cube, cfg);
        cfg.singleStage = "f2l";
        if (!crossSolved(cw)) {
            SolveSession s;
            std::string err;
            check(!s.start(cube, cfg, &err) && !err.empty(), "single f2l precondition");
            ++checked;
        }
        cfg.singleStage = "oll";
        if (!f2lComplete(cw)) {
            SolveSession s;
            std::string err;
            check(!s.start(cube, cfg, &err) && !err.empty(), "single oll precondition");
            ++checked;
        }
        cfg.singleStage = "sb";
        if (!fbSolved(cw)) {
            SolveSession s;
            std::string err;
            check(!s.start(cube, cfg, &err) && !err.empty(), "single sb precondition");
            ++checked;
        }
        cfg.singleStage = "unknown_stage";
        SolveSession s;
        std::string err;
        check(!s.start(cube, cfg, &err) && !err.empty(), "unknown single stage rejected");
        ++checked;
    }
    // A valid single cross solve on a random state must reach the cross goal.
    for (int i = 0; i < 20; ++i) {
        Cube cube = randomCube(14, 24);
        PlanConfig cfg;
        cfg.singleStage = "cross";
        SolveRun r = runSession(cube, cfg);
        if (!r.ok) {
            check(false, "single cross solve: " + r.err);
            continue;
        }
        check(crossSolved(soakCanonicalWhite(applyMoves(cube, r.sol.moves), cfg)) && r.sol.verified,
              "single cross reaches cross goal");
        ++checked;
    }
    std::printf("Single-stage precondition checks: %d\n", checked);
}

void testOptimalModes() {
    struct OptCase {
        const char* label;
        OptimalMode mode;
        Metric metric;
    };
    const OptCase cases[] = {
        {"optimal fast HTM", OptimalMode::Fast, Metric::HTM},
        {"optimal fast QTM", OptimalMode::Fast, Metric::QTM},
        {"optimal proven HTM", OptimalMode::ProvenOptimal, Metric::HTM},
        {"optimal proven QTM", OptimalMode::ProvenOptimal, Metric::QTM},
    };
    int pass = 0, total = 0;
    for (const auto& oc : cases) {
        // Short random states keep proven-optimal search bounded.
        int trials = 10;
        for (int i = 0; i < trials; ++i) {
            Cube cube = randomCube(8, 8);
            PlanConfig cfg;
            cfg.method = Method::Optimal;
            cfg.optimalMode = oc.mode;
            cfg.metric = oc.metric;
            ++total;
            SolveRun r = runSession(cube, cfg);
            std::string ctx = std::string(oc.label) + " state " + std::to_string(i);
            if (!r.ok) {
                check(false, ctx + ": " + r.err);
                continue;
            }
            std::string err;
            bool ok = verifySolution(cube, r.plan, r.sol, &r.finalProgress, ctx, err);
            if (ok && !applyMoves(cube, r.sol.moves).isSolved()) {
                ok = false;
                err = ctx + ": optimal solution does not solve cube";
            }
            if (ok) {
                check(true, ctx);
                ++pass;
            } else {
                check(false, err);
            }
        }
    }
    std::printf("Optimal mode checks: %d/%d\n", pass, total);
}

} // namespace

int main(int argc, char** argv) {
    int states = 2000;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--states") == 0 && i + 1 < argc) {
            states = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--help") == 0) {
            std::printf("usage: soak_tests [--states N]   (default 2000)\n");
            return 0;
        } else {
            std::fprintf(stderr, "soak_tests: unknown argument '%s'\n", argv[i]);
            return 2;
        }
    }
    if (states < 1) {
        std::fprintf(stderr, "soak_tests: --states must be >= 1\n");
        return 2;
    }

    testWeightedFullSolves(states);
    testStopAfter(8);
    testSingleStagePreconditions();
    testOptimalModes();

    std::printf("Soak checks: %d failed out of %d\n", gFailures, gChecks);
    return gFailures == 0 ? 0 : 1;
}
