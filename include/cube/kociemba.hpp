#pragma once

#include "cube/cube.hpp"
#include "cube/search.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace cube {

enum class Metric { HTM, QTM };
enum class OptimalMode { Fast, ProvenOptimal };

struct KociembaOption {
    Metric metric = Metric::HTM;
    OptimalMode mode = OptimalMode::Fast;
};

// Coordinates for the two-phase algorithm.
uint16_t encodeTwist(const Cube& c);
Cube decodeTwist(uint16_t t);
uint16_t encodeFlip(const Cube& c);
Cube decodeFlip(uint16_t f);
uint16_t encodeSlice(const Cube& c);
Cube decodeSlice(uint16_t s);
uint32_t encodeCornerPerm(const Cube& c);
Cube decodeCornerPerm(uint32_t p);
uint32_t encodeUDPerm(const Cube& c);
Cube decodeUDPerm(uint32_t p);
uint8_t encodeSlicePerm(const Cube& c);
Cube decodeSlicePerm(uint8_t p);

struct KociembaTables {
    bool coordsReady = false;
    std::vector<std::array<uint16_t, 18>> twistMove;
    std::vector<std::array<uint16_t, 18>> flipMove;
    std::vector<std::array<uint16_t, 18>> sliceMove;
    std::vector<std::array<uint16_t, 10>> cpMove;
    std::vector<std::array<uint16_t, 10>> epMove;
    std::vector<std::array<uint8_t, 10>> spMove;

    bool tablesReady = false;
    DistanceTable tsTable;    // twist x slice
    DistanceTable fsTable;    // flip x slice
    DistanceTable cpSpTable;  // cp x slice perm
    DistanceTable epSpTable;  // ud edge perm x slice perm
    int buildPhase = 0;
    uint64_t totalWork = 0;

    void ensureCoords();
    uint64_t stepBuild(uint64_t workBudget);
    bool distReady() const { return tablesReady; }
    uint64_t tableStatesTotal() const;
    uint64_t tableStatesDone() const;
    static constexpr int PHASE2_MOVES[10] = {0, 1, 2, 9, 10, 11, 4, 7, 13, 16};

    int h1(uint16_t twist, uint16_t flip, uint16_t slice) const;
    int h2(uint16_t cp, uint16_t ep, uint8_t sp) const;
};

std::shared_ptr<KociembaTables> kociembaTables();

// Binary cache for the four Kociemba distance tables (versioned + checksummed).
// Loading a valid cache makes kociembaTables() ready immediately.
bool loadKociembaCache(const std::string& path, std::string* err = nullptr);
bool saveKociembaCache(const std::string& path, std::string* err = nullptr);

class KociembaSession {
public:
    KociembaSession();
    void start(const Cube& state, const KociembaOption& opt);
    SolveStatus step(uint64_t nodeBudget);
    void cancel() { cancelled_ = true; }
    const Progress& progress() const { return progress_; }
    const Solution& solution() const { return solution_; }
    const std::string& error() const { return error_; }
    bool tablesReady() const { return tablesReady_; }
    double elapsedMs() const { return timer_.ms(); }

private:
    struct P1Frame {
        uint16_t twist = 0, flip = 0, slice = 0;
        uint16_t rem = 0;
        uint8_t move = 0, nextMove = 0;
    };
    struct P2Frame {
        uint16_t cp = 0, ep = 0;
        uint16_t rem = 0;
        uint8_t sp = 0, moveJ = 0, nextMove = 0;
    };

    void startP1(uint16_t twist, uint16_t flip, uint16_t slice, int costLimit);
    void startP1Optimal(uint16_t twist, uint16_t flip, uint16_t slice, int totalBudget);
    void startP2(uint16_t cp, uint16_t ep, uint8_t sp, int costLimit, int prevFace);
    int runP1(uint64_t& budget, bool& exhausted);
    int runP2(uint64_t& budget, bool& exhausted);
    void computeLeafPhase2();
    void finishSuccess();
    int moveCost(int token) const {
        if (opt_.metric == Metric::HTM) return 1;
        return (token % 3 == 1) ? 2 : 1;
    }
    int p2MoveCost(int j) const { return moveCost(KociembaTables::PHASE2_MOVES[j]); }

    KociembaOption opt_;
    std::shared_ptr<KociembaTables> tables_;
    bool tablesReady_ = false;
    bool cancelled_ = false;
    bool finished_ = false;
    std::string error_;
    Progress progress_;
    Solution solution_;
    Timer timer_;
    uint64_t nodes_ = 0;
    Cube startCube_;

    uint16_t rootTwist_ = 0, rootFlip_ = 0, rootSlice_ = 0;
    uint16_t rootCp_ = 0, rootEp_ = 0;
    uint8_t rootSp_ = 0;
    bool rootInG1_ = false;

    // Phase 1 state.
    bool p1Active_ = false;
    int p1DepthLimit_ = 0;
    uint16_t p1RootTw_ = 0, p1RootFl_ = 0, p1RootSl_ = 0;
    uint8_t p1RootNext_ = 0;
    std::vector<P1Frame> p1_;
    std::vector<int> p1Path_;
    bool leafPending_ = false;
    bool leafRoot_ = false;
    uint16_t leafTwist_ = 0, leafFlip_ = 0, leafSlice_ = 0;
    uint16_t leafCp_ = 0, leafEp_ = 0;
    uint8_t leafSp_ = 0;
    int leafPrevFace_ = -1;
    uint16_t leafRem_ = 0;

    // Phase 2 state.
    bool p2Active_ = false;
    int p2DepthLimit_ = 0;
    uint16_t p2RootCp_ = 0, p2RootEp_ = 0;
    uint8_t p2RootSp_ = 0;
    uint8_t p2RootNext_ = 0;
    int p2BoundaryPrevFace_ = -1;
    std::vector<P2Frame> p2_;
    std::vector<uint8_t> p2Path_;

    // Mode control.
    bool inPhase2_ = false;
    bool phase1Started_ = false;
    bool phase2Started_ = false;
    int totalBound_ = -1;
    bool optimalStarted_ = false;
    bool p1OptimalMode_ = false;
    int p2Origin_ = 0; // 0=fast, 1=optimal root-in-G1, 2=optimal leaf
};

bool solveKociembaSync(const Cube& state, const KociembaOption& opt, std::vector<int>& solution,
                       Solution* outReport = nullptr, std::string* err = nullptr);

} // namespace cube
