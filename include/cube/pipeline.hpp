#pragma once

#include "cube/cube.hpp"
#include "cube/kociemba.hpp"
#include "cube/methods.hpp"
#include "cube/search.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace cube {

enum class Method { Optimal, CFOP, Roux, ZZ, Petrus, BLD };
enum class Neutrality { Fixed, Opposite, Full };
enum class SearchDepth { Off = 0, Normal = 1, Extended = 2 };

struct PlanConfig {
    Method method = Method::CFOP;
    Neutrality neutrality = Neutrality::Fixed;
    bool rouxRightBlock = false; // Roux: use the right-hand 1x2x3 block frame
    SearchDepth searchDepth = SearchDepth::Normal; // multi-solution search depth

    // Optimal
    Metric metric = Metric::HTM;
    OptimalMode optimalMode = OptimalMode::Fast;

    // CFOP / ZZ / Petrus last-layer plan
    std::string llPlan = "oll_pll"; // oll_pll, coll_epll, ollcp_epll, zbll, zbls_zbll, wv, vhls, custom
    int ollLooks = 1;               // 1 (OLL) or 2 (EOLL -> OCLL)
    int pllLooks = 1;               // 1 (PLL) or 2 (CPLL -> EPLL)
    std::string customChain;        // comma-separated stage ids when llPlan == "custom"

    // ZZ / Roux options
    bool zzCross = false; // build EOCross instead of EOLine
    bool rouxEolr = false; // use a combined EOLR stage (EO + UL/UR) instead of split 4a/4b

    // Stopping / single-stage solving
    std::string stopAfter;   // empty = solve whole plan; otherwise stop after this stage
    std::string singleStage; // empty = normal method plan; otherwise solve only this stage

    // Blindfolded
    bool bldM2Edges = true; // true = M2/OP, false = Old Pochmann (T-perm/Y-perm)

    // Resource limits (0 = unlimited)
    uint64_t timeLimitMs = 0;
    uint64_t nodeLimit = 0;
};

// A planned pipeline stage. `kind` is an internal stage solver identifier.
struct PlanStage {
    std::string id;
    std::string name;
    int kind = 0;
    std::vector<PlanStage> fallback; // executed if the lookup is unavailable
};

struct Plan {
    std::vector<PlanStage> stages; // already truncated at stopAfter when applicable
    bool singleStage = false;
    bool truncated = false; // true when stopAfter stopped before the full preset end
    std::string requestedStop;
};

// Validates a configuration and resolves it into concrete stages.
bool buildPlan(const PlanConfig& config, Plan& out, std::string* err = nullptr);

// Machine-readable method/stage/option registry (JSON).
std::string describeMethodsJson();

// Resumable unified solve session used by the CLI, tests and the WASM bridge.
class SolveSession {
public:
    SolveSession();
    ~SolveSession();
    SolveSession(SolveSession&&) noexcept;
    SolveSession& operator=(SolveSession&&) noexcept;
    SolveSession(const SolveSession&) = delete;
    SolveSession& operator=(const SolveSession&) = delete;

    // Starts a solve. Returns false and sets err on invalid input/configuration.
    // Preconditions for single-stage solves are checked here immediately.
    bool start(const Cube& state, const PlanConfig& config, std::string* err = nullptr);

    // Runs until the next bounded work slice is consumed or the solve finishes.
    SolveStatus step(uint64_t workBudget = 4000000);

    void cancel();

    const Progress& progress() const;
    const Solution& solution() const;
    const BldResult* bldResult() const; // non-null for BLD solves that produced a result
    const Plan& plan() const;           // resolved plan (valid after start)
    const PlanConfig& config() const;
    const std::string& error() const;
    bool isBld() const;

    std::function<void(const Progress&)> onProgress;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// String helpers (also useful to the CLI and tests).
const char* methodName(Method method);
bool parseMethodName(const std::string& s, Method& out);
const char* neutralityName(Neutrality n);
bool parseNeutralityName(const std::string& s, Neutrality& out);
const char* neutralityLabel(Neutrality n);
const char* searchDepthName(SearchDepth d);
bool parseSearchDepthName(const std::string& s, SearchDepth& out);

} // namespace cube
