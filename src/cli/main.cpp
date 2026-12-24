#include "cube/pipeline.hpp"
#include "cube/report.hpp"
#include "cube/puzzle.hpp"
#include "cube/algs.hpp"
#include "cube/kociemba.hpp"
#include "cube/methods.hpp"

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <io.h>
#define CUBE_ISATTY(fd) _isatty(fd)
#else
#include <unistd.h>
#define CUBE_ISATTY(fd) isatty(fd)
#endif

using namespace cube;

namespace {

volatile std::sig_atomic_t gInterrupted = 0;
void onSigInt(int) { gInterrupted = 1; }

constexpr const char* CLI_VERSION = "0.1.0";

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string formatInt(uint64_t v) {
    std::string s = std::to_string(v);
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (i && (s.size() - i) % 3 == 0) out.push_back(',');
        out.push_back(s[i]);
    }
    return out;
}

std::string formatSeconds(double ms) {
    char buf[64];
    if (ms < 1000.0) std::snprintf(buf, sizeof(buf), "%.1f ms", ms);
    else std::snprintf(buf, sizeof(buf), "%.3f s", ms / 1000.0);
    return buf;
}


std::string formatProgressLine(const Progress& p) {
    std::ostringstream o;
    if (p.kind == "table") {
        double pct = p.tableTotal ? 100.0 * static_cast<double>(p.tableDone) / p.tableTotal : 0.0;
        o << "Optimal tables: " << formatInt(p.tableDone) << "/" << formatInt(p.tableTotal) << " ("
          << static_cast<int>(pct) << "%) | " << formatJsonDouble(p.elapsedMs) << " ms";
        return o.str();
    }
    if (p.kind == "error") {
        o << "ERROR";
        if (!p.message.empty()) o << ": " << p.message;
        return o.str();
    }
    if (p.stageIndex > 0 && p.stageCount > 0)
        o << "[" << p.stageIndex << "/" << p.stageCount << "] ";
    if (!p.stageName.empty()) o << p.stageName;
    if (!p.phase.empty()) o << " | " << p.phase;
    if (p.kind == "search") {
        o << " | depth " << p.depth << " bound " << p.bound;
    }
    o << " | nodes " << formatInt(p.nodes);
    if (p.nodesPerSec > 0) o << " (" << formatJsonDouble(p.nodesPerSec / 1e6) << " M/s)";
    o << " | " << formatSeconds(p.elapsedMs);
    if (p.tableTotal > 0 && p.kind != "table") {
        double pct = 100.0 * static_cast<double>(p.tableDone) / p.tableTotal;
        o << " | tables " << static_cast<int>(pct) << "%";
    }
    if (p.solutions > 0) o << " | solutions " << p.solutions;
    if (p.kind == "done") o << " | verified";
    if (!p.message.empty() && p.message != "ready" && p.message != "verified") o << " | " << p.message;
    return o.str();
}

// ---------------------------------------------------------------------------
// Input handling

bool readAllStdin(std::string& out) {
    std::ostringstream ss;
    ss << std::cin.rdbuf();
    out = ss.str();
    return true;
}

// Parses either a scramble algorithm or a 54-character facelet string.
bool parseCubeText(const std::string& raw, Cube& out, std::string& err, bool allowEmptyScramble) {
    std::string text = trim(raw);
    if (text.empty()) {
        if (allowEmptyScramble) {
            out = Cube::solved();
            return true;
        }
        err = "empty input: expected a scramble or a 54-character facelet string";
        return false;
    }
    std::string compact;
    for (char c : text)
        if (!std::isspace(static_cast<unsigned char>(c))) compact.push_back(c);
    // A facelet string is exactly 54 facelet letters.  Scrambles cannot be
    // mistaken for it because they contain move counts/prime marks.
    bool looksFacelets = compact.size() == 54;
    if (looksFacelets) {
        for (char c : compact) {
            if (!(c == 'U' || c == 'R' || c == 'F' || c == 'D' || c == 'L' || c == 'B' ||
                  c == 'u' || c == 'r' || c == 'f' || c == 'd' || c == 'l' || c == 'b' ||
                  c == 'W' || c == 'w' || c == 'Y' || c == 'y' || c == 'G' || c == 'g' ||
                  c == 'O' || c == 'o')) {
                looksFacelets = false;
                break;
            }
        }
    }
    if (looksFacelets) {
        Facelets f;
        std::string ferr;
        if (!faceletsFromString(compact, f, &ferr)) {
            err = "invalid facelet string: " + ferr;
            return false;
        }
        if (!fromFacelets(f, out, &err)) {
            err = "invalid cube state: " + err;
            return false;
        }
        return true;
    }
    std::vector<int> moves;
    std::string perr;
    if (!parseAlg(text, moves, &perr)) {
        err = "could not parse input as a scramble or 54-character facelets: " + perr;
        return false;
    }
    // Normalise rotations into physical moves so applying a scramble containing
    // x/y/z produces the standard fixed-frame state.
    std::vector<int> norm;
    if (!normalizeAlg(text, norm, &perr)) {
        err = "could not normalise scramble: " + perr;
        return false;
    }
    out = applyMoves(Cube::solved(), norm);
    std::string verr;
    if (!isValidState(out, &verr)) {
        err = "scramble produced an invalid state: " + verr;
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Cache directory

std::string homeDir() {
    const char* h = std::getenv("HOME");
    if (h && *h) return h;
    return ".";
}

std::string defaultCacheDir() {
    const char* c = std::getenv("CUBE_SOLVER_CACHE_DIR");
    if (c && *c) return c;
    const char* x = std::getenv("XDG_CACHE_HOME");
    if (x && *x) return std::string(x) + "/cube-solver";
    return homeDir() + "/.cache/cube-solver";
}

std::string kociembaCachePath(const std::string& dir) {
    return (std::filesystem::path(dir) / "kociemba_dist_v1.bin").string();
}

void ensureDir(const std::string& dir) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
}

// ---------------------------------------------------------------------------
// Human output

struct HumanOptions {
    bool showProgressText = false;
};

void printHumanResult(const Cube& input, const SolveSession& session, const PlanConfig& cfg,
                      const std::string& cacheStatus) {
    const Solution& sol = session.solution();
    const Plan& plan = session.plan();
    std::printf("Method: %s", methodName(cfg.method));
    if (!cfg.singleStage.empty()) std::printf(" | single stage: %s", cfg.singleStage.c_str());
    if (!cfg.stopAfter.empty()) std::printf(" | stop after: %s", cfg.stopAfter.c_str());
    const bool algorithmic = cfg.method == Method::CFOP || cfg.method == Method::Roux ||
                             cfg.method == Method::ZZ || cfg.method == Method::Petrus;
    if (algorithmic) {
        std::printf(" | neutrality: %s", neutralityLabel(cfg.neutrality));
        if (cfg.searchDepth != SearchDepth::Off)
            std::printf(" | search: %s", searchDepthName(cfg.searchDepth));
    }
    std::printf("\nPlan: ");
    for (size_t i = 0; i < plan.stages.size(); ++i) {
        if (i) std::printf(" -> ");
        std::printf("%s", plan.stages[i].id.c_str());
    }
    std::printf("\n");
    if (!cacheStatus.empty()) std::printf("Tables: %s\n", cacheStatus.c_str());
    if (!sol.ok || !sol.verified) {
        std::printf("Status: FAILED: %s\n", session.error().c_str());
        return;
    }
    bool complete = applyMoves(input, sol.moves).isSolved();
    std::printf("Status: VERIFIED%s ", complete ? "" : " (stage goal reached; cube not fully solved)");
    if (!plan.truncated && !plan.singleStage) std::printf("(full cube solved)");
    else if (plan.singleStage) std::printf("(single stage)");
    else std::printf("(stopped after '%s')", plan.requestedStop.c_str());
    std::printf("\n");
    double nps = sol.elapsedMs > 0 ? sol.nodes * 1000.0 / sol.elapsedMs : 0.0;
    std::printf("Totals: %d HTM, %d QTM, %zu moves, %s, %s nodes", sol.htm, sol.qtm,
                sol.moves.size(), formatSeconds(sol.elapsedMs).c_str(), formatInt(sol.nodes).c_str());
    if (sol.nodes > 0) std::printf(" (%.2f M nodes/s)", nps / 1e6);
    std::printf("\n");
    std::string solution = formatAlg(sol.moves);
    if (solution.empty()) solution = "(no moves - already at goal)";
    std::printf("Solution: %s\n", solution.c_str());
    std::printf("Stages (%zu):\n", sol.stages.size());
    for (size_t i = 0; i < sol.stages.size(); ++i) {
        const StageReport& r = sol.stages[i];
        std::string alg = r.alg.empty() ? "(skip)" : r.alg;
        std::printf("  %2zu. %-30s %s\n", i + 1, r.name.c_str(), alg.c_str());
        std::printf("      %d HTM / %d QTM / %zu moves / %s / %s nodes", r.htm, r.qtm, r.moves.size(),
                    formatSeconds(r.elapsedMs).c_str(), formatInt(r.nodes).c_str());
        if (r.fallback) std::printf(" [FALLBACK]");
        if (!r.caseName.empty()) std::printf(" | case: %s", r.caseName.c_str());
        std::printf("\n");
        if (!r.note.empty()) std::printf("      note: %s\n", r.note.c_str());
    }
    if (const BldResult* b = session.bldResult()) {
        std::printf("Blindfolded (%s):\n", b->method.c_str());
        std::printf("  Edge memo (%d): %s\n", b->edgeLetters, b->edgeMemo.c_str());
        std::printf("  Corner memo (%d): %s\n", b->cornerLetters, b->cornerMemo.c_str());
        std::printf("  Parity: %s\n", b->parity ? "yes (edge parity alg inserted before corners)" : "no");
        if (!b->memo.empty()) std::printf("  Full memo: %s\n", b->memo.c_str());
        for (size_t i = 0; i < b->groups.size(); ++i)
            std::printf("  Group %zu: %s\n", i + 1, b->groups[i].c_str());
    }
}

// ---------------------------------------------------------------------------
// Commands

void printUsage() {
    std::printf(
        "cube-solver %s - multi-puzzle speedcube solver (3x3x3, 2x2x2, 4x4x4, NxN and Square-1 implemented)\n"
        "\n"
        "Usage:\n"
        "  cube-solver solve [SCRAMBLE | --scramble ALG | --state STATE | --facelets 54-CHARS | -] [options]\n"
        "  cube-solver methods [--json] [--puzzle NAME] [--size N]\n"
        "  cube-solver puzzles [--json]\n"
        "  cube-solver validate [INPUT | --state STATE | --facelets 54-CHARS | -] [--puzzle NAME] [--size N] [--json]\n"
        "  cube-solver tables [status|build|clear] [--cache-dir DIR] [--json]\n"
        "  cube-solver version\n"
        "  cube-solver help\n"
        "\n"
        "Puzzle selection:\n"
        "      --puzzle NAME          puzzle id or alias (default 3x3); implemented: 3x3, 2x2, 4x4, nxn, sq1\n"
        "                             planned: skewb, clock, megaminx, pyraminx, fto\n"
        "      --size N               NxN size (N >= 2, arbitrary); required for nxn\n"
        "                             (also accepted as --size=N; numeric aliases 5x5, 7x7x7, ...)\n"
        "      --state STATE          canonical state (3x3: 54 facelets; Square-1: 25-char slot state;\n"
        "                             cube family: 6*N*N facelets in URFDLB order)\n"
        "      --parity BOOL          honours/ignores parity handling where the cube method supports it\n"
        "\n"
        "3x3x3 method options (solve):\n"
        "  -m, --method NAME          optimal | cfop | roux | zz | petrus | bld (default cfop)\n"
        "      --stop-after STAGE     stop after a plan stage (cross, f2l, oll, pll, cmll, lse, ...)\n"
        "      --single-stage STAGE   solve only one stage after validating its preconditions\n"
        "      --neutrality MODE      fixed/white | opposite/white-yellow | full/CN\n"
        "      --search-depth LEVEL   off | normal | extended multi-solution search (default normal)\n"
        "      --ll-plan NAME         oll_pll | coll_epll | ollcp_epll | zbll | zbls_zbll | wv | vhls | custom\n"
        "      --oll-looks N          1 (OLL) or 2 (EOLL -> OCLL) for oll_pll\n"
        "      --pll-looks N          1 (PLL) or 2 (CPLL -> EPLL) for oll_pll\n"
        "      --custom-chain LIST    comma-separated stages for --ll-plan custom\n"
        "      --zz-cross             ZZ: build EOCross instead of EOLine\n"
        "      --roux-eolr            Roux: combined 4b EOLR stage instead of split 4a/4b\n"
        "      --roux-right-block     Roux: use right-hand block frame\n"
        "      --metric METRIC        htm | qtm (optimal; default htm)\n"
        "      --optimal-mode MODE    fast | optimal (proven optimal; default fast)\n"
        "      --mode MODE            alias for --optimal-mode\n"
        "      --bld-edges EDGES      m2 | op (default m2; corners always Old Pochmann)\n"
        "\n"
        "Cube-family method options (solve):\n"
        "  -m, --method NAME         2x2: optimal | ortega | lbl; 4x4: reduction | yau (beta);\n"
        "                             nxn: reduction | yau (beta) | beginner\n"
        "      --metric METRIC        htm | qtm (2x2 optimal/Ortega, 4x4/NxN final stage)\n"
        "      --optimal-mode MODE    fast | optimal (where supported)\n"
        "      --ll-plan NAME         accepted for 2x2 Ortega/LBL registry compatibility\n"
        "      --parity BOOL          enable/disable parity handling (default true; 4x4/NxN)\n"
        "\n"
        "Square-1 method options (solve):\n"
        "  -m, --method NAME          vandenbergh | lin (default vandenbergh)\n"
        "      --stop-after STAGE     cubeshape | co | eo | cp | ep (lin: cubeshape | obl | pbl)\n"
        "      --single-stage STAGE   solve only one stage after validating its preconditions\n"
        "      --metric METRIC        htm | qtm (Square-1 currently counts each twist or / as 1 move)\n"
        "\n"
        "Common solve options:\n"
        "      --time-limit-ms N      abort after N ms (0 = unlimited)\n"
        "      --node-limit N         abort after N search nodes (0 = unlimited)\n"
        "      --threads N            accepted for compatibility (current build is single-threaded)\n"
        "\n"
        "Input/output options:\n"
        "      --scramble ALG         scramble in the puzzle's WCA notation (or pass positionally)\n"
        "      --facelets STR         54 facelets in URFDLB order (3x3 only; accepts W/Y/G/O colours)\n"
        "      --state STR            canonical state for the selected puzzle\n"
        "      --json                 print one JSON result object on stdout\n"
        "      --jsonl                stream JSON progress events on stderr and JSON result on stdout\n"
        "      --progress MODE        auto | tty | jsonl | none (default auto)\n"
        "      --cache-dir DIR        table cache directory (default ~/.cache/cube-solver)\n"
        "      --no-cache             do not read or write the table cache\n"
        "      --no-progress          disable live progress output\n"
        "\n"
        "Beta methods are labelled (beta) in human output and flagged \"beta\":true in JSON.\n"
        "Exit codes: 0 success, 2 usage/config/precondition, 3 invalid input/state, 4 solve failure/cancel/limit.\n",
        CLI_VERSION);
}

struct SolveArgs {
    PlanConfig cfg;
    PuzzleRunConfig generic;
    std::string puzzle = "3x3";
    bool havePuzzle = false;
    std::string sizeRaw;
    bool haveSize = false;
    std::string state;
    bool haveState = false;
    std::string methodRaw;
    std::string metricRaw;
    bool haveLlPlan = false;
    std::vector<std::string> cubeOnlyOptions;
    bool haveMethod = false;
    bool haveNeutrality = false;
    bool haveMetric = false;
    bool haveOptimalMode = false;
    bool haveParity = false;
    std::string parityRaw;
    bool haveBldEdges = false;
    std::string scramble;
    bool haveScramble = false;
    std::string facelets;
    bool haveFacelets = false;
    bool json = false;
    bool jsonl = false;
    bool noProgress = false;
    bool noCache = false;
    std::string progressMode = "auto";
    std::string cacheDir = defaultCacheDir();
    std::string positional;
    bool havePositional = false;
    int threads = 1;
};

bool parsePositiveU64(const std::string& s, uint64_t& out) {
    if (s.empty()) return false;
    uint64_t v = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        uint64_t nv = v * 10 + static_cast<uint64_t>(c - '0');
        if (nv < v) return false;
        v = nv;
    }
    out = v;
    return true;
}

bool parseUInt(const std::string& s, int& out) {
    uint64_t v = 0;
    if (!parsePositiveU64(s, v) || v > 1000000000ull) return false;
    out = static_cast<int>(v);
    return true;
}

bool applySolveOption(const std::vector<std::string>& args, size_t& i, SolveArgs& a, std::string& err) {
    const std::string& arg = args[i];
    auto nextValue = [&](const std::string& name, std::string& out) -> bool {
        if (i + 1 >= args.size()) {
            err = "missing value for " + name;
            return false;
        }
        out = args[++i];
        return true;
    };
    std::string val;
    if (arg.rfind("--puzzle=", 0) == 0) {
        a.puzzle = arg.substr(9);
        a.havePuzzle = true;
        return true;
    }
    if (arg.rfind("--size=", 0) == 0) {
        a.sizeRaw = arg.substr(7);
        a.haveSize = true;
        return true;
    }
    if (arg.rfind("--state=", 0) == 0) {
        a.state = arg.substr(8);
        a.haveState = true;
        return true;
    }
    if (arg == "--puzzle") {
        if (!nextValue(arg, val)) return false;
        a.puzzle = val;
        a.havePuzzle = true;
        return true;
    }
    if (arg == "--size") {
        if (!nextValue(arg, val)) return false;
        a.sizeRaw = val;
        a.haveSize = true;
        return true;
    }
    if (arg == "--state") {
        if (!nextValue(arg, val)) return false;
        a.state = val;
        a.haveState = true;
        return true;
    }
    if (arg == "-m" || arg == "--method") {
        if (!nextValue(arg, val)) return false;
        a.methodRaw = val;
        a.haveMethod = true;
        return true;
    }
    if (arg == "--stop-after") {
        if (!nextValue(arg, val)) return false;
        a.cfg.stopAfter = val;
        return true;
    }
    if (arg == "--single-stage") {
        if (!nextValue(arg, val)) return false;
        a.cfg.singleStage = val;
        return true;
    }
    if (arg == "--neutrality" || arg == "--color-neutrality") {
        if (!nextValue(arg, val)) return false;
        if (!parseNeutralityName(val, a.cfg.neutrality)) {
            err = "unknown neutrality mode '" + val +
                  "' (use fixed/white, opposite/white-yellow or full/CN)";
            return false;
        }
        a.haveNeutrality = true;
        a.cubeOnlyOptions.push_back("--neutrality");
        return true;
    }
    if (arg == "--search-depth" || arg == "--multi-solution" || arg == "--solutions") {
        if (!nextValue(arg, val)) return false;
        if (!parseSearchDepthName(val, a.cfg.searchDepth)) {
            err = "unknown search depth '" + val + "' (use off, normal or extended)";
            return false;
        }
        a.cubeOnlyOptions.push_back("--search-depth");
        return true;
    }
    if (arg == "--ll-plan" || arg == "--ll") {
        if (!nextValue(arg, val)) return false;
        a.cfg.llPlan = val;
        a.haveLlPlan = true;
        return true;
    }
    if (arg == "--oll-looks") {
        if (!nextValue(arg, val)) return false;
        int n = 0;
        if (!parseUInt(val, n) || (n != 1 && n != 2)) {
            err = "--oll-looks must be 1 or 2";
            return false;
        }
        a.cfg.ollLooks = n;
        a.cubeOnlyOptions.push_back("--oll-looks");
        return true;
    }
    if (arg == "--pll-looks") {
        if (!nextValue(arg, val)) return false;
        int n = 0;
        if (!parseUInt(val, n) || (n != 1 && n != 2)) {
            err = "--pll-looks must be 1 or 2";
            return false;
        }
        a.cfg.pllLooks = n;
        a.cubeOnlyOptions.push_back("--pll-looks");
        return true;
    }
    if (arg == "--custom-chain") {
        if (!nextValue(arg, val)) return false;
        a.cfg.customChain = val;
        a.cubeOnlyOptions.push_back("--custom-chain");
        return true;
    }
    if (arg == "--zz-cross") {
        a.cfg.zzCross = true;
        a.cubeOnlyOptions.push_back("--zz-cross");
        return true;
    }
    if (arg == "--roux-eolr") {
        a.cfg.rouxEolr = true;
        a.cubeOnlyOptions.push_back("--roux-eolr");
        return true;
    }
    if (arg == "--roux-right-block") {
        a.cfg.rouxRightBlock = true;
        a.cubeOnlyOptions.push_back("--roux-right-block");
        return true;
    }
    if (arg == "--metric") {
        if (!nextValue(arg, val)) return false;
        std::string l = lower(val);
        if (l == "htm" || l == "stm" || l == "ftm") a.cfg.metric = Metric::HTM;
        else if (l == "qtm") a.cfg.metric = Metric::QTM;
        else {
            err = "unknown metric '" + val + "' (use htm or qtm)";
            return false;
        }
        a.metricRaw = l;
        a.haveMetric = true;
        return true;
    }
    if (arg == "--optimal-mode" || arg == "--mode") {
        if (!nextValue(arg, val)) return false;
        std::string l = lower(val);
        if (l == "fast" || l == "first") a.cfg.optimalMode = OptimalMode::Fast;
        else if (l == "optimal" || l == "proven" || l == "proven-optimal" || l == "proof")
            a.cfg.optimalMode = OptimalMode::ProvenOptimal;
        else {
            err = "unknown optimal mode '" + val + "' (use fast or optimal)";
            return false;
        }
        a.haveOptimalMode = true;
        return true;
    }
    if (arg == "--parity" || arg.rfind("--parity=", 0) == 0) {
        std::string raw;
        if (arg.rfind("--parity=", 0) == 0) {
            raw = arg.substr(9);
        } else if (i + 1 < args.size() && args[i + 1].rfind("--", 0) != 0) {
            raw = args[++i];
        } else {
            raw = "true";
        }
        std::string l = lower(raw);
        if (l == "1" || l == "true" || l == "yes" || l == "on") a.parityRaw = "true";
        else if (l == "0" || l == "false" || l == "no" || l == "off") a.parityRaw = "false";
        else {
            err = "invalid boolean for --parity (use true/false)";
            return false;
        }
        a.haveParity = true;
        return true;
    }
    if (arg == "--bld-edges" || arg == "--bld") {
        if (!nextValue(arg, val)) return false;
        std::string l = lower(val);
        if (l == "m2" || l == "m2/op" || l == "m2op") a.cfg.bldM2Edges = true;
        else if (l == "op" || l == "old-pochmann" || l == "pochmann") a.cfg.bldM2Edges = false;
        else {
            err = "unknown BLD edge method '" + val + "' (use m2 or op)";
            return false;
        }
        a.haveBldEdges = true;
        a.cubeOnlyOptions.push_back("--bld-edges");
        return true;
    }
    if (arg == "--time-limit-ms") {
        if (!nextValue(arg, val)) return false;
        if (!parsePositiveU64(val, a.cfg.timeLimitMs)) {
            err = "invalid --time-limit-ms value '" + val + "'";
            return false;
        }
        return true;
    }
    if (arg == "--node-limit") {
        if (!nextValue(arg, val)) return false;
        if (!parsePositiveU64(val, a.cfg.nodeLimit)) {
            err = "invalid --node-limit value '" + val + "'";
            return false;
        }
        return true;
    }
    if (arg == "--threads") {
        if (!nextValue(arg, val)) return false;
        int n = 0;
        if (!parseUInt(val, n) || n < 1) {
            err = "--threads must be a positive integer";
            return false;
        }
        a.threads = n;
        return true;
    }
    if (arg == "--scramble") {
        if (!nextValue(arg, val)) return false;
        if (a.haveScramble) a.scramble += " " + val;
        else a.scramble = val;
        a.haveScramble = true;
        return true;
    }
    if (arg == "--facelets") {
        if (!nextValue(arg, val)) return false;
        a.facelets = val;
        a.haveFacelets = true;
        return true;
    }
    if (arg == "--json") {
        a.json = true;
        return true;
    }
    if (arg == "--jsonl") {
        a.json = true;
        a.jsonl = true;
        a.progressMode = "jsonl";
        return true;
    }
    if (arg == "--progress") {
        if (!nextValue(arg, val)) return false;
        a.progressMode = lower(val);
        if (a.progressMode == "jsonl") a.json = true;
        return true;
    }
    if (arg == "--no-progress" || arg == "--quiet") {
        a.noProgress = true;
        return true;
    }
    if (arg == "--cache-dir") {
        if (!nextValue(arg, val)) return false;
        a.cacheDir = val;
        return true;
    }
    if (arg == "--no-cache") {
        a.noCache = true;
        return true;
    }
    return false;
}

bool resolveCubeFromArgs(const SolveArgs& a, const std::string& command, Cube& cube, std::string& err,
                         bool* usageError = nullptr) {
    if (usageError) *usageError = false;
    int inputs = (a.havePositional ? 1 : 0) + (a.haveScramble ? 1 : 0) +
                 (a.haveFacelets ? 1 : 0) + (a.haveState ? 1 : 0);
    if (inputs > 1) {
        err = "cannot combine more than one of positional input, --scramble, --facelets and --state";
        if (usageError) *usageError = true;
        return false;
    }
    if (a.haveState) {
        std::string canonical;
        std::string perr;
        bool wasCanonical = false;
        if (!parsePuzzleInput("3x3", a.state, false, canonical, &perr, &wasCanonical)) {
            err = perr;
            return false;
        }
        if (!wasCanonical) {
            err = "--state expects a canonical 54-character facelet string";
            return false;
        }
        return parseCubeText(canonical, cube, err, false);
    }
    std::string text;
    bool allowEmptyScramble = false;
    if (a.havePositional) {
        if (a.positional == "-") {
            readAllStdin(text);
        } else {
            text = a.positional;
            allowEmptyScramble = false;
        }
    } else if (a.haveScramble) {
        text = a.scramble;
        allowEmptyScramble = true;
    } else if (a.haveFacelets) {
        text = a.facelets;
    } else {
        if (CUBE_ISATTY(fileno(stdin))) {
            err = "no input: pass a scramble, --facelets STR, or '-' to read stdin";
            if (usageError) *usageError = true;
            return false;
        }
        readAllStdin(text);
    }
    std::string raw = trim(text);
    if (raw.empty() && a.haveFacelets) {
        err = "empty --facelets value";
        if (usageError) *usageError = true;
        return false;
    }
    // For stdin with an empty line, treat as usage error unless it's an explicit
    // empty --scramble.
    if (raw.empty() && !allowEmptyScramble) {
        err = "empty input: expected a scramble or a 54-character facelet string";
        if (usageError) *usageError = true;
        return false;
    }
    if (a.haveFacelets) {
        std::string compact;
        for (char c : raw)
            if (!std::isspace(static_cast<unsigned char>(c))) compact.push_back(c);
        Facelets f;
        std::string ferr;
        if (!faceletsFromString(compact, f, &ferr)) {
            err = "invalid facelet string: " + ferr;
            return false;
        }
        if (!fromFacelets(f, cube, &err)) {
            err = "invalid cube state: " + err;
            return false;
        }
        return true;
    }
    (void)command;
    return parseCubeText(text, cube, err, allowEmptyScramble);
}

void printMinimalErrorJson(const std::string& err, int exitCode) {
    std::printf("{\"ok\":false,\"error\":%s,\"exitCode\":%d}\n", jsonString(err).c_str(), exitCode);
}

bool preparePuzzleSelection(SolveArgs& a, PuzzleResolution& res, std::string& err) {
    uint64_t explicitSize = 0;
    if (a.haveSize) {
        if (!parsePositiveU64(a.sizeRaw, explicitSize)) {
            err = "invalid --size value '" + a.sizeRaw + "' (expected a non-negative integer)";
            return false;
        }
    }
    if (!resolvePuzzle(a.puzzle, explicitSize, res, &err)) return false;
    const PuzzleDescriptor& pd = *res.descriptor;
    if (!pd.implemented) {
        err = "puzzle '" + pd.id + "' is not implemented yet";
        return false;
    }
    if (pd.id == "3x3") {
        if (a.haveParity) {
            err = "option --parity is only supported for 4x4x4 and NxN puzzles";
            return false;
        }
        if (a.haveMethod && !parseMethodName(a.methodRaw, a.cfg.method)) {
            err = "unknown method '" + a.methodRaw + "'";
            return false;
        }
        return true;
    }
    if (!a.cubeOnlyOptions.empty()) {
        err = "option " + a.cubeOnlyOptions.front() + " is only supported for the 3x3x3 puzzle";
        return false;
    }
    if (a.haveFacelets) {
        err = "--facelets is only supported for the 3x3x3 puzzle; use --state for canonical states";
        return false;
    }
    if (a.haveMetric && a.metricRaw != "htm" && a.metricRaw != "qtm") {
        err = "unknown metric '" + a.metricRaw + "' for " + pd.name + " (use htm or qtm)";
        return false;
    }
    a.generic = PuzzleRunConfig{};
    if (a.haveMethod) {
        const PuzzleMethodDescriptor* md = findMethodDescriptor(pd, a.methodRaw);
        if (!md) {
            err = "unknown method '" + a.methodRaw + "' for " + pd.name;
            return false;
        }
        if (!md->implemented) {
            err = "method '" + md->id + "' is not implemented yet for " + pd.name;
            return false;
        }
        a.generic.method = md->id;
    } else {
        for (const auto& md : pd.methods) {
            if (md.implemented) {
                a.generic.method = md.id;
                break;
            }
        }
        if (a.generic.method.empty()) {
            err = "puzzle '" + pd.id + "' has no implemented methods yet";
            return false;
        }
    }
    a.generic.stopAfter = a.cfg.stopAfter;
    a.generic.singleStage = a.cfg.singleStage;
    a.generic.timeLimitMs = a.cfg.timeLimitMs;
    a.generic.nodeLimit = a.cfg.nodeLimit;
    a.generic.size = res.size;
    if (a.haveMetric) a.generic.options["metric"] = a.metricRaw;
    if (a.haveOptimalMode)
        a.generic.options["optimalMode"] =
            (a.cfg.optimalMode == OptimalMode::ProvenOptimal) ? "optimal" : "fast";
    if (a.haveLlPlan) a.generic.options["llPlan"] = a.cfg.llPlan;
    if (a.haveParity) a.generic.options["parity"] = a.parityRaw;
    return true;
}

bool resolveGenericFromArgs(const SolveArgs& a, const PuzzleResolution& res, std::string& canonical,
                            std::string& err, bool* usageError) {
    const PuzzleDescriptor& pd = *res.descriptor;
    if (usageError) *usageError = false;
    int inputs = (a.havePositional ? 1 : 0) + (a.haveScramble ? 1 : 0) +
                 (a.haveFacelets ? 1 : 0) + (a.haveState ? 1 : 0);
    if (inputs > 1) {
        err = "cannot combine more than one of positional input, --scramble and --state";
        if (usageError) *usageError = true;
        return false;
    }
    if (a.haveState) {
        std::string perr;
        bool wasCanonical = false;
        if (!parsePuzzleInput(res, a.state, false, canonical, &perr, &wasCanonical)) {
            err = perr;
            return false;
        }
        if (!wasCanonical) {
            err = "--state expects a canonical " + pd.name + " state (" + pd.stateFormat + ")";
            return false;
        }
        return true;
    }
    std::string text;
    bool allowEmpty = false;
    if (a.havePositional) {
        if (a.positional == "-") readAllStdin(text);
        else text = a.positional;
    } else if (a.haveScramble) {
        text = a.scramble;
        allowEmpty = true;
    } else {
        if (CUBE_ISATTY(fileno(stdin))) {
            err = "no input: pass a scramble, --state STR, or '-' to read stdin";
            if (usageError) *usageError = true;
            return false;
        }
        readAllStdin(text);
    }
    if (trim(text).empty() && !allowEmpty) {
        err = "empty input: expected a " + pd.name + " scramble or canonical state";
        if (usageError) *usageError = true;
        return false;
    }
    if (!parsePuzzleInput(res, text, allowEmpty, canonical, &err, nullptr)) return false;
    return true;
}

void printGenericHumanResult(const PuzzleDescriptor& pd, const PuzzleResolution& res,
                             const PuzzleSession& session, const PuzzleRunConfig& cfg,
                             const PuzzlePlanInfo& plan) {
    const PuzzleSolveResult& r = session.result();
    const PuzzleMethodDescriptor* md = findMethodDescriptor(pd, cfg.method);
    if (pd.arbitrarySize) {
        std::printf("Puzzle: %s (%s) | size: %llux%llux%llu\n", pd.name.c_str(), pd.id.c_str(),
                    static_cast<unsigned long long>(res.size),
                    static_cast<unsigned long long>(res.size),
                    static_cast<unsigned long long>(res.size));
    } else {
        std::printf("Puzzle: %s (%s)\n", pd.name.c_str(), pd.id.c_str());
    }
    std::printf("Method: %s", md ? md->name.c_str() : cfg.method.c_str());
    if (md && md->beta) std::printf(" (beta)");
    if (!cfg.singleStage.empty()) std::printf(" | single stage: %s", cfg.singleStage.c_str());
    if (!cfg.stopAfter.empty()) std::printf(" | stop after: %s", cfg.stopAfter.c_str());
    std::printf("\nPlan: ");
    for (size_t i = 0; i < plan.stages.size(); ++i) {
        if (i) std::printf(" -> ");
        std::printf("%s", plan.stages[i].id.c_str());
    }
    std::printf("\n");
    if (!r.ok || !r.verified) {
        std::printf("Status: FAILED: %s\n", session.error().c_str());
        return;
    }
    std::printf("Status: VERIFIED");
    if (r.complete) std::printf(" (full %s solved)", pd.name.c_str());
    else if (plan.singleStage) std::printf(" (single stage)");
    else std::printf(" (stopped after '%s')", plan.requestedStop.c_str());
    std::printf("\n");
    double nps = r.elapsedMs > 0 ? static_cast<double>(r.nodes) * 1000.0 / r.elapsedMs : 0.0;
    std::printf("Totals: %d HTM, %d QTM, %zu moves, %s, %s nodes", r.htm, r.qtm, r.moves.size(),
                formatSeconds(r.elapsedMs).c_str(), formatInt(r.nodes).c_str());
    if (r.nodes > 0) std::printf(" (%.2f M nodes/s)", nps / 1e6);
    std::printf("\n");
    std::string solution = r.solution;
    if (solution.empty()) solution = "(no moves - already at goal)";
    std::printf("Solution: %s\n", solution.c_str());
    std::printf("Stages (%zu):\n", r.stages.size());
    for (size_t i = 0; i < r.stages.size(); ++i) {
        const PuzzleStageResult& stage = r.stages[i];
        std::string alg = stage.alg.empty() ? "(skip)" : stage.alg;
        std::printf("  %2zu. %-30s %s\n", i + 1, stage.name.c_str(), alg.c_str());
        std::printf("      %d HTM / %d QTM / %zu moves / %s / %s nodes",
                    stage.htm, stage.qtm, stage.moves.size(),
                    formatSeconds(stage.elapsedMs).c_str(), formatInt(stage.nodes).c_str());
        if (stage.fallback) std::printf(" [FALLBACK]");
        if (!stage.caseName.empty()) std::printf(" | case: %s", stage.caseName.c_str());
        std::printf("\n");
        if (!stage.note.empty()) std::printf("      note: %s\n", stage.note.c_str());
    }
}

int cmdSolveGeneric(SolveArgs& a, const PuzzleResolution& res) {
    const PuzzleDescriptor& pd = *res.descriptor;
    std::string err;
    bool usageError = false;
    std::string canonical;
    if (!resolveGenericFromArgs(a, res, canonical, err, &usageError)) {
        const int code = usageError ? 2 : 3;
        std::fprintf(stderr, "error: %s\n", err.c_str());
        if (a.json) printMinimalErrorJson(err, code);
        return code;
    }

    PuzzlePlanInfo plan;
    std::string planErr;
    if (!buildPuzzlePlan(res, a.generic, plan, &planErr)) {
        std::fprintf(stderr, "error: %s\n", planErr.c_str());
        if (a.json) printMinimalErrorJson(planErr, 2);
        return 2;
    }

    std::string progMode = a.progressMode;
    if (a.noProgress) progMode = "none";
    if (progMode == "auto") {
        if (a.jsonl) progMode = "jsonl";
        else if (CUBE_ISATTY(fileno(stderr))) progMode = "tty";
        else progMode = "none";
    }
    if (progMode != "auto" && progMode != "tty" && progMode != "jsonl" && progMode != "none") {
        std::fprintf(stderr, "error: unknown --progress mode '%s'\n", progMode.c_str());
        if (a.json) printMinimalErrorJson("unknown --progress mode '" + progMode + "'", 2);
        return 2;
    }

    std::unique_ptr<PuzzleSession> session = createPuzzleSession(res, &err);
    if (!session) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        if (a.json) printMinimalErrorJson(err, 2);
        return 2;
    }
    session->onProgress = [&](const Progress& p) {
        if (progMode == "none") return;
        if (progMode == "jsonl") {
            std::fprintf(stderr, "%s\n", progressToJson(p).c_str());
            std::fflush(stderr);
            return;
        }
        static auto lastDraw = std::chrono::steady_clock::now();
        bool important = p.kind == "done" || p.kind == "error" || p.phase == "done" ||
                         p.phase == "ready" || p.done || p.cancelled;
        auto now = std::chrono::steady_clock::now();
        double since = std::chrono::duration<double, std::milli>(now - lastDraw).count();
        if (!important && since < 60.0) return;
        lastDraw = now;
        std::string line = formatProgressLine(p);
        std::fprintf(stderr, "\r\x1b[2K%s", line.c_str());
        if (important) std::fprintf(stderr, "\n");
        std::fflush(stderr);
    };

    gInterrupted = 0;
    void (*prevSig)(int) = std::signal(SIGINT, onSigInt);
    if (!session->start(canonical, a.generic, &err)) {
        std::signal(SIGINT, prevSig);
        int code = err.find("precondition failed") != std::string::npos ? 2
                   : (err.find("invalid") != std::string::npos ? 3 : 4);
        if (a.json) printMinimalErrorJson(err, code);
        else std::fprintf(stderr, "error: %s\n", err.c_str());
        return code;
    }

    SolveStatus status = SolveStatus::Running;
    while (status == SolveStatus::Running) {
        if (gInterrupted) session->cancel();
        status = session->step(1000000);
    }
    std::signal(SIGINT, prevSig);

    if (status == SolveStatus::Cancelled) {
        std::string msg = "cancelled";
        if (a.json) {
            std::printf("%s\n", puzzleResultToJson(session->result(), plan, a.generic, res, &msg, 4).c_str());
        } else {
            if (progMode == "tty") std::fprintf(stderr, "\n");
            std::fprintf(stderr, "Cancelled.\n");
        }
        return 4;
    }
    if (status == SolveStatus::Error) {
        std::string msg = session->error();
        if (msg.empty()) msg = "solve failed";
        if (a.json) {
            std::printf("%s\n", puzzleResultToJson(session->result(), plan, a.generic, res, &msg, 4).c_str());
        } else {
            if (progMode == "tty") std::fprintf(stderr, "\n");
            std::fprintf(stderr, "error: %s\n", msg.c_str());
        }
        return 4;
    }
    if (status != SolveStatus::Done) {
        std::string msg = "solver did not converge";
        if (a.json) {
            std::printf("%s\n", puzzleResultToJson(session->result(), plan, a.generic, res, &msg, 4).c_str());
        } else {
            std::fprintf(stderr, "error: %s\n", msg.c_str());
        }
        return 4;
    }

    if (a.json) {
        std::printf("%s\n", puzzleResultToJson(session->result(), plan, a.generic, res, nullptr, 0).c_str());
    } else {
        if (progMode == "tty") std::fprintf(stderr, "\n");
        printGenericHumanResult(pd, res, *session, a.generic, plan);
    }
    return 0;
}

int cmdSolve(const std::vector<std::string>& args) {
    SolveArgs a;
    std::string err;
    std::vector<std::string> positional;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        if (arg == "--") {
            for (size_t j = i + 1; j < args.size(); ++j) positional.push_back(args[j]);
            break;
        }
        if (arg == "-" || arg.empty() || arg[0] != '-') {
            positional.push_back(arg);
            continue;
        }
        if (arg == "-h" || arg == "--help") {
            printUsage();
            return 0;
        }
        if (!applySolveOption(args, i, a, err)) {
            if (err.empty()) err = "unknown option '" + arg + "'";
            std::fprintf(stderr, "error: %s\n", err.c_str());
            return 2;
        }
    }
    if (positional.size() > 1) {
        // Join multiple positional tokens as one scramble, e.g. R U R' U'.
        bool allMoves = true;
        for (const auto& p : positional)
            if (p == "-") allMoves = false;
        if (allMoves) {
            std::string joined;
            for (size_t i = 0; i < positional.size(); ++i) {
                if (i) joined += " ";
                joined += positional[i];
            }
            a.positional = joined;
            a.havePositional = true;
        } else {
            std::fprintf(stderr, "error: too many positional arguments (use quotes around a scramble)\n");
            return 2;
        }
    } else if (positional.size() == 1) {
        a.positional = positional[0];
        a.havePositional = true;
    }

    PuzzleResolution pres;
    if (!preparePuzzleSelection(a, pres, err)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        if (a.json) printMinimalErrorJson(err, 2);
        return 2;
    }
    if (pres.descriptor->id != "3x3") return cmdSolveGeneric(a, pres);

    Cube cube;
    bool usageError = false;
    if (!resolveCubeFromArgs(a, "solve", cube, err, &usageError)) {
        const int code = usageError ? 2 : 3;
        std::fprintf(stderr, "error: %s\n", err.c_str());
        if (a.json) {
            std::printf("{\"ok\":false,\"error\":%s,\"exitCode\":%d}\n", jsonString(err).c_str(), code);
        }
        return code;
    }

    // Validate the requested plan before starting so usage errors get exit 2.
    Plan probePlan;
    std::string planErr;
    if (!buildPlan(a.cfg, probePlan, &planErr)) {
        std::fprintf(stderr, "error: %s\n", planErr.c_str());
        if (a.json) std::printf("{\"ok\":false,\"error\":%s,\"exitCode\":2}\n", jsonString(planErr).c_str());
        return 2;
    }

    bool isOptimal = probePlan.stages.front().kind == 1; // SK_Optimal
    std::string cacheFile = kociembaCachePath(a.cacheDir);
    std::string cacheStatus;
    bool cacheLoaded = false;
    if (isOptimal && !a.noCache) {
        std::string cerr;
        if (loadKociembaCache(cacheFile, &cerr)) {
            cacheLoaded = true;
            cacheStatus = "loaded from " + cacheFile;
        } else {
            cacheStatus = "will build (cache miss)";
        }
    }

    std::string progMode = a.progressMode;
    if (a.noProgress) progMode = "none";
    if (progMode == "auto") {
        if (a.jsonl) progMode = "jsonl";
        else if (CUBE_ISATTY(fileno(stderr))) progMode = "tty";
        else progMode = "none";
    }
    if (progMode != "auto" && progMode != "tty" && progMode != "jsonl" && progMode != "none") {
        std::fprintf(stderr, "error: unknown --progress mode '%s'\n", progMode.c_str());
        return 2;
    }

    SolveSession session;
    session.onProgress = [&](const Progress& p) {
        if (progMode == "none") return;
        if (progMode == "jsonl") {
            std::fprintf(stderr, "%s\n", progressToJson(p).c_str());
            std::fflush(stderr);
            return;
        }
        // tty: throttled single-line redraw; always print substantive transitions.
        static auto lastDraw = std::chrono::steady_clock::now();
        bool important = p.kind == "done" || p.kind == "error" || p.phase == "done" ||
                         p.phase == "ready" || p.done || p.cancelled;
        auto now = std::chrono::steady_clock::now();
        double since = std::chrono::duration<double, std::milli>(now - lastDraw).count();
        if (!important && since < 60.0) return;
        lastDraw = now;
        std::string line = formatProgressLine(p);
        std::fprintf(stderr, "\r\x1b[2K%s", line.c_str());
        if (important) std::fprintf(stderr, "\n");
        std::fflush(stderr);
    };

    gInterrupted = 0;
    void (*prevSig)(int) = std::signal(SIGINT, onSigInt);
    if (!session.start(cube, a.cfg, &err)) {
        std::signal(SIGINT, prevSig);
        if (a.json) {
            std::printf("{\"ok\":false,\"error\":%s,\"exitCode\":3}\n", jsonString(err).c_str());
        } else {
            std::fprintf(stderr, "error: %s\n", err.c_str());
        }
        // Distinguish precondition/config errors (2) from invalid cube input (3).
        bool precondition = err.find("precondition failed") != std::string::npos;
        return precondition ? 2 : 3;
    }

    SolveStatus status = SolveStatus::Running;
    while (status == SolveStatus::Running) {
        if (gInterrupted) session.cancel();
        uint64_t budget = isOptimal ? 400000ull : 2000000ull;
        status = session.step(budget);
    }
    std::signal(SIGINT, prevSig);

    // Persist freshly generated Kociemba tables.
    if (isOptimal && !a.noCache && status == SolveStatus::Done && !cacheLoaded) {
        ensureDir(a.cacheDir);
        std::string serr;
        if (saveKociembaCache(cacheFile, &serr)) cacheStatus = "built and saved to " + cacheFile;
        else cacheStatus = "built (cache not saved: " + serr + ")";
    } else if (isOptimal && cacheLoaded) {
        // keep loaded status
    }

    if (status == SolveStatus::Cancelled) {
        std::string msg = "cancelled";
        if (a.json) {
            std::printf("%s\n", solutionToJson(cube, session, a.cfg, &msg, 4).c_str());
        } else {
            if (progMode == "tty") std::fprintf(stderr, "\n");
            std::fprintf(stderr, "Cancelled.\n");
        }
        return 4;
    }
    if (status == SolveStatus::Error) {
        std::string msg = session.error();
        if (a.json) {
            std::printf("%s\n", solutionToJson(cube, session, a.cfg, &msg, 4).c_str());
        } else {
            if (progMode == "tty") std::fprintf(stderr, "\n");
            std::fprintf(stderr, "error: %s\n", msg.c_str());
        }
        return 4;
    }

    if (a.json) {
        std::printf("%s\n", solutionToJson(cube, session, a.cfg, nullptr, 0).c_str());
    } else {
        if (progMode == "tty") std::fprintf(stderr, "\n");
        printHumanResult(cube, session, a.cfg, cacheStatus);
    }
    return 0;
}

void appendJsonStringArray(std::ostream& o, const std::vector<std::string>& v) {
    o << "[";
    for (size_t i = 0; i < v.size(); ++i) {
        if (i) o << ",";
        o << jsonString(v[i]);
    }
    o << "]";
}

std::string puzzleMethodsToJson(const PuzzleDescriptor& pd, uint64_t resolvedSize = 0) {
    std::ostringstream o;
    o << "{\"ok\":true,\"puzzle\":" << jsonString(pd.id) << ",\"name\":" << jsonString(pd.name)
      << ",\"implemented\":" << (pd.implemented ? "true" : "false") << ",\"status\":"
      << jsonString(pd.implemented ? "implemented" : "planned")
      << ",\"arbitrarySize\":" << (pd.arbitrarySize ? "true" : "false");
    if (pd.fixedSize) o << ",\"fixedSize\":" << pd.fixedSize;
    if (resolvedSize) o << ",\"size\":" << resolvedSize;
    o << ",\"notation\":" << jsonString(pd.notation)
      << ",\"stateFormat\":" << jsonString(pd.stateFormat)
      << ",\"renderer\":" << jsonString(pd.renderer) << ",\"methods\":[";
    for (size_t i = 0; i < pd.methods.size(); ++i) {
        const PuzzleMethodDescriptor& m = pd.methods[i];
        if (i) o << ",";
        o << "{\"id\":" << jsonString(m.id) << ",\"name\":" << jsonString(m.name)
          << ",\"description\":" << jsonString(m.description) << ",\"aliases\":";
        appendJsonStringArray(o, m.aliases);
        o << ",\"beta\":" << (m.beta ? "true" : "false")
          << ",\"implemented\":" << (m.implemented ? "true" : "false") << ",\"stages\":[";
        for (size_t j = 0; j < m.stages.size(); ++j) {
            if (j) o << ",";
            o << "{\"id\":" << jsonString(m.stages[j].id) << ",\"name\":"
              << jsonString(m.stages[j].name) << "}";
        }
        o << "],\"stopAfter\":";
        appendJsonStringArray(o, m.stopAfter);
        o << ",\"options\":";
        appendJsonStringArray(o, m.options);
        o << "}";
    }
    o << "]}";
    return o.str();
}

void printPuzzleMethodsHuman(const PuzzleDescriptor& pd) {
    std::printf("%s (%s) — %s\n", pd.name.c_str(), pd.id.c_str(),
                pd.implemented ? "implemented" : "planned");
    std::printf("  Renderer: %s | Notation: %s\n", pd.renderer.c_str(), pd.notation.c_str());
    for (const auto& m : pd.methods) {
        std::printf("  - %s", m.id.c_str());
        if (m.beta) std::printf(" (beta)");
        if (!m.implemented) std::printf(" [planned]");
        std::printf(" — %s\n", m.name.c_str());
        std::printf("      stages: ");
        for (size_t j = 0; j < m.stages.size(); ++j) {
            if (j) std::printf(" -> ");
            std::printf("%s", m.stages[j].id.c_str());
        }
        std::printf("\n");
    }
}

void printCube3MethodsHuman() {
    std::printf("Methods: optimal, cfop, roux, zz, petrus, bld\n\n");
    std::printf("Optimal:\n  Two-phase Kociemba. Modes: fast (first solution), optimal (proven optimal).\n");
    std::printf("  Metrics: HTM (default), QTM.\n\n");
    std::printf("CFOP:\n  cross -> f2l -> last layer. LL plans: oll_pll (ollLooks 1/2, pllLooks 1/2),\n");
    std::printf("  coll_epll, ollcp_epll, zbll (ZBLS->ZBLL), zbls_zbll, wv (EOCross->F2L-1->WV->PLL),\n");
    std::printf("  vhls (F2L-1->VHLS->COLL->EPLL), custom (comma-separated: eoll,ocll,oll,cpll,epll,\n");
    std::printf("  pll,coll,ollcp,zbls,zbll,wv,vhls).\n");
    std::printf("  Neutrality: White/fixed, White-Yellow/opposite, Full CN/full.\n");
    std::printf("  Search depth: off, normal (4 early-stage candidates), extended (8).\n");
    std::printf("  CFOP options: --oll-looks, --pll-looks, --custom-chain, --neutrality,\n");
    std::printf("  --search-depth, --stop-after.\n\n");
    std::printf("Roux:\n  fb -> sb -> cmll -> lse_eo -> lse_ulur -> lse_l4e (or --roux-eolr: eolr -> lse_l4e).\n");
    std::printf("  Options: --neutrality, --search-depth, --roux-eolr, --roux-right-block, --stop-after (fb, sb, cmll, ...).\n\n");
    std::printf("ZZ:\n  eoline (or --zz-cross: eocross) -> f2l -> last layer (same LL plans as CFOP).\n");
    std::printf("  Options: --neutrality, --search-depth, --zz-cross, --ll-plan, --stop-after.\n");
    std::printf("Petrus:\n  p222 -> p223 -> eo -> (cross_edge -> f2l3 for advanced LL) -> f2l -> last layer.\n");
    std::printf("  Options: --neutrality, --search-depth, --ll-plan, --stop-after.\n\n");
    std::printf("BLD:\n  Old Pochmann or M2 edges + Old Pochmann corners, Speffz memo, grouped execution.\n");
    std::printf("  Option: --bld-edges m2|op.\n\n");
    std::printf("Single stages (--single-stage ID):\n  cross, f2l, f2l3, f2l_last, f2l_last_eo, eoll, ocll, oll, cpll, epll, pll,\n");
    std::printf("  coll, ollcp, zbls, vhls, wv, zbll, eoline, eocross, zzf2l, fb, sb, cmll, lse_eo,\n");
    std::printf("  lse_ulur, lse_l4e, p222, p223, petrus_eo, petrus_crossedge, petrus_f2l, optimal, bld.\n\n");
    std::printf("Use `cube-solver methods --json` for the full machine-readable registry.\n");
}

int cmdMethods(const std::vector<std::string>& args) {
    bool json = false;
    std::string puzzle = "3x3";
    bool havePuzzle = false;
    std::string sizeRaw;
    bool haveSize = false;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        if (arg == "--json") json = true;
        else if (arg == "-h" || arg == "--help") {
            std::printf("Usage: cube-solver methods [--json] [--puzzle NAME] [--size N]\n");
            return 0;
        } else if (arg == "--puzzle") {
            if (i + 1 >= args.size()) {
                std::fprintf(stderr, "error: missing value for --puzzle\n");
                return 2;
            }
            puzzle = args[++i];
            havePuzzle = true;
        } else if (arg.rfind("--puzzle=", 0) == 0) {
            puzzle = arg.substr(9);
            havePuzzle = true;
        } else if (arg == "--size") {
            if (i + 1 >= args.size()) {
                std::fprintf(stderr, "error: missing value for --size\n");
                return 2;
            }
            sizeRaw = args[++i];
            haveSize = true;
        } else if (arg.rfind("--size=", 0) == 0) {
            sizeRaw = arg.substr(7);
            haveSize = true;
        } else {
            std::fprintf(stderr, "error: unknown methods option '%s'\n", arg.c_str());
            return 2;
        }
    }
    if (!havePuzzle && !haveSize) {
        if (json) {
            std::printf("%s", describeMethodsJson().c_str());
            return 0;
        }
        printCube3MethodsHuman();
        return 0;
    }
    uint64_t explicitSize = 0;
    if (haveSize && !parsePositiveU64(sizeRaw, explicitSize)) {
        std::fprintf(stderr, "error: invalid --size value '%s'\n", sizeRaw.c_str());
        return 2;
    }
    PuzzleResolution res;
    std::string err;
    if (!resolvePuzzle(puzzle, explicitSize, res, &err)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        if (json) printMinimalErrorJson(err, 2);
        return 2;
    }
    if (res.descriptor->id == "3x3") {
        if (json) std::printf("%s", describeMethodsJson().c_str());
        else printCube3MethodsHuman();
        return 0;
    }
    if (json) std::printf("%s\n", puzzleMethodsToJson(*res.descriptor, res.size).c_str());
    else printPuzzleMethodsHuman(*res.descriptor);
    return 0;
}

int cmdPuzzles(const std::vector<std::string>& args) {
    bool json = false;
    for (const auto& arg : args) {
        if (arg == "--json") json = true;
        else if (arg == "-h" || arg == "--help") {
            std::printf("Usage: cube-solver puzzles [--json]\n");
            return 0;
        } else {
            std::fprintf(stderr, "error: unknown puzzles option '%s'\n", arg.c_str());
            return 2;
        }
    }
    if (json) {
        std::printf("%s\n", puzzlesJson().c_str());
        return 0;
    }
    std::printf("Supported puzzles (beta methods are marked):\n");
    for (const auto& pd : puzzleDescriptors()) {
        std::printf("\n%s — %s [%s]\n", pd.id.c_str(), pd.name.c_str(),
                    pd.implemented ? "implemented" : "planned");
        if (pd.arbitrarySize) std::printf("  size: arbitrary N >= 2 (--size N)\n");
        else if (pd.fixedSize) std::printf("  size: %llu\n", static_cast<unsigned long long>(pd.fixedSize));
        std::printf("  renderer: %s | notation: %s\n", pd.renderer.c_str(), pd.notation.c_str());
        for (const auto& m : pd.methods) {
            std::printf("  - %s", m.id.c_str());
            if (m.beta) std::printf(" (beta)");
            if (!m.implemented) std::printf(" [planned]");
            std::printf(" — %s\n", m.name.c_str());
        }
    }
    std::printf("\nUse `cube-solver puzzles --json` or `cube-solver methods --puzzle NAME --json` for details.\n");
    return 0;
}

int cmdTables(const std::vector<std::string>& args) {
    std::string sub = "status";
    std::string cacheDir = defaultCacheDir();
    bool json = false;
    bool haveSub = false;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        if (arg == "--json") json = true;
        else if (arg == "--cache-dir") {
            if (i + 1 >= args.size()) {
                std::fprintf(stderr, "error: missing value for --cache-dir\n");
                return 2;
            }
            cacheDir = args[++i];
        } else if (arg == "-h" || arg == "--help") {
            std::printf("Usage: cube-solver tables [status|build|clear] [--cache-dir DIR] [--json]\n");
            return 0;
        } else if (!arg.empty() && arg[0] == '-') {
            std::fprintf(stderr, "error: unknown tables option '%s'\n", arg.c_str());
            return 2;
        } else if (!haveSub) {
            sub = lower(arg);
            haveSub = true;
        } else {
            std::fprintf(stderr, "error: unexpected tables argument '%s'\n", arg.c_str());
            return 2;
        }
    }
    if (sub != "status" && sub != "build" && sub != "clear") {
        std::fprintf(stderr, "error: unknown tables command '%s' (use status, build or clear)\n", sub.c_str());
        return 2;
    }
    std::string path = kociembaCachePath(cacheDir);
    std::error_code ec;
    bool exists = std::filesystem::exists(path, ec);
    uint64_t fileSize = exists ? static_cast<uint64_t>(std::filesystem::file_size(path, ec)) : 0;
    if (sub == "status") {
        bool valid = false;
        std::string loadErr;
        if (exists) valid = loadKociembaCache(path, &loadErr);
        if (json) {
            std::printf("{\"cached\":%s,\"valid\":%s,\"path\":%s,\"bytes\":%llu}\n",
                        exists ? "true" : "false", valid ? "true" : "false", jsonString(path).c_str(),
                        static_cast<unsigned long long>(fileSize));
        } else if (!exists) {
            std::printf("Kociemba tables: not cached (will build on first optimal solve: %s)\n", path.c_str());
        } else {
            std::printf("Kociemba tables: %s at %s (%llu bytes)\n",
                        valid ? "valid" : "invalid/corrupt", path.c_str(),
                        static_cast<unsigned long long>(fileSize));
        }
        return valid || !exists ? 0 : 4;
    }
    if (sub == "clear") {
        std::error_code rmec;
        bool removed = std::filesystem::remove(path, rmec);
        if (json) {
            std::printf("{\"cleared\":%s,\"path\":%s}\n", removed ? "true" : "false", jsonString(path).c_str());
        } else {
            std::printf(removed ? "Removed %s\n" : "No cache file at %s\n", path.c_str());
        }
        return 0;
    }
    // build
    if (exists) {
        std::string loadErr;
        if (loadKociembaCache(path, &loadErr)) {
            if (json) {
                std::printf("{\"ok\":true,\"cached\":true,\"path\":%s,\"bytes\":%llu}\n",
                            jsonString(path).c_str(), static_cast<unsigned long long>(fileSize));
            } else {
                std::printf("Kociemba tables already cached at %s\n", path.c_str());
            }
            return 0;
        }
    }
    auto tables = kociembaTables();
    Timer timer;
    bool tty = CUBE_ISATTY(fileno(stderr)) && !json;
    auto last = std::chrono::steady_clock::now();
    while (!tables->distReady()) {
        tables->stepBuild(400000);
        if (tty) {
            auto now = std::chrono::steady_clock::now();
            double since = std::chrono::duration<double, std::milli>(now - last).count();
            if (since >= 60.0 || tables->distReady()) {
                last = now;
                uint64_t done = tables->tableStatesDone(), total = tables->tableStatesTotal();
                std::fprintf(stderr, "\r\x1b[2KBuilding optimal tables: %s/%s (%d%%) | %.1f ms",
                             formatInt(done).c_str(), formatInt(total).c_str(),
                             static_cast<int>(total ? 100.0 * done / total : 0.0), timer.ms());
                if (tables->distReady()) std::fprintf(stderr, "\n");
                std::fflush(stderr);
            }
        }
    }
    ensureDir(cacheDir);
    std::string serr;
    bool saved = saveKociembaCache(path, &serr);
    if (json) {
        std::error_code bec;
        uint64_t savedSize = saved && std::filesystem::exists(path, bec)
                                 ? static_cast<uint64_t>(std::filesystem::file_size(path, bec))
                                 : 0;
        std::printf("{\"ok\":%s,\"cached\":%s,\"path\":%s,\"bytes\":%llu,\"elapsedMs\":%s%s}\n",
                    saved ? "true" : "false", saved ? "true" : "false", jsonString(path).c_str(),
                    static_cast<unsigned long long>(savedSize),
                    formatJsonDouble(timer.ms()).c_str(),
                    saved ? "" : (",\"error\":" + jsonString(serr)).c_str());
    } else if (saved) {
        std::printf("Built Kociemba tables in %s and saved to %s\n", formatSeconds(timer.ms()).c_str(),
                    path.c_str());
    } else {
        std::fprintf(stderr, "Tables built in %s but cache could not be saved: %s\n",
                     formatSeconds(timer.ms()).c_str(), serr.c_str());
    }
    return saved ? 0 : 4;
}

int cmdValidate(const std::vector<std::string>& args) {
    SolveArgs a;
    a.cacheDir = defaultCacheDir();
    std::string err;
    std::vector<std::string> positional;
    bool json = false;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        auto need = [&](const char* name, std::string& out) -> bool {
            if (i + 1 >= args.size()) {
                std::fprintf(stderr, "error: missing value for %s\n", name);
                return false;
            }
            out = args[++i];
            return true;
        };
        std::string val;
        if (arg == "--json") json = true;
        else if (arg == "-h" || arg == "--help") {
            std::printf("Usage: cube-solver validate [INPUT | --scramble ALG | --state STATE | --facelets 54-CHARS | -] [--puzzle NAME] [--size N] [--json]\n");
            return 0;
        } else if (arg == "--facelets") {
            if (!need("--facelets", val)) return 2;
            a.facelets = val;
            a.haveFacelets = true;
        } else if (arg.rfind("--facelets=", 0) == 0) {
            a.facelets = arg.substr(11);
            a.haveFacelets = true;
        } else if (arg == "--state") {
            if (!need("--state", val)) return 2;
            a.state = val;
            a.haveState = true;
        } else if (arg.rfind("--state=", 0) == 0) {
            a.state = arg.substr(8);
            a.haveState = true;
        } else if (arg == "--scramble") {
            if (!need("--scramble", val)) return 2;
            a.scramble = val;
            a.haveScramble = true;
        } else if (arg.rfind("--scramble=", 0) == 0) {
            a.scramble = arg.substr(11);
            a.haveScramble = true;
        } else if (arg == "--puzzle") {
            if (!need("--puzzle", val)) return 2;
            a.puzzle = val;
            a.havePuzzle = true;
        } else if (arg.rfind("--puzzle=", 0) == 0) {
            a.puzzle = arg.substr(9);
            a.havePuzzle = true;
        } else if (arg == "--size") {
            if (!need("--size", val)) return 2;
            a.sizeRaw = val;
            a.haveSize = true;
        } else if (arg.rfind("--size=", 0) == 0) {
            a.sizeRaw = arg.substr(7);
            a.haveSize = true;
        } else if (arg == "-" || arg.empty() || arg[0] != '-') {
            positional.push_back(arg);
        } else {
            std::fprintf(stderr, "error: unknown validate option '%s'\n", arg.c_str());
            return 2;
        }
    }
    if (positional.size() == 1) {
        a.positional = positional[0];
        a.havePositional = true;
    } else if (positional.size() > 1) {
        bool allTokens = true;
        for (const auto& p : positional)
            if (p == "-") allTokens = false;
        if (!allTokens) {
            std::fprintf(stderr, "error: too many positional arguments\n");
            return 2;
        }
        std::string joined;
        for (size_t i = 0; i < positional.size(); ++i) {
            if (i) joined += " ";
            joined += positional[i];
        }
        a.positional = joined;
        a.havePositional = true;
    }

    PuzzleResolution pres;
    if (!preparePuzzleSelection(a, pres, err)) {
        std::fprintf(stderr, "error: %s\n", err.c_str());
        if (json) printMinimalErrorJson(err, 2);
        return 2;
    }
    if (pres.descriptor->id != "3x3") {
        const PuzzleDescriptor& pd = *pres.descriptor;
        bool usageError = false;
        std::string canonical;
        bool ok = resolveGenericFromArgs(a, pres, canonical, err, &usageError);
        if (json) {
            if (ok) {
                std::printf("{\"ok\":true,\"valid\":true,\"puzzle\":%s",
                            jsonString(pd.id).c_str());
                if (pres.size != 0) std::printf(",\"size\":%llu",
                                                 static_cast<unsigned long long>(pres.size));
                std::printf(",\"state\":%s}\n", jsonString(canonical).c_str());
            } else {
                std::printf("{\"ok\":false,\"valid\":false,\"puzzle\":%s",
                            jsonString(pd.id).c_str());
                if (pres.size != 0) std::printf(",\"size\":%llu",
                                                 static_cast<unsigned long long>(pres.size));
                std::printf(",\"error\":%s}\n", jsonString(err).c_str());
            }
        } else if (ok) {
            std::printf("Valid %s state.\nState: %s\n", pd.name.c_str(), canonical.c_str());
        } else {
            std::fprintf(stderr, "error: %s\n", err.c_str());
        }
        if (ok) return 0;
        return usageError ? 2 : 3;
    }

    Cube cube;
    bool usageError = false;
    bool ok = resolveCubeFromArgs(a, "validate", cube, err, &usageError);
    if (ok) {
        std::string verr;
        ok = isValidState(cube, &verr);
        if (!ok) err = "invalid cube state: " + verr;
    }
    if (json) {
        if (ok) {
            std::printf("{\"ok\":true,\"valid\":true,\"facelets\":%s}\n",
                        jsonString(faceletsToString(toFacelets(cube))).c_str());
        } else {
            std::printf("{\"ok\":false,\"valid\":false,\"error\":%s}\n", jsonString(err).c_str());
        }
    } else if (ok) {
        std::printf("Valid 3x3 state.\nFacelets: %s\n", faceletsToString(toFacelets(cube)).c_str());
    } else {
        std::fprintf(stderr, "error: %s\n", err.c_str());
    }
    if (ok) return 0;
    return usageError ? 2 : 3;
}

} // namespace

int main(int argc, char** argv) {
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);
    if (args.empty() || args[0] == "-h" || args[0] == "--help" || args[0] == "help") {
        printUsage();
        return args.empty() ? 2 : 0;
    }
    const std::string cmd = args[0];
    std::vector<std::string> rest(args.begin() + 1, args.end());
    if (cmd == "version" || cmd == "--version" || cmd == "-v") {
        std::printf("cube-solver %s\n", CLI_VERSION);
        return 0;
    }
    if (cmd == "solve") return cmdSolve(rest);
    if (cmd == "methods") return cmdMethods(rest);
    if (cmd == "puzzles") return cmdPuzzles(rest);
    if (cmd == "tables") return cmdTables(rest);
    if (cmd == "validate") return cmdValidate(rest);
    std::fprintf(stderr, "error: unknown command '%s' (try `cube-solver help`)\n", cmd.c_str());
    return 2;
}
