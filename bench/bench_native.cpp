// In-process native benchmark for the shared solver pipeline.
// Usage: bench_native <scrambles.txt> [main|proven|all]
// Outputs JSON with first-trial (cold lazy tables) and warm median/p95 timings.
// "main" runs the standard presets (plus Optimal Fast) on long scrambles;
// "proven" runs the proven-optimal presets on short scrambles.
#include "cube/cube.hpp"
#include "cube/pipeline.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

using namespace cube;

namespace {

struct Preset {
    const char* name;
    const char* suite;
    PlanConfig cfg;
};

std::vector<Preset> makePresets() {
    std::vector<Preset> v;
    const char* suite = "main";
    auto add = [&](const char* name, PlanConfig c) { v.push_back({name, suite, std::move(c)}); };

    {
        PlanConfig c;
        c.method = Method::CFOP;
        add("CFOP OLL->PLL", c);
    }
    {
        PlanConfig c;
        c.method = Method::CFOP;
        c.ollLooks = 2;
        c.pllLooks = 2;
        add("CFOP 2-look LL", c);
    }
    {
        PlanConfig c;
        c.method = Method::CFOP;
        c.llPlan = "coll_epll";
        add("CFOP COLL->EPLL", c);
    }
    {
        PlanConfig c;
        c.method = Method::CFOP;
        c.llPlan = "ollcp_epll";
        add("CFOP OLLCP->EPLL", c);
    }
    {
        PlanConfig c;
        c.method = Method::CFOP;
        c.llPlan = "zbls_zbll";
        add("CFOP ZBLS->ZBLL", c);
    }
    {
        PlanConfig c;
        c.method = Method::CFOP;
        c.llPlan = "wv";
        add("CFOP WV->PLL", c);
    }
    {
        PlanConfig c;
        c.method = Method::CFOP;
        c.llPlan = "vhls";
        add("CFOP VHLS->COLL->EPLL", c);
    }
    {
        PlanConfig c;
        c.method = Method::CFOP;
        c.neutrality = Neutrality::Full;
        add("CFOP full CN", c);
    }
    {
        PlanConfig c;
        c.method = Method::Roux;
        add("Roux", c);
        c.rouxEolr = true;
        add("Roux EOLR", c);
        c.rouxEolr = false;
        c.neutrality = Neutrality::Full;
        add("Roux full CN", c);
    }
    {
        PlanConfig c;
        c.method = Method::ZZ;
        add("ZZ EOLine", c);
        c.zzCross = true;
        add("ZZ EOCross", c);
    }
    {
        PlanConfig c;
        c.method = Method::Petrus;
        add("Petrus", c);
    }
    {
        PlanConfig c;
        c.method = Method::BLD;
        add("BLD M2/OP", c);
        c.bldM2Edges = false;
        add("BLD Old Pochmann", c);
    }
    {
        PlanConfig c;
        c.method = Method::Optimal;
        c.optimalMode = OptimalMode::Fast;
        c.metric = Metric::HTM;
        add("Optimal Fast HTM", c);
    }
    suite = "proven";
    {
        PlanConfig c;
        c.method = Method::Optimal;
        c.optimalMode = OptimalMode::ProvenOptimal;
        c.metric = Metric::HTM;
        add("Optimal Proven HTM", c);
    }
    {
        PlanConfig c;
        c.method = Method::Optimal;
        c.optimalMode = OptimalMode::ProvenOptimal;
        c.metric = Metric::QTM;
        add("Optimal Proven QTM", c);
    }
    return v;
}

double percentile(const std::vector<double>& sorted, double p) {
    if (sorted.empty()) return 0.0;
    size_t idx = static_cast<size_t>(std::ceil(p * static_cast<double>(sorted.size()))) - 1;
    if (idx >= sorted.size()) idx = sorted.size() - 1;
    return sorted[idx];
}

double median(const std::vector<double>& sorted) {
    if (sorted.empty()) return 0.0;
    size_t n = sorted.size();
    return n % 2 ? sorted[n / 2] : 0.5 * (sorted[n / 2 - 1] + sorted[n / 2]);
}

std::string jsonEscape(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '"' || c == '\\') out.push_back('\\');
        out.push_back(c);
    }
    return out;
}

} // namespace

int main(int argc, char** argv) {
    const std::string file = argc > 1 ? argv[1] : "bench/scrambles.txt";
    const std::string suiteArg = argc > 2 ? argv[2] : "all";
    if (suiteArg != "all" && suiteArg != "main" && suiteArg != "proven") {
        std::fprintf(stderr, "bench_native: unknown suite '%s'\n", suiteArg.c_str());
        return 1;
    }
    std::ifstream in(file);
    if (!in) {
        std::fprintf(stderr, "bench_native: cannot read %s\n", file.c_str());
        return 1;
    }
    std::vector<Cube> cubes;
    std::string line;
    while (std::getline(in, line)) {
        size_t a = line.find_first_not_of(" \t\r\n");
        if (a == std::string::npos || line[a] == '#') continue;
        size_t b = line.find_last_not_of(" \t\r\n");
        std::string scr = line.substr(a, b - a + 1);
        std::vector<int> tokens;
        std::string err;
        if (!parseAlg(scr, tokens, &err)) {
            std::fprintf(stderr, "bench_native: bad scramble '%s': %s\n", scr.c_str(), err.c_str());
            return 1;
        }
        cubes.push_back(applyMoves(Cube::solved(), tokens));
    }
    if (cubes.empty()) {
        std::fprintf(stderr, "bench_native: no scrambles in %s\n", file.c_str());
        return 1;
    }

    const auto presets = makePresets();
    std::printf("{\"trials\":%zu,\"presets\":[", cubes.size());
    bool firstOut = true;
    for (const auto& p : presets) {
        if (suiteArg != "all" && suiteArg != p.suite) continue;
        std::vector<double> walls, reportedMs;
        double firstMs = -1.0;
        uint64_t htmSum = 0, qtmSum = 0, nodeSum = 0, failures = 0, timed = 0;
        for (size_t i = 0; i < cubes.size(); ++i) {
            SolveSession s;
            std::string err;
            if (!s.start(cubes[i], p.cfg, &err)) {
                ++failures;
                continue;
            }
            const auto t0 = std::chrono::steady_clock::now();
            SolveStatus st = SolveStatus::Running;
            int guard = 0;
            while (st == SolveStatus::Running && ++guard < 100000) st = s.step(2000000);
            const auto t1 = std::chrono::steady_clock::now();
            const double wall = std::chrono::duration<double, std::milli>(t1 - t0).count();
            const Solution& sol = s.solution();
            bool ok = st == SolveStatus::Done && sol.ok && sol.verified &&
                      applyMoves(cubes[i], sol.moves).isSolved();
            if (!ok) {
                ++failures;
                continue;
            }
            if (i == 0) firstMs = wall;
            walls.push_back(wall);
            reportedMs.push_back(sol.elapsedMs);
            htmSum += static_cast<uint64_t>(sol.htm);
            qtmSum += static_cast<uint64_t>(sol.qtm);
            nodeSum += sol.nodes;
            ++timed;
        }
        std::sort(walls.begin(), walls.end());
        std::sort(reportedMs.begin(), reportedMs.end());
        if (!firstOut) std::printf(",");
        firstOut = false;
        std::printf(
            "{\"name\":\"%s\",\"timed\":%llu,\"failures\":%llu,\"firstMs\":%.3f,"
            "\"medianMs\":%.3f,\"p95Ms\":%.3f,\"reportedMedianMs\":%.3f,"
            "\"avgHtm\":%.1f,\"avgQtm\":%.1f,\"avgNodes\":%.0f}",
            jsonEscape(p.name).c_str(), static_cast<unsigned long long>(timed),
            static_cast<unsigned long long>(failures), firstMs, median(walls), percentile(walls, 0.95),
            median(reportedMs), timed ? static_cast<double>(htmSum) / static_cast<double>(timed) : 0.0,
            timed ? static_cast<double>(qtmSum) / static_cast<double>(timed) : 0.0,
            timed ? static_cast<double>(nodeSum) / static_cast<double>(timed) : 0.0);
    }
    std::printf("]}\n");
    return 0;
}
