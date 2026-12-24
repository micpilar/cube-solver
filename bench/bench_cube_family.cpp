// In-process native benchmark for the cube-family solvers (2x2, 4x4, NxN).
//
// Usage:
//   cube_family_bench [--states N] [--seed S] [--nxn-sizes 3,4,5] [--only TEXT]
//
// States are generated directly with random layer moves (no scramble parsing)
// so the measured solve latency excludes input generation. Tables/models are
// warmed up before timing, and each preset also reports the warm-up cost.
#include "cube/cube2_solver.hpp"
#include "cube/nxn.hpp"
#include "cube/nxn_solver.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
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
        length = 8 + static_cast<int>(rng.next() % 12);
        if (rng.next() % 19 == 0) length += 10;
    } else {
        length = 12 + static_cast<int>(rng.next() % (8 * N + 4));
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

struct Preset {
    std::string label;
    std::string method;
    bool isCube2 = false;
    bool alternateMetric = false;
    bool beta = false;
    std::vector<int> sizes;
    std::vector<std::string> stages;
};

std::vector<Preset> makePresets(const std::vector<int>& nxnSizes) {
    std::vector<Preset> v;
    v.push_back({"2x2 optimal", "optimal", true, true, false, {2}, {"optimal"}});
    v.push_back({"2x2 ortega", "ortega", true, false, false, {2}, {"face", "oll", "pbl"}});
    v.push_back({"2x2 lbl", "lbl", true, false, false, {2}, {"first_layer", "oll", "pll"}});
    v.push_back({"4x4 reduction", "reduction", false, false, false, {4},
                 {"centers", "edge_pairing", "three_by_three"}});
    v.push_back({"4x4 yau", "yau", false, false, true, {4},
                 {"first_centers", "cross_edges", "remaining_centers", "edge_pairing",
                  "three_by_three"}});
    v.push_back({"nxn reduction", "reduction", false, false, false, nxnSizes,
                 {"centers", "edge_pairing", "reduce_to_3x3"}});
    v.push_back({"nxn yau", "yau", false, false, true, nxnSizes,
                 {"first_centers", "cross_edges", "remaining_centers", "edge_pairing",
                  "three_by_three"}});
    v.push_back({"nxn beginner", "beginner", false, false, false, nxnSizes,
                 {"centers", "edge_pairing", "three_by_three"}});
    return v;
}

struct SolveOutcome {
    bool ok = false;
    double wallMs = 0;
    int moves = 0;
    std::string error;
};

SolveOutcome solveState(const Preset& p, const State& state, const std::string& metric) {
    SolveOutcome out;
    auto t0 = std::chrono::steady_clock::now();
    std::vector<Move> moves;
    if (p.isCube2) {
        Cube2Options opts;
        opts.method = p.method;
        if (p.alternateMetric) opts.metric = metric;
        Cube2Result res = solveCube2Sync(state, opts);
        auto t1 = std::chrono::steady_clock::now();
        out.wallMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
        if (!res.ok || res.cancelled || !res.error.empty()) {
            out.error = res.error.empty() ? "cancelled" : res.error;
            return out;
        }
        moves = res.moves;
    } else {
        ReductionOptions opts;
        opts.method = p.method;
        opts.thirdStageId = p.stages.back();
        ReductionResult res = solveNxNSync(state, opts);
        auto t1 = std::chrono::steady_clock::now();
        out.wallMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
        if (!res.ok || res.cancelled || !res.error.empty()) {
            out.error = res.error.empty() ? "cancelled" : res.error;
            return out;
        }
        moves = res.moves;
    }
    State replay = state;
    std::vector<uint8_t> scratch;
    applyMovesFast(replay, moves, geometry(state.N), scratch);
    if (!replay.isSolvedForSize()) {
        out.error = "solution did not solve state";
        return out;
    }
    out.ok = true;
    out.moves = static_cast<int>(moves.size());
    return out;
}

double percentile(const std::vector<double>& sorted, double q) {
    if (sorted.empty()) return 0.0;
    size_t idx = static_cast<size_t>(std::ceil(q * static_cast<double>(sorted.size()))) - 1;
    if (idx >= sorted.size()) idx = sorted.size() - 1;
    return sorted[idx];
}

double median(const std::vector<double>& sorted) {
    if (sorted.empty()) return 0.0;
    size_t n = sorted.size();
    return n % 2 ? sorted[n / 2] : 0.5 * (sorted[n / 2 - 1] + sorted[n / 2]);
}

std::vector<int> parseSizes(const char* text) {
    std::vector<int> sizes;
    std::string s = text ? text : "";
    size_t pos = 0;
    while (pos < s.size()) {
        size_t comma = s.find(',', pos);
        if (comma == std::string::npos) comma = s.size();
        std::string part = s.substr(pos, comma - pos);
        int n = std::atoi(part.c_str());
        if (n >= 2) sizes.push_back(n);
        pos = comma + 1;
    }
    if (sizes.empty()) sizes = {3, 4, 5};
    return sizes;
}

} // namespace

int main(int argc, char** argv) {
    int states = 1000;
    uint64_t seed = 0x5eedc0de1234ULL;
    std::vector<int> nxnSizes = {3, 4, 5};
    std::string only;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--states") == 0 && i + 1 < argc) {
            states = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--seed") == 0 && i + 1 < argc) {
            seed = std::strtoull(argv[++i], nullptr, 0);
        } else if (std::strcmp(argv[i], "--nxn-sizes") == 0 && i + 1 < argc) {
            nxnSizes = parseSizes(argv[++i]);
        } else if (std::strcmp(argv[i], "--only") == 0 && i + 1 < argc) {
            only = argv[++i];
        } else if (std::strcmp(argv[i], "--help") == 0) {
            std::printf(
                "usage: cube_family_bench [--states N] [--seed S] "
                "[--nxn-sizes 3,4,5] [--only TEXT]\n");
            return 0;
        } else {
            std::fprintf(stderr, "cube_family_bench: unknown argument '%s'\n", argv[i]);
            return 2;
        }
    }
    if (states < 1) {
        std::fprintf(stderr, "cube_family_bench: --states must be >= 1\n");
        return 2;
    }

    const auto presets = makePresets(nxnSizes);
    int failures = 0;
    for (const Preset& p : presets) {
        if (!only.empty() && p.label.find(only) == std::string::npos) continue;
        Rng warmRng{mixSeed(p.label + "/warmup", seed)};
        std::vector<uint8_t> scratch;
        double warmupMs = 0.0;
        int warmupStates = 0;
        for (int N : p.sizes) {
            for (int k = 0; k < 2; ++k) {
                State s = randomState(N, warmRng, scratch);
                if (s.isSolvedForSize()) continue;
                std::string metric =
                    (p.isCube2 && p.alternateMetric && k % 2 == 1) ? "qtm" : "htm";
                SolveOutcome o = solveState(p, s, metric);
                warmupMs += o.wallMs;
                ++warmupStates;
                if (!o.ok) {
                    ++failures;
                    std::fprintf(stderr, "FAIL warmup %s: %s\n", p.label.c_str(),
                                 o.error.c_str());
                }
            }
        }

        Rng rng{mixSeed(p.label, seed)};
        std::unordered_set<std::string> seen;
        seen.reserve(static_cast<size_t>(states) * 2 + 32);
        std::vector<double> walls;
        walls.reserve(static_cast<size_t>(states));
        double totalMs = 0.0;
        double totalMoves = 0.0;
        int maxMoves = 0;
        uint64_t attempts = 0;
        uint64_t sizeCounts[16] = {};
        int htmCount = 0, qtmCount = 0;
        int lastSize = 0;
        int collected = 0;
        const uint64_t maxAttempts = static_cast<uint64_t>(states) * 20ULL + 100000ULL;
        while (collected < states && attempts < maxAttempts) {
            int N = p.sizes[static_cast<size_t>(attempts % p.sizes.size())];
            ++attempts;
            State s = randomState(N, rng, scratch);
            if (s.isSolvedForSize()) {
                continue;
            }
            std::string canonical = stateToString(s);
            if (!seen.insert(canonical).second) continue;
            std::string metric =
                (p.isCube2 && p.alternateMetric) ? ((collected % 2 == 0) ? "htm" : "qtm") : "";
            SolveOutcome o = solveState(p, s, metric);
            ++collected;
            if (!o.ok) {
                ++failures;
                std::fprintf(stderr, "FAIL %s state #%d size %d: %s\n", p.label.c_str(),
                             collected - 1, N, o.error.c_str());
                continue;
            }
            walls.push_back(o.wallMs);
            totalMs += o.wallMs;
            totalMoves += static_cast<double>(o.moves);
            maxMoves = std::max(maxMoves, o.moves);
            if (N < 16) ++sizeCounts[N];
            else ++sizeCounts[15];
            if (p.alternateMetric) {
                if (metric == "htm") ++htmCount;
                else ++qtmCount;
            }
            lastSize = N;
        }
        (void)lastSize;
        std::sort(walls.begin(), walls.end());
        const double avgMs = walls.empty() ? 0.0 : totalMs / static_cast<double>(walls.size());
        const double avgMoves = walls.empty() ? 0.0 : totalMoves / static_cast<double>(walls.size());
        std::printf(
            "%-15s states=%d warmup=%.2fms/%d avg=%.3fms median=%.3fms p95=%.3fms "
            "avgMoves=%.1f maxMoves=%d",
            p.label.c_str(), static_cast<int>(walls.size()), warmupMs, warmupStates, avgMs,
            median(walls), percentile(walls, 0.95), avgMoves, maxMoves);
        if (p.sizes.size() > 1) {
            std::printf(" sizes=");
            bool first = true;
            for (int N : p.sizes) {
                if (!first) std::printf(",");
                first = false;
                std::printf("%d:%llu", N,
                            static_cast<unsigned long long>(
                                sizeCounts[N < 16 ? N : 15]));
            }
        }
        if (p.alternateMetric) std::printf(" htm=%d qtm=%d", htmCount, qtmCount);
        if (p.beta) std::printf(" [beta]");
        std::printf("\n");
        std::fflush(stdout);
    }
    std::printf("Cube-family benchmark failures: %d\n", failures);
    return failures == 0 ? 0 : 1;
}
