#pragma once

// In-repo 2x2x2 solvers: optimal face-turn table, Ortega and layer-by-layer.
// All states are parameterised through the shared NxN engine at N = 2.

#include "cube/nxn.hpp"

#include <functional>
#include <string>
#include <vector>

namespace cube::nxn {

struct Cube2StageResult {
    std::string id;
    std::string name;
    std::vector<Move> moves;
    int htm = 0;
    int qtm = 0;
};

struct Cube2Options {
    std::string method = "optimal"; // optimal, ortega, lbl
    std::string metric = "htm";     // htm (face-turn metric) or qtm
    std::string llPlan;             // accepted for registry option compatibility
    std::function<bool()> cancelled;
};

struct Cube2Result {
    bool ok = false;
    bool cancelled = false;
    std::string error;
    std::vector<Move> moves;
    std::vector<Cube2StageResult> stages;
    int htm = 0;
    int qtm = 0;
};

Cube2Result solveCube2Sync(const State& state, const Cube2Options& opt = {});

// True when the physical state satisfies the natural, rotation-invariant goal
// of the given 2x2 stage (face / oll / pbl / first_layer / pll / optimal).
bool cube2StageGoal(const State& state, const std::string& stageId,
                    std::string* err = nullptr);

} // namespace cube::nxn
