#pragma once

// Multi-puzzle registry and generic session interfaces.
//
// The existing 3x3x3 engine keeps its own SolveSession/PlanConfig API. This
// header adds the shared puzzle/method registry used by the CLI, WASM bridge
// and web app, plus a puzzle-agnostic session/result interface. The 3x3 engine
// is exposed through a thin Cube3Adapter so existing solver code and the legacy
// JSON schema remain unchanged.

#include "cube/search.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace cube {

struct PuzzleStageDescriptor {
    std::string id;
    std::string name;
};

struct PuzzleMethodDescriptor {
    std::string id;
    std::string name;
    std::string description;
    std::vector<std::string> aliases;
    bool beta = false;
    bool implemented = false;
    std::vector<PuzzleStageDescriptor> stages;
    std::vector<std::string> stopAfter;
    std::vector<std::string> options;
};

struct PuzzleDescriptor {
    std::string id;
    std::string name;
    std::vector<std::string> aliases;
    bool implemented = false;
    bool arbitrarySize = false;
    uint64_t fixedSize = 0; // 2, 3, 4; 0 for nxn / non-cubes
    std::string notation;
    std::string stateFormat;
    std::vector<std::string> inputModes;
    std::string renderer;
    std::vector<PuzzleMethodDescriptor> methods;
};

struct PuzzleResolution {
    const PuzzleDescriptor* descriptor = nullptr;
    uint64_t size = 0;
};

const std::vector<PuzzleDescriptor>& puzzleDescriptors();
const PuzzleDescriptor* findPuzzleDescriptor(std::string_view id);
const PuzzleMethodDescriptor* findMethodDescriptor(const PuzzleDescriptor& puzzle,
                                                   std::string_view methodId);
const PuzzleMethodDescriptor* findMethodDescriptor(const std::string& puzzleId,
                                                   std::string_view methodId);

// Resolves a puzzle name/alias. Numeric aliases such as 5x5, 7x7x7 and the
// generic nxn name accept arbitrary N >= 2 (no fixed size cap). `explicitSize`
// is 0 when --size / size= was not supplied.
bool resolvePuzzle(std::string_view name, uint64_t explicitSize, PuzzleResolution& out,
                   std::string* err = nullptr);

// Machine-readable registry for `puzzles --json`, cs_puzzles_json and the web
// selector. Includes planned puzzles, beta flags and method metadata.
std::string puzzlesJson();

// ---------------------------------------------------------------------------
// Generic session interface

struct PuzzleRunConfig {
    std::string method; // empty = puzzle default
    std::string stopAfter;
    std::string singleStage;
    uint64_t size = 0; // explicit NxN size (0 = derive from puzzle alias/descriptor)
    uint64_t timeLimitMs = 0;
    uint64_t nodeLimit = 0;
    std::map<std::string, std::string> options; // extra puzzle-specific options
};

struct PuzzleStageResult {
    std::string id;
    std::string name;
    std::string alg;
    std::vector<std::string> moves;
    std::string caseName;
    std::string note;
    bool fallback = false;
    uint64_t nodes = 0;
    double elapsedMs = 0;
    int htm = 0;
    int qtm = 0;
};

struct PuzzleSolveResult {
    bool ok = false;
    bool verified = false;
    bool solved = false;
    bool complete = false;
    std::string error;
    std::string inputState;
    std::string method;
    std::string solution;
    std::vector<std::string> moves;
    std::vector<PuzzleStageResult> stages;
    std::vector<std::string> plan;
    int htm = 0;
    int qtm = 0;
    uint64_t nodes = 0;
    double elapsedMs = 0;
    int solutionsFound = 0;
};

struct PuzzlePlanInfo {
    std::vector<PuzzleStageDescriptor> stages;
    bool singleStage = false;
    bool truncated = false;
    std::string requestedStop;
    std::vector<PuzzleStageDescriptor> stopChoices;
};

class PuzzleSession {
public:
    virtual ~PuzzleSession() = default;

    // `canonicalState` is the puzzle's canonical state string (54 facelets for
    // 3x3, 25-char slot string for Square-1).
    virtual bool start(const std::string& canonicalState, const PuzzleRunConfig& config,
                       std::string* err = nullptr) = 0;
    virtual SolveStatus step(uint64_t workBudget = 4000000) = 0;
    virtual void cancel() = 0;
    virtual const Progress& progress() const = 0;
    virtual const PuzzleSolveResult& result() const = 0;
    virtual const PuzzlePlanInfo& plan() const = 0;
    virtual const std::string& error() const = 0;

    std::function<void(const Progress&)> onProgress;
};

// Builds a validated/resolved plan without starting a solve. The string form
// resolves `puzzleId` with `config.size` (aliases such as 5x5 carry a size).
bool buildPuzzlePlan(const std::string& puzzleId, const PuzzleRunConfig& config,
                     PuzzlePlanInfo& out, std::string* err = nullptr);
bool buildPuzzlePlan(const PuzzleResolution& resolution, const PuzzleRunConfig& config,
                     PuzzlePlanInfo& out, std::string* err = nullptr);

std::unique_ptr<PuzzleSession> createCube3Session();
std::unique_ptr<PuzzleSession> createSq1Session();
std::unique_ptr<PuzzleSession> createPuzzleSession(const std::string& puzzleId,
                                                   std::string* err = nullptr);
std::unique_ptr<PuzzleSession> createPuzzleSession(const PuzzleResolution& resolution,
                                                   std::string* err = nullptr);

// Parses and validates a puzzle state string / scramble into the puzzle's
// canonical state string. Square-1 accepts either a scramble or a canonical
// 25-character state; 3x3 accepts a scramble or a 54-character facelet string;
// cube-family puzzles accept a scramble, canonical state or (2x2) either.
bool parsePuzzleInput(const std::string& puzzleId, std::string_view text, bool allowEmpty,
                      std::string& canonicalState, std::string* err = nullptr,
                      bool* wasCanonicalState = nullptr);
bool parsePuzzleInput(const PuzzleResolution& resolution, std::string_view text, bool allowEmpty,
                      std::string& canonicalState, std::string* err = nullptr,
                      bool* wasCanonicalState = nullptr);

// Generates a random scramble in the puzzle's notation.
bool randomPuzzleScramble(const std::string& puzzleId, int length, std::string& out,
                          std::string* err = nullptr);
bool randomPuzzleScramble(const PuzzleResolution& resolution, int length, std::string& out,
                          std::string* err = nullptr);

// Gives each call a fresh seed for randomScramble helpers.
uint64_t nextRandomSeed();

// JSON serializers shared by the CLI and WASM bridge for puzzle-agnostic
// plans/results. The legacy 3x3 schema remains in report.hpp.
std::string puzzlePlanToJson(const PuzzlePlanInfo& plan);
std::string puzzleResultToJson(const PuzzleSolveResult& result, const PuzzlePlanInfo& plan,
                               const PuzzleRunConfig& config, const std::string& puzzleId,
                               const std::string* errorOverride = nullptr, int exitCode = 0);
std::string puzzleResultToJson(const PuzzleSolveResult& result, const PuzzlePlanInfo& plan,
                               const PuzzleRunConfig& config, const PuzzleResolution& resolution,
                               const std::string* errorOverride = nullptr, int exitCode = 0);

} // namespace cube
