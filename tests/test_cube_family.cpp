// Cube-family solver and generic-session tests: 2x2 methods and metrics,
// arbitrary NxN reduction/Yau/beginner, stage goals, single-stage
// preconditions/merging, stop-after prefixes, parity handling, options, JSON
// and cancellation/limits.
#include "cube/cube2_solver.hpp"
#include "cube/nxn.hpp"
#include "cube/nxn_model.hpp"
#include "cube/nxn_solver.hpp"
#include "cube/puzzle.hpp"

#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

using namespace cube;

namespace {

using std::string;

int gFails = 0;
void check(bool cond, const std::string& msg) {
    if (!cond) {
        ++gFails;
        std::printf("  FAIL: %s\n", msg.c_str());
    }
}

std::string joinStrings(const std::vector<std::string>& v, const std::string& sep) {
    std::string out;
    for (size_t i = 0; i < v.size(); ++i) {
        if (i) out += sep;
        out += v[i];
    }
    return out;
}

struct RunOutcome {
    bool factoryOk = false;
    bool startOk = false;
    SolveStatus finalStatus = SolveStatus::Error;
    std::string factoryErr;
    std::string startErr;
    PuzzlePlanInfo plan;
    PuzzleSolveResult result;
    std::vector<Progress> events;
};

RunOutcome runOutcome(const PuzzleResolution& res, const std::string& canonical,
                      const PuzzleRunConfig& cfg) {
    RunOutcome out;
    std::string err;
    auto session = createPuzzleSession(res, &err);
    if (!session) {
        out.factoryErr = err;
        return out;
    }
    out.factoryOk = true;
    session->onProgress = [&](const Progress& p) { out.events.push_back(p); };
    if (!session->start(canonical, cfg, &err)) {
        out.startErr = err;
        return out;
    }
    out.startOk = true;
    SolveStatus st = SolveStatus::Running;
    int guard = 0;
    while (st == SolveStatus::Running && ++guard < 1000) st = session->step(2000000);
    out.finalStatus = st;
    out.plan = session->plan();
    out.result = session->result();
    return out;
}

PuzzleResolution resolveOr(const char* name, uint64_t size, const std::string& label) {
    PuzzleResolution r;
    std::string err;
    check(resolvePuzzle(name, size, r, &err), "resolve " + label + ": " + err);
    return r;
}

std::string canonicalFromInput(const PuzzleResolution& res, const std::string& input,
                               const std::string& label) {
    std::string canonical, err;
    bool wasCanonical = false;
    check(parsePuzzleInput(res, input, true, canonical, &err, &wasCanonical),
          "parse input " + label + ": " + err);
    return canonical;
}

nxn::State decodeState(const std::string& canonical, int N, const std::string& label) {
    nxn::State state;
    std::string err;
    check(nxn::parseState(canonical, N, state, &err), "decode state " + label + ": " + err);
    check(nxn::isValidState(state, &err), "valid state " + label + ": " + err);
    return state;
}

bool applyMoveStrings(const nxn::State& start, const std::vector<std::string>& tokens,
                      nxn::State& out, std::vector<nxn::Move>* allMoves, int* htm, int* qtm,
                      std::string& err) {
    out = start;
    if (htm) *htm = 0;
    if (qtm) *qtm = 0;
    for (const std::string& token : tokens) {
        std::vector<nxn::Move> moves;
        if (!nxn::parseMoves(token, start.N, moves, &err)) {
            err = "move token '" + token + "': " + err;
            return false;
        }
        for (const nxn::Move& mv : moves) {
            nxn::applyMoveInPlace(out, mv);
            if (allMoves) allMoves->push_back(mv);
            if (htm) *htm += 1;
            if (qtm) *qtm += (mv.power == 2 ? 2 : 1);
        }
    }
    return true;
}

bool stageGoal2(const nxn::State& state, const std::string& method, const std::string& stageId,
                std::string* err) {
    if (method == "lbl") {
        if (stageId == "oll") return nxn::cube2StageGoal(state, "lbl_oll", err);
        if (stageId == "pll") return nxn::cube2StageGoal(state, "pll", err);
    }
    return nxn::cube2StageGoal(state, stageId, err);
}

bool stageGoalFor(const PuzzleResolution& res, const nxn::State& state,
                  const std::string& method, const std::string& stageId, std::string* err) {
    if (res.descriptor && res.descriptor->id == "2x2") return stageGoal2(state, method, stageId, err);
    if (state.N == 2) {
        if (stageId == "centers" || stageId == "edge_pairing" || stageId == "first_centers" ||
            stageId == "cross_edges" || stageId == "remaining_centers")
            return true;
        if (stageId == "reduce_to_3x3" || stageId == "three_by_three") {
            if (!state.isFaceUniform()) {
                if (err) *err = "2x2 is not solved up to rotation";
                return false;
            }
            return true;
        }
        if (err) *err = "unknown 2x2 descriptor stage '" + stageId + "'";
        return false;
    }
    return nxn::cubeNStageGoal(state, method, stageId, err);
}

std::string previousStage2(const std::string& method, const std::string& stage) {
    if (method == "ortega") {
        if (stage == "oll") return "face";
        if (stage == "pbl") return "oll";
    } else if (method == "lbl") {
        if (stage == "oll") return "first_layer";
        if (stage == "pll") return "lbl_oll";
    }
    return {};
}

std::string previousStageN(const std::string& method, const std::string& stage) {
    if (method == "reduction" || method == "beginner") {
        if (stage == "edge_pairing") return "centers";
        if (stage == "reduce_to_3x3" || stage == "three_by_three") return "edge_pairing";
    } else if (method == "yau") {
        if (stage == "cross_edges") return "first_centers";
        if (stage == "remaining_centers") return "cross_edges";
        if (stage == "edge_pairing") return "remaining_centers";
        if (stage == "three_by_three") return "edge_pairing";
    }
    return {};
}

bool previousGoalHolds(const PuzzleResolution& res, const nxn::State& state,
                       const std::string& method, const std::string& targetStage,
                       std::string* err) {
    if (res.descriptor && res.descriptor->id == "2x2") {
        std::string prev = previousStage2(method, targetStage);
        if (prev.empty()) return true;
        return nxn::cube2StageGoal(state, prev, err);
    }
    if (state.N == 2) return true;
    std::string prev = previousStageN(method, targetStage);
    if (prev.empty()) return true;
    return stageGoalFor(res, state, method, prev, err);
}

void verifyOutcome(const RunOutcome& o, const PuzzleResolution& res,
                   const PuzzleRunConfig& cfg, const std::string& canonical,
                   const std::string& label) {
    check(o.factoryOk, label + ": session factory: " + o.factoryErr);
    check(o.startOk, label + ": start: " + o.startErr);
    if (!o.startOk) return;
    check(o.finalStatus == SolveStatus::Done, label + ": final status Done");
    const PuzzleSolveResult& r = o.result;
    const int N = static_cast<int>(res.size);
    const PuzzleDescriptor& pd = *res.descriptor;
    const PuzzleMethodDescriptor* md =
        cfg.method.empty() ? (pd.methods.empty() ? nullptr : &pd.methods.front())
                           : findMethodDescriptor(pd, cfg.method);
    check(md != nullptr, label + ": method descriptor");
    const std::string methodId = md ? md->id : cfg.method;
    check(r.ok && r.verified, label + ": result ok and verified");
    check(r.error.empty(), label + ": successful result has no error");
    check(r.method == methodId, label + ": result method id");
    check(r.inputState == canonical, label + ": inputState matches canonical");
    check(!o.events.empty(), label + ": progress events emitted");

    check(o.plan.singleStage == !cfg.singleStage.empty(),
          label + ": plan singleStage flag");
    check(r.plan.size() == o.plan.stages.size(), label + ": result plan length");
    check(r.stages.size() == o.plan.stages.size(),
          label + ": result stage count matches plan");
    for (size_t i = 0; i < o.plan.stages.size(); ++i) {
        check(r.plan[i] == o.plan.stages[i].id, label + ": plan id " + std::to_string(i));
        if (i < r.stages.size()) {
            check(r.stages[i].id == o.plan.stages[i].id,
                  label + ": stage id " + std::to_string(i));
            check(r.stages[i].name == o.plan.stages[i].name,
                  label + ": stage name " + std::to_string(i));
            check(!r.stages[i].name.empty(), label + ": stage name non-empty");
        }
    }

    nxn::State start = decodeState(canonical, N, label);
    nxn::State cur = start;
    std::vector<std::string> flatStrings;
    std::vector<nxn::Move> flatMoves;
    int totalHtm = 0, totalQtm = 0;
    for (const PuzzleStageResult& st : r.stages) {
        check(st.alg == joinStrings(st.moves, " "), label + ": stage alg joins moves");
        nxn::State before = cur;
        int sHtm = 0, sQtm = 0;
        std::string applyErr;
        check(applyMoveStrings(before, st.moves, cur, nullptr, &sHtm, &sQtm, applyErr),
              label + ": parse stage moves for " + st.id + ": " + applyErr);
        // Replay through the flat move vector too.
        for (const std::string& token : st.moves) {
            std::vector<nxn::Move> one;
            std::string perr;
            check(nxn::parseMoves(token, N, one, &perr),
                  label + ": parse token " + token + ": " + perr);
            for (const nxn::Move& mv : one) flatMoves.push_back(mv);
            flatStrings.push_back(token);
        }
        check(st.htm == static_cast<int>(st.moves.size()) && st.htm == sHtm,
              label + ": stage htm for " + st.id);
        check(st.qtm == sQtm, label + ": stage qtm for " + st.id);
        check(st.nodes == st.moves.size(), label + ": stage nodes for " + st.id);
        check(st.elapsedMs >= 0.0, label + ": stage elapsed non-negative");
        totalHtm += st.htm;
        totalQtm += st.qtm;
        std::string gerr;
        check(stageGoalFor(res, cur, methodId, st.id, &gerr),
              label + ": stage goal '" + st.id + "' held after its moves: " + gerr);
    }
    check(flatStrings == r.moves, label + ": stage moves concatenate to result.moves");
    check(r.solution == joinStrings(r.moves, " "), label + ": solution equals formatted moves");
    std::vector<nxn::Move> solutionMoves;
    std::string serr;
    check(nxn::parseMoves(r.solution, N, solutionMoves, &serr),
          label + ": solution parses: " + serr);
    check(solutionMoves == flatMoves, label + ": parsed solution matches stage moves");
    check(r.htm == totalHtm, label + ": total htm");
    check(r.qtm == totalQtm, label + ": total qtm");
    check(r.nodes == flatMoves.size() + r.stages.size(), label + ": total nodes");
    check(r.solutionsFound == 1, label + ": solutionsFound");
    check(r.elapsedMs >= 0.0, label + ": elapsedMs non-negative");
    check(r.solved == cur.isSolvedForSize(), label + ": solved flag matches final state");
    const bool expectedComplete = !o.plan.truncated && !o.plan.singleStage;
    check(r.complete == expectedComplete, label + ": complete flag");
    if (expectedComplete) check(r.solved, label + ": complete solve is solved");

    if (!o.events.empty()) {
        const Progress& last = o.events.back();
        check(last.kind == "done" && last.done && !last.cancelled,
              label + ": final progress is done");
        check(last.stageCount == static_cast<int>(r.stages.size()),
              label + ": final progress stageCount");
        check(last.stageIndex == static_cast<int>(r.stages.size()),
              label + ": final progress stageIndex");
        check(last.solutions == 1, label + ": final progress solutions");
    }
}

void testStagesForMethod(const PuzzleResolution& res, const std::string& method,
                         const std::string& canonical,
                         const std::vector<std::string>& stageIds,
                         const std::string& label);

void testCube2Methods() {
    PuzzleResolution res = resolveOr("2x2", 0, "2x2");
    struct MethodCase {
        const char* id;
        std::vector<std::string> stages;
    };
    const std::vector<MethodCase> methods = {
        {"optimal", {"optimal"}},
        {"ortega", {"face", "oll", "pbl"}},
        {"lbl", {"first_layer", "oll", "pll"}},
    };
    const std::string solvedCanonical = nxn::stateToString(nxn::State::solved(2));
    for (const auto& mc : methods) {
        const bool isOptimal = std::strcmp(mc.id, "optimal") == 0;
        const std::vector<const char*> metrics = isOptimal
                                                    ? std::vector<const char*>{"htm", "qtm"}
                                                    : std::vector<const char*>{""};
        for (const char* metric : metrics) {
            for (int trial = 0; trial < 14; ++trial) {
                std::string scramble = nxn::randomScramble(
                    2, 7 + (trial % 8),
                    0x1234567ULL + static_cast<uint64_t>(trial) * 97ULL +
                        static_cast<uint64_t>(std::strlen(mc.id)) * 1009ULL +
                        (std::strcmp(metric, "qtm") == 0 ? 50000ULL : 0ULL));
                std::string canonical =
                    canonicalFromInput(res, scramble, std::string(mc.id) + "/" + metric);
                PuzzleRunConfig cfg;
                cfg.method = mc.id;
                if (*metric) cfg.options["metric"] = metric;
                RunOutcome o = runOutcome(res, canonical, cfg);
                std::string label = std::string("2x2 ") + mc.id + "/" +
                                    (*metric ? metric : "default") + " #" +
                                    std::to_string(trial) + " (" + scramble + ")";
                verifyOutcome(o, res, cfg, canonical, label);
                if (o.result.ok) {
                    if (isOptimal) {
                        if (std::strcmp(metric, "htm") == 0)
                            check(o.result.htm <= 11, label + ": 2x2 HTM optimal <= 11");
                        else
                            check(o.result.qtm <= 14, label + ": 2x2 QTM optimal <= 14");
                    }
                    check(o.result.stages.size() == mc.stages.size(), label + ": stage count");
                    for (size_t i = 0; i < mc.stages.size() && i < o.result.stages.size(); ++i)
                        check(o.result.stages[i].id == mc.stages[i], label + ": stage id");
                }
            }
        }
        // Determinism: same state, same result.
        std::string canonical = canonicalFromInput(res, "R U F' R2 U'", "2x2 deterministic");
        PuzzleRunConfig cfg;
        cfg.method = mc.id;
        RunOutcome a = runOutcome(res, canonical, cfg);
        RunOutcome b = runOutcome(res, canonical, cfg);
        verifyOutcome(a, res, cfg, canonical, std::string("2x2 det a ") + mc.id);
        verifyOutcome(b, res, cfg, canonical, std::string("2x2 det b ") + mc.id);
        check(a.result.moves == b.result.moves && a.result.htm == b.result.htm,
              std::string("2x2 determinism ") + mc.id);

        // Solved input returns no moves and every stage goal holds immediately.
        cfg.options.clear();
        RunOutcome solvedRun = runOutcome(res, solvedCanonical, cfg);
        verifyOutcome(solvedRun, res, cfg, solvedCanonical,
                      std::string("2x2 solved ") + mc.id);
        check(solvedRun.result.moves.empty(), std::string("2x2 solved zero moves ") + mc.id);
        check(solvedRun.result.htm == 0 && solvedRun.result.qtm == 0,
              std::string("2x2 solved zero metrics ") + mc.id);

        // A U turn is a legal 2x2 state that is not solved up to whole-cube rotation.
        std::string uCanonical = canonicalFromInput(res, "U", "2x2 U");
        RunOutcome uRun = runOutcome(res, uCanonical, cfg);
        verifyOutcome(uRun, res, cfg, uCanonical, std::string("2x2 U ") + mc.id);
        check(!decodeState(uCanonical, 2, "2x2 U").isFaceUniform(),
              "2x2 U state is not solved");
    }

    // Optimal metric counts on known simple states.
    {
        std::string u2 = canonicalFromInput(res, "U2", "2x2 U2");
        PuzzleRunConfig htm;
        htm.method = "optimal";
        htm.options["metric"] = "htm";
        RunOutcome h = runOutcome(res, u2, htm);
        verifyOutcome(h, res, htm, u2, "2x2 optimal U2 HTM");
        check(h.result.htm == 1 && h.result.qtm == 2 && h.result.moves.size() == 1,
              "U2 HTM solution is one half turn");
        PuzzleRunConfig qtm = htm;
        qtm.options["metric"] = "qtm";
        RunOutcome qr = runOutcome(res, u2, qtm);
        verifyOutcome(qr, res, qtm, u2, "2x2 optimal U2 QTM");
        check(qr.result.qtm == 2, "U2 QTM distance two");
    }
    {
        std::string state = canonicalFromInput(res, "R2 U2", "2x2 R2 U2");
        PuzzleRunConfig cfg;
        cfg.method = "optimal";
        cfg.options["metric"] = "htm";
        RunOutcome h = runOutcome(res, state, cfg);
        verifyOutcome(h, res, cfg, state, "2x2 optimal R2 U2 HTM");
        check(h.result.htm == 2, "R2 U2 HTM distance two");
        cfg.options["metric"] = "qtm";
        RunOutcome q = runOutcome(res, state, cfg);
        verifyOutcome(q, res, cfg, state, "2x2 optimal R2 U2 QTM");
        check(q.result.qtm == 4, "R2 U2 QTM distance four");
    }

    // Stage plans: structure, stop-after and single-stage semantics.
    testStagesForMethod(res, "optimal", canonicalFromInput(res, "R U R' F2", "2x2 base"),
                        {"optimal"}, "2x2 optimal");
    testStagesForMethod(res, "ortega", canonicalFromInput(res, "R U R' U' F2", "2x2 base"),
                        {"face", "oll", "pbl"}, "2x2 ortega");
    testStagesForMethod(res, "lbl", canonicalFromInput(res, "R U2 F' U R2", "2x2 base"),
                        {"first_layer", "oll", "pll"}, "2x2 lbl");
}

void testStagesForMethod(const PuzzleResolution& res, const std::string& method,
                         const std::string& canonical,
                         const std::vector<std::string>& stageIds,
                         const std::string& label) {
    const int N = static_cast<int>(res.size);
    PuzzleRunConfig fullCfg;
    fullCfg.method = method;
    RunOutcome full = runOutcome(res, canonical, fullCfg);
    verifyOutcome(full, res, fullCfg, canonical, label + " full");
    if (full.finalStatus != SolveStatus::Done) return;

    PuzzlePlanInfo plan;
    std::string err;
    check(buildPuzzlePlan(res, fullCfg, plan, &err), label + ": full plan builds");
    check(plan.stages.size() == stageIds.size(), label + ": full plan stage count");
    check(!plan.singleStage && !plan.truncated && plan.requestedStop.empty(),
          label + ": full plan flags");
    check(plan.stopChoices.size() == stageIds.size(), label + ": stop choices cover stages");
    for (size_t i = 0; i < stageIds.size(); ++i) {
        check(i < plan.stages.size() && plan.stages[i].id == stageIds[i],
              label + ": full plan stage id " + stageIds[i]);
        check(i < plan.stopChoices.size() && plan.stopChoices[i].id == stageIds[i],
              label + ": stop choice id " + stageIds[i]);
    }

    nxn::State original = decodeState(canonical, N, label);
    std::vector<nxn::State> prefixes;
    prefixes.push_back(original);
    nxn::State cur = original;
    for (const PuzzleStageResult& st : full.result.stages) {
        nxn::State next;
        std::string aerr;
        check(applyMoveStrings(cur, st.moves, next, nullptr, nullptr, nullptr, aerr),
              label + ": apply full stage moves: " + aerr);
        cur = next;
        prefixes.push_back(cur);
    }
    check(prefixes.size() == stageIds.size() + 1, label + ": prefix state count");

    for (size_t k = 0; k < stageIds.size(); ++k) {
        const std::string& target = stageIds[k];
        // --stop-after target on the original state.
        PuzzleRunConfig stopCfg;
        stopCfg.method = method;
        stopCfg.stopAfter = target;
        RunOutcome stop = runOutcome(res, canonical, stopCfg);
        verifyOutcome(stop, res, stopCfg, canonical, label + " stopAfter " + target);
        const bool expectTruncated = k + 1 < stageIds.size();
        check(stop.plan.stages.size() == k + 1, label + " stopAfter plan size " + target);
        check(stop.plan.truncated == expectTruncated,
              label + " stopAfter truncated " + target);
        check(stop.plan.requestedStop == target, label + " stopAfter requestedStop " + target);
        check(stop.result.stages.size() == k + 1,
              label + " stopAfter result stage count " + target);
        if (expectTruncated) {
            check(!stop.result.complete, label + " stopAfter prefix complete=false " + target);
        } else {
            check(stop.result.complete, label + " stopAfter final complete=true " + target);
            check(stop.result.solved, label + " stopAfter final solved " + target);
        }
        PuzzlePlanInfo stopPlan;
        string perr;
        check(buildPuzzlePlan(res, stopCfg, stopPlan, &perr),
              label + " stopAfter plan builds: " + perr);
        check(stopPlan.stages.size() == k + 1 && stopPlan.truncated == expectTruncated &&
                  stopPlan.requestedStop == target && !stopPlan.singleStage &&
                  stopPlan.stopChoices.size() == stageIds.size(),
              label + " stopAfter plan flags " + target);

        // --single-stage target plan.
        PuzzleRunConfig singleCfg;
        singleCfg.method = method;
        singleCfg.singleStage = target;
        PuzzlePlanInfo singlePlan;
        string sperr;
        check(buildPuzzlePlan(res, singleCfg, singlePlan, &sperr),
              label + " single plan builds " + target + ": " + sperr);
        check(singlePlan.singleStage && !singlePlan.truncated &&
                  singlePlan.requestedStop.empty() && singlePlan.stages.size() == 1 &&
                  singlePlan.stages[0].id == target,
              label + " single plan flags " + target);

        // Single-stage on a state satisfying the preceding goal (prefixes[k]).
        std::string prefixCanonical = nxn::stateToString(prefixes[k]);
        RunOutcome single = runOutcome(res, prefixCanonical, singleCfg);
        verifyOutcome(single, res, singleCfg, prefixCanonical,
                      label + " single " + target);
        PuzzleRunConfig prefixStopCfg;
        prefixStopCfg.method = method;
        prefixStopCfg.stopAfter = target;
        RunOutcome prefixStop = runOutcome(res, prefixCanonical, prefixStopCfg);
        verifyOutcome(prefixStop, res, prefixStopCfg, prefixCanonical,
                      label + " prefix stopAfter " + target);
        if (single.result.ok && prefixStop.result.ok) {
            check(single.result.moves == prefixStop.result.moves,
                  label + " single moves equal stopAfter prefix moves for " + target);
            check(single.result.htm == prefixStop.result.htm &&
                      single.result.qtm == prefixStop.result.qtm,
                  label + " single metrics equal stopAfter prefix for " + target);
            std::vector<std::string> merged;
            for (const auto& st : prefixStop.result.stages)
                merged.insert(merged.end(), st.moves.begin(), st.moves.end());
            check(single.result.stages.size() == 1 &&
                      single.result.stages[0].moves == merged,
                  label + " single merged stage covers prefix stages for " + target);
            check(!single.result.complete, label + " single complete=false " + target);
            if (k + 1 == stageIds.size())
                check(single.result.solved, label + " single final solved " + target);
        }

        // Precondition failure when the preceding stage goal is not yet met.
        const bool nxnSize2 = res.descriptor && res.descriptor->id == "nxn" && res.size == 2;
        if (k > 0 && !nxnSize2) {
            std::string failCanonical = canonical;
            nxn::State failState = original;
            bool found = false;
            std::string gerr;
            if (!previousGoalHolds(res, original, method, target, &gerr)) {
                found = true;
            } else {
                for (int s = 0; s < 80 && !found; ++s) {
                    std::string scramble = nxn::randomScramble(
                        2, 8 + (s % 5), 0x9000ULL + static_cast<uint64_t>(s) * 131ULL);
                    if (N != 2) {
                        scramble = nxn::randomScramble(
                            N, 10 + (s % 7),
                            0x9000ULL + static_cast<uint64_t>(s) * 131ULL +
                                static_cast<uint64_t>(k) * 17ULL);
                    }
                    std::string c = canonicalFromInput(res, scramble,
                                                       label + " precondition probe");
                    nxn::State st = decodeState(c, N, label + " precondition probe");
                    std::string perr;
                    if (!previousGoalHolds(res, st, method, target, &perr)) {
                        found = true;
                        failCanonical = c;
                        failState = st;
                    }
                }
            }
            (void)failState;
            check(found, label + " found precondition-failing state for " + target);
            if (found) {
                RunOutcome failed = runOutcome(res, failCanonical, singleCfg);
                check(!failed.startOk,
                      label + " single precondition failure start " + target);
                check(failed.startErr.find("precondition failed") != std::string::npos,
                      label + " single precondition error text " + target + ": " +
                          failed.startErr);
            }
        }
    }

    // Invalid stage names and conflicting flags.
    PuzzleRunConfig cfg;
    cfg.method = method;
    cfg.singleStage = stageIds.front();
    cfg.stopAfter = stageIds.back();
    PuzzlePlanInfo bad;
    string stageErr;
    check(!buildPuzzlePlan(res, cfg, bad, &stageErr) && !stageErr.empty(),
          label + ": single+stop conflict rejected");
    cfg = PuzzleRunConfig{};
    cfg.method = method;
    cfg.stopAfter = "not_a_stage";
    check(!buildPuzzlePlan(res, cfg, bad, &stageErr) &&
              stageErr.find("unknown") != std::string::npos,
          label + ": unknown stop stage rejected");
    cfg.stopAfter.clear();
    cfg.singleStage = "not_a_stage";
    check(!buildPuzzlePlan(res, cfg, bad, &stageErr) &&
              stageErr.find("unknown") != std::string::npos,
          label + ": unknown single stage rejected");
    cfg.singleStage.clear();
    cfg.method = "cfop";
    check(!buildPuzzlePlan(res, cfg, bad, &stageErr) &&
              stageErr.find("unknown method") != std::string::npos,
          label + ": 3x3 method rejected");
}

void testNxnSolversAndN2() {
    struct SolveCase {
        const char* puzzle;
        uint64_t sizeArg;
        uint64_t size;
        const char* method;
        const char* scramble;
        std::vector<std::pair<std::string, std::string>> options;
        std::vector<std::string> stages;
    };
    const std::vector<SolveCase> cases = {
        {"4x4", 0, 4, "reduction", "R U 2R F2 Rw D Lw'", {}, {"centers", "edge_pairing", "three_by_three"}},
        {"4x4", 0, 4, "yau", "R U 2R F2 Rw D Lw'", {}, {"first_centers", "cross_edges", "remaining_centers", "edge_pairing", "three_by_three"}},
        {"4x4", 0, 4, "reduction", "R U F2", {{"metric", "qtm"}, {"optimalMode", "fast"}}, {"centers", "edge_pairing", "three_by_three"}},
        {"4x4", 0, 4, "reduction", "", {{"metric", "qtm"}, {"optimalMode", "optimal"}}, {"centers", "edge_pairing", "three_by_three"}},
        {"4x4", 0, 4, "reduction", "R U 2R F2", {{"parity", "true"}}, {"centers", "edge_pairing", "three_by_three"}},
        {"4x4", 0, 4, "yau", "R U 2R F2", {}, {"first_centers", "cross_edges", "remaining_centers", "edge_pairing", "three_by_three"}},
        {"nxn", 3, 3, "reduction", "R U R' U' F2 L D B' R2 U2", {}, {"centers", "edge_pairing", "reduce_to_3x3"}},
        {"nxn", 3, 3, "yau", "R U R' U' F2 L D B' R2 U2", {}, {"first_centers", "cross_edges", "remaining_centers", "edge_pairing", "three_by_three"}},
        {"nxn", 3, 3, "beginner", "R U R' U' F2 L D B' R2 U2", {}, {"centers", "edge_pairing", "three_by_three"}},
        {"nxn", 4, 4, "reduction", "R U 2R F2 Rw D", {}, {"centers", "edge_pairing", "reduce_to_3x3"}},
        {"nxn", 4, 4, "yau", "R U 2R F2 Rw D", {}, {"first_centers", "cross_edges", "remaining_centers", "edge_pairing", "three_by_three"}},
        {"nxn", 4, 4, "beginner", "R U 2R F2 Rw D", {}, {"centers", "edge_pairing", "three_by_three"}},
        {"nxn", 5, 5, "reduction", "R U 2R F2 3Rw L", {}, {"centers", "edge_pairing", "reduce_to_3x3"}},
        {"nxn", 5, 5, "yau", "R U 2R F2 3Rw L", {}, {"first_centers", "cross_edges", "remaining_centers", "edge_pairing", "three_by_three"}},
        {"nxn", 5, 5, "beginner", "R U 2R F2 3Rw L", {}, {"centers", "edge_pairing", "three_by_three"}},
        {"nxn", 6, 6, "reduction", "R U 2R F2 3Rw L", {}, {"centers", "edge_pairing", "reduce_to_3x3"}},
        {"nxn", 7, 7, "yau", "R U 2R F2 3Rw L", {}, {"first_centers", "cross_edges", "remaining_centers", "edge_pairing", "three_by_three"}},
        {"nxn", 10, 10, "reduction", "R U 2R F2 3Rw L", {}, {"centers", "edge_pairing", "reduce_to_3x3"}},
        {"nxn", 2, 2, "reduction", "R U R' F2", {}, {"centers", "edge_pairing", "reduce_to_3x3"}},
        {"nxn", 2, 2, "yau", "R U R' F2", {}, {"first_centers", "cross_edges", "remaining_centers", "edge_pairing", "three_by_three"}},
        {"nxn", 2, 2, "beginner", "R U R' F2", {}, {"centers", "edge_pairing", "three_by_three"}},
    };
    for (const SolveCase& sc : cases) {
        PuzzleResolution res = resolveOr(sc.puzzle, sc.sizeArg,
                                         std::string(sc.puzzle) + "/" + sc.method);
        std::string canonical = canonicalFromInput(res, sc.scramble,
                                                   std::string(sc.puzzle) + " " + sc.method);
        PuzzleRunConfig cfg;
        cfg.method = sc.method;
        for (const auto& kv : sc.options) cfg.options[kv.first] = kv.second;
        RunOutcome o = runOutcome(res, canonical, cfg);
        std::string label = std::string(sc.puzzle) + " size " + std::to_string(sc.size) + " " +
                            sc.method + " (" + sc.scramble + ")";
        verifyOutcome(o, res, cfg, canonical, label);
        if (o.result.ok) {
            check(o.result.stages.size() == sc.stages.size(), label + ": stage count");
            for (size_t i = 0; i < sc.stages.size() && i < o.result.stages.size(); ++i)
                check(o.result.stages[i].id == sc.stages[i], label + ": stage id " + sc.stages[i]);
            check(o.result.plan == sc.stages, label + ": result plan ids");
            check(o.result.complete && o.result.solved, label + ": full solve complete");
            if (sc.size >= 3) check(decodeState(canonical, static_cast<int>(sc.size), label).N == static_cast<int>(sc.size), "decoded N");
            if (sc.size == 2) {
                for (size_t i = 0; i + 1 < o.result.stages.size(); ++i)
                    check(o.result.stages[i].moves.empty(),
                          label + ": 2x2 prefinal stage empty");
                check(!o.result.stages.back().moves.empty(),
                      label + ": 2x2 final stage has moves");
            }
        }
    }

    // N=2 via the nxn descriptor: single-stage and stop-after semantics.
    {
        PuzzleResolution res2 = resolveOr("nxn", 2, "nxn size2");
        std::string canonical = canonicalFromInput(res2, "R U R' F2", "nxn size2 base");
        struct N2Case {
            const char* method;
            const char* prefinal;
            const char* finalStage;
        };
        const N2Case n2cases[] = {
            {"reduction", "centers", "reduce_to_3x3"},
            {"yau", "first_centers", "three_by_three"},
            {"beginner", "centers", "three_by_three"},
        };
        for (const auto& nc : n2cases) {
            std::string label = std::string("nxn size2 ") + nc.method;
            // stop-after prefinal
            PuzzleRunConfig stopCfg;
            stopCfg.method = nc.method;
            stopCfg.stopAfter = nc.prefinal;
            RunOutcome stop = runOutcome(res2, canonical, stopCfg);
            verifyOutcome(stop, res2, stopCfg, canonical, label + " stop prefinal");
            check(stop.result.complete == false, label + " stop prefinal complete=false");
            check(!stop.result.solved, label + " stop prefinal unsolved");
            check(stop.plan.truncated, label + " stop prefinal truncated");
            check(stop.result.stages.size() == 1 && stop.result.stages[0].moves.empty(),
                  label + " stop prefinal empty stage");
            // stop-after final
            PuzzleRunConfig stopFinal = stopCfg;
            stopFinal.stopAfter = nc.finalStage;
            RunOutcome stopF = runOutcome(res2, canonical, stopFinal);
            verifyOutcome(stopF, res2, stopFinal, canonical, label + " stop final");
            check(!stopF.plan.truncated && stopF.result.complete && stopF.result.solved,
                  label + " stop final complete solved");
            // single-stage prefinal (vacuously satisfied goals, no moves, not complete)
            PuzzleRunConfig singlePre;
            singlePre.method = nc.method;
            singlePre.singleStage = nc.prefinal;
            RunOutcome sp = runOutcome(res2, canonical, singlePre);
            verifyOutcome(sp, res2, singlePre, canonical, label + " single prefinal");
            check(sp.plan.singleStage && sp.result.complete == false, label + " single prefinal flags");
            check(!sp.result.solved && sp.result.stages.size() == 1 &&
                      sp.result.stages[0].moves.empty(),
                  label + " single prefinal empty unsolved");
            // single-stage final solves the 2x2 up to rotation.
            PuzzleRunConfig singleFin;
            singleFin.method = nc.method;
            singleFin.singleStage = nc.finalStage;
            RunOutcome sf = runOutcome(res2, canonical, singleFin);
            verifyOutcome(sf, res2, singleFin, canonical, label + " single final");
            check(sf.result.complete == false && sf.result.solved,
                  label + " single final solved not complete");
            check(sf.result.stages.size() == 1 && !sf.result.stages[0].moves.empty(),
                  label + " single final non-empty merged stage");
        }
    }

    // Multi-size stage/single-stage/stop-after checks for NxN and 4x4.
    {
        PuzzleResolution r4 = resolveOr("4x4", 0, "4x4 stages");
        std::string c4 = canonicalFromInput(r4, "R U 2R F2 Rw D", "4x4 base");
        testStagesForMethod(r4, "reduction", c4,
                            {"centers", "edge_pairing", "three_by_three"}, "4x4 reduction");
        testStagesForMethod(r4, "yau", c4,
                            {"first_centers", "cross_edges", "remaining_centers",
                             "edge_pairing", "three_by_three"},
                            "4x4 yau");
        PuzzleResolution rn4 = resolveOr("nxn", 4, "nxn4 stages");
        std::string cn4 = canonicalFromInput(rn4, "R U 2R F2 Rw D", "nxn4 base");
        testStagesForMethod(rn4, "reduction", cn4,
                            {"centers", "edge_pairing", "reduce_to_3x3"}, "nxn4 reduction");
        testStagesForMethod(rn4, "beginner", cn4,
                            {"centers", "edge_pairing", "three_by_three"}, "nxn4 beginner");
        PuzzleResolution rn5 = resolveOr("nxn", 5, "nxn5 stages");
        std::string cn5 = canonicalFromInput(rn5, "R U 2R F2 3Rw L", "nxn5 base");
        testStagesForMethod(rn5, "reduction", cn5,
                            {"centers", "edge_pairing", "reduce_to_3x3"}, "nxn5 reduction");
        testStagesForMethod(rn5, "yau", cn5,
                            {"first_centers", "cross_edges", "remaining_centers",
                             "edge_pairing", "three_by_three"},
                            "nxn5 yau");
    }
}

void testCubeFamilyParity() {
    struct ParityCase {
        const char* puzzle;
        uint64_t sizeArg;
        const char* method;
    };
    const ParityCase cases[] = {
        {"4x4", 0, "reduction"},
        {"4x4", 0, "yau"},
        {"nxn", 5, "reduction"},
        {"nxn", 5, "yau"},
        {"nxn", 4, "reduction"},
    };
    for (const auto& pc : cases) {
        PuzzleResolution res = resolveOr(pc.puzzle, pc.sizeArg,
                                         std::string(pc.puzzle) + "/" + pc.method);
        std::string label = std::string(pc.puzzle) + " " + pc.method;
        // Odd wing permutation rejected when parity handling is disabled.
        std::string oddCanonical =
            canonicalFromInput(res, "R U 2R F2", label + " odd parity base");
        PuzzleRunConfig cfg;
        cfg.method = pc.method;
        cfg.options["parity"] = "false";
        RunOutcome odd = runOutcome(res, oddCanonical, cfg);
        check(odd.startOk, label + " parity-false odd start ok: " + odd.startErr);
        check(odd.finalStatus == SolveStatus::Error, label + " parity-false odd errors");
        check(!odd.result.ok && !odd.result.verified, label + " parity-false odd not ok");
        check(odd.result.error.find("parity handling is disabled") != std::string::npos,
              label + " parity-false error text: " + odd.result.error);
        check(!odd.events.empty() && odd.events.back().kind == "error" &&
                  odd.events.back().done && !odd.events.back().cancelled,
              label + " parity-false error progress");

        // Even permutation (only outer turns) succeeds with parity disabled.
        std::string evenCanonical = canonicalFromInput(res, "R U F2", label + " even parity base");
        RunOutcome even = runOutcome(res, evenCanonical, cfg);
        verifyOutcome(even, res, cfg, evenCanonical, label + " parity-false even");
        check(even.result.complete && even.result.solved,
              label + " parity-false even full solve");

        // Default parity handling solves the same odd state successfully.
        PuzzleRunConfig on;
        on.method = pc.method;
        RunOutcome ok = runOutcome(res, oddCanonical, on);
        verifyOutcome(ok, res, on, oddCanonical, label + " parity-true odd");
        check(ok.result.complete && ok.result.solved, label + " parity-true odd full solve");
    }
}

void testPlansAndOptions() {
    struct MethodDescCase {
        const char* puzzle;
        uint64_t sizeArg;
        uint64_t size;
        const char* method;
        std::vector<std::string> stages;
        bool beta;
    };
    const std::vector<MethodDescCase> cases = {
        {"2x2", 0, 2, "optimal", {"optimal"}, false},
        {"2x2", 0, 2, "ortega", {"face", "oll", "pbl"}, false},
        {"2x2", 0, 2, "lbl", {"first_layer", "oll", "pll"}, false},
        {"4x4", 0, 4, "reduction", {"centers", "edge_pairing", "three_by_three"}, false},
        {"4x4", 0, 4, "yau", {"first_centers", "cross_edges", "remaining_centers",
                              "edge_pairing", "three_by_three"}, true},
        {"nxn", 4, 4, "reduction", {"centers", "edge_pairing", "reduce_to_3x3"}, false},
        {"nxn", 4, 4, "yau", {"first_centers", "cross_edges", "remaining_centers",
                              "edge_pairing", "three_by_three"}, true},
        {"nxn", 4, 4, "beginner", {"centers", "edge_pairing", "three_by_three"}, false},
    };
    for (const auto& mc : cases) {
        PuzzleResolution res = resolveOr(mc.puzzle, mc.sizeArg,
                                         std::string(mc.puzzle) + "/" + mc.method);
        std::string label = std::string(mc.puzzle) + " " + mc.method;
        const PuzzleMethodDescriptor* md =
            findMethodDescriptor(*res.descriptor, mc.method);
        check(md != nullptr, label + ": method descriptor exists");
        if (!md) continue;
        check(md->implemented && md->beta == mc.beta, label + ": beta/implemented flags");

        PuzzleRunConfig cfg;
        cfg.method = mc.method;
        PuzzlePlanInfo plan;
        std::string err;
        check(buildPuzzlePlan(res, cfg, plan, &err), label + ": full plan: " + err);
        check(plan.stages.size() == mc.stages.size(), label + ": full plan size");
        check(!plan.singleStage && !plan.truncated && plan.requestedStop.empty(),
              label + ": full plan flags");
        check(plan.stopChoices.size() == mc.stages.size(), label + ": stop choices size");
        for (size_t i = 0; i < mc.stages.size(); ++i) {
            check(i < plan.stages.size() && plan.stages[i].id == mc.stages[i],
                  label + ": stage id " + mc.stages[i]);
            check(i < plan.stages.size() && !plan.stages[i].name.empty(),
                  label + ": stage name non-empty");
            check(i < plan.stopChoices.size() && plan.stopChoices[i].id == mc.stages[i],
                  label + ": stop choice " + mc.stages[i]);
        }

        for (size_t k = 0; k < mc.stages.size(); ++k) {
            cfg.stopAfter = mc.stages[k];
            PuzzlePlanInfo sp;
            string sperr;
            check(buildPuzzlePlan(res, cfg, sp, &sperr), label + ": stop plan: " + sperr);
            check(sp.stages.size() == k + 1 && sp.truncated == (k + 1 < mc.stages.size()) &&
                      sp.requestedStop == mc.stages[k] && !sp.singleStage &&
                      sp.stopChoices.size() == mc.stages.size(),
                  label + ": stop plan flags " + mc.stages[k]);
            for (size_t i = 0; i <= k && i < sp.stages.size(); ++i)
                check(sp.stages[i].id == mc.stages[i], label + ": stop plan prefix");
        }
        cfg.stopAfter.clear();
        for (const std::string& stage : mc.stages) {
            cfg.singleStage = stage;
            PuzzlePlanInfo sng;
            string serr;
            check(buildPuzzlePlan(res, cfg, sng, &serr), label + ": single plan: " + serr);
            check(sng.singleStage && !sng.truncated && sng.requestedStop.empty() &&
                      sng.stages.size() == 1 && sng.stages[0].id == stage,
                  label + ": single plan flags " + stage);
        }
        cfg.singleStage = mc.stages.front();
        cfg.stopAfter = mc.stages.back();
        PuzzlePlanInfo bad;
        check(!buildPuzzlePlan(res, cfg, bad, &err) &&
                  err.find("cannot be combined") != std::string::npos,
              label + ": single+stop conflict: " + err);
        cfg = PuzzleRunConfig{};
        cfg.method = mc.method;
        cfg.stopAfter = "nope";
        check(!buildPuzzlePlan(res, cfg, bad, &err) && err.find("unknown") != std::string::npos,
              label + ": unknown stop rejected");
        cfg.stopAfter.clear();
        cfg.singleStage = "nope";
        check(!buildPuzzlePlan(res, cfg, bad, &err) && err.find("unknown") != std::string::npos,
              label + ": unknown single rejected");
        cfg.singleStage.clear();
        cfg.method = "cfop";
        check(!buildPuzzlePlan(res, cfg, bad, &err) &&
                  err.find("unknown method") != std::string::npos,
              label + ": unknown method rejected");
        cfg.method = "bogus";
        check(!buildPuzzlePlan(res, cfg, bad, &err) && err.find("unknown method") != std::string::npos,
              label + ": bogus method rejected");

        // Method options: every descriptor option has a valid value; unknown
        // options and invalid values are rejected.
        cfg = PuzzleRunConfig{};
        cfg.method = mc.method;
        for (const std::string& rawOpt : md->options) {
            std::string val;
            if (rawOpt == "metric") val = "qtm";
            else if (rawOpt == "optimalMode") val = "optimal";
            else if (rawOpt == "parity") val = "false";
            else if (rawOpt == "llPlan") val = "oll_pll";
            else if (rawOpt == "size") val = std::to_string(mc.size);
            check(!val.empty(), label + ": known option value mapping for " + rawOpt);
            cfg.options.clear();
            cfg.options[rawOpt] = val;
            PuzzlePlanInfo op;
            string oerr;
            check(buildPuzzlePlan(res, cfg, op, &oerr),
                  label + ": accepts option " + rawOpt + ": " + oerr);
            // Invalid values per option.
            cfg.options.clear();
            if (rawOpt == "metric") cfg.options[rawOpt] = "ftm";
            else if (rawOpt == "optimalMode") cfg.options[rawOpt] = "maybe";
            else if (rawOpt == "parity") cfg.options[rawOpt] = "maybe";
            else if (rawOpt == "llPlan") cfg.options[rawOpt] = "";
            else if (rawOpt == "size") cfg.options[rawOpt] = "abc";
            if (!cfg.options.empty()) {
                check(!buildPuzzlePlan(res, cfg, op, &oerr),
                      label + ": rejects invalid value for " + rawOpt);
            }
        }
        // Unknown option rejected.
        cfg.options.clear();
        cfg.options["bogusOption"] = "1";
        PuzzlePlanInfo op;
        string oerr;
        check(!buildPuzzlePlan(res, cfg, op, &oerr) &&
                  oerr.find("unknown option") != std::string::npos,
              label + ": unknown option rejected: " + oerr);
        // At least one option allowed elsewhere is rejected here.
        const char* candidates[] = {"metric", "optimalMode", "parity", "llPlan"};
        std::string rejected;
        for (const char* cand : candidates) {
            bool allowed = false;
            for (const std::string& rawOpt : md->options)
                if (rawOpt == cand) allowed = true;
            if (!allowed) {
                rejected = cand;
                break;
            }
        }
        if (!rejected.empty()) {
            cfg.options.clear();
            cfg.options[rejected] = "true";
            check(!buildPuzzlePlan(res, cfg, op, &oerr) &&
                      oerr.find("unknown option") != std::string::npos,
                  label + ": rejects foreign option " + rejected + ": " + oerr);
        }
    }

    // Size option and config.size consistency.
    {
        PuzzleResolution rn5 = resolveOr("nxn", 5, "nxn size option");
        PuzzleRunConfig cfg;
        cfg.method = "reduction";
        cfg.options["size"] = "5";
        PuzzlePlanInfo plan;
        string err;
        check(buildPuzzlePlan(rn5, cfg, plan, &err), "nxn size option matching accepted");
        cfg.options["size"] = "6";
        check(!buildPuzzlePlan(rn5, cfg, plan, &err) &&
                  err.find("conflicts") != std::string::npos,
              "nxn conflicting size option rejected");
        cfg.options.clear();
        cfg.size = 5;
        check(buildPuzzlePlan(rn5, cfg, plan, &err), "config.size matching accepted");
        cfg.size = 4;
        check(!buildPuzzlePlan(rn5, cfg, plan, &err) &&
                  err.find("conflicts") != std::string::npos,
              "config.size conflict rejected");
        cfg.size = 0;
        cfg.options["size"] = "1";
        check(!buildPuzzlePlan(rn5, cfg, plan, &err), "size below 2 rejected");
        // String overload resolves size from options.
        cfg.options["size"] = "5";
        check(buildPuzzlePlan("nxn", cfg, plan, &err), "string nxn size option plan: " + err);
        check(plan.stages.size() == 3 && plan.stages[2].id == "reduce_to_3x3",
              "string nxn plan stages");
    }

    // A few canonical option aliases.
    {
        PuzzleResolution r2 = resolveOr("2x2", 0, "2x2 aliases");
        PuzzleRunConfig cfg;
        cfg.method = "optimal";
        cfg.options["mode"] = "proven";
        cfg.options["Metric"] = "QTM";
        PuzzlePlanInfo plan;
        std::string err;
        check(buildPuzzlePlan(r2, cfg, plan, &err), "2x2 option key/value normalization: " + err);
        cfg = PuzzleRunConfig{};
        cfg.method = "ortega";
        cfg.options["ll"] = "oll_pll";
        check(buildPuzzlePlan(r2, cfg, plan, &err), "ll alias accepted for 2x2 llPlan");
        PuzzleResolution r4 = resolveOr("4x4", 0, "4x4 bool aliases");
        cfg = PuzzleRunConfig{};
        cfg.method = "reduction";
        cfg.options["parity"] = "OFF";
        check(buildPuzzlePlan(r4, cfg, plan, &err), "parity OFF accepted");
        cfg.options["parity"] = "1";
        check(buildPuzzlePlan(r4, cfg, plan, &err), "parity 1 accepted");
    }

    // Default method when config.method is empty.
    {
        PuzzleResolution r4 = resolveOr("4x4", 0, "4x4 default");
        PuzzleRunConfig cfg;
        PuzzlePlanInfo plan;
        std::string err;
        check(buildPuzzlePlan(r4, cfg, plan, &err) && plan.stages.size() == 3 &&
                  plan.stages[0].id == "centers",
              "4x4 default method is reduction");
        PuzzleResolution rn = resolveOr("nxn", 4, "nxn default");
        check(buildPuzzlePlan(rn, cfg, plan, &err) && plan.stages.size() == 3 &&
                  plan.stages[2].id == "reduce_to_3x3",
              "nxn default method is reduction");
        PuzzleResolution r2 = resolveOr("2x2", 0, "2x2 default");
        check(buildPuzzlePlan(r2, cfg, plan, &err) && plan.stages.size() == 1 &&
                  plan.stages[0].id == "optimal",
              "2x2 default method is optimal");
    }
}

void testInputAndScrambleIntegration() {
    struct ResCase {
        const char* puzzle;
        uint64_t sizeArg;
        int N;
    };
    const ResCase cases[] = {
        {"2x2", 0, 2}, {"4x4", 0, 4}, {"nxn", 2, 2}, {"nxn", 5, 5}, {"nxn", 7, 7},
    };
    for (const auto& rc : cases) {
        PuzzleResolution res = resolveOr(rc.puzzle, rc.sizeArg,
                                         std::string(rc.puzzle) + " input");
        const int N = rc.N;
        std::string label = std::string(rc.puzzle) + " size " + std::to_string(N);
        std::string solved = nxn::stateToString(nxn::State::solved(N));
        std::string canonical, err;
        bool wasCanonical = false;
        check(parsePuzzleInput(res, "", true, canonical, &err, &wasCanonical),
              label + ": empty allowed -> solved");
        check(!wasCanonical && canonical == solved, label + ": empty produces solved state");
        check(!parsePuzzleInput(res, "", false, canonical, &err),
              label + ": empty rejected when not allowed");

        std::string scramble;
        check(randomPuzzleScramble(res, 20, scramble, &err),
              label + ": random scramble generates: " + err);
        std::string parsed;
        bool parsedCanonical = false;
        check(parsePuzzleInput(res, scramble, false, parsed, &err, &parsedCanonical),
              label + ": random scramble parses: " + err);
        check(!parsedCanonical && parsed.size() == static_cast<size_t>(6 * N * N),
              label + ": random scramble canonical length");
        std::string round;
        bool roundCanonical = false;
        check(parsePuzzleInput(res, parsed, false, round, &err, &roundCanonical),
              label + ": canonical parses");
        check(roundCanonical && round == parsed, label + ": canonical round-trip");
        nxn::State scrambleState = decodeState(parsed, N, label + " scramble state");
        check(nxn::isValidState(scrambleState, &err), label + ": scramble state valid");

        // Case/color aliases on the canonical state.
        std::string alias = solved;
        for (char& ch : alias) {
            if (ch == 'U') ch = 'W';
            else if (ch == 'D') ch = 'Y';
            else if (ch == 'F') ch = 'G';
            else if (ch == 'L') ch = 'O';
        }
        std::string fromAlias, aerr;
        bool aliasCanonical = false;
        check(parsePuzzleInput(res, alias, false, fromAlias, &aerr, &aliasCanonical),
              label + ": colour aliases parse: " + aerr);
        check(aliasCanonical && fromAlias == solved, label + ": colour aliases canonicalize");
        std::string lower = solved;
        for (char& ch : lower) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        std::string fromLower, lerr;
        bool lowerCanonical = false;
        check(parsePuzzleInput(res, lower, false, fromLower, &lerr, &lowerCanonical),
              label + ": lowercase facelets parse");
        check(lowerCanonical && fromLower == solved, label + ": lowercase canonicalize");

        // Invalid inputs.
        std::string bad;
        check(!parsePuzzleInput(res, "?", false, bad, &err), label + ": invalid token rejected");
        std::string badCount = solved;
        badCount[0] = 'R';
        check(!parsePuzzleInput(res, badCount, false, bad, &err),
              label + ": invalid facelet state rejected");
        if (N >= 3) {
            nxn::State twisted = nxn::State::solved(N);
            const nxn::Model& m = nxn::modelRef(N);
            int a = m.cornerSticker[0][0], b = m.cornerSticker[0][1], c = m.cornerSticker[0][2];
            uint8_t ca = twisted.f[static_cast<size_t>(a)];
            uint8_t cb = twisted.f[static_cast<size_t>(b)];
            uint8_t cc = twisted.f[static_cast<size_t>(c)];
            twisted.f[static_cast<size_t>(a)] = cb;
            twisted.f[static_cast<size_t>(b)] = cc;
            twisted.f[static_cast<size_t>(c)] = ca;
            check(!parsePuzzleInput(res, nxn::stateToString(twisted), false, bad, &err),
                  label + ": invalid twisted state rejected");
        }
    }

    // String random-scramble overload needs an explicit size for nxn.
    std::string out;
    std::string err;
    check(!randomPuzzleScramble("nxn", 20, out, &err) && !err.empty(),
          "randomPuzzleScramble nxn without size rejected");
    check(randomPuzzleScramble("2x2", 12, out, &err), "randomPuzzleScramble 2x2 by id");
}

void testJsonAndErrors() {
    // JSON for 2x2 Ortega.
    {
        PuzzleResolution res = resolveOr("2x2", 0, "2x2 json");
        std::string canonical = canonicalFromInput(res, "U", "2x2 json");
        PuzzleRunConfig cfg;
        cfg.method = "ortega";
        RunOutcome o = runOutcome(res, canonical, cfg);
        verifyOutcome(o, res, cfg, canonical, "2x2 json run");
        std::string json = puzzleResultToJson(o.result, o.plan, cfg, res);
        for (const char* key : {"\"ok\":true", "\"verified\":true", "\"solved\":true",
                                "\"complete\":true", "\"puzzle\":\"2x2\"", "\"size\":2",
                                "\"method\":\"ortega\"", "\"beta\":false",
                                "\"plan\":[\"face\",\"oll\",\"pbl\"]"}) {
            check(json.find(key) != std::string::npos,
                  std::string("2x2 ortega JSON has ") + key);
        }
    }
    // JSON for 4x4 Yau (beta) and stop-after.
    {
        PuzzleResolution res = resolveOr("4x4", 0, "4x4 json");
        std::string canonical = canonicalFromInput(res, "R U F2", "4x4 json");
        PuzzleRunConfig cfg;
        cfg.method = "yau";
        RunOutcome o = runOutcome(res, canonical, cfg);
        verifyOutcome(o, res, cfg, canonical, "4x4 yau json run");
        std::string json = puzzleResultToJson(o.result, o.plan, cfg, res);
        for (const char* key : {"\"puzzle\":\"4x4\"", "\"size\":4", "\"method\":\"yau\"",
                                "\"methodName\":\"Yau\"", "\"beta\":true",
                                "\"complete\":true", "\"solved\":true",
                                "\"plan\":[\"first_centers\",\"cross_edges\",\"remaining_centers\",\"edge_pairing\",\"three_by_three\"]",
                                "\"stages\":[{\"index\":1"}) {
            check(json.find(key) != std::string::npos,
                  std::string("4x4 yau JSON has ") + key);
        }
        PuzzleRunConfig stopCfg;
        stopCfg.method = "reduction";
        stopCfg.stopAfter = "centers";
        RunOutcome stop = runOutcome(res, canonical, stopCfg);
        verifyOutcome(stop, res, stopCfg, canonical, "4x4 reduction stop json run");
        std::string stopJson = puzzleResultToJson(stop.result, stop.plan, stopCfg, res);
        for (const char* key : {"\"stopAfter\":\"centers\"", "\"complete\":false",
                                "\"plan\":[\"centers\"]", "\"beta\":false"}) {
            check(stopJson.find(key) != std::string::npos,
                  std::string("4x4 stop JSON has ") + key);
        }
    }
    // JSON for arbitrary NxN reduction.
    {
        PuzzleResolution res = resolveOr("nxn", 5, "nxn5 json");
        std::string canonical = canonicalFromInput(res, "R U F2", "nxn5 json");
        PuzzleRunConfig cfg;
        cfg.method = "reduction";
        RunOutcome o = runOutcome(res, canonical, cfg);
        verifyOutcome(o, res, cfg, canonical, "nxn5 json run");
        std::string json = puzzleResultToJson(o.result, o.plan, cfg, res);
        for (const char* key : {"\"puzzle\":\"nxn\"", "\"size\":5", "\"method\":\"reduction\"",
                                "\"beta\":false", "\"complete\":true", "\"solved\":true",
                                "\"plan\":[\"centers\",\"edge_pairing\",\"reduce_to_3x3\"]"}) {
            check(json.find(key) != std::string::npos,
                  std::string("nxn5 JSON has ") + key);
        }
    }
    // Invalid start parameters report explicit errors.
    {
        PuzzleResolution r4 = resolveOr("4x4", 0, "4x4 invalid start");
        std::string canonical = canonicalFromInput(r4, "R U", "4x4 invalid start");
        PuzzleRunConfig cfg;
        cfg.method = "reduction";
        RunOutcome badState = runOutcome(r4, "not-a-state", cfg);
        check(!badState.startOk && !badState.startErr.empty(),
              "invalid canonical state rejected at start");
        RunOutcome badSize = runOutcome(r4, canonical, [&]() {
            PuzzleRunConfig c = cfg;
            c.options["size"] = "5";
            return c;
        }());
        check(!badSize.startOk && badSize.startErr.find("conflicts") != std::string::npos,
              "conflicting size rejected at start");
        RunOutcome badOpt = runOutcome(r4, canonical, [&]() {
            PuzzleRunConfig c = cfg;
            c.options["bogus"] = "1";
            return c;
        }());
        check(!badOpt.startOk && badOpt.startErr.find("unknown option") != std::string::npos,
              "unknown option rejected at start");
        RunOutcome badMethod = runOutcome(r4, canonical, [&]() {
            PuzzleRunConfig c = cfg;
            c.method = "cfop";
            return c;
        }());
        check(!badMethod.startOk && badMethod.startErr.find("unknown method") != std::string::npos,
              "unknown method rejected at start");
        RunOutcome badStage = runOutcome(r4, canonical, [&]() {
            PuzzleRunConfig c = cfg;
            c.singleStage = "nope";
            return c;
        }());
        check(!badStage.startOk && badStage.startErr.find("unknown") != std::string::npos,
              "unknown single stage rejected at start");
        std::string err;
        PuzzleResolution badRes;
        check(!resolvePuzzle("nxn", 1, badRes, &err) && !err.empty(),
              "resolvePuzzle rejects size 1");
        PuzzleResolution manualBad;
        manualBad.descriptor = findPuzzleDescriptor("nxn");
        manualBad.size = 1;
        check(manualBad.descriptor != nullptr &&
                  createPuzzleSession(manualBad, &err) == nullptr && !err.empty(),
              "session factory rejects size 1 resolution");
    }
    // Cancellation.
    {
        PuzzleResolution r4 = resolveOr("4x4", 0, "4x4 cancel");
        std::string canonical = canonicalFromInput(r4, "R U 2R F2", "4x4 cancel");
        PuzzleRunConfig cfg;
        cfg.method = "reduction";
        std::string err;
        auto session = createPuzzleSession(r4, &err);
        check(session != nullptr, "cancel session factory");
        if (session) {
            std::vector<Progress> events;
            session->onProgress = [&](const Progress& p) { events.push_back(p); };
            check(session->start(canonical, cfg, &err), "cancel session start");
            session->cancel();
            SolveStatus st = session->step(2000000);
            check(st == SolveStatus::Cancelled, "cancel status Cancelled");
            check(session->result().ok == false && !session->result().complete,
                  "cancelled result not ok/complete");
            check(session->result().error == "cancelled", "cancelled result error");
            check(!events.empty() && events.back().kind == "error" &&
                      events.back().done && events.back().cancelled &&
                      events.back().phase == "cancelled",
                  "cancelled progress event");
            check(session->error() == "cancelled", "session error cancelled");
        }
    }
    // Node limit.
    {
        PuzzleResolution r4 = resolveOr("4x4", 0, "4x4 node limit");
        std::string canonical = canonicalFromInput(r4, "R U 2R F2", "4x4 node limit");
        PuzzleRunConfig cfg;
        cfg.method = "reduction";
        cfg.nodeLimit = 1;
        RunOutcome o = runOutcome(r4, canonical, cfg);
        check(o.startOk, "node limit start ok");
        check(o.finalStatus == SolveStatus::Error, "node limit error status");
        check(o.result.error.find("node limit exceeded") != std::string::npos,
              "node limit error text: " + o.result.error);
        check(!o.events.empty() && o.events.back().kind == "error" && o.events.back().done,
              "node limit error progress");
    }
    // Time limit (sleep ensures the deadline passes before solving starts).
    {
        PuzzleResolution r2 = resolveOr("2x2", 0, "2x2 time limit");
        std::string canonical = canonicalFromInput(r2, "R U F'", "2x2 time limit");
        PuzzleRunConfig cfg;
        cfg.method = "ortega";
        cfg.timeLimitMs = 1;
        std::string err;
        auto session = createPuzzleSession(r2, &err);
        check(session != nullptr, "time limit session factory");
        if (session) {
            std::vector<Progress> events;
            session->onProgress = [&](const Progress& p) { events.push_back(p); };
            check(session->start(canonical, cfg, &err), "time limit session start");
            std::this_thread::sleep_for(std::chrono::milliseconds(12));
            SolveStatus st = session->step(2000000);
            check(st == SolveStatus::Error, "time limit error status");
            check(session->result().error.find("time limit exceeded") != std::string::npos,
                  "time limit error text: " + session->result().error);
            check(!events.empty() && events.back().done, "time limit progress done");
        }
    }
}

} // namespace


int main() {
    testCube2Methods();
    testNxnSolversAndN2();
    testCubeFamilyParity();
    testPlansAndOptions();
    testInputAndScrambleIntegration();
    testJsonAndErrors();
    if (gFails == 0) std::printf("cube family tests passed\n");
    else std::printf("cube family tests FAILED (%d failures)\n", gFails);
    return gFails == 0 ? 0 : 1;
}
