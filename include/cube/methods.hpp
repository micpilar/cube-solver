#pragma once

#include "cube/cube.hpp"

#include <string>
#include <vector>

namespace cube {

struct MethodResult {
    bool ok = false;
    std::vector<int> moves;
    std::string note;
    uint64_t nodes = 0;
    std::string error;
};

// ---- State predicates (canonical frame, centres solved) ----
bool crossSolved(const Cube& c);          // D cross: pieces 4..7 at 4..7, oriented
bool eoLineSolved(const Cube& c);         // all edges oriented, DF(5) at 5, DB(7) at 7
bool eoCrossSolved(const Cube& c);        // cross solved + all edges oriented
bool f2lComplete(const Cube& c);          // cross + 4 slots (edges 8..11, corners 4..7)
bool fbSolved(const Cube& c);             // left 1x2x3 block
bool sbSolved(const Cube& c);             // right 1x2x3 block
bool blocksSolved(const Cube& c);         // both Roux blocks

// Heuristic distances for choosing a colour-neutral frame.
int crossFrameDistance(const Cube& c);
int eoLineFrameDistance(const Cube& c);   // 255 if unreachable
int fbFrameDistance(const Cube& c);
int petrusFrameDistance(const Cube& c);   // 2x2x2 block heuristic

// ---- Stage solvers, all in canonical centre-solved frame ----
MethodResult solveCrossStage(const Cube& start);
// order: slots to solve in sequence, e.g. {0,1,2,3} or {1,2,3}.
// zzMode enforces all edges oriented and uses the ZZ F2L table.
MethodResult solveF2LStage(const Cube& start, const std::vector<int>& order, bool zzMode);

MethodResult solveFBStage(const Cube& start);
MethodResult solveSBStage(const Cube& start);
MethodResult solveCMLLStage(const Cube& start);
// variant: full, eo, ulur, l4e
MethodResult solveLSEStage(const Cube& start, const std::string& variant);
bool lseStageGoal(const Cube& c, const std::string& variant);

MethodResult solveEOLineStage(const Cube& start);
MethodResult solveEOCrossStage(const Cube& start);

MethodResult solvePetrusBlock222(const Cube& start);
MethodResult solvePetrusBlock223(const Cube& start);
MethodResult solvePetrusEO(const Cube& start);
// Place the remaining D-cross edge (DF) with block-preserving EO-safe macros,
// turning a Petrus 2x2x3+EO state into an EOCross state.
MethodResult solvePetrusCrossEdge(const Cube& start);
MethodResult solvePetrusF2L(const Cube& start);

// Multi-solution search: enumerate several valid solutions for an early
// branching stage (optimal alternatives plus deliberately non-optimal ones).
enum class BranchStage { Cross, FB, EOLine, EOCross, Petrus222 };
std::vector<MethodResult> enumerateStageCandidates(BranchStage stage, const Cube& start,
                                                   int maxCandidates);

// Blindfolded solver (OP edges/corners or M2 edges + OP corners).
struct BldResult {
    bool ok = false;
    std::string method;
    std::vector<int> moves;
    std::string memo;
    std::string edgeMemo;
    std::string cornerMemo;
    int edgeLetters = 0;
    int cornerLetters = 0;
    bool parity = false;
    std::vector<std::string> groups;
    std::string error;
};
BldResult solveBlindfolded(const Cube& start, bool m2Edges);

// Utilities shared with the pipeline.
Cube applyMoves(const Cube& c, const std::vector<int>& moves);
int rotationOrientationX2();
int rotationOrientationY2();

} // namespace cube
