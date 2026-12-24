#include "cube/puzzle.hpp"
#include "cube/pipeline.hpp"
#include "cube/report.hpp"
#include "cube/algs.hpp"
#include "cube/sq1.hpp"

#include <cstdio>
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

bool runLegacy(Cube cube, const PlanConfig& cfg, SolveSession& session, std::string& err) {
    if (!session.start(cube, cfg, &err)) return false;
    SolveStatus st = SolveStatus::Running;
    int guard = 0;
    while (st == SolveStatus::Running && ++guard < 100000) st = session.step(2000000);
    if (st != SolveStatus::Done) {
        err = session.error();
        return false;
    }
    return true;
}

void testRegistry() {
    const auto& list = puzzleDescriptors();
    check(list.size() == 10, "registry has all 10 puzzle descriptors");
    const char* ids[] = {"3x3", "2x2", "4x4", "nxn", "sq1",
                         "skewb", "clock", "megaminx", "pyraminx", "fto"};
    for (const char* id : ids) check(findPuzzleDescriptor(id) != nullptr, std::string("descriptor ") + id);
    check(findPuzzleDescriptor("3x3")->implemented, "3x3 implemented");
    check(findPuzzleDescriptor("sq1")->implemented, "sq1 implemented");
    check(findPuzzleDescriptor("2x2")->implemented, "2x2 implemented");
    check(findPuzzleDescriptor("4x4")->implemented, "4x4 implemented");
    check(findPuzzleDescriptor("nxn")->implemented, "nxn implemented");
    check(findPuzzleDescriptor("nxn")->arbitrarySize, "nxn arbitrary size");
    check(findPuzzleDescriptor("2x2")->renderer == "cube3d", "2x2 renderer metadata");
    check(findPuzzleDescriptor("4x4")->renderer == "cube3d", "4x4 renderer metadata");
    check(findPuzzleDescriptor("nxn")->renderer == "cube3d", "nxn renderer metadata");
    check(findPuzzleDescriptor("sq1")->renderer == "sq1", "sq1 renderer metadata");

    auto hasMethod = [&](const char* pid, const char* mid, bool beta, bool implemented) {
        const PuzzleDescriptor* p = findPuzzleDescriptor(pid);
        if (!p) return false;
        const PuzzleMethodDescriptor* m = findMethodDescriptor(*p, mid);
        return m && m->beta == beta && m->implemented == implemented;
    };
    check(hasMethod("3x3", "optimal", false, true), "3x3 optimal");
    check(hasMethod("3x3", "bld", false, true), "3x3 bld");
    check(hasMethod("2x2", "optimal", false, true), "2x2 optimal");
    check(hasMethod("2x2", "ortega", false, true), "2x2 ortega");
    check(hasMethod("2x2", "lbl", false, true), "2x2 lbl");
    check(hasMethod("4x4", "reduction", false, true), "4x4 reduction");
    check(hasMethod("4x4", "yau", true, true), "4x4 yau beta");
    check(hasMethod("nxn", "reduction", false, true), "nxn reduction");
    check(hasMethod("nxn", "yau", true, true), "nxn yau beta");
    check(hasMethod("nxn", "beginner", false, true), "nxn beginner");
    check(hasMethod("sq1", "vandenbergh", false, true), "sq1 vandenbergh");
    check(hasMethod("sq1", "lin", false, true), "sq1 lin graduated from beta");
    check(hasMethod("skewb", "sarah", true, false), "skewb sarah beta");
    check(hasMethod("clock", "7simul", true, false), "clock 7simul beta");
    check(hasMethod("megaminx", "westlund", true, false), "megaminx westlund beta");
    check(hasMethod("pyraminx", "vfirst", true, false), "pyraminx vfirst beta");
    check(hasMethod("fto", "bencisco", true, false), "fto bencisco beta");
    check(findMethodDescriptor("sq1", "vdb") != nullptr, "sq1 vdb alias");
    check(findMethodDescriptor("sq1", "vdb")->id == "vandenbergh", "sq1 alias canonical id");

    PuzzleResolution r;
    check(resolvePuzzle("", 0, r) && r.descriptor->id == "3x3" && r.size == 3,
          "default puzzle resolves to 3x3");
    check(resolvePuzzle("3", 0, r) && r.descriptor->id == "3x3", "numeric alias 3");
    check(resolvePuzzle("2x2", 0, r) && r.descriptor->id == "2x2" && r.size == 2, "2x2 alias");
    check(resolvePuzzle("4x4x4", 0, r) && r.descriptor->id == "4x4" && r.size == 4, "4x4 alias");
    check(resolvePuzzle("5x5", 0, r) && r.descriptor->id == "nxn" && r.size == 5, "5x5 -> nxn size 5");
    check(resolvePuzzle("7x7x7", 0, r) && r.descriptor->id == "nxn" && r.size == 7,
          "7x7x7 -> nxn size 7");
    check(resolvePuzzle("nxn", 1001, r) && r.descriptor->id == "nxn" && r.size == 1001,
          "arbitrary NxN accepts large explicit size");
    check(resolvePuzzle("1000x1000", 0, r) && r.descriptor->id == "nxn" && r.size == 1000,
          "arbitrary NxN accepts large numeric alias");
    check(!resolvePuzzle("nxn", 0, r), "nxn requires size");
    check(!resolvePuzzle("nxn", 1, r), "nxn rejects size < 2");
    check(!resolvePuzzle("3x3", 4, r), "3x3 rejects conflicting size");
    check(!resolvePuzzle("sq1", 3, r), "sq1 rejects --size");
    check(!resolvePuzzle("bogus", 0, r), "unknown puzzle rejected");
    check(resolvePuzzle("square-1", 0, r) && r.descriptor->id == "sq1", "square-1 alias");

    std::string json = puzzlesJson();
    for (const char* id : ids) check(json.find(std::string("\"id\":\"") + id + "\"") != std::string::npos,
                                     std::string("puzzlesJson contains ") + id);
    check(json.find("\"renderer\":\"sq1\"") != std::string::npos, "puzzlesJson renderer");
    check(json.find("\"status\":\"implemented\"") != std::string::npos, "puzzlesJson implemented status");
    check(json.find("\"status\":\"planned\"") != std::string::npos, "puzzlesJson planned status");
    size_t betaCount = 0;
    for (size_t pos = 0; (pos = json.find("\"beta\":true", pos)) != std::string::npos; ++pos)
        ++betaCount;
    check(betaCount == 7, "puzzlesJson carries exactly 7 beta flags (cube yau + planned)");
    for (const auto& p : list) {
        for (const auto& m : p.methods) {
            const bool cubeBeta = (p.id == "4x4" || p.id == "nxn") && m.id == "yau";
            if (p.implemented && p.id != "4x4" && p.id != "nxn")
                check(!m.beta, "no implemented 3x3/sq1 method is beta: " + p.id + "/" + m.id);
            if (p.id == "2x2" || p.id == "4x4" || p.id == "nxn") {
                check(m.implemented, "cube-family method implemented: " + p.id + "/" + m.id);
                check(m.beta == cubeBeta, "cube-family beta policy: " + p.id + "/" + m.id);
            }
        }
    }
    check(json.find("\"id\":\"lin\",\"name\":\"Lin\"") != std::string::npos, "sq1 Lin in registry JSON");
}

void testGenericPlans() {
    PuzzlePlanInfo plan;
    std::string err;
    PuzzleRunConfig cfg;
    cfg.method = "vandenbergh";
    check(buildPuzzlePlan("sq1", cfg, plan, &err), "sq1 plan builds: " + err);
    check(plan.stages.size() == 5, "vdb five stages");
    check(plan.stages[0].id == "cubeshape" && plan.stages[4].id == "ep", "vdb stage order");
    check(!plan.singleStage && !plan.truncated, "vdb full plan flags");

    cfg.stopAfter = "cp";
    check(buildPuzzlePlan("sq1", cfg, plan, &err), "sq1 stop-after builds");
    check(plan.stages.size() == 4 && plan.truncated && plan.requestedStop == "cp",
          "sq1 stop-after truncation");

    cfg.stopAfter.clear();
    cfg.singleStage = "eo";
    check(buildPuzzlePlan("sq1", cfg, plan, &err), "sq1 single stage builds");
    check(plan.singleStage && plan.stages.size() == 1 && plan.stages[0].id == "eo",
          "sq1 single stage plan");

    cfg.singleStage = "co";
    cfg.stopAfter = "cp";
    check(!buildPuzzlePlan("sq1", cfg, plan, &err), "single-stage/stop-after conflict rejected");
    cfg.singleStage = "nope";
    cfg.stopAfter.clear();
    check(!buildPuzzlePlan("sq1", cfg, plan, &err), "unknown square-1 stage rejected");

    PuzzleRunConfig lin;
    lin.method = "lin";
    check(buildPuzzlePlan("sq1", lin, plan, &err), "lin plan builds");
    check(plan.stages.size() == 3 && plan.stages[1].id == "obl" && plan.stages[2].id == "pbl",
          "lin stages");

    PuzzleRunConfig bad;
    bad.method = "cfop";
    check(!buildPuzzlePlan("sq1", bad, plan, &err), "3x3 method rejected on sq1");
    bad = PuzzleRunConfig{};
    bad.options["neutrality"] = "full";
    check(!buildPuzzlePlan("sq1", bad, plan, &err), "3x3 option rejected on sq1");

    PuzzleRunConfig cube;
    cube.method = "cfop";
    cube.stopAfter = "cross";
    check(buildPuzzlePlan("3x3", cube, plan, &err), "3x3 generic plan builds");
    check(plan.truncated && plan.requestedStop == "cross" && plan.stages.size() == 1 &&
              plan.stages[0].id == "cross",
          "3x3 generic plan stop-after");
    check(!plan.stopChoices.empty(), "3x3 generic plan stop choices");

    PuzzleRunConfig planned;
    check(!buildPuzzlePlan("skewb", planned, plan, &err), "planned puzzle plan rejected");
    check(err.find("not implemented") != std::string::npos, "planned puzzle error message");
}

void testParsingAndRandom() {
    std::string canonical, err;
    bool wasCanonical = false;
    check(parsePuzzleInput("sq1", "(-2,-1)/(3,0)/", false, canonical, &err, &wasCanonical),
          "sq1 scramble parse: " + err);
    check(!wasCanonical && canonical.size() == 25, "sq1 scramble canonical 25 chars");
    std::string again;
    bool wasCanonical2 = false;
    check(parsePuzzleInput("sq1", canonical, false, again, &err, &wasCanonical2),
          "sq1 canonical state parse");
    check(wasCanonical2 && again == canonical, "sq1 canonical state round-trip");
    check(!parsePuzzleInput("sq1", "(2,0)/", false, again, &err, nullptr),
          "illegal slash rejected in parser");
    check(!parsePuzzleInput("sq1", "", false, again, &err, nullptr), "non-empty sq1 required");
    check(parsePuzzleInput("sq1", "", true, again, &err, nullptr), "empty allowed -> solved");
    check(again == sq1::stateToString(sq1::State::solved()), "empty -> solved state");
    check(parsePuzzleInput("2x2", "", true, again, &err, nullptr),
          "2x2 empty allowed -> solved");
    check(again.size() == 24, "2x2 canonical state is 24 facelets");
    check(!parsePuzzleInput("2x2", "R U F2", false, again, &err, nullptr) ? false : true,
          "2x2 scramble parse");

    check(parsePuzzleInput("3x3", "R U R' U' F2 L D B' R2 U2", false, canonical, &err, &wasCanonical),
          "3x3 scramble parse");
    check(!wasCanonical && canonical == "UDRUUBFLBDLBURLBRLUDRUFRRBDDULDDFFRDLFRDLLUBFUFBFBRFBL",
          "3x3 canonical facelets");
    check(parsePuzzleInput("3x3", canonical, false, again, &err, &wasCanonical2),
          "3x3 canonical parse");
    check(wasCanonical2 && again == canonical, "3x3 canonical roundtrip");

    std::string scr1, scr2;
    check(randomPuzzleScramble("sq1", 16, scr1, &err), "sq1 random scramble generates");
    check(randomPuzzleScramble("sq1", 16, scr2, &err), "sq1 random scramble generates twice");
    check(parsePuzzleInput("sq1", scr1, false, again, &err, nullptr), "sq1 random scramble parses");
    check(parsePuzzleInput("sq1", scr2, false, again, &err, nullptr), "sq1 random scramble 2 parses");
    check(randomPuzzleScramble("3x3", 20, scr1, &err), "3x3 random scramble generates");
    check(parsePuzzleInput("3x3", scr1, false, again, &err, nullptr), "3x3 random scramble parses");
    check(!randomPuzzleScramble("nope", 20, scr1, &err), "unknown puzzle random rejected");
    check(randomPuzzleScramble("2x2", 20, scr1, &err), "2x2 random scramble generates");
    check(parsePuzzleInput("2x2", scr1, false, again, &err, nullptr), "2x2 random scramble parses");
}

void testCube3AdapterParity() {
    const std::string scramble = "R U R' U' F2 L D B' R2 U2";
    std::vector<int> norm;
    std::string err;
    check(normalizeAlg(scramble, norm, &err), "normalize test scramble");
    Cube cube = applyMoves(Cube::solved(), norm);
    std::string canonical;
    bool wasCanonical = false;
    check(parsePuzzleInput("3x3", scramble, false, canonical, &err, &wasCanonical),
          "3x3 adapter input parse");

    PlanConfig lcfg;
    lcfg.method = Method::CFOP;
    lcfg.stopAfter = "cross";
    SolveSession legacy;
    check(runLegacy(cube, lcfg, legacy, err), "legacy CFOP cross solve: " + err);
    const Solution& lsol = legacy.solution();
    const Plan& lplan = legacy.plan();

    PuzzleRunConfig gcfg;
    gcfg.method = "cfop";
    gcfg.stopAfter = "cross";
    PuzzlePlanInfo gplan;
    check(buildPuzzlePlan("3x3", gcfg, gplan, &err), "generic 3x3 cross plan");
    check(gplan.truncated && gplan.requestedStop == "cross", "generic plan truncation");
    check(gplan.stages.size() == lplan.stages.size(), "generic/legacy plan stage count");
    for (size_t i = 0; i < gplan.stages.size() && i < lplan.stages.size(); ++i)
        check(gplan.stages[i].id == lplan.stages[i].id, "generic/legacy stage id parity");

    auto generic = createPuzzleSession("3x3", &err);
    check(generic != nullptr, "generic 3x3 session factory");
    if (!generic) return;
    std::vector<Progress> events;
    generic->onProgress = [&](const Progress& p) { events.push_back(p); };
    check(generic->start(canonical, gcfg, &err), "generic 3x3 start: " + err);
    SolveStatus st = SolveStatus::Running;
    int guard = 0;
    while (st == SolveStatus::Running && ++guard < 100000) st = generic->step(2000000);
    check(st == SolveStatus::Done, "generic 3x3 done");
    const PuzzleSolveResult& gr = generic->result();
    check(gr.ok && gr.verified, "generic result ok/verified");
    bool legacySolved = lsol.ok && applyMoves(cube, lsol.moves).isSolved();
    check(gr.solved == legacySolved, "generic solved parity");
    check(gr.complete == (lsol.ok && !lplan.truncated && !lplan.singleStage),
          "generic complete parity");
    check(gr.htm == lsol.htm && gr.qtm == lsol.qtm, "generic metric parity");
    check(gr.inputState == faceletsToString(toFacelets(cube)), "generic inputState canonical facelets");
    check(gr.method == "cfop", "generic method id");
    check(gr.plan.size() == lplan.stages.size(), "generic result plan length");
    check(gr.stages.size() == lsol.stages.size(), "generic result stages count");
    for (size_t i = 0; i < gr.stages.size() && i < lsol.stages.size(); ++i) {
        check(gr.stages[i].id == lsol.stages[i].id, "generic stage id parity");
        check(gr.stages[i].alg == lsol.stages[i].alg, "generic stage alg parity");
        check(gr.stages[i].moves.size() == lsol.stages[i].moves.size(), "generic stage moves parity");
        check(gr.stages[i].htm == lsol.stages[i].htm, "generic stage htm parity");
    }
    std::string legacyAlg = formatAlg(lsol.moves);
    check(gr.solution == legacyAlg, "generic solution alg parity");
    check(!events.empty() && events.back().kind == "done" && events.back().done,
          "generic final progress done");

    std::string legJson = solutionToJson(cube, legacy, lcfg, nullptr, 0);
    PuzzleRunConfig fullCfg = gcfg;
    fullCfg.stopAfter.clear();
    std::string genJson = puzzleResultToJson(gr, generic->plan(), gcfg, "3x3", nullptr, 0);
    for (const char* key : {"\"ok\":true", "\"verified\":true", "\"solution\":", "\"stages\":",
                            "\"puzzle\":\"3x3\"", "\"beta\":false", "\"exitCode\":0"})
        check(genJson.find(key) != std::string::npos, std::string("generic JSON has ") + key);
    check(legJson.find("\"ok\":true") != std::string::npos, "legacy JSON ok true");
    check(legJson.find("\"puzzle\"") == std::string::npos, "legacy 3x3 JSON unchanged (no puzzle key)");

    std::string ferr;
    check(createPuzzleSession("skewb", &ferr) == nullptr, "planned puzzle session rejected");
    check(ferr.find("not implemented") != std::string::npos, "planned session error text");
    check(createPuzzleSession("unknown", &ferr) == nullptr, "unknown puzzle session rejected");
}

} // namespace

int main() {
    testRegistry();
    testGenericPlans();
    testParsingAndRandom();
    testCube3AdapterParity();
    if (gFails == 0) std::printf("puzzle tests passed\n");
    else std::printf("puzzle tests FAILED (%d failures)\n", gFails);
    return gFails == 0 ? 0 : 1;
}
