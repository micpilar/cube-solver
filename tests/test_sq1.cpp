#include "cube/puzzle.hpp"
#include "cube/sq1.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <set>
#include <cstdlib>
#include <string>
#include <vector>

using namespace cube;

namespace {

int gFails = 0;
void check(bool cond, const std::string& msg) {
    if (!cond) {
        ++gFails;
        std::printf("  FAIL: %s\n", msg.c_str());
    }
}

bool solveSq1(const std::string& canonical, const PuzzleRunConfig& cfg,
              PuzzleSolveResult* outResult = nullptr, PuzzlePlanInfo* outPlan = nullptr,
              std::vector<Progress>* outEvents = nullptr, std::string* outErr = nullptr) {
    auto s = createPuzzleSession("sq1");
    if (!s) {
        if (outErr) *outErr = "session factory failed";
        return false;
    }
    if (outEvents) {
        s->onProgress = [&](const Progress& p) { outEvents->push_back(p); };
    }
    std::string err;
    if (!s->start(canonical, cfg, &err)) {
        if (outErr) *outErr = err;
        return false;
    }
    SolveStatus st = SolveStatus::Running;
    int guard = 0;
    while (st == SolveStatus::Running && ++guard < 100000) st = s->step(2000000);
    if (st != SolveStatus::Done) {
        if (outErr) *outErr = s->error();
        return false;
    }
    const PuzzleSolveResult& r = s->result();
    if (!r.ok || !r.verified) {
        if (outErr) *outErr = r.error.empty() ? "unverified" : r.error;
        return false;
    }
    if (outResult) *outResult = r;
    if (outPlan) *outPlan = s->plan();
    return true;
}

bool startRejects(const std::string& canonical, const PuzzleRunConfig& cfg,
                  std::string& errOut) {
    auto s = createPuzzleSession("sq1");
    if (!s) {
        errOut = "no session";
        return false;
    }
    return !s->start(canonical, cfg, &errOut);
}

std::string randomCanonical(int length, uint64_t seed) {
    std::string scr = sq1::randomScramble(length, seed);
    sq1::State st = sq1::State::solved();
    if (!sq1::parseScramble(scr, st, nullptr, nullptr)) return {};
    return sq1::stateToString(st);
}

std::vector<std::string> stagesOf(const PuzzleSolveResult& r) {
    std::vector<std::string> out;
    for (const auto& st : r.stages) out.push_back(st.id);
    return out;
}

bool applySolution(const sq1::State& input, const std::string& solution, sq1::State& out) {
    std::vector<sq1::Move> moves;
    std::string err;
    if (!sq1::parseMoves(solution, moves, &err)) return false;
    sq1::State s = input;
    for (const auto& m : moves)
        if (!sq1::applyMove(s, m, &err)) return false;
    out = s;
    return true;
}

void testStateEngine() {
    sq1::State solved = sq1::State::solved();
    std::string canonical = sq1::stateToString(solved);
    check(canonical == "001223445667899abbcddeff1", "solved canonical string");
    check(solved.isSolved(), "solved predicate");
    check(sq1::isValidState(solved), "solved valid");
    sq1::State parsed;
    std::string err;
    check(sq1::parseState(canonical, parsed, &err) && parsed == solved, "canonical state roundtrip");
    check(!sq1::parseState("", parsed, &err), "empty state rejected");
    check(!sq1::parseState("001223445667899abbcddeff", parsed, &err), "short state rejected");
    check(!sq1::parseState("001223445667899abbcddeff2", parsed, &err), "bad slice bit rejected");
    check(!sq1::parseState("001223445667899abbcddeffg", parsed, &err), "non-hex state rejected");

    // Valid counts but a non-contiguous corner and a corner spanning layers.
    {
        sq1::State s = solved;
        std::swap(s.slot[1], s.slot[2]); // piece 0 now at slots 0 and 2
        std::string serr;
        check(!sq1::isValidState(s, &serr), "non-adjacent corner rejected");
        check(serr.find("not adjacent") != std::string::npos, "non-adjacent corner error");
        std::string text = sq1::stateToString(s);
        check(!sq1::parseState(text, parsed, &err), "non-adjacent corner rejected by parseState");
    }
    {
        sq1::State s = solved;
        std::swap(s.slot[1], s.slot[12]); // corner 0 split across top and bottom
        std::string serr;
        check(!sq1::isValidState(s, &serr), "split-layer corner rejected");
        check(serr.find("spans both layers") != std::string::npos, "split-layer corner error");
    }
    {
        sq1::State s = solved;
        s.slot[0] = 16;
        std::string serr;
        check(!sq1::isValidState(s, &serr), "out-of-range piece id rejected");
    }
    {
        sq1::State s = solved;
        s.slot[2] = 0;
        std::string serr;
        check(!sq1::isValidState(s, &serr), "wrong piece counts rejected");
    }
    check(!sq1::State{}.isSolved(), "default zero state is not solved");

    std::vector<sq1::Move> moves;
    check(sq1::parseMoves("(1,0)/(-1,-1)/(0,1)", moves, &err), "parse slash notation");
    check(moves.size() == 5 && moves[1].slash && moves[3].slash, "slash token positions");
    check(sq1::formatMoves(moves) == "(1,0)/(-1,-1)/(0,1)", "format slash notation");
    check(sq1::parseMoves(" (13,-13) ", moves, &err), "parse modular twist");
    check(moves.size() == 1 && moves[0].x == 1 && moves[0].y == -1, "twist reduced mod 12");
    check(sq1::formatMoves(moves) == "(1,-1)", "display range normalized");
    check(!sq1::parseMoves("(1)", moves, &err), "missing comma rejected");
    check(!sq1::parseMoves("(1,2", moves, &err), "missing close paren rejected");
    check(!sq1::parseMoves("R U", moves, &err), "non-square-1 token rejected");
    check(!sq1::parseMoves("(1,2)junk", moves, &err), "trailing garbage rejected");

    std::vector<sq1::Move> raw;
    sq1::parseMoves("(1,2)(3,4)", raw, &err);
    check(sq1::formatMoves(sq1::simplifyMoves(raw)) == "(4,6)", "adjacent twists merge");
    sq1::parseMoves("(6,6)(6,6)", raw, &err);
    check(sq1::simplifyMoves(raw).empty(), "identity twists disappear");
    sq1::parseMoves("(3,0)/(-3,0)", raw, &err);
    check(sq1::formatMoves(sq1::simplifyMoves(raw)) == "(3,0)/(-3,0)",
          "slash kept while simplifying");

    // Inverse and repeat algebra.
    {
        std::vector<sq1::Move> seq;
        check(sq1::parseMoves("(-2,-1)/(3,0)/(-4,-3)/", seq, &err), "parse inverse fixture");
        sq1::State start = solved;
        sq1::State end = start;
        for (const auto& mv : seq) check(sq1::applyMove(end, mv, &err), "inverse forward step");
        check(!(end == start), "inverse fixture changes state");
        std::vector<sq1::Move> inv = sq1::inverseMoves(seq);
        for (const auto& mv : inv) check(sq1::applyMove(end, mv, &err), "inverse reverse step");
        check(end == start, "inverse restores start state");
        std::vector<sq1::Move> inv2 = sq1::inverseMoves(inv);
        check(sq1::formatMoves(sq1::simplifyMoves(inv2)) ==
                  sq1::formatMoves(sq1::simplifyMoves(seq)),
              "inverse involution formatting");
        std::vector<sq1::Move> twist;
        check(sq1::parseMoves("(1,0)", twist, &err), "parse repeat twist");
        sq1::State rep = solved;
        check(sq1::applyMovesRepeated(rep, twist, 12, &err) && rep == solved,
              "12 twists of (1,0) are identity");
        sq1::State slur = solved;
        std::vector<sq1::Move> sl;
        check(sq1::parseMoves("/", sl, &err), "parse repeat slash");
        check(sq1::applyMovesRepeated(slur, sl, 2, &err) && slur == solved,
              "two slashes are identity");
        check(!sq1::applyMovesRepeated(slur, sl, -1, &err), "negative repeat rejected");
    }

    // Slash legality: (2,0) wraps a corner over the 11/0 cut.
    sq1::State s = solved;
    sq1::Move twist{false, 2, 0};
    check(sq1::applyMove(s, twist, &err), "legal twist applies");
    check(sq1::isValidState(s), "state remains valid after twist");
    check(!sq1::canApplySlash(s), "corner crossing cut makes slash illegal");
    sq1::Move slash{true, 0, 0};
    std::string slashErr;
    check(!sq1::applyMove(s, slash, &slashErr), "illegal slash rejected");
    check(slashErr.find("illegal slash") != std::string::npos, "illegal slash error text");
    check(!sq1::parseScramble("(2,0)/", parsed, nullptr, &err), "illegal slash rejected in scramble");

    // Double slash cancels slice bit, but slash is only legal at cubic cuts.
    sq1::State t = solved;
    sq1::Move m1{false, 0, 0};
    check(sq1::applyMove(t, m1, &err), "zero twist applies");
    check(t == solved, "zero twist identity");
    check(sq1::canApplySlash(t), "solved allows slash");
    sq1::State t0 = t;
    check(sq1::applyMove(t, slash, &err), "slash from solved legal");
    check(!t.slice && t != solved, "slash toggles slice bit");
    check(sq1::stateToString(t).back() == '0', "slice bit serialized");
    check(sq1::applyMove(t0, slash, &err), "slash from solved legal 2");
    check(t == t0, "applySlash deterministic");

    // Parse scramble applies all tokens and matches manual replay.
    sq1::State fromScr;
    std::string scr = "(-2,-1)/(3,0)/(-4,-3)/";
    check(sq1::parseScramble(scr, fromScr, nullptr, &err), "parse sample scramble");
    check(sq1::isValidState(fromScr), "sample scramble valid");
    sq1::State replay = solved;
    std::vector<sq1::Move> smoves;
    check(sq1::parseMoves(scr, smoves, &err), "parse sample tokens");
    for (const auto& mv : smoves)
        check(sq1::applyMove(replay, mv, &err), "replay sample token");
    check(replay == fromScr, "parseScramble equals manual replay");
    check(sq1::stateToString(fromScr) == sq1::stateToString(replay), "canonical string stable");

    // Random scramble determinism and round trips.
    std::string r1 = sq1::randomScramble(16, 12345), r2 = sq1::randomScramble(16, 12345);
    check(r1 == r2, "randomScramble deterministic for a seed");
    check(!r1.empty(), "randomScramble non-empty");
    sq1::State rs;
    check(sq1::parseScramble(r1, rs, nullptr, &err), "random scramble parses");
    check(sq1::isValidState(rs), "random scramble valid");
    std::string rc = sq1::stateToString(rs);
    check(rc.size() == 25 && sq1::parseState(rc, parsed, &err) && parsed == rs,
          "random canonical roundtrip");
    check(sq1::stateToString(sq1::State::solved()) == canonical, "solved shape canonical");

    // Shape coordinates.
    check(sq1::shapeOf(solved) == sq1::solvedShape(), "solved shape matches");
    check(sq1::isCubicSlice(solved), "solved is cubic slice");
    check(sq1::isCubicShape(sq1::solvedShape()), "solvedShape predicate");
    sq1::State nonCubic = rs;
    if (sq1::isCubicSlice(nonCubic)) nonCubic = s; // (2,0) is non-cubic shape
    check(!sq1::isCubicSlice(nonCubic), "non-cubic fixture available");
}

void testRandomStateScrambles() {
    const int count = 48;
    std::set<std::string> uniqueStates;
    std::set<std::uint32_t> uniqueShapes;
    int nonCubic = 0;
    int cutFree = 0;
    int minTokens = 1000000;
    int maxTokens = 0;
    for (int i = 0; i < count; ++i) {
        std::uint64_t seed = 0xc0ffee1234567890ULL +
                             static_cast<std::uint64_t>(i) * 0x9e3779b97f4a7c15ULL;
        std::string scramble = sq1::randomScramble(16, seed);
        if (i < 4) {
            check(scramble == sq1::randomScramble(16, seed),
                  "random-state scramble deterministic per seed");
        }
        if (scramble.empty()) {
            check(false, "random-state scramble non-empty");
            continue;
        }
        sq1::State state;
        std::string err;
        if (!sq1::parseScramble(scramble, state, nullptr, &err)) {
            check(false, "random-state scramble parses: " + err);
            continue;
        }
        std::string canonical = sq1::stateToString(state);
        sq1::State reparsed;
        check(sq1::parseState(canonical, reparsed, &err) && reparsed == state,
              "random-state canonical roundtrip");
        uniqueStates.insert(canonical);
        sq1::Shape shape = sq1::shapeOf(state);
        uniqueShapes.insert((static_cast<std::uint32_t>(shape.top) << 12) |
                            static_cast<std::uint32_t>(shape.bot));
        if (!sq1::isCubicSlice(state)) ++nonCubic;
        if (sq1::canApplySlash(state)) ++cutFree;
        int tokens = 0;
        for (char ch : scramble)
            if (ch == '/' || ch == '(') ++tokens;
        minTokens = std::min(minTokens, tokens);
        maxTokens = std::max(maxTokens, tokens);
    }
    check(uniqueStates.size() >= static_cast<size_t>(count - 2),
          "random-state scrambles produce distinct states");
    check(uniqueShapes.size() >= 24, "random-state scrambles span many cut-free shapes");
    check(nonCubic >= count - 4, "random-state scrambles are not cubic-biased");
    check(cutFree == count, "random-state targets are cut-free");
    check(minTokens >= 12 && maxTokens <= 40,
          "random-state scramble token counts are reasonable");

    // The length argument is accepted for API compatibility; small and large
    // values still yield full random-state scrambles.
    const int lengths[] = {-4, 0, 1, 4, 64};
    for (int length : lengths) {
        std::string scramble = sq1::randomScramble(length, 0xabc123ULL + static_cast<uint64_t>(length + 5));
        sq1::State state;
        std::string err;
        check(sq1::parseScramble(scramble, state, nullptr, &err),
              "random-state scramble accepts length=" + std::to_string(length) + ": " + err);
    }
}

void testSingleStagesAndPreconditions() {
    std::string solved = sq1::stateToString(sq1::State::solved());
    struct Case { const char* method; const char* stage; };
    const Case cases[] = {
        {"vandenbergh", "cubeshape"}, {"vandenbergh", "co"}, {"vandenbergh", "eo"},
        {"vandenbergh", "cp"},        {"vandenbergh", "ep"}, {"lin", "cubeshape"},
        {"lin", "obl"},               {"lin", "pbl"},
    };
    for (const auto& c : cases) {
        PuzzleRunConfig cfg;
        cfg.method = c.method;
        cfg.singleStage = c.stage;
        PuzzleSolveResult r;
        PuzzlePlanInfo plan;
        std::string err;
        check(solveSq1(solved, cfg, &r, &plan, nullptr, &err),
              std::string("single stage ") + c.method + "/" + c.stage + " on solved: " + err);
        check(plan.singleStage && plan.stages.size() == 1 && plan.stages[0].id == c.stage,
              "single stage plan");
        check(r.plan.size() == 1 && r.plan[0] == c.stage, "single stage result plan");
        check(r.complete == false, "single stage not complete");
        check(r.stages.size() == 1 && r.stages[0].id == c.stage, "single stage result stage");
        check(r.solution.empty(), "solved single stage needs no moves");
    }

    // Non-cubic inputs fail every stage except cubeshape.
    std::string nonCubic;
    sq1::State st;
    for (int i = 0; i < 200; ++i) {
        std::string candidate = randomCanonical(12, 778 + static_cast<uint64_t>(i));
        if (!sq1::parseState(candidate, st, nullptr)) continue;
        if (!sq1::isCubicSlice(st)) {
            nonCubic = candidate;
            break;
        }
    }
    check(!nonCubic.empty() && !sq1::isCubicSlice(st), "found non-cubic fixture");
    struct StageFixture { const char* method; const char* stage; };
    const StageFixture cubicOnly[] = {
        {"vandenbergh", "co"}, {"vandenbergh", "eo"}, {"vandenbergh", "cp"},
        {"vandenbergh", "ep"}, {"lin", "obl"},          {"lin", "pbl"},
    };
    for (const auto& sf : cubicOnly) {
        PuzzleRunConfig cfg;
        cfg.method = sf.method;
        cfg.singleStage = sf.stage;
        std::string err;
        check(startRejects(nonCubic, cfg, err),
              std::string("non-cubic rejected for ") + sf.method + "/" + sf.stage);
        check(err.find("precondition failed") != std::string::npos, "precondition failure wording");
    }

    // Build cubic states at stage boundaries and verify downstream preconditions.
    sq1::State cubic;
    PuzzleSolveResult shapeRes;
    PuzzleRunConfig shapeCfg;
    shapeCfg.method = "vandenbergh";
    shapeCfg.singleStage = "cubeshape";
    std::string err;
    check(solveSq1(nonCubic, shapeCfg, &shapeRes, nullptr, nullptr, &err),
          "cubeshape single stage solves arbitrary shape: " + err);
    check(applySolution(st, shapeRes.solution, cubic) && sq1::isCubicShape(sq1::shapeOf(cubic)) &&
              sq1::isCubicSlice(cubic),
          "cubeshape stage output is cubic slice");

    // Find a cubic state whose corners need orienting.
    sq1::State cubicMis = cubic;
    for (int seed = 1000; sq1::cornersOriented(cubicMis) && seed < 1300; ++seed) {
        std::string candidate = randomCanonical(14, static_cast<uint64_t>(seed));
        sq1::State cs;
        if (!sq1::parseState(candidate, cs, nullptr)) continue;
        if (!sq1::isCubicSlice(cs)) {
            PuzzleSolveResult r;
            if (!solveSq1(candidate, shapeCfg, &r, nullptr, nullptr, &err)) continue;
            sq1::State shaped;
            if (!applySolution(cs, r.solution, shaped)) continue;
            cs = shaped;
        }
        if (!sq1::cornersOriented(cs)) cubicMis = cs;
    }
    if (!sq1::cornersOriented(cubicMis)) {
        std::string cubicCan = sq1::stateToString(cubicMis);
        for (const char* stage : {"eo", "cp", "ep"}) {
            PuzzleRunConfig cfg;
            cfg.method = "vandenbergh";
            cfg.singleStage = stage;
            std::string serr;
            check(startRejects(cubicCan, cfg, serr),
                  std::string("misoriented corner cubic rejected for ") + stage);
            check(serr.find("precondition failed") != std::string::npos, "corner precondition wording");
        }
        PuzzleRunConfig pcfg;
        pcfg.method = "lin";
        pcfg.singleStage = "pbl";
        std::string perr;
        check(startRejects(cubicCan, pcfg, perr), "lin pbl rejects misoriented cubic");
        check(perr.find("precondition failed") != std::string::npos, "lin pbl precondition wording");

        PuzzleRunConfig coCfg;
        coCfg.method = "vandenbergh";
        coCfg.singleStage = "co";
        PuzzleSolveResult coRes;
        check(solveSq1(cubicCan, coCfg, &coRes, nullptr, nullptr, &err), "CO single stage succeeds");
        sq1::State coState;
        check(applySolution(cubicMis, coRes.solution, coState) && sq1::cornersOriented(coState),
              "CO stage output corners oriented");
        std::string coCan = sq1::stateToString(coState);
        if (!sq1::edgesOriented(coState)) {
            PuzzleRunConfig cpCfg;
            cpCfg.method = "vandenbergh";
            cpCfg.singleStage = "cp";
            std::string cerr;
            check(startRejects(coCan, cpCfg, cerr), "CP rejects unoriented edges");
            check(cerr.find("edges must be oriented") != std::string::npos,
                  "CP edge precondition detail");
            PuzzleRunConfig pblCfg;
            pblCfg.method = "lin";
            pblCfg.singleStage = "pbl";
            std::string pberr;
            check(startRejects(coCan, pblCfg, pberr), "PBL rejects unoriented edges");
            check(pberr.find("precondition failed") != std::string::npos, "PBL precondition detail");
        }
        PuzzleRunConfig eoCfg;
        eoCfg.method = "vandenbergh";
        eoCfg.singleStage = "eo";
        PuzzleSolveResult eoRes;
        check(solveSq1(coCan, eoCfg, &eoRes, nullptr, nullptr, &err), "EO single stage succeeds");
        sq1::State eoState;
        check(applySolution(coState, eoRes.solution, eoState) && sq1::cornersOriented(eoState) &&
                  sq1::edgesOriented(eoState),
              "EO stage output both oriented");
        std::string eoCan = sq1::stateToString(eoState);
        if (!sq1::cornersPermuted(eoState)) {
            PuzzleRunConfig epCfg;
            epCfg.method = "vandenbergh";
            epCfg.singleStage = "ep";
            std::string eerr;
            check(startRejects(eoCan, epCfg, eerr), "EP rejects unpermuted corners");
            check(eerr.find("corners must be permuted") != std::string::npos,
                  "EP corner precondition detail");
        }

        // Lin OBL -> PBL stage boundary.
        PuzzleRunConfig oblCfg;
        oblCfg.method = "lin";
        oblCfg.singleStage = "obl";
        PuzzleSolveResult oblRes;
        check(solveSq1(cubicCan, oblCfg, &oblRes, nullptr, nullptr, &err), "OBL single stage succeeds");
        sq1::State oblState;
        check(applySolution(cubicMis, oblRes.solution, oblState) && sq1::cornersOriented(oblState) &&
                  sq1::edgesOriented(oblState),
              "OBL stage output both oriented");
        PuzzleRunConfig pblCfg;
        pblCfg.method = "lin";
        pblCfg.singleStage = "pbl";
        PuzzleSolveResult pblRes;
        check(solveSq1(sq1::stateToString(oblState), pblCfg, &pblRes, nullptr, nullptr, &err),
              "PBL single stage after OBL: " + err);
        sq1::State afterPbl;
        check(applySolution(oblState, pblRes.solution, afterPbl) && afterPbl.isSolved(),
              "PBL single stage solves cubic state");
    } else {
        check(false, "could not find corners-misaligned cubic fixture");
    }
}

void testFullSolvesAndStops() {
    std::string scramble = "(-2,-1)/(3,0)/(-4,-3)/";
    std::string canonical;
    std::string err;
    check(parsePuzzleInput("sq1", scramble, false, canonical, &err, nullptr),
          "parse full-solve scramble");
    sq1::State input;
    check(sq1::parseState(canonical, input, &err), "canonical input parses");

    {
        PuzzleRunConfig cfg;
        cfg.method = "vandenbergh";
        PuzzleSolveResult r;
        PuzzlePlanInfo plan;
        std::vector<Progress> events;
        check(solveSq1(canonical, cfg, &r, &plan, &events, &err), "vdb full solve: " + err);
        check(r.complete && r.solved && r.verified && r.ok, "vdb complete flags");
        check(r.plan == std::vector<std::string>({"cubeshape", "co", "eo", "cp", "ep"}),
              "vdb result plan");
        check(stagesOf(r) == r.plan, "vdb stages match plan");
        check(r.htm == static_cast<int>(r.moves.size()) && r.qtm == r.htm, "vdb metrics token count");
        check(!r.solution.empty(), "vdb solution non-empty");
        sq1::State end;
        check(applySolution(input, r.solution, end) && end.isSolved(), "vdb solution replays to solved");
        std::string concat;
        for (const auto& st : r.stages) {
            check(st.moves.size() == static_cast<size_t>(st.htm), "stage move count matches htm");
            check(st.alg == sq1::formatMoves([&] {
                      std::vector<sq1::Move> mv;
                      sq1::parseMoves(st.alg, mv, nullptr);
                      return mv;
                  }()),
                  "stage alg canonical formatting");
            concat += st.alg;
        }
        check(concat == r.solution, "stage algorithms concatenate to solution");
        check(!events.empty(), "vdb progress emitted");
        bool sawDone = false, sawStageSolving = false, sawStageDone = false;
        for (const auto& p : events) {
            if (p.kind == "done" && p.done && p.phase == "complete" && p.message == "verified")
                sawDone = true;
            if (p.kind == "stage" && p.phase == "solving") sawStageSolving = true;
            if (p.kind == "stage" && p.phase == "done") sawStageDone = true;
            check(p.stageCount == 5 || p.stageCount == 0, "vdb progress stageCount");
        }
        check(sawDone && sawStageSolving && sawStageDone, "vdb progress lifecycle");

        std::string json = puzzleResultToJson(r, plan, cfg, "sq1", nullptr, 0);
        for (const char* key : {"\"puzzle\":\"sq1\"", "\"method\":\"vandenbergh\"",
                                "\"beta\":false", "\"complete\":true", "\"solved\":true",
                                "\"verified\":true", "\"exitCode\":0", "\"plan\":[\"cubeshape\""})
            check(json.find(key) != std::string::npos, std::string("sq1 JSON has ") + key);
    }

    {
        PuzzleRunConfig cfg;
        cfg.method = "lin";
        PuzzleSolveResult r;
        PuzzlePlanInfo plan;
        check(solveSq1(canonical, cfg, &r, &plan, nullptr, &err), "lin full solve: " + err);
        check(r.complete && r.solved && r.verified, "lin complete flags");
        check(r.plan == std::vector<std::string>({"cubeshape", "obl", "pbl"}), "lin result plan");
        check(stagesOf(r) == r.plan, "lin stages match plan");
        std::string json = puzzleResultToJson(r, plan, cfg, "sq1", nullptr, 0);
        check(json.find("\"method\":\"lin\"") != std::string::npos, "lin method JSON");
        check(json.find("\"methodName\":\"Lin\"") != std::string::npos, "lin display name JSON");
        check(json.find("\"beta\":false") != std::string::npos, "lin beta flag cleared in JSON");
    }

    // Stop-after each stage and validate the stage boundary state.
    struct StopCheck {
        const char* method;
        const char* stop;
        std::vector<std::string> plan;
        bool expectSolved;
    };
    const std::vector<StopCheck> stopChecks = {
        {"vandenbergh", "cubeshape", {"cubeshape"}, false},
        {"vandenbergh", "co", {"cubeshape", "co"}, false},
        {"vandenbergh", "eo", {"cubeshape", "co", "eo"}, false},
        {"vandenbergh", "cp", {"cubeshape", "co", "eo", "cp"}, false},
        {"vandenbergh", "ep", {"cubeshape", "co", "eo", "cp", "ep"}, true},
        {"lin", "cubeshape", {"cubeshape"}, false},
        {"lin", "obl", {"cubeshape", "obl"}, false},
        {"lin", "pbl", {"cubeshape", "obl", "pbl"}, true},
    };
    for (const auto& sc : stopChecks) {
        PuzzleRunConfig cfg;
        cfg.method = sc.method;
        cfg.stopAfter = sc.stop;
        PuzzleSolveResult r;
        PuzzlePlanInfo plan;
        check(solveSq1(canonical, cfg, &r, &plan, nullptr, &err),
              std::string("stop-after ") + sc.method + "/" + sc.stop + ": " + err);
        check(r.plan == sc.plan, "stop-after plan prefix");
        check(stagesOf(r) == sc.plan, "stop-after stages match prefix");
        check(r.complete == sc.expectSolved, "stop-after complete flag");
        sq1::State end;
        check(applySolution(input, r.solution, end), "stop-after replay succeeds");
        check(r.solved == end.isSolved(), "stop-after solved flag matches replay");
        if (sc.expectSolved) check(r.solved, "stop-after final stage is solved");
        if (std::string(sc.stop) == "cubeshape")
            check(sq1::isCubicSlice(end), "stop-after cubeshape goal");
        else if (std::string(sc.stop) == "co")
            check(sq1::cornersOriented(end), "stop-after CO goal");
        else if (std::string(sc.stop) == "eo" || std::string(sc.stop) == "obl")
            check(sq1::cornersOriented(end) && sq1::edgesOriented(end), "stop-after EO/OBL goal");
        else if (std::string(sc.stop) == "cp")
            check(sq1::cornersOriented(end) && sq1::edgesOriented(end) && sq1::cornersPermuted(end),
                  "stop-after CP goal");
        else
            check(end.isSolved(), "stop-after EP/PBL solved goal");
        std::string json = puzzleResultToJson(r, plan, cfg, "sq1", nullptr, 0);
        check(json.find(std::string("\"stopAfter\":\"") + sc.stop + "\"") != std::string::npos,
              "stopAfter JSON field");
    }

    // Configuration errors and failure limits.
    {
        PuzzleRunConfig bad;
        bad.method = "nope";
        PuzzleSolveResult r;
        check(!solveSq1(canonical, bad, &r, nullptr, nullptr, &err), "unknown method rejected");
        check(err.find("unknown Square-1 method") != std::string::npos, "unknown method error");
        bad = PuzzleRunConfig{};
        bad.singleStage = "cubeshape";
        bad.stopAfter = "co";
        check(!solveSq1(canonical, bad, &r, nullptr, nullptr, &err), "conflicting stop/single rejected");
        check(err.find("cannot be combined") != std::string::npos, "conflict error");
        bad = PuzzleRunConfig{};
        bad.options["neutrality"] = "full";
        check(!solveSq1(canonical, bad, &r, nullptr, nullptr, &err), "unknown option rejected");
        std::string serr;
        check(!solveSq1("bad-state", PuzzleRunConfig{}, &r, nullptr, nullptr, &serr),
              "invalid canonical state rejected");
    }
    {
        PuzzleRunConfig cfg;
        cfg.method = "vandenbergh";
        cfg.nodeLimit = 1;
        auto s = createPuzzleSession("sq1");
        check(s && s->start(canonical, cfg, &err), "node-limit session starts");
        if (s) {
            SolveStatus st = SolveStatus::Running;
            int guard = 0;
            while (st == SolveStatus::Running && ++guard < 1000) st = s->step(1000000);
            check(st == SolveStatus::Error, "node limit yields error status");
            check(s->error().find("node limit") != std::string::npos, "node limit error message");
        }
    }
    {
        PuzzleRunConfig cfg;
        cfg.method = "lin";
        auto s = createPuzzleSession("sq1");
        check(s && s->start(canonical, cfg, &err), "cancel session starts");
        if (s) {
            s->step(0);
            s->cancel();
            SolveStatus st = s->step(1000000);
            check(st == SolveStatus::Cancelled, "cancel yields Cancelled");
            check(s->progress().cancelled, "cancel progress flag");
            check(s->error() == "cancelled", "cancel error text");
        }
    }
}

void testSoak(int perMethod) {
    std::string err;
    const char* methods[] = {"vandenbergh", "lin"};
    const int lengths[] = {1, 4, 9, 16, 24, 32};
    struct Fixture {
        sq1::State state;
        std::string canonical;
    };
    // Build a compact pool of full random-state targets, then derive one
    // deterministic valid state per soak iteration with legal twists/slashes.
    // This keeps thousands of distinct target states without paying the full
    // two-phase random-state search inside the per-method soak loop.
    std::vector<Fixture> pool;
    int poolSize = std::min(perMethod, 128);
    pool.reserve(static_cast<size_t>(poolSize));
    int poolFailures = 0;
    for (int i = 0; i < poolSize; ++i) {
        int length = lengths[static_cast<size_t>(i) % (sizeof(lengths) / sizeof(lengths[0]))];
        uint64_t seed = 0x123456789abcdef0ULL +
                        static_cast<uint64_t>(i) * 0x9e3779b97f4a7c15ULL;
        std::string scr = sq1::randomScramble(length, seed);
        sq1::State st = sq1::State::solved();
        if (!sq1::parseScramble(scr, st, nullptr, &err)) {
            ++poolFailures;
            if (poolFailures < 5) std::printf("  soak parse fail %d: %s\n", i, err.c_str());
            continue;
        }
        pool.push_back(Fixture{st, sq1::stateToString(st)});
    }
    check(poolFailures == 0, "soak random-state fixture parse failures=" +
                                 std::to_string(poolFailures));
    if (pool.empty()) {
        check(false, "soak fixture pool is non-empty");
        return;
    }
    auto nextRandom = [](uint64_t& rng) {
        uint64_t z = (rng += 0x9e3779b97f4a7c15ULL);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return z ^ (z >> 31);
    };
    std::vector<std::string> states;
    states.reserve(static_cast<size_t>(perMethod));
    std::set<std::string> uniqueStates;
    for (int i = 0; i < perMethod; ++i) {
        sq1::State st = pool[static_cast<size_t>(i) % pool.size()].state;
        uint64_t rng = 0x6a09e667f3bcc909ULL ^
                       (static_cast<uint64_t>(i + 1) * 0x9e3779b97f4a7c15ULL);
        for (int step = 0; step < 8; ++step) {
            bool slashed = false;
            for (int attempt = 0; attempt < 32; ++attempt) {
                int x = static_cast<int>(nextRandom(rng) % 12u);
                int y = static_cast<int>(nextRandom(rng) % 12u);
                sq1::State candidate = st;
                sq1::applyTwist(candidate, x, y);
                if (sq1::canApplySlash(candidate)) {
                    sq1::applySlash(candidate);
                    st = candidate;
                    slashed = true;
                    break;
                }
            }
            if (!slashed) {
                int x = static_cast<int>(nextRandom(rng) % 12u);
                int y = static_cast<int>(nextRandom(rng) % 12u);
                sq1::applyTwist(st, x, y);
            }
        }
        sq1::applyTwist(st, static_cast<int>(nextRandom(rng) % 12u),
                        static_cast<int>(nextRandom(rng) % 12u));
        states.push_back(sq1::stateToString(st));
        uniqueStates.insert(states.back());
    }
    check(uniqueStates.size() >= (states.size() * 99 + 99) / 100,
          "soak derived states are nearly all distinct");
    for (const char* method : methods) {
        PuzzleRunConfig cfg;
        cfg.method = method;
        auto session = createPuzzleSession("sq1");
        check(session != nullptr, "soak session factory");
        if (!session) return;
        int failures = 0;
        int maxMoves = 0;
        auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < perMethod; ++i) {
            const std::string& canonical = states[static_cast<size_t>(i)];
            sq1::State input;
            if (!sq1::parseState(canonical, input, &err)) {
                ++failures;
                continue;
            }
            if (!session->start(canonical, cfg, &err)) {
                ++failures;
                if (failures < 5)
                    std::printf("  soak start fail %s %d state=%s: %s\n", method, i,
                                canonical.c_str(), err.c_str());
                continue;
            }
            SolveStatus status = SolveStatus::Running;
            int guard = 0;
            while (status == SolveStatus::Running && ++guard < 10000)
                status = session->step(2000000);
            const PuzzleSolveResult& r = session->result();
            if (status != SolveStatus::Done || !r.ok || !r.verified || !r.solved || !r.complete) {
                ++failures;
                if (failures < 5)
                    std::printf("  soak solve fail %s %d state=%s status=%d err=%s\n", method, i,
                                canonical.c_str(), static_cast<int>(status), session->error().c_str());
                continue;
            }
            sq1::State end;
            if (!applySolution(input, r.solution, end) || !end.isSolved()) {
                ++failures;
                if (failures < 5) std::printf("  soak replay fail %s %d\n", method, i);
                continue;
            }
            if (i % 250 == 0) {
                std::vector<sq1::Move> mv;
                if (!sq1::parseMoves(r.solution, mv, &err) ||
                    sq1::formatMoves(mv) != r.solution) {
                    ++failures;
                    if (failures < 5) std::printf("  soak notation roundtrip fail %s %d\n", method, i);
                }
            }
            maxMoves = std::max(maxMoves, r.htm);
        }
        double ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - t0)
                        .count();
        check(failures == 0, std::string("soak ") + method + " failures=" +
                                 std::to_string(failures));
        std::printf("  soak %s: %d states (%zu distinct), 0 failures expected, maxMoves=%d, %.1f ms\n",
                    method, perMethod, uniqueStates.size(), maxMoves, ms);
    }
}


void testAdversarialShapes() {
    // Deterministic short scrambles exercise non-cubic, cut-jammed and
    // long-solution shapes; both methods must solve and replay every state.
    std::vector<std::string> states;
    std::set<std::string> seen;
    int nonCubic = 0;
    auto addState = [&](const sq1::State& st, const std::string& scr) {
        std::string canonical = sq1::stateToString(st);
        if (seen.insert(canonical).second) {
            states.push_back(canonical);
            if (!sq1::isCubicSlice(st)) ++nonCubic;
        }
        (void)scr;
    };
    std::string err;
    for (int length = 1; length <= 8; ++length) {
        for (int k = 0; k < 12; ++k) {
            uint64_t seed = 0xfeedfacecafebeefULL ^
                            (static_cast<uint64_t>(length) << 32) ^
                            (static_cast<uint64_t>(k) * 0x9e3779b97f4a7c15ULL);
            std::string scr = sq1::randomScramble(length, seed);
            sq1::State st = sq1::State::solved();
            if (!sq1::parseScramble(scr, st, nullptr, &err)) {
                check(false, "adversarial scramble parse: " + scr + " (" + err + ")");
                continue;
            }
            addState(st, scr);
        }
    }
    // Single twists place corners directly across each slice cut.
    for (int x = -2; x <= 2; ++x) {
        for (int y = -2; y <= 2; ++y) {
            std::string scr = "(" + std::to_string(x) + "," + std::to_string(y) + ")";
            sq1::State st = sq1::State::solved();
            check(sq1::parseScramble(scr, st, nullptr, &err), "adversarial twist parse: " + scr);
            addState(st, scr);
        }
    }
    check(nonCubic > 0, "adversarial fixtures include non-cubic shapes");
    check(states.size() >= 64, "adversarial fixture set is broad");

    const char* methods[] = {"vandenbergh", "lin"};
    const size_t expectedStages[] = {5, 3};
    for (size_t mi = 0; mi < 2; ++mi) {
        PuzzleRunConfig cfg;
        cfg.method = methods[mi];
        auto session = createPuzzleSession("sq1");
        check(session != nullptr, "adversarial session factory");
        if (!session) return;
        int failures = 0;
        for (const std::string& canonical : states) {
            sq1::State input;
            if (!sq1::parseState(canonical, input, &err)) {
                ++failures;
                continue;
            }
            if (!session->start(canonical, cfg, &err)) {
                ++failures;
                continue;
            }
            SolveStatus status = SolveStatus::Running;
            int guard = 0;
            while (status == SolveStatus::Running && ++guard < 100000)
                status = session->step(2000000);
            const PuzzleSolveResult& r = session->result();
            if (status != SolveStatus::Done || !r.ok || !r.verified || !r.solved ||
                !r.complete) {
                ++failures;
                continue;
            }
            if (r.stages.size() != expectedStages[mi]) {
                ++failures;
                continue;
            }
            sq1::State end;
            if (!applySolution(input, r.solution, end) || !end.isSolved()) {
                ++failures;
            }
        }
        check(failures == 0, std::string("adversarial shapes ") + methods[mi] +
                                   " failures=" + std::to_string(failures) +
                                   " total=" + std::to_string(states.size()));
    }
    std::printf("  adversarial shapes: %zu states (%d non-cubic), both methods passed\n",
                states.size(), nonCubic);
}

} // namespace

int main(int argc, char** argv) {
    int perMethod = 10000;
    if (argc > 1) perMethod = std::max(1, std::atoi(argv[1]));
    testStateEngine();
    testRandomStateScrambles();
    testSingleStagesAndPreconditions();
    testFullSolvesAndStops();
    testAdversarialShapes();
    testSoak(perMethod);
    if (gFails == 0) std::printf("sq1 tests passed\n");
    else std::printf("sq1 tests FAILED (%d failures)\n", gFails);
    return gFails == 0 ? 0 : 1;
}
