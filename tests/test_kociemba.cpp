#include "cube/cube.hpp"
#include "cube/kociemba.hpp"

#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

using namespace cube;

static int failures = 0;
#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                                  \
        }                                                                                \
    } while (0)

static Cube applyStr(const Cube& start, const std::string& alg) {
    std::vector<int> toks;
    std::string err;
    if (!parseAlg(alg, toks, &err)) {
        std::fprintf(stderr, "bad alg %s: %s\n", alg.c_str(), err.c_str());
        ++failures;
        return start;
    }
    Cube c = start;
    for (int t : toks) c = applyTransform(c, tokenMove(t));
    return c;
}

int main() {
    // Coordinate round trips.
    uint64_t rng = 987654321;
    auto rnd = [&]() { rng = rng * 6364136223846793005ull + 1442695040888963407ull; return rng >> 33; };
    for (int i = 0; i < 200; ++i) {
        Cube c = Cube::solved();
        for (int k = 0; k < 30; ++k) c = applyTransform(c, tokenMove(static_cast<int>(rnd() % 18)));
        CHECK(encodeTwist(decodeTwist(encodeTwist(c))) == encodeTwist(c));
        CHECK(encodeFlip(decodeFlip(encodeFlip(c))) == encodeFlip(c));
        CHECK(encodeSlice(decodeSlice(encodeSlice(c))) == encodeSlice(c));
        CHECK(encodeCornerPerm(decodeCornerPerm(encodeCornerPerm(c))) == encodeCornerPerm(c));
        CHECK(encodeUDPerm(decodeUDPerm(encodeUDPerm(c))) == encodeUDPerm(c));
        CHECK(encodeSlicePerm(decodeSlicePerm(encodeSlicePerm(c))) == encodeSlicePerm(c));
    }
    CHECK(encodeSlice(Cube::solved()) == 0);
    CHECK(encodeCornerPerm(Cube::solved()) == 0);
    CHECK(encodeUDPerm(Cube::solved()) == 0);
    CHECK(encodeSlicePerm(Cube::solved()) == 0);

    auto t0 = std::chrono::steady_clock::now();
    {
        KociembaTables probe;
        probe.ensureCoords();
    }
    auto t1 = std::chrono::steady_clock::now();
    std::printf("coord tables: %.1f ms\n", std::chrono::duration<double, std::milli>(t1 - t0).count());

    auto tables = kociembaTables();
    KociembaSession warm;
    warm.start(Cube::solved(), {});
    while (!warm.tablesReady()) {
        SolveStatus st = warm.step(500000);
        if (st != SolveStatus::Running) break;
    }
    auto t2 = std::chrono::steady_clock::now();
    std::printf("distance tables: %.1f ms (done=%llu/%llu)\n",
                std::chrono::duration<double, std::milli>(t2 - t1).count(),
                static_cast<unsigned long long>(tables->tableStatesDone()),
                static_cast<unsigned long long>(tables->tableStatesTotal()));

    CHECK(tables->distReady());

    struct Case { const char* name; const char* alg; };
    const Case cases[] = {
        {"R U R' U'", "R U R' U'"},
        {"superflip-ish", "U R2 F B R B2 R U2 L B2 R U' D' R2 F R' L B2 U2 F2"},
        {"T-perm", "R U R' U' R' F R2 U' R' U' R U R' F'"},
        {"long", "D2 R' B2 U2 L2 F2 D' L2 U R2 B2 U' B2 R' B' R F' U' L' D2 R2"},
    };
    for (const auto& cs : cases) {
        Cube state = applyStr(Cube::solved(), cs.alg);
        for (int mode = 0; mode < 2; ++mode) {
            if (mode == 1 && std::string(cs.name) != "R U R' U'") continue; // keep optimal proof test quick
            KociembaOption opt;
            opt.mode = mode == 0 ? OptimalMode::Fast : OptimalMode::ProvenOptimal;
            auto ts = std::chrono::steady_clock::now();
            std::vector<int> sol;
            Solution report;
            std::string err;
            bool ok = solveKociembaSync(state, opt, sol, &report, &err);
            auto te = std::chrono::steady_clock::now();
            if (!ok) {
                std::fprintf(stderr, "FAILED %s mode %d: %s\n", cs.name, mode, err.c_str());
                ++failures;
                continue;
            }
            Cube check = state;
            for (int t : sol) check = applyTransform(check, tokenMove(t));
            CHECK(check.isSolved());
            std::printf("%-14s mode=%-6s len=%2d htm=%2d qtm=%2d nodes=%llu time=%.1f ms verified=%d\n",
                        cs.name, mode == 0 ? "fast" : "optimal", static_cast<int>(sol.size()),
                        report.htm, report.qtm, static_cast<unsigned long long>(report.nodes),
                        std::chrono::duration<double, std::milli>(te - ts).count(),
                        report.verified ? 1 : 0);
            if (mode == 1 && std::string(cs.name) == "R U R' U'") CHECK(report.htm == 4);
        }
    }

    // QTM fast smoke test.
    {
        Cube state = applyStr(Cube::solved(), "R U R' U'");
        KociembaOption opt;
        opt.metric = Metric::QTM;
        opt.mode = OptimalMode::Fast;
        std::vector<int> sol;
        std::string err;
        bool ok = solveKociembaSync(state, opt, sol, nullptr, &err);
        CHECK(ok);
        Cube check = state;
        for (int t : sol) check = applyTransform(check, tokenMove(t));
        CHECK(check.isSolved());
        std::printf("QTM fast len=%zu qtm=%d\n", sol.size(), countQTM(sol));
    }

    // Resumability: solving in small slices gives same valid result.
    {
        Cube state = applyStr(Cube::solved(), "R U R' U'");
        KociembaOption opt;
        opt.mode = OptimalMode::Fast;
        KociembaSession s;
        s.start(state, opt);
        SolveStatus st = SolveStatus::Running;
        int calls = 0;
        while (st == SolveStatus::Running) {
            st = s.step(37);
            ++calls;
        }
        CHECK(st == SolveStatus::Done);
        CHECK(s.solution().verified);
        CHECK(calls > 5);
    }

    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::printf("kociemba tests passed\n");
    return 0;
}
