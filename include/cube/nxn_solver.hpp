#pragma once

// Parameterised NxN reduction solver (N >= 3, arbitrary size).
//
// Reduction builds centres with pure centre 3-cycles, pairs all wing orbits by
// conjugation of pure wing 3-cycles plus parity slices, converts the reduced
// cube to the 3x3x3 engine and rewrites the 3x3x3 solution into fixed-frame
// outer face turns. All moves are derived in-repo from the NxN model.

#include "cube/nxn.hpp"

#include <functional>
#include <string>
#include <vector>

namespace cube::nxn {

struct SolveStage {
    std::string id;
    std::string name;
    std::vector<Move> moves;
};

struct ReductionOptions {
    std::string method = "reduction"; // reduction, beginner, yau
    // Overrides the final-stage id when the descriptor uses a different name
    // (4x4.yau/reduction use three_by_three, nxn.reduction uses reduce_to_3x3).
    std::string thirdStageId;
    // Parity handling for odd wing permutations on even/inner slices. When
    // false, states with an unreachable wing parity fail with an explicit error.
    bool parity = true;
    // Options for the final reduced 3x3x3 stage. "optimal" (or metric "qtm")
    // uses the optimal solver with the requested metric; the default fast/htm
    // route uses the staged CFOP solver.
    std::string metric = "htm";
    std::string optimalMode = "fast";
    // Return true to cancel. Called between solver steps.
    std::function<bool()> cancelled;
    // Called with stage index (0-based) whenever a stage starts.
    std::function<void(int, int, const std::string&, const std::string&)> onStage;
};

struct ReductionResult {
    bool ok = false;
    bool cancelled = false;
    std::string error;
    std::vector<Move> moves;
    std::vector<SolveStage> stages;
    int htm = 0;
    int qtm = 0;
};

// Solves any valid NxN state with N >= 3. The result is verified by replaying
// every returned move on the original state.
ReductionResult solveNxNSync(const State& state, const ReductionOptions& opt = {});

// Verifies the natural, rotation/canonical-frame stage goal for an NxN state
// (N >= 3). Supported ids are the registry stage ids for reduction/beginner
// (centers, edge_pairing, reduce_to_3x3/three_by_three) and Yau
// (first_centers, cross_edges, remaining_centers, edge_pairing, three_by_three).
bool cubeNStageGoal(const State& state, const std::string& method, const std::string& stageId,
                    std::string* err = nullptr);

// Solves a 3x3x3 cube state with a staged solver and rewrites the physical
// solution into outer face turns only. Exposed for tests.
bool solveReducedCube3(const State& reducedFacelets, int N, std::vector<Move>& outMoves,
                       std::string* err = nullptr, const std::string& metric = "htm",
                       const std::string& optimalMode = "fast");

// Helper exposed for tests: rewrites a 3x3 token sequence that has net identity
// centre action into equivalent fixed-frame outer face turns.
bool rewriteCube3SolutionToFaces(const std::vector<int>& tokens, std::vector<int>& outTokens,
                                 std::string* err = nullptr);

} // namespace cube::nxn
