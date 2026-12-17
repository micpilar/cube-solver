#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace cube {

// Structured progress event shared by CLI, WASM and tests.
struct Progress {
    std::string kind = "search";   // table | search | stage | done | error
    std::string stageId;
    std::string stageName;
    std::string phase;
    std::string message;
    int stageIndex = 0;
    int stageCount = 0;
    int depth = 0;
    int bound = 0;
    uint64_t nodes = 0;
    double nodesPerSec = 0.0;
    double elapsedMs = 0.0;
    uint64_t tableDone = 0;
    uint64_t tableTotal = 0;
    int solutions = 0;
    bool done = false;
    bool cancelled = false;
};

enum class SolveStatus { Running, Done, Cancelled, Error };

struct StageReport {
    std::string id;
    std::string name;
    std::string alg;        // formatted stage moves
    std::vector<int> moves; // tokens (physical frame, rotations removed)
    std::string caseName;   // algorithm/case identifier when applicable
    std::string note;       // fallback explanation etc.
    bool fallback = false;
    uint64_t nodes = 0;
    double elapsedMs = 0.0;
    int htm = 0;
    int qtm = 0;
};

struct Solution {
    bool ok = false;
    std::vector<StageReport> stages;
    std::vector<int> moves; // concatenated verified solution
    int htm = 0;
    int qtm = 0;
    bool verified = false;
    uint64_t nodes = 0;
    double elapsedMs = 0.0;
};

// Resumable BFS distance table. Initialised with goal states at distance 0,
// then expanded layer by layer in bounded work slices.
struct DistanceTable {
    uint32_t numStates = 0;
    std::vector<uint8_t> dist;
    std::vector<uint32_t> frontier;
    std::vector<uint32_t> next;
    size_t cursor = 0;
    uint8_t depth = 0;
    uint32_t visited = 0;
    bool started = false;
    bool done = false;

    static constexpr uint8_t UNREACHED = 0xFF;

    void init(uint32_t n, const std::vector<uint32_t>& goals) {
        numStates = n;
        dist.assign(n, UNREACHED);
        frontier.clear();
        next.clear();
        cursor = 0;
        depth = 0;
        visited = 0;
        started = true;
        done = false;
        for (uint32_t g : goals) {
            if (g >= n) continue;
            if (dist[g] == UNREACHED) {
                dist[g] = 0;
                frontier.push_back(g);
                ++visited;
            }
        }
        if (frontier.empty()) done = true;
    }

    // expand(state, out) must fill out[0..numMoves-1] with neighbour states.
    // Returns work units consumed. Budget is charged per transition examined.
    template <class Expand>
    uint64_t step(Expand&& expand, uint64_t workBudget, int numMoves) {
        if (done || !started) return 0;
        uint64_t work = 0;
        const uint8_t nextDepth = static_cast<uint8_t>(depth + 1);
        while (cursor < frontier.size() && work < workBudget) {
            uint32_t s = frontier[cursor++];
            uint32_t out[32];
            expand(s, out);
            work += static_cast<uint64_t>(numMoves);
            for (int m = 0; m < numMoves; ++m) {
                uint32_t ns = out[m];
                if (ns < numStates && dist[ns] == UNREACHED) {
                    dist[ns] = nextDepth;
                    next.push_back(ns);
                    ++visited;
                }
            }
        }
        if (cursor >= frontier.size()) {
            frontier.swap(next);
            next.clear();
            cursor = 0;
            ++depth;
            if (frontier.empty()) done = true;
        }
        return work;
    }
};

struct Timer {
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    double ms() const {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    }
};

} // namespace cube
