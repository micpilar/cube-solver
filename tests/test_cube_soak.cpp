// Deterministic cube-family soak test for 2x2, 4x4 and arbitrary NxN solvers.
//
// For each method, generate distinct random valid states from random move
// scrambles, solve every state, replay the full solution, verify each stage
// goal and the aggregate metrics. A sample of states per method is also run
// through the generic PuzzleSession adapter. Tables are warmed up before
// timing; state generation is direct (no per-iteration scramble parsing).
//
// Not registered with CTest (it is intentionally longer-running); build it
// with the normal test build and run:
//   ./build/cube_soak_tests [--states N] [--seed S]
#include "cube/cube2_solver.hpp"
#include "cube/nxn.hpp"
#include "cube/nxn_solver.hpp"
#include "cube/puzzle.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_set>
#include <vector>

using namespace cube;
using namespace cube::nxn;

namespace {

int gFailures = 0;
uint64_t gChecks = 0;
uint64_t gVerifiedStates = 0;
uint64_t gSessionChecks = 0;

void failLog(const std::string& msg) {
    ++gFailures;
    if (gFailures <= 16) std::printf("FAIL: %s\n", msg.c_str());
}

struct Rng {
    uint64_t state = 0;
    uint64_t next() {
        state += 0x9e3779b97f4a7c15ULL;
        uint64_t z = state;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return z ^ (z >> 31);
    }
};

uint64_t mixSeed(const std::string& text, uint64_t seed) {
    uint64_t h = 1469598103934665603ULL;
    for (unsigned char c : text) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    h ^= seed;
    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdULL;
    h ^= h >> 33;
    h *= 0xc4ceb9fe1a85ec53ULL;
    h ^= h >> 33;
    return h;
}

// Applies a physical move without allocating a fresh facelet buffer per move.
void applyMoveFast(State& s, const Move& m, const Geometry& g, std::vector<uint8_t>& scratch) {
    const auto& perm = g.movePerm(m);
    const size_t n = s.f.size();
    if (scratch.size() != n) scratch.resize(n);
    for (size_t i = 0; i < n; ++i) scratch[i] = s.f[perm[i]];
    s.f.swap(scratch);
}

void applyMovesFast(State& s, const std::vector<Move>& moves, const Geometry& g,
                    std::vector<uint8_t>& scratch) {
    for (const Move& m : moves) applyMoveFast(s, m, g, scratch);
}

Move randomLayerMove(int N, Rng& rng, int lastFace, int lastDepth, int lastWidth) {
    Move m;
    m.kind = Move::Kind::Layer;
    m.face = static_cast<uint8_t>(rng.next() % 6);
    m.depth = 1;
    m.width = 1;
    m.power = static_cast<uint8_t>(1 + rng.next() % 3);
    if (N > 2) {
        int maxWidth = N / 2;
        if (maxWidth < 1) maxWidth = 1;
        int maxInner = maxWidth;
        if (N % 2 == 1 && maxInner >= (N + 1) / 2) maxInner = (N - 1) / 2;
        uint64_t r = rng.next() % 10;
        if (r < 5) {
            // outer face turn
        } else if (r < 9 && maxWidth >= 2) {
            m.width = static_cast<uint32_t>(2 + rng.next() % static_cast<uint64_t>(maxWidth - 1));
        } else if (maxInner >= 2) {
            uint64_t maxd = static_cast<uint64_t>(std::min(maxInner, N - 1));
            m.depth = static_cast<uint32_t>(2 + rng.next() % (maxd - 1));
        }
    }
    if (lastFace == m.face && lastDepth == static_cast<int>(m.depth) &&
        lastWidth == static_cast<int>(m.width)) {
        m.face = static_cast<uint8_t>((m.face + 1 + rng.next() % 5) % 6);
    }
    return m;
}

State randomState(int N, Rng& rng, std::vector<uint8_t>& scratch) {
    State s = State::solved(N);
    const Geometry& g = geometry(N);
    int length = 0;
    if (N == 2) {
        length = 8 + static_cast<int>(rng.next() % 12); // 8..19
        if (rng.next() % 19 == 0) length += 10;
    } else {
        length = 12 + static_cast<int>(rng.next() % (8 * N + 4)); // 12..15+8N
        if (rng.next() % 19 == 0) length += 4 * N;
    }
    int lastFace = -1, lastDepth = 0, lastWidth = 0;
    for (int i = 0; i < length; ++i) {
        Move m = randomLayerMove(N, rng, lastFace, lastDepth, lastWidth);
        applyMoveFast(s, m, g, scratch);
        lastFace = m.face;
        lastDepth = static_cast<int>(m.depth);
        lastWidth = static_cast<int>(m.width);
    }
    return s;
}

bool stageGoal2(const State& state, const std::string& method, const std::string& stageId,
                std::string& err) {
    std::string id = stageId;
    if (method == "lbl" && id == "oll") id = "lbl_oll";
    return cube2StageGoal(state, id, &err);
}

bool verifyCube2(const State& start, const Cube2Result& res, const std::string& method,
                 const std::vector<std::string>& expectedStages, int& moveCount,
                 std::string& err) {
    if (!res.ok || res.cancelled) {
        err = "solver failed: " + (res.error.empty() ? "cancelled" : res.error);
        return false;
    }
    if (!res.error.empty()) {
        err = "successful result carries error: " + res.error;
        return false;
    }
    if (res.stages.size() != expectedStages.size()) {
        err = "stage count mismatch";
        return false;
    }
    State cur = start;
    const Geometry& g = geometry(2);
    std::vector<uint8_t> scratch;
    std::vector<Move> concatenated;
    int htm = 0, qtm = 0;
    for (size_t i = 0; i < res.stages.size(); ++i) {
        const Cube2StageResult& st = res.stages[i];
        if (st.id != expectedStages[i] || st.name.empty()) {
            err = "unexpected stage id/name '" + st.id + "'";
            return false;
        }
        int shtm = 0, sqtm = 0;
        for (const Move& mv : st.moves) {
            shtm += 1;
            sqtm += mv.power == 2 ? 2 : 1;
            concatenated.push_back(mv);
        }
        if (st.htm != shtm || st.qtm != sqtm) {
            err = "stage metric mismatch on '" + st.id + "'";
            return false;
        }
        applyMovesFast(cur, st.moves, g, scratch);
        std::string gerr;
        if (!stageGoal2(cur, method, st.id, gerr)) {
            err = "stage goal '" + st.id + "' failed: " + gerr;
            return false;
        }
        htm += shtm;
        qtm += sqtm;
    }
    if (concatenated.size() != res.moves.size()) {
        err = "stage moves do not concatenate to result moves";
        return false;
    }
    for (size_t i = 0; i < concatenated.size(); ++i) {
        if (!(concatenated[i] == res.moves[i])) {
            err = "concatenated move differs from result move at " + std::to_string(i);
            return false;
        }
    }
    if (htm != res.htm || qtm != res.qtm) {
        err = "aggregate HTM/QTM mismatch";
        return false;
    }
    if (!cur.isSolvedForSize()) {
        err = "solution does not solve the 2x2 state";
        return false;
    }
    moveCount = static_cast<int>(concatenated.size());
    return true;
}

bool verifyNxn(const State& start, const ReductionResult& res, const std::string& method,
               const std::vector<std::string>& expectedStages, int& moveCount,
               std::string& err) {
    if (!res.ok || res.cancelled) {
        err = "solver failed: " + (res.error.empty() ? "cancelled" : res.error);
        return false;
    }
    if (!res.error.empty()) {
        err = "successful result carries error: " + res.error;
        return false;
    }
    if (res.stages.size() != expectedStages.size()) {
        err = "stage count mismatch";
        return false;
    }
    State cur = start;
    const Geometry& g = geometry(start.N);
    std::vector<uint8_t> scratch;
    std::vector<Move> concatenated;
    int htm = 0, qtm = 0;
    for (size_t i = 0; i < res.stages.size(); ++i) {
        const SolveStage& st = res.stages[i];
        if (st.id != expectedStages[i] || st.name.empty()) {
            err = "unexpected stage id/name '" + st.id + "'";
            return false;
        }
        for (const Move& mv : st.moves) {
            htm += 1;
            qtm += mv.power == 2 ? 2 : 1;
            concatenated.push_back(mv);
        }
        applyMovesFast(cur, st.moves, g, scratch);
        std::string gerr;
        if (!cubeNStageGoal(cur, method, st.id, &gerr)) {
            err = "stage goal '" + st.id + "' failed: " + gerr;
            return false;
        }
    }
    if (concatenated.size() != res.moves.size()) {
        err = "stage moves do not concatenate to result moves";
        return false;
    }
    for (size_t i = 0; i < concatenated.size(); ++i) {
        if (!(concatenated[i] == res.moves[i])) {
            err = "concatenated move differs from result move at " + std::to_string(i);
            return false;
        }
    }
    if (htm != res.htm || qtm != res.qtm) {
        err = "aggregate HTM/QTM mismatch";
        return false;
    }
    if (!cur.isSolved()) {
        err = "solution does not solve the NxN state";
        return false;
    }
    moveCount = static_cast<int>(concatenated.size());
    return true;
}

struct MethodCase {
    std::string label;
    std::string puzzleId; // descriptor id: 2x2, 4x4, nxn
    std::string method;
    bool isCube2 = false;
    bool beta = false;
    bool alternateMetric = false;
    std::vector<int> sizes;
    std::vector<std::string> expectedStages;
};

std::vector<MethodCase> makeMethodCases() {
    std::vector<MethodCase> cases;
    {
        MethodCase c;
        c.label = "2x2 optimal";
        c.puzzleId = "2x2";
        c.method = "optimal";
        c.isCube2 = true;
        c.alternateMetric = true;
        c.sizes = {2};
        c.expectedStages = {"optimal"};
        cases.push_back(c);
    }
    {
        MethodCase c;
        c.label = "2x2 ortega";
        c.puzzleId = "2x2";
        c.method = "ortega";
        c.isCube2 = true;
        c.sizes = {2};
        c.expectedStages = {"face", "oll", "pbl"};
        cases.push_back(c);
    }
    {
        MethodCase c;
        c.label = "2x2 lbl";
        c.puzzleId = "2x2";
        c.method = "lbl";
        c.isCube2 = true;
        c.sizes = {2};
        c.expectedStages = {"first_layer", "oll", "pll"};
        cases.push_back(c);
    }
    {
        MethodCase c;
        c.label = "4x4 reduction";
        c.puzzleId = "4x4";
        c.method = "reduction";
        c.sizes = {4};
        c.expectedStages = {"centers", "edge_pairing", "three_by_three"};
        cases.push_back(c);
    }
    {
        MethodCase c;
        c.label = "4x4 yau";
        c.puzzleId = "4x4";
        c.method = "yau";
        c.beta = true;
        c.sizes = {4};
        c.expectedStages = {"first_centers", "cross_edges", "remaining_centers",
                            "edge_pairing", "three_by_three"};
        cases.push_back(c);
    }
    {
        MethodCase c;
        c.label = "nxn reduction";
        c.puzzleId = "nxn";
        c.method = "reduction";
        c.sizes = {3, 4, 5};
        c.expectedStages = {"centers", "edge_pairing", "reduce_to_3x3"};
        cases.push_back(c);
    }
    {
        MethodCase c;
        c.label = "nxn yau";
        c.puzzleId = "nxn";
        c.method = "yau";
        c.beta = true;
        c.sizes = {3, 4, 5};
        c.expectedStages = {"first_centers", "cross_edges", "remaining_centers",
                            "edge_pairing", "three_by_three"};
        cases.push_back(c);
    }
    {
        MethodCase c;
        c.label = "nxn beginner";
        c.puzzleId = "nxn";
        c.method = "beginner";
        c.sizes = {3, 4, 5};
        c.expectedStages = {"centers", "edge_pairing", "three_by_three"};
        cases.push_back(c);
    }
    return cases;
}

bool solveCaseState(const MethodCase& mc, const State& state, const std::string& metric,
                    double& solveMs, int& moveCount, std::string& err) {
    auto t0 = std::chrono::steady_clock::now();
    bool verified = false;
    if (mc.isCube2) {
        Cube2Options opts;
        opts.method = mc.method;
        if (mc.alternateMetric) opts.metric = metric;
        Cube2Result res = solveCube2Sync(state, opts);
        auto t1 = std::chrono::steady_clock::now();
        solveMs += std::chrono::duration<double, std::milli>(t1 - t0).count();
        verified = verifyCube2(state, res, mc.method, mc.expectedStages, moveCount, err);
    } else {
        ReductionOptions opts;
        opts.method = mc.method;
        opts.thirdStageId = mc.expectedStages.back();
        ReductionResult res = solveNxNSync(state, opts);
        auto t1 = std::chrono::steady_clock::now();
        solveMs += std::chrono::duration<double, std::milli>(t1 - t0).count();
        verified = verifyNxn(state, res, mc.method, mc.expectedStages, moveCount, err);
    }
    return verified;
}

void warmupMethod(const MethodCase& mc, uint64_t seed) {
    Rng rng{mixSeed(mc.label + "/warmup", seed)};
    std::vector<uint8_t> scratch;
    int solvedWarmups = 0;
    for (int N : mc.sizes) {
        for (int k = 0; k < 2; ++k) {
            State s = randomState(N, rng, scratch);
            if (s.isSolvedForSize()) {
                ++solvedWarmups;
                continue;
            }
            double solveMs = 0.0;
            int moveCount = 0;
            std::string err;
            std::string metric = (mc.isCube2 && mc.alternateMetric && k % 2 == 1) ? "qtm" : "htm";
            if (!solveCaseState(mc, s, metric, solveMs, moveCount, err)) {
                failLog(mc.label + " warmup failed: " + err);
            }
        }
    }
    (void)solvedWarmups;
}

struct SampleState {
    int size = 0;
    std::string canonical;
    std::string metric;
};

bool verifySessionSample(const MethodCase& mc, const SampleState& sample, std::string& err) {
    PuzzleResolution res;
    std::string rerr;
    uint64_t explicitSize = mc.puzzleId == "nxn" ? static_cast<uint64_t>(sample.size) : 0;
    if (!resolvePuzzle(mc.puzzleId, explicitSize, res, &rerr)) {
        err = "resolve failed: " + rerr;
        return false;
    }
    std::string ferr;
    auto session = createPuzzleSession(res, &ferr);
    if (!session) {
        err = "session create failed: " + ferr;
        return false;
    }
    PuzzleRunConfig cfg;
    cfg.method = mc.method;
    if (mc.alternateMetric) cfg.options["metric"] = sample.metric;
    std::string serr;
    if (!session->start(sample.canonical, cfg, &serr)) {
        err = "session start failed: " + serr;
        return false;
    }
    SolveStatus status = SolveStatus::Running;
    int guard = 0;
    while (status == SolveStatus::Running && ++guard < 1000) status = session->step(2000000);
    if (status != SolveStatus::Done) {
        err = "session did not finish (" + session->error() + ")";
        return false;
    }
    const PuzzleSolveResult& r = session->result();
    if (!r.ok || !r.verified || !r.complete || !r.solved) {
        err = "session result flags wrong" + (r.error.empty() ? "" : (": " + r.error));
        return false;
    }
    if (r.method != mc.method || r.inputState != sample.canonical) {
        err = "session result method/inputState mismatch";
        return false;
    }
    if (r.plan != mc.expectedStages || r.stages.size() != mc.expectedStages.size()) {
        err = "session plan/stage count mismatch";
        return false;
    }
    State cur;
    std::string perr;
    if (!parseState(sample.canonical, sample.size, cur, &perr)) {
        err = "sample state parse failed: " + perr;
        return false;
    }
    const Geometry& g = geometry(sample.size);
    std::vector<uint8_t> scratch;
    std::vector<Move> concatenated;
    int htm = 0, qtm = 0;
    for (size_t i = 0; i < r.stages.size(); ++i) {
        const PuzzleStageResult& st = r.stages[i];
        if (st.id != mc.expectedStages[i] || st.name.empty() || st.alg.empty() != st.moves.empty()) {
            err = "session stage metadata mismatch on '" + st.id + "'";
            return false;
        }
        std::vector<Move> moves;
        if (!parseMoves(st.alg, sample.size, moves, &perr)) {
            err = "session stage alg parse failed: " + perr;
            return false;
        }
        if (formatMoves(moves) != st.alg || moves.size() != st.moves.size()) {
            err = "session stage alg/move list mismatch";
            return false;
        }
        int shtm = 0, sqtm = 0;
        for (const Move& mv : moves) {
            shtm += 1;
            sqtm += mv.power == 2 ? 2 : 1;
            concatenated.push_back(mv);
        }
        if (st.htm != shtm || st.qtm != sqtm) {
            err = "session stage metric mismatch";
            return false;
        }
        applyMovesFast(cur, moves, g, scratch);
        std::string gerr;
        bool goalOk = mc.isCube2 ? stageGoal2(cur, mc.method, st.id, gerr)
                                 : cubeNStageGoal(cur, mc.method, st.id, &gerr);
        if (!goalOk) {
            err = "session stage goal '" + st.id + "' failed: " + gerr;
            return false;
        }
        htm += shtm;
        qtm += sqtm;
    }
    if (concatenated.size() != r.moves.size() ||
        r.nodes != concatenated.size() + r.stages.size()) {
        err = "session move list/node count mismatch";
        return false;
    }
    if (r.solution != formatMoves(concatenated) || r.htm != htm || r.qtm != qtm) {
        err = "session aggregate solution/metric mismatch";
        return false;
    }
    if (!cur.isSolvedForSize()) {
        err = "session replay did not solve the state";
        return false;
    }
    return true;
}

struct MethodStats {
    uint64_t attempts = 0;
    uint64_t duplicates = 0;
    uint64_t skippedSolved = 0;
    uint64_t failures = 0;
    int maxMoves = 0;
    double totalMoves = 0.0;
    double solveMs = 0.0;
    double loopMs = 0.0;
    uint64_t sizeCounts[16] = {0};
    int metricCounts[2] = {0, 0}; // htm, qtm
};

void runMethod(const MethodCase& mc, int states, uint64_t baseSeed) {
    warmupMethod(mc, baseSeed);
    Rng rng{mixSeed(mc.label, baseSeed)};
    std::unordered_set<std::string> seen;
    seen.reserve(static_cast<size_t>(states) * 2 + 32);
    std::vector<uint8_t> scratch;
    std::vector<SampleState> samples;
    MethodStats stats;
    const int maxSamples = 3;

    auto t0 = std::chrono::steady_clock::now();
    int collected = 0;
    const uint64_t maxAttempts = static_cast<uint64_t>(states) * 20ULL + 100000ULL;
    while (collected < states) {
        if (stats.attempts >= maxAttempts) {
            failLog(mc.label + ": could not collect " + std::to_string(states) +
                    " distinct states after " + std::to_string(stats.attempts) + " attempts");
            break;
        }
        int sizeIndex = static_cast<int>(stats.attempts % mc.sizes.size());
        int N = mc.sizes[static_cast<size_t>(sizeIndex)];
        State state = randomState(N, rng, scratch);
        ++stats.attempts;
        if (state.isSolvedForSize()) {
            ++stats.skippedSolved;
            continue;
        }
        std::string canonical = stateToString(state);
        if (!seen.insert(canonical).second) {
            ++stats.duplicates;
            continue;
        }
        std::string metric = (mc.isCube2 && mc.alternateMetric)
                                 ? ((collected % 2 == 0) ? "htm" : "qtm")
                                 : "";
        int moveCount = 0;
        std::string err;
        bool ok = solveCaseState(mc, state, metric, stats.solveMs, moveCount, err);
        ++gChecks;
        ++collected;
        if (!ok) {
            ++stats.failures;
            failLog(mc.label + " size " + std::to_string(N) + " state #" +
                    std::to_string(collected - 1) + " (" + canonical + "): " + err);
        } else {
            ++gVerifiedStates;
        }
        ++stats.sizeCounts[N < 16 ? N : 15];
        if (mc.alternateMetric) {
            if (metric == "htm") ++stats.metricCounts[0];
            else ++stats.metricCounts[1];
        }
        stats.maxMoves = std::max(stats.maxMoves, moveCount);
        stats.totalMoves += static_cast<double>(moveCount);
        if (static_cast<int>(samples.size()) < maxSamples) {
            samples.push_back(SampleState{N, canonical, metric});
        }
    }
    auto t1 = std::chrono::steady_clock::now();
    stats.loopMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    gChecks += seen.size();

    for (const SampleState& sample : samples) {
        std::string err;
        bool ok = verifySessionSample(mc, sample, err);
        ++gChecks;
        if (!ok) {
            failLog(mc.label + " session sample size " + std::to_string(sample.size) + ": " + err);
        } else {
            ++gSessionChecks;
        }
    }

    const double avgMoves = collected > 0 ? stats.totalMoves / static_cast<double>(collected) : 0.0;
    const double usPerState =
        collected > 0 ? stats.solveMs * 1000.0 / static_cast<double>(collected) : 0.0;
    std::printf("  %-16s states=%d distinct=%zu attempts=%llu dup=%llu maxMoves=%d avgMoves=%.1f "
                "solve=%.1fms (%.3f ms/state) loop=%.1fms%s",
                mc.label.c_str(), collected, seen.size(),
                static_cast<unsigned long long>(stats.attempts),
                static_cast<unsigned long long>(stats.duplicates), stats.maxMoves, avgMoves,
                stats.solveMs, usPerState / 1000.0, stats.loopMs, mc.beta ? " [beta]" : "");
    if (mc.sizes.size() > 1) {
        std::printf(" sizes=");
        bool first = true;
        for (int N : mc.sizes) {
            if (!first) std::printf(",");
            first = false;
            std::printf("%d:%llu", N,
                        static_cast<unsigned long long>(stats.sizeCounts[N < 16 ? N : 15]));
        }
    }
    if (mc.alternateMetric)
        std::printf(" htm=%d qtm=%d", stats.metricCounts[0], stats.metricCounts[1]);
    std::printf("\n");
    std::fflush(stdout);
}

} // namespace

int main(int argc, char** argv) {
    int states = 10000;
    uint64_t seed = 0x5eedc0de1234ULL;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--states") == 0 && i + 1 < argc) {
            states = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--seed") == 0 && i + 1 < argc) {
            seed = std::strtoull(argv[++i], nullptr, 0);
        } else if (std::strcmp(argv[i], "--help") == 0) {
            std::printf("usage: cube_soak_tests [--states N] [--seed S]   (default 10000)\n");
            return 0;
        } else {
            std::fprintf(stderr, "cube_soak_tests: unknown argument '%s'\n", argv[i]);
            return 2;
        }
    }
    if (states < 1) {
        std::fprintf(stderr, "cube_soak_tests: --states must be >= 1\n");
        return 2;
    }
    const auto cases = makeMethodCases();
    std::printf("Cube family soak: %d distinct states per method across %zu methods (seed=%llu)\n",
                states, cases.size(), static_cast<unsigned long long>(seed));
    for (const MethodCase& mc : cases) runMethod(mc, states, seed);
    std::printf("Cube soak summary: %llu states verified, %llu session checks, %d failures\n",
                static_cast<unsigned long long>(gVerifiedStates),
                static_cast<unsigned long long>(gSessionChecks), gFailures);
    return gFailures == 0 ? 0 : 1;
}
