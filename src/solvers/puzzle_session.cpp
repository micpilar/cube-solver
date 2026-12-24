#include "cube/puzzle.hpp"

#include "cube/cube.hpp"
#include "cube/cube2_solver.hpp"
#include "cube/nxn.hpp"
#include "cube/nxn_solver.hpp"
#include "cube/pipeline.hpp"
#include "cube/report.hpp"
#include "cube/sq1.hpp"

#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>
#include <vector>

namespace cube {
namespace {

std::string lowerCopy(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    return out;
}

std::string trimCopy(std::string_view s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return std::string(s.substr(a, b - a));
}

const PuzzleDescriptor* findDescriptorAny(std::string_view name) {
    std::string low = trimCopy(name);
    if (low.empty()) low = "3x3";
    for (const auto& p : puzzleDescriptors()) {
        if (p.id == low) return &p;
        for (const auto& a : p.aliases)
            if (lowerCopy(a) == low) return &p;
    }
    return nullptr;
}

bool parseBoolValue(const std::string& v, bool& out) {
    std::string l = lowerCopy(trimCopy(v));
    if (l == "1" || l == "true" || l == "yes" || l == "on") {
        out = true;
        return true;
    }
    if (l == "0" || l == "false" || l == "no" || l == "off") {
        out = false;
        return true;
    }
    return false;
}

bool parseIntValue(const std::string& v, int& out) {
    std::string s = trimCopy(v);
    if (s.empty()) return false;
    char* end = nullptr;
    long n = std::strtol(s.c_str(), &end, 10);
    if (!end || *end != '\0') return false;
    if (n < -1000000 || n > 1000000) return false;
    out = static_cast<int>(n);
    return true;
}

bool cube3ConfigFromGeneric(const PuzzleRunConfig& config, PlanConfig& cfg, std::string& err) {
    cfg = PlanConfig{};
    if (!config.method.empty()) {
        const PuzzleMethodDescriptor* md = findMethodDescriptor("3x3", config.method);
        if (!md) {
            err = "unknown method '" + config.method + "'";
            return false;
        }
        if (!md->implemented) {
            err = "method '" + md->id + "' is not implemented yet";
            return false;
        }
        if (!parseMethodName(md->id, cfg.method)) {
            err = "unknown method '" + md->id + "'";
            return false;
        }
    }
    for (const auto& kv : config.options) {
        std::string key = lowerCopy(trimCopy(kv.first));
        const std::string& val = kv.second;
        if (key == "neutrality" || key == "colorneutrality") {
            if (!parseNeutralityName(val, cfg.neutrality)) {
                err = "unknown neutrality mode '" + val +
                      "' (use fixed/white, opposite/white-yellow or full/CN)";
                return false;
            }
        } else if (key == "searchdepth") {
            if (!parseSearchDepthName(val, cfg.searchDepth)) {
                err = "unknown search depth '" + val + "' (use off, normal or extended)";
                return false;
            }
        } else if (key == "rouxrightblock") {
            if (!parseBoolValue(val, cfg.rouxRightBlock)) {
                err = "invalid boolean for rouxRightBlock";
                return false;
            }
        } else if (key == "metric") {
            std::string l = lowerCopy(trimCopy(val));
            if (l == "htm" || l == "stm" || l == "ftm") cfg.metric = Metric::HTM;
            else if (l == "qtm") cfg.metric = Metric::QTM;
            else {
                err = "unknown metric '" + val + "' (use htm or qtm)";
                return false;
            }
        } else if (key == "optimalmode" || key == "mode") {
            std::string l = lowerCopy(trimCopy(val));
            if (l == "fast" || l == "first") cfg.optimalMode = OptimalMode::Fast;
            else if (l == "optimal" || l == "proven" || l == "proven-optimal" || l == "proof")
                cfg.optimalMode = OptimalMode::ProvenOptimal;
            else {
                err = "unknown optimal mode '" + val + "' (use fast or optimal)";
                return false;
            }
        } else if (key == "llplan" || key == "ll") {
            cfg.llPlan = val;
        } else if (key == "olllooks") {
            int n = 0;
            if (!parseIntValue(val, n) || (n != 1 && n != 2)) {
                err = "--oll-looks must be 1 or 2";
                return false;
            }
            cfg.ollLooks = n;
        } else if (key == "plllooks") {
            int n = 0;
            if (!parseIntValue(val, n) || (n != 1 && n != 2)) {
                err = "--pll-looks must be 1 or 2";
                return false;
            }
            cfg.pllLooks = n;
        } else if (key == "customchain") {
            cfg.customChain = val;
        } else if (key == "zzcross") {
            if (!parseBoolValue(val, cfg.zzCross)) {
                err = "invalid boolean for zzCross";
                return false;
            }
        } else if (key == "rouxeolr") {
            if (!parseBoolValue(val, cfg.rouxEolr)) {
                err = "invalid boolean for rouxEolr";
                return false;
            }
        } else if (key == "bldm2edges") {
            if (!parseBoolValue(val, cfg.bldM2Edges)) {
                err = "invalid boolean for bldM2Edges";
                return false;
            }
        } else if (key == "size") {
            // Sizes are resolved by the registry; a fixed 3x3 ignores size 3.
        } else {
            err = "unknown option '" + kv.first + "' for 3x3";
            return false;
        }
    }
    cfg.stopAfter = config.stopAfter;
    cfg.singleStage = config.singleStage;
    cfg.timeLimitMs = config.timeLimitMs;
    cfg.nodeLimit = config.nodeLimit;
    return true;
}

bool parseCanonicalCube3(std::string_view text, Cube& cube, std::string& err,
                         std::string* canonicalOut) {
    std::string compact;
    compact.reserve(text.size());
    for (char c : text)
        if (!std::isspace(static_cast<unsigned char>(c))) compact.push_back(c);
    if (compact.size() != 54) {
        err = "facelet string must contain exactly 54 letters (got " +
              std::to_string(compact.size()) + ")";
        return false;
    }
    Facelets f;
    if (!faceletsFromString(compact, f, &err)) {
        err = "invalid facelet string: " + err;
        return false;
    }
    if (!fromFacelets(f, cube, &err)) {
        err = "invalid cube state: " + err;
        return false;
    }
    std::string verr;
    if (!isValidState(cube, &verr)) {
        err = "invalid cube state: " + verr;
        return false;
    }
    if (canonicalOut) *canonicalOut = faceletsToString(toFacelets(cube));
    return true;
}

bool parseCube3Input(std::string_view raw, bool allowEmpty, std::string& canonical,
                     std::string& err, bool* wasCanonicalState) {
    if (wasCanonicalState) *wasCanonicalState = false;
    std::string text = trimCopy(raw);
    if (text.empty()) {
        if (!allowEmpty) {
            err = "empty input: expected a scramble or a 54-character facelet string";
            return false;
        }
        canonical = faceletsToString(toFacelets(Cube::solved()));
        return true;
    }
    std::string compact;
    compact.reserve(text.size());
    for (char c : text)
        if (!std::isspace(static_cast<unsigned char>(c))) compact.push_back(c);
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
        Cube cube;
        if (!parseCanonicalCube3(compact, cube, err, &canonical)) return false;
        if (wasCanonicalState) *wasCanonicalState = true;
        return true;
    }
    std::vector<int> norm;
    if (!normalizeAlg(text, norm, &err)) {
        err = "could not parse input as a scramble or 54-character facelets: " + err;
        return false;
    }
    Cube cube = applyMoves(Cube::solved(), norm);
    std::string verr;
    if (!isValidState(cube, &verr)) {
        err = "scramble produced an invalid state: " + verr;
        return false;
    }
    canonical = faceletsToString(toFacelets(cube));
    return true;
}

bool isHexChar(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

bool parseSq1Input(std::string_view raw, bool allowEmpty, std::string& canonical,
                   std::string& err, bool* wasCanonicalState) {
    if (wasCanonicalState) *wasCanonicalState = false;
    std::string text = trimCopy(raw);
    if (text.empty()) {
        if (!allowEmpty) {
            err = "empty input: expected a Square-1 scramble or canonical 25-character state";
            return false;
        }
        canonical = sq1::stateToString(sq1::State::solved());
        return true;
    }
    std::string compact;
    compact.reserve(text.size());
    for (char c : text)
        if (!std::isspace(static_cast<unsigned char>(c))) compact.push_back(c);
    if (compact.size() == 25 && (compact[24] == '0' || compact[24] == '1')) {
        bool hex = true;
        for (int i = 0; i < 24; ++i)
            if (!isHexChar(compact[static_cast<size_t>(i)])) {
                hex = false;
                break;
            }
        if (hex) {
            sq1::State st;
            std::string serr;
            if (!sq1::parseState(compact, st, &serr)) {
                err = serr;
                return false;
            }
            canonical = sq1::stateToString(st);
            if (wasCanonicalState) *wasCanonicalState = true;
            return true;
        }
    }
    sq1::State st;
    std::string serr;
    if (!sq1::parseScramble(text, st, nullptr, &serr)) {
        err = "could not parse Square-1 input: " + serr;
        return false;
    }
    std::string verr;
    if (!sq1::isValidState(st, &verr)) {
        err = "Square-1 scramble produced an invalid state: " + verr;
        return false;
    }
    canonical = sq1::stateToString(st);
    return true;
}


// ---------------------------------------------------------------------------
// Cube-family helpers (2x2, 4x4 and arbitrary NxN)

bool parseU64Strict(const std::string& raw, uint64_t& out) {
    std::string s = trimCopy(raw);
    if (s.empty()) return false;
    uint64_t v = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        uint64_t d = static_cast<uint64_t>(c - '0');
        if (v > (UINT64_MAX - d) / 10) return false;
        v = v * 10 + d;
    }
    out = v;
    return true;
}

struct ParsedCubeOptions {
    std::string metric = "htm";
    bool parity = true;
    bool haveParity = false;
    std::string optimalMode = "fast";
    std::string llPlan;
    uint64_t size = 0;
};

std::string canonicalCubeOption(std::string_view key) {
    std::string low = lowerCopy(trimCopy(key));
    if (low == "optimalmode" || low == "mode") return "optimalmode";
    if (low == "llplan" || low == "ll") return "llplan";
    return low;
}

bool cubeMethodAllowsOption(const PuzzleMethodDescriptor& md, const std::string& canonical) {
    if (canonical == "size") return true; // meta option resolved by the registry
    for (const auto& raw : md.options) {
        if (canonicalCubeOption(raw) == canonical) return true;
    }
    return false;
}

bool parseCubeMethodOptions(const PuzzleDescriptor& pd, const PuzzleMethodDescriptor& md,
                            const PuzzleRunConfig& config, uint64_t resolvedSize,
                            ParsedCubeOptions& out, std::string& err) {
    out = ParsedCubeOptions{};
    for (const auto& kv : config.options) {
        std::string canon = canonicalCubeOption(kv.first);
        if (!cubeMethodAllowsOption(md, canon)) {
            err = "unknown option '" + kv.first + "' for " + pd.name + " method '" + md.id + "'";
            return false;
        }
        const std::string& val = kv.second;
        if (canon == "size") {
            uint64_t sz = 0;
            if (!parseU64Strict(val, sz)) {
                err = "invalid size '" + val + "'";
                return false;
            }
            if (resolvedSize != 0 && sz != resolvedSize) {
                err = "size " + std::to_string(sz) + " conflicts with puzzle '" + pd.id + "' size " +
                      std::to_string(resolvedSize);
                return false;
            }
            if (sz < 2) {
                err = "cube size must be at least 2";
                return false;
            }
            out.size = sz;
        } else if (canon == "metric") {
            std::string l = lowerCopy(trimCopy(val));
            if (l == "htm" || l == "qtm") out.metric = l;
            else {
                err = "unknown metric '" + val + "' (use htm or qtm)";
                return false;
            }
        } else if (canon == "optimalmode") {
            std::string l = lowerCopy(trimCopy(val));
            if (l == "fast" || l == "first") out.optimalMode = "fast";
            else if (l == "optimal" || l == "proven" || l == "proven-optimal" || l == "proof")
                out.optimalMode = "optimal";
            else {
                err = "unknown optimal mode '" + val + "' (use fast or optimal)";
                return false;
            }
        } else if (canon == "parity") {
            bool b = false;
            if (!parseBoolValue(val, b)) {
                err = "invalid boolean for parity";
                return false;
            }
            out.parity = b;
            out.haveParity = true;
        } else if (canon == "llplan") {
            std::string p = trimCopy(val);
            if (p.empty()) {
                err = "llPlan must not be empty";
                return false;
            }
            out.llPlan = p;
        } else {
            err = "unknown option '" + kv.first + "' for " + pd.name + " method '" + md.id + "'";
            return false;
        }
    }
    return true;
}

const PuzzleMethodDescriptor* resolveCubeMethodDescriptor(const PuzzleDescriptor& pd,
                                                         const PuzzleRunConfig& config,
                                                         std::string& err) {
    if (config.method.empty()) {
        for (const auto& m : pd.methods) {
            if (m.implemented) return &m;
        }
        err = "puzzle '" + pd.id + "' has no implemented methods yet";
        return nullptr;
    }
    const PuzzleMethodDescriptor* md = findMethodDescriptor(pd, config.method);
    if (!md) {
        err = "unknown method '" + config.method + "' for " + pd.name;
        return nullptr;
    }
    if (!md->implemented) {
        err = "method '" + md->id + "' is not implemented yet for " + pd.name;
        return nullptr;
    }
    return md;
}

bool buildCubeFamilyPlan(const PuzzleResolution& res, const PuzzleRunConfig& config,
                         PuzzlePlanInfo& out, std::string& err) {
    out = PuzzlePlanInfo{};
    if (!res.descriptor) {
        err = "no puzzle selected";
        return false;
    }
    const PuzzleDescriptor& pd = *res.descriptor;
    if (!pd.implemented) {
        err = "puzzle '" + pd.id + "' is not implemented yet";
        return false;
    }
    if (res.size == 0) {
        err = "puzzle '" + pd.id + "' requires a cube size";
        return false;
    }
    std::string serr;
    if (!nxn::validateSize(res.size, &serr)) {
        err = serr;
        return false;
    }
    if (config.size != 0 && config.size != res.size) {
        err = "size " + std::to_string(config.size) + " conflicts with puzzle '" + pd.id +
              "' size " + std::to_string(res.size);
        return false;
    }

    const PuzzleMethodDescriptor* md = resolveCubeMethodDescriptor(pd, config, err);
    if (!md) return false;

    ParsedCubeOptions po;
    if (!parseCubeMethodOptions(pd, *md, config, res.size, po, err)) return false;
    if (po.size != 0 && po.size != res.size) {
        err = "size " + std::to_string(po.size) + " conflicts with puzzle '" + pd.id + "' size " +
              std::to_string(res.size);
        return false;
    }

    const std::vector<PuzzleStageDescriptor>& full = md->stages;
    if (full.empty()) {
        err = "method '" + md->id + "' has no stages";
        return false;
    }
    if (!config.singleStage.empty() && !config.stopAfter.empty()) {
        err = "stop-after cannot be combined with single-stage solving";
        return false;
    }
    auto findStageIndex = [&](const std::string& raw) -> int {
        std::string id = lowerCopy(trimCopy(raw));
        for (size_t i = 0; i < full.size(); ++i)
            if (full[i].id == id) return static_cast<int>(i);
        return -1;
    };
    auto available = [&]() {
        std::string s;
        for (size_t i = 0; i < full.size(); ++i) {
            if (i) s += ", ";
            s += full[i].id;
        }
        return s;
    };

    if (!config.singleStage.empty()) {
        int idx = findStageIndex(config.singleStage);
        if (idx < 0) {
            err = "unknown single stage '" + config.singleStage + "' for " + pd.name +
                  " method '" + md->id + "'; available: " + available();
            return false;
        }
        out.stages.push_back(full[static_cast<size_t>(idx)]);
        out.singleStage = true;
        out.truncated = false;
        out.requestedStop.clear();
        return true;
    }

    out.stages = full;
    out.stopChoices = full;
    if (!config.stopAfter.empty()) {
        int idx = findStageIndex(config.stopAfter);
        if (idx < 0) {
            err = "unknown stop-after stage '" + config.stopAfter + "' for " + pd.name +
                  " method '" + md->id + "'; available: " + available();
            return false;
        }
        out.stages.resize(static_cast<size_t>(idx) + 1);
        out.truncated = static_cast<size_t>(idx) + 1 < full.size();
        out.requestedStop = out.stages.back().id;
    }
    return true;
}

bool isCubeFaceletChar(char c) {
    switch (std::toupper(static_cast<unsigned char>(c))) {
    case 'U': case 'R': case 'F': case 'D': case 'L': case 'B':
    case 'W': case 'Y': case 'G': case 'O':
        return true;
    default:
        return false;
    }
}

bool parseCubeFamilyInput(const PuzzleResolution& res, std::string_view raw, bool allowEmpty,
                          std::string& canonical, std::string& err, bool* wasCanonicalState) {
    if (wasCanonicalState) *wasCanonicalState = false;
    const PuzzleDescriptor* pd = res.descriptor;
    if (!pd) {
        err = "no puzzle selected";
        return false;
    }
    std::string serr;
    if (!nxn::validateSize(res.size, &serr)) {
        err = serr;
        return false;
    }
    const int N = static_cast<int>(res.size);
    const size_t want = static_cast<size_t>(6LL) * static_cast<size_t>(N) *
                        static_cast<size_t>(N);
    std::string text = trimCopy(raw);
    if (text.empty()) {
        if (!allowEmpty) {
            err = "empty input: expected a scramble or a " + std::to_string(want) +
                  "-character facelet string";
            return false;
        }
        canonical = nxn::stateToString(nxn::State::solved(N));
        return true;
    }
    std::string compact;
    compact.reserve(text.size());
    for (char c : text)
        if (!std::isspace(static_cast<unsigned char>(c))) compact.push_back(c);
    bool looksFacelets = compact.size() == want;
    if (looksFacelets) {
        for (char c : compact) {
            if (!isCubeFaceletChar(c)) {
                looksFacelets = false;
                break;
            }
        }
    }
    if (looksFacelets) {
        nxn::State st;
        std::string perr;
        if (!nxn::parseState(compact, N, st, &perr)) {
            err = "invalid facelet string: " + perr;
            return false;
        }
        std::string verr;
        if (!nxn::isValidState(st, &verr)) {
            err = "invalid cube state: " + verr;
            return false;
        }
        canonical = nxn::stateToString(st);
        if (wasCanonicalState) *wasCanonicalState = true;
        return true;
    }
    std::vector<nxn::Move> norm;
    std::string perr;
    if (!nxn::normalizeAlg(text, N, norm, &perr)) {
        err = "could not parse input as a scramble or " + std::to_string(want) +
              "-character facelets: " + perr;
        return false;
    }
    nxn::State st = nxn::applyMoves(nxn::State::solved(N), norm);
    std::string verr;
    if (!nxn::isValidState(st, &verr)) {
        err = "scramble produced an invalid state: " + verr;
        return false;
    }
    canonical = nxn::stateToString(st);
    return true;
}

int nxnMoveHtm(const nxn::Move&) { return 1; }
int nxnMoveQtm(const nxn::Move& m) { return m.power == 2 ? 2 : 1; }

std::string cube2PreconditionStage(const std::string& method, const std::string& stage) {
    if (method == "ortega") {
        if (stage == "oll") return "face";
        if (stage == "pbl") return "oll";
    } else if (method == "lbl") {
        if (stage == "oll") return "first_layer";
        if (stage == "pll") return "lbl_oll";
    }
    return {};
}

std::string cubeNPreconditionStage(const std::string& method, const std::string& stage) {
    if (method == "reduction" || method == "beginner") {
        if (stage == "edge_pairing") return "centers";
        if (stage == "reduce_to_3x3" || stage == "three_by_three") return "edge_pairing";
    } else if (method == "yau") {
        if (stage == "cross_edges") return "first_centers";
        if (stage == "remaining_centers") return "cross_edges";
        if (stage == "edge_pairing") return "remaining_centers";
        if (stage == "three_by_three") return "edge_pairing";
    }
    return {};
}

bool cubeNGoalAny(const nxn::State& state, const std::string& method, const std::string& stage,
                  std::string* err) {
    if (state.N == 2) {
        // A 2x2x2 has no centres or wing orbits, so the pre-final reduction
        // stages are vacuously satisfied; the final stage must actually solve
        // the 2x2x2 (face-uniform up to whole-cube orientation).
        if (stage == "centers" || stage == "edge_pairing" || stage == "first_centers" ||
            stage == "cross_edges" || stage == "remaining_centers") {
            return true;
        }
        if (stage == "reduce_to_3x3" || stage == "three_by_three") {
            if (!state.isFaceUniform()) {
                if (err) *err = "stage goal: cube is not solved";
                return false;
            }
            return true;
        }
        if (err) *err = "unknown NxN stage '" + stage + "' for method '" + method + "'";
        return false;
    }
    return nxn::cubeNStageGoal(state, method, stage, err);
}

bool cube2PlanGoal(const nxn::State& state, const std::string& method, const std::string& stage,
                   std::string* err) {
    if (method == "lbl") {
        if (stage == "oll") return nxn::cube2StageGoal(state, "lbl_oll", err);
        if (stage == "pll") return nxn::cube2StageGoal(state, "pll", err);
    }
    return nxn::cube2StageGoal(state, stage, err);
}

bool cubeNPlanGoal(const nxn::State& state, const std::string& method, const std::string& stage,
                   std::string* err) {
    return cubeNGoalAny(state, method, stage, err);
}

std::string formatSingleToken(int token) { return formatAlg({token}); }

} // namespace

// ---------------------------------------------------------------------------
// Registry-backed planning

bool resolveSizeFromOptions(const PuzzleRunConfig& config, uint64_t& out, std::string& err) {
    out = config.size;
    for (const auto& kv : config.options) {
        if (canonicalCubeOption(kv.first) != "size") continue;
        uint64_t sz = 0;
        if (!parseU64Strict(kv.second, sz)) {
            err = "invalid size '" + kv.second + "'";
            return false;
        }
        if (out == 0) out = sz;
        break;
    }
    return true;
}

bool buildPuzzlePlan(const PuzzleResolution& res, const PuzzleRunConfig& config,
                     PuzzlePlanInfo& out, std::string* errOut) {
    out = PuzzlePlanInfo{};
    std::string err;
    auto fail = [&](const std::string& msg) {
        if (errOut) *errOut = msg;
        return false;
    };
    const PuzzleDescriptor* pdesc = res.descriptor;
    if (!pdesc) return fail("no puzzle selected");
    if (!pdesc->implemented) return fail("puzzle '" + pdesc->id + "' is not implemented yet");

    if (pdesc->id == "3x3") {
        PlanConfig cfg;
        if (!cube3ConfigFromGeneric(config, cfg, err)) return fail(err);
        Plan plan;
        if (!buildPlan(cfg, plan, &err)) return fail(err);
        out.singleStage = plan.singleStage;
        out.truncated = plan.truncated;
        out.requestedStop = plan.requestedStop;
        for (const auto& st : plan.stages) out.stages.push_back({st.id, st.name});
        if (config.singleStage.empty()) {
            PlanConfig fullCfg = cfg;
            fullCfg.stopAfter.clear();
            fullCfg.singleStage.clear();
            Plan full;
            std::string ferr;
            if (buildPlan(fullCfg, full, &ferr)) {
                for (const auto& st : full.stages)
                    out.stopChoices.push_back({st.id, st.name});
            }
        }
        return true;
    }

    if (pdesc->id == "sq1") {
        std::string requestedMethod = config.method.empty() ? "vandenbergh" : config.method;
        const PuzzleMethodDescriptor* md = findMethodDescriptor(*pdesc, requestedMethod);
        if (!md) return fail("unknown method '" + requestedMethod + "' for Square-1");
        if (!md->implemented)
            return fail("Square-1 method '" + md->id + "' is not implemented yet");
        for (const auto& kv : config.options) {
            std::string key = lowerCopy(trimCopy(kv.first));
            if (key != "metric" && key != "nodes" && key != "size")
                return fail("unknown option '" + kv.first + "' for Square-1");
        }
        if (!config.singleStage.empty() && !config.stopAfter.empty())
            return fail("stop-after cannot be combined with single-stage solving");

        std::vector<PuzzleStageDescriptor> fullStages = md->stages;
        auto findStageIndex = [&](const std::string& raw) -> int {
            std::string id = lowerCopy(trimCopy(raw));
            for (size_t i = 0; i < fullStages.size(); ++i)
                if (fullStages[i].id == id) return static_cast<int>(i);
            return -1;
        };
        auto available = [&]() {
            std::string s;
            for (size_t i = 0; i < fullStages.size(); ++i) {
                if (i) s += ", ";
                s += fullStages[i].id;
            }
            return s;
        };

        if (!config.singleStage.empty()) {
            int idx = findStageIndex(config.singleStage);
            if (idx < 0)
                return fail("unknown single stage '" + config.singleStage +
                            "' for Square-1 method '" + md->id + "'; available: " + available());
            out.stages.push_back(fullStages[static_cast<size_t>(idx)]);
            out.singleStage = true;
            out.truncated = false;
            out.requestedStop.clear();
            return true;
        }

        out.stages = fullStages;
        out.stopChoices = fullStages;
        if (!config.stopAfter.empty()) {
            int idx = findStageIndex(config.stopAfter);
            if (idx < 0)
                return fail("unknown stop-after stage '" + config.stopAfter +
                            "' for Square-1 method '" + md->id + "'; available: " + available());
            out.stages.resize(static_cast<size_t>(idx) + 1);
            out.truncated = static_cast<size_t>(idx) + 1 < fullStages.size();
            out.requestedStop = out.stages.back().id;
        }
        return true;
    }

    if (pdesc->id == "2x2" || pdesc->id == "4x4" || pdesc->id == "nxn") {
        if (!buildCubeFamilyPlan(res, config, out, err)) return fail(err);
        return true;
    }

    return fail("puzzle '" + pdesc->id + "' is not implemented yet");
}

bool buildPuzzlePlan(const std::string& puzzleId, const PuzzleRunConfig& config,
                     PuzzlePlanInfo& out, std::string* errOut) {
    PuzzleResolution res;
    std::string err;
    uint64_t explicitSize = 0;
    if (!resolveSizeFromOptions(config, explicitSize, err)) {
        if (errOut) *errOut = err;
        return false;
    }
    if (!resolvePuzzle(puzzleId, explicitSize, res, &err)) {
        if (errOut) *errOut = err;
        return false;
    }
    return buildPuzzlePlan(res, config, out, errOut);
}

// ---------------------------------------------------------------------------
// 3x3 adapter over the existing SolveSession

class Cube3Adapter final : public PuzzleSession {
public:
    Cube3Adapter() {
        session_.onProgress = [this](const Progress& p) {
            if (onProgress) onProgress(p);
        };
    }

    bool start(const std::string& canonicalState, const PuzzleRunConfig& config,
               std::string* err = nullptr) override;
    SolveStatus step(uint64_t workBudget = 4000000) override;
    void cancel() override { session_.cancel(); }
    const Progress& progress() const override { return session_.progress(); }
    const PuzzleSolveResult& result() const override { return result_; }
    const PuzzlePlanInfo& plan() const override { return plan_; }
    const std::string& error() const override {
        if (!session_.error().empty()) return session_.error();
        return ownError_;
    }

private:
    void refreshResult();

    SolveSession session_;
    Cube input_;
    PuzzleRunConfig runCfg_;
    PuzzlePlanInfo plan_;
    PuzzleSolveResult result_;
    std::string ownError_;
};

bool Cube3Adapter::start(const std::string& canonicalState, const PuzzleRunConfig& config,
                         std::string* errOut) {
    result_ = PuzzleSolveResult{};
    plan_ = PuzzlePlanInfo{};
    ownError_.clear();
    runCfg_ = config;
    Cube cube;
    std::string err;
    std::string canonical;
    if (!parseCanonicalCube3(canonicalState, cube, err, &canonical)) {
        ownError_ = err;
        result_.error = err;
        if (errOut) *errOut = err;
        return false;
    }
    PlanConfig cfg;
    if (!cube3ConfigFromGeneric(config, cfg, err)) {
        ownError_ = err;
        result_.error = err;
        if (errOut) *errOut = err;
        return false;
    }
    if (!session_.start(cube, cfg, &err)) {
        ownError_ = err;
        result_.ok = false;
        result_.error = err;
        result_.inputState = canonical;
        if (errOut) *errOut = err;
        refreshResult();
        result_.ok = false;
        result_.error = err;
        return false;
    }
    input_ = cube;
    const Plan& plan = session_.plan();
    plan_.singleStage = plan.singleStage;
    plan_.truncated = plan.truncated;
    plan_.requestedStop = plan.requestedStop;
    for (const auto& st : plan.stages) plan_.stages.push_back({st.id, st.name});
    if (config.singleStage.empty()) {
        PlanConfig fullCfg = cfg;
        fullCfg.stopAfter.clear();
        fullCfg.singleStage.clear();
        Plan full;
        std::string ferr;
        if (buildPlan(fullCfg, full, &ferr)) {
            for (const auto& st : full.stages) plan_.stopChoices.push_back({st.id, st.name});
        }
    }
    runCfg_.method = methodName(cfg.method);
    result_.inputState = canonical;
    result_.method = runCfg_.method;
    refreshResult();
    return true;
}

SolveStatus Cube3Adapter::step(uint64_t workBudget) {
    SolveStatus st = session_.step(workBudget);
    refreshResult();
    return st;
}

void Cube3Adapter::refreshResult() {
    const Solution& sol = session_.solution();
    const Plan& plan = session_.plan();
    result_.ok = sol.ok && sol.verified;
    result_.verified = sol.verified;
    result_.inputState = faceletsToString(toFacelets(input_));
    result_.method = runCfg_.method.empty() ? "cfop" : runCfg_.method;
    result_.solution = formatAlg(sol.moves);
    result_.moves.clear();
    for (int t : sol.moves) result_.moves.push_back(formatSingleToken(t));
    result_.plan.clear();
    for (const auto& st : plan.stages) result_.plan.push_back(st.id);
    result_.htm = sol.htm;
    result_.qtm = sol.qtm;
    result_.nodes = sol.nodes;
    result_.elapsedMs = sol.elapsedMs;
    result_.solutionsFound = session_.progress().solutions;
    result_.solved = result_.ok && applyMoves(input_, sol.moves).isSolved();
    result_.complete = result_.ok && !plan.truncated && !plan.singleStage;
    result_.error = sol.ok ? std::string() : session_.error();
    result_.stages.clear();
    for (const auto& r : sol.stages) {
        PuzzleStageResult ps;
        ps.id = r.id;
        ps.name = r.name;
        ps.alg = r.alg;
        ps.moves.clear();
        for (int t : r.moves) ps.moves.push_back(formatSingleToken(t));
        ps.caseName = r.caseName;
        ps.note = r.note;
        ps.fallback = r.fallback;
        ps.nodes = r.nodes;
        ps.elapsedMs = r.elapsedMs;
        ps.htm = r.htm;
        ps.qtm = r.qtm;
        result_.stages.push_back(std::move(ps));
    }
}

std::unique_ptr<PuzzleSession> createCube3Session() { return std::make_unique<Cube3Adapter>(); }

// ---------------------------------------------------------------------------
// Cube-family adapter (2x2, 4x4 and arbitrary NxN)

struct CubeSolverStage {
    std::string id;
    std::string name;
    std::vector<nxn::Move> moves;
};

class CubeFamilyAdapter final : public PuzzleSession {
public:
    explicit CubeFamilyAdapter(PuzzleResolution res) : res_(res) {}

    bool start(const std::string& canonicalState, const PuzzleRunConfig& config,
               std::string* errOut = nullptr) override;
    SolveStatus step(uint64_t workBudget = 4000000) override;
    void cancel() override { cancelled_ = true; }
    const Progress& progress() const override { return progress_; }
    const PuzzleSolveResult& result() const override { return result_; }
    const PuzzlePlanInfo& plan() const override { return plan_; }
    const std::string& error() const override { return error_; }

private:
    void emit();
    SolveStatus fail(const std::string& msg);
    SolveStatus finishCancel();
    bool shouldCancel();
    void reset();

    PuzzleResolution res_;
    const PuzzleMethodDescriptor* methodDesc_ = nullptr;
    PuzzleRunConfig cfg_;
    PuzzlePlanInfo plan_;
    PuzzleSolveResult result_;
    Progress progress_;
    Timer timer_;
    nxn::State original_;
    ParsedCubeOptions opts_;
    std::string methodId_;
    std::string canonical_;
    std::string error_;
    bool started_ = false;
    bool finished_ = false;
    bool cancelled_ = false;
    bool limitHit_ = false;
    SolveStatus finalStatus_ = SolveStatus::Running;
    uint64_t nodes_ = 0;
};

void CubeFamilyAdapter::reset() {
    methodDesc_ = nullptr;
    cfg_ = PuzzleRunConfig{};
    plan_ = PuzzlePlanInfo{};
    result_ = PuzzleSolveResult{};
    progress_ = Progress{};
    timer_ = Timer{};
    original_ = nxn::State{};
    opts_ = ParsedCubeOptions{};
    methodId_.clear();
    canonical_.clear();
    error_.clear();
    started_ = false;
    finished_ = false;
    cancelled_ = false;
    limitHit_ = false;
    finalStatus_ = SolveStatus::Running;
    nodes_ = 0;
}

void CubeFamilyAdapter::emit() {
    progress_.nodes = nodes_;
    progress_.elapsedMs = timer_.ms();
    progress_.nodesPerSec = progress_.elapsedMs > 0
                                ? static_cast<double>(progress_.nodes) * 1000.0 /
                                      progress_.elapsedMs
                                : 0.0;
    if (onProgress) onProgress(progress_);
}

SolveStatus CubeFamilyAdapter::fail(const std::string& msg) {
    error_ = msg;
    finished_ = true;
    finalStatus_ = SolveStatus::Error;
    result_.ok = false;
    result_.verified = false;
    result_.solved = false;
    result_.complete = false;
    result_.error = msg;
    result_.inputState = canonical_;
    result_.method = methodId_;
    result_.nodes = nodes_;
    result_.elapsedMs = timer_.ms();
    result_.plan.clear();
    for (const auto& st : plan_.stages) result_.plan.push_back(st.id);
    progress_.kind = "error";
    progress_.phase = "error";
    progress_.message = msg;
    progress_.done = true;
    progress_.cancelled = false;
    emit();
    return SolveStatus::Error;
}

SolveStatus CubeFamilyAdapter::finishCancel() {
    error_ = "cancelled";
    finished_ = true;
    finalStatus_ = SolveStatus::Cancelled;
    result_.ok = false;
    result_.verified = false;
    result_.solved = false;
    result_.complete = false;
    result_.error = "cancelled";
    result_.inputState = canonical_;
    result_.method = methodId_;
    result_.nodes = nodes_;
    result_.elapsedMs = timer_.ms();
    result_.plan.clear();
    for (const auto& st : plan_.stages) result_.plan.push_back(st.id);
    progress_.kind = "error";
    progress_.phase = "cancelled";
    progress_.message = "cancelled";
    progress_.done = true;
    progress_.cancelled = true;
    emit();
    return SolveStatus::Cancelled;
}

bool CubeFamilyAdapter::shouldCancel() {
    if (cancelled_) return true;
    if (cfg_.timeLimitMs > 0 && timer_.ms() > static_cast<double>(cfg_.timeLimitMs)) {
        limitHit_ = true;
        return true;
    }
    return false;
}

bool CubeFamilyAdapter::start(const std::string& canonicalState, const PuzzleRunConfig& config,
                              std::string* errOut) {
    reset();
    timer_ = Timer{};
    auto failStart = [&](const std::string& msg) {
        error_ = msg;
        result_.ok = false;
        result_.error = msg;
        if (errOut) *errOut = msg;
        return false;
    };
    if (!res_.descriptor) return failStart("no puzzle selected");
    const PuzzleDescriptor& pd = *res_.descriptor;
    if (!pd.implemented) return failStart("puzzle '" + pd.id + "' is not implemented yet");
    if (pd.id != "2x2" && pd.id != "4x4" && pd.id != "nxn")
        return failStart("puzzle '" + pd.id + "' is not implemented yet");
    if (res_.size < 2) return failStart("cube size must be at least 2");
    std::string serr;
    if (!nxn::validateSize(res_.size, &serr)) return failStart(serr);

    std::string planErr;
    if (!buildPuzzlePlan(res_, config, plan_, &planErr)) return failStart(planErr);
    if (plan_.stages.empty()) return failStart("method has no stages");

    std::string merr;
    methodDesc_ = resolveCubeMethodDescriptor(pd, config, merr);
    if (!methodDesc_) return failStart(merr);
    methodId_ = methodDesc_->id;
    if (!parseCubeMethodOptions(pd, *methodDesc_, config, res_.size, opts_, merr))
        return failStart(merr);
    cfg_ = config;
    cfg_.method = methodId_;
    cfg_.size = res_.size;

    nxn::State parsed;
    std::string perr;
    if (!nxn::parseState(canonicalState, static_cast<int>(res_.size), parsed, &perr))
        return failStart(perr);
    std::string verr;
    if (!nxn::isValidState(parsed, &verr)) return failStart("invalid cube state: " + verr);
    original_ = std::move(parsed);
    canonical_ = nxn::stateToString(original_);

    const bool isCube2 = pd.id == "2x2";
    if (plan_.singleStage) {
        const std::string& stageId = plan_.stages[0].id;
        std::string pre = isCube2 ? cube2PreconditionStage(methodId_, stageId)
                                  : cubeNPreconditionStage(methodId_, stageId);
        if (!pre.empty()) {
            std::string gerr;
            bool ok = isCube2 ? nxn::cube2StageGoal(original_, pre, &gerr)
                              : cubeNPlanGoal(original_, methodId_, pre, &gerr);
            if (!ok) {
                return failStart("precondition failed for single stage '" + stageId + "': " +
                                 (gerr.empty() ? "previous stage goal is not satisfied" : gerr));
            }
        }
    }

    result_.inputState = canonical_;
    result_.method = methodId_;
    result_.plan.clear();
    for (const auto& st : plan_.stages) result_.plan.push_back(st.id);
    progress_ = Progress{};
    progress_.kind = "stage";
    progress_.stageId = plan_.stages[0].id;
    progress_.stageName = plan_.stages[0].name;
    progress_.stageIndex = 1;
    progress_.stageCount = static_cast<int>(plan_.stages.size());
    progress_.phase = "ready";
    progress_.message = "ready";
    progress_.nodes = 0;
    progress_.solutions = 0;
    progress_.done = false;
    progress_.cancelled = false;
    started_ = true;
    return true;
}

SolveStatus CubeFamilyAdapter::step(uint64_t workBudget) {
    if (!started_) return SolveStatus::Error;
    if (finished_) return finalStatus_;
    if (cancelled_) return finishCancel();
    if (limitHit_) return fail("time limit exceeded");
    if (workBudget == 0) return SolveStatus::Running;

    const PuzzleDescriptor& pd = *res_.descriptor;
    const bool isCube2 = pd.id == "2x2";
    std::vector<CubeSolverStage> solverStages;

    if (isCube2) {
        nxn::Cube2Options o;
        o.method = methodId_;
        o.metric = opts_.metric;
        o.llPlan = opts_.llPlan;
        o.cancelled = [this]() { return shouldCancel(); };
        nxn::Cube2Result sr = nxn::solveCube2Sync(original_, o);
        if (sr.cancelled) {
            if (cancelled_) return finishCancel();
            if (limitHit_) return fail("time limit exceeded");
            return finishCancel();
        }
        if (!sr.ok) return fail(sr.error.empty() ? "2x2 solve failed" : sr.error);
        for (auto& st : sr.stages)
            solverStages.push_back(CubeSolverStage{st.id, st.name, std::move(st.moves)});
    } else if (res_.size == 2) {
        for (const auto& st : methodDesc_->stages)
            solverStages.push_back(CubeSolverStage{st.id, st.name, {}});
        const std::string& finalId = methodDesc_->stages.back().id;
        bool includesFinal = false;
        for (const auto& st : plan_.stages)
            if (st.id == finalId) includesFinal = true;
        if (includesFinal) {
            nxn::Cube2Options o;
            o.method = "optimal";
            o.metric = opts_.metric;
            o.cancelled = [this]() { return shouldCancel(); };
            nxn::Cube2Result sr = nxn::solveCube2Sync(original_, o);
            if (sr.cancelled) {
                if (cancelled_) return finishCancel();
                if (limitHit_) return fail("time limit exceeded");
                return finishCancel();
            }
            if (!sr.ok) return fail(sr.error.empty() ? "2x2 solve failed" : sr.error);
            solverStages.back().moves = std::move(sr.moves);
        }
    } else {
        nxn::ReductionOptions ro;
        ro.method = methodId_;
        ro.thirdStageId = methodDesc_->stages.back().id;
        ro.parity = opts_.parity;
        ro.metric = opts_.metric;
        ro.optimalMode = opts_.optimalMode;
        ro.cancelled = [this]() { return shouldCancel(); };
        nxn::ReductionResult sr = nxn::solveNxNSync(original_, ro);
        if (sr.cancelled) {
            if (cancelled_) return finishCancel();
            if (limitHit_) return fail("time limit exceeded");
            return finishCancel();
        }
        if (!sr.ok) return fail(sr.error.empty() ? "NxN solve failed" : sr.error);
        for (auto& st : sr.stages)
            solverStages.push_back(CubeSolverStage{st.id, st.name, std::move(st.moves)});
    }

    std::vector<CubeSolverStage> outStages;
    if (plan_.singleStage) {
        const std::string& target = plan_.stages[0].id;
        int idx = -1;
        for (size_t i = 0; i < solverStages.size(); ++i)
            if (solverStages[i].id == target) {
                idx = static_cast<int>(i);
                break;
            }
        if (idx < 0) return fail("internal error: solver did not produce stage '" + target + "'");
        CubeSolverStage merged;
        merged.id = plan_.stages[0].id;
        merged.name = plan_.stages[0].name;
        for (int i = 0; i <= idx; ++i)
            merged.moves.insert(merged.moves.end(), solverStages[static_cast<size_t>(i)].moves.begin(),
                                solverStages[static_cast<size_t>(i)].moves.end());
        outStages.push_back(std::move(merged));
    } else {
        for (size_t i = 0; i < plan_.stages.size(); ++i) {
            if (i >= solverStages.size() || solverStages[i].id != plan_.stages[i].id)
                return fail("internal error: solver stage sequence does not match plan at '" +
                            plan_.stages[i].id + "'");
            CubeSolverStage os;
            os.id = plan_.stages[i].id;
            os.name = plan_.stages[i].name;
            os.moves = std::move(solverStages[i].moves);
            outStages.push_back(std::move(os));
        }
    }

    nxn::State cur = original_;
    std::vector<nxn::Move> allMoves;
    std::vector<PuzzleStageResult> stageReports;
    int totalHtm = 0;
    int totalQtm = 0;
    for (const auto& os : outStages) {
        cur = nxn::applyMoves(cur, os.moves);
        std::string gerr;
        bool goalOk = isCube2 ? cube2PlanGoal(cur, methodId_, os.id, &gerr)
                              : cubeNPlanGoal(cur, methodId_, os.id, &gerr);
        if (!goalOk)
            return fail("verification failed for stage '" + os.id + "': " +
                        (gerr.empty() ? "stage goal is not satisfied" : gerr));
        PuzzleStageResult rep;
        rep.id = os.id;
        rep.name = os.name;
        rep.alg = nxn::formatMoves(os.moves);
        rep.htm = 0;
        rep.qtm = 0;
        for (const nxn::Move& mv : os.moves) {
            rep.moves.push_back(nxn::formatMove(mv));
            rep.htm += nxnMoveHtm(mv);
            rep.qtm += nxnMoveQtm(mv);
            totalHtm += nxnMoveHtm(mv);
            totalQtm += nxnMoveQtm(mv);
            allMoves.push_back(mv);
        }
        rep.nodes = os.moves.size();
        stageReports.push_back(std::move(rep));
    }

    nodes_ = static_cast<uint64_t>(allMoves.size()) + outStages.size();
    if (cfg_.nodeLimit > 0 && nodes_ > cfg_.nodeLimit) return fail("node limit exceeded");

    bool solved = cur.isSolvedForSize();
    bool complete = !plan_.truncated && !plan_.singleStage;
    if (complete && !solved)
        return fail("verification failed: full plan did not solve the cube");

    result_.ok = true;
    result_.verified = true;
    result_.solved = solved;
    result_.complete = complete;
    result_.error.clear();
    result_.inputState = canonical_;
    result_.method = methodId_;
    result_.solution = nxn::formatMoves(allMoves);
    result_.moves.clear();
    for (const nxn::Move& mv : allMoves) result_.moves.push_back(nxn::formatMove(mv));
    result_.stages = std::move(stageReports);
    result_.plan.clear();
    for (const auto& st : plan_.stages) result_.plan.push_back(st.id);
    result_.htm = totalHtm;
    result_.qtm = totalQtm;
    result_.nodes = nodes_;
    result_.elapsedMs = timer_.ms();
    result_.solutionsFound = 1;

    for (size_t i = 0; i < result_.stages.size(); ++i) {
        const PuzzleStageResult& st = result_.stages[i];
        progress_.kind = "stage";
        progress_.stageId = st.id;
        progress_.stageName = st.name;
        progress_.stageIndex = static_cast<int>(i) + 1;
        progress_.stageCount = static_cast<int>(result_.stages.size());
        progress_.phase = "solving";
        progress_.message = "running " + st.name;
        progress_.solutions = 0;
        progress_.done = false;
        progress_.cancelled = false;
        emit();
        progress_.phase = "done";
        progress_.message = "solved " + st.name;
        emit();
    }

    finished_ = true;
    finalStatus_ = SolveStatus::Done;
    const PuzzleStageResult& last = result_.stages.back();
    progress_.kind = "done";
    progress_.stageId = last.id;
    progress_.stageName = last.name;
    progress_.stageIndex = static_cast<int>(result_.stages.size());
    progress_.stageCount = static_cast<int>(result_.stages.size());
    progress_.phase = "complete";
    progress_.message = "verified";
    progress_.solutions = 1;
    progress_.done = true;
    progress_.cancelled = false;
    emit();
    return SolveStatus::Done;
}

std::unique_ptr<PuzzleSession> createCubeFamilySession(const PuzzleResolution& res) {
    return std::make_unique<CubeFamilyAdapter>(res);
}


std::unique_ptr<PuzzleSession> createPuzzleSession(const PuzzleResolution& resolution,
                                                   std::string* err) {
    const PuzzleDescriptor* pdesc = resolution.descriptor;
    if (!pdesc) {
        if (err) *err = "no puzzle selected";
        return nullptr;
    }
    if (!pdesc->implemented) {
        if (err) *err = "puzzle '" + pdesc->id + "' is not implemented yet";
        return nullptr;
    }
    if (pdesc->id == "3x3") return createCube3Session();
    if (pdesc->id == "sq1") return createSq1Session();
    if (pdesc->id == "2x2" || pdesc->id == "4x4" || pdesc->id == "nxn") {
        if (resolution.size < 2) {
            if (err) *err = "cube size must be at least 2";
            return nullptr;
        }
        return createCubeFamilySession(resolution);
    }
    if (err) *err = "puzzle '" + pdesc->id + "' is not implemented yet";
    return nullptr;
}

std::unique_ptr<PuzzleSession> createPuzzleSession(const std::string& puzzleId, std::string* err) {
    PuzzleResolution res;
    std::string rerr;
    if (!resolvePuzzle(puzzleId, 0, res, &rerr)) {
        if (err) *err = rerr;
        return nullptr;
    }
    return createPuzzleSession(res, err);
}

// ---------------------------------------------------------------------------
// Parsing helpers and random scrambles

bool parsePuzzleInput(const PuzzleResolution& resolution, std::string_view text, bool allowEmpty,
                      std::string& canonicalState, std::string* errOut,
                      bool* wasCanonicalState) {
    std::string err;
    auto fail = [&](const std::string& msg) {
        if (errOut) *errOut = msg;
        return false;
    };
    const PuzzleDescriptor* pdesc = resolution.descriptor;
    if (!pdesc) return fail("no puzzle selected");
    if (!pdesc->implemented) return fail("puzzle '" + pdesc->id + "' is not implemented yet");
    if (pdesc->id == "3x3")
        return parseCube3Input(text, allowEmpty, canonicalState, err, wasCanonicalState) ||
               fail(err);
    if (pdesc->id == "sq1")
        return parseSq1Input(text, allowEmpty, canonicalState, err, wasCanonicalState) ||
               fail(err);
    if (pdesc->id == "2x2" || pdesc->id == "4x4" || pdesc->id == "nxn")
        return parseCubeFamilyInput(resolution, text, allowEmpty, canonicalState, err,
                                    wasCanonicalState) ||
               fail(err);
    return fail("puzzle '" + pdesc->id + "' is not implemented yet");
}

bool parsePuzzleInput(const std::string& puzzleId, std::string_view text, bool allowEmpty,
                      std::string& canonicalState, std::string* errOut,
                      bool* wasCanonicalState) {
    PuzzleResolution res;
    std::string err;
    if (!resolvePuzzle(puzzleId, 0, res, &err)) {
        if (errOut) *errOut = err;
        return false;
    }
    return parsePuzzleInput(res, text, allowEmpty, canonicalState, errOut, wasCanonicalState);
}

bool randomPuzzleScramble(const PuzzleResolution& resolution, int length, std::string& out,
                          std::string* errOut) {
    const PuzzleDescriptor* pdesc = resolution.descriptor;
    if (!pdesc) {
        if (errOut) *errOut = "no puzzle selected";
        return false;
    }
    if (!pdesc->implemented) {
        if (errOut) *errOut = "puzzle '" + pdesc->id + "' is not implemented yet";
        return false;
    }
    if (pdesc->id == "sq1") {
        out = sq1::randomScramble(length, nextRandomSeed());
        return true;
    }
    if (pdesc->id == "2x2" || pdesc->id == "4x4" || pdesc->id == "nxn") {
        std::string serr;
        if (!nxn::validateSize(resolution.size, &serr)) {
            if (errOut) *errOut = serr;
            return false;
        }
        out = nxn::randomScramble(static_cast<int>(resolution.size), length, nextRandomSeed());
        return true;
    }
    if (pdesc->id == "3x3") {
        if (length <= 0) length = 20;
        if (length > 1000) length = 1000;
        uint64_t rng = nextRandomSeed();
        auto next = [&]() {
            rng += 0x9e3779b97f4a7c15ULL;
            uint64_t z = rng;
            z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
            z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
            return z ^ (z >> 31);
        };
        std::vector<int> tokens;
        tokens.reserve(static_cast<size_t>(length));
        int lastBase = -1;
        for (int i = 0; i < length; ++i) {
            int base = static_cast<int>(next() % 6);
            if (base == lastBase && i > 0) base = (base + 1 + static_cast<int>(next() % 5)) % 6;
            int power = static_cast<int>(next() % 3) + 1;
            tokens.push_back(makeToken(base, power));
            lastBase = base;
        }
        out = formatAlg(tokens);
        return true;
    }
    if (errOut) *errOut = "puzzle '" + pdesc->id + "' is not implemented yet";
    return false;
}

bool randomPuzzleScramble(const std::string& puzzleId, int length, std::string& out,
                          std::string* errOut) {
    PuzzleResolution res;
    std::string err;
    if (!resolvePuzzle(puzzleId, 0, res, &err)) {
        if (errOut) *errOut = err;
        return false;
    }
    return randomPuzzleScramble(res, length, out, errOut);
}

uint64_t nextRandomSeed() {
    static const uint64_t base = []() {
        uint64_t t = static_cast<uint64_t>(
            std::chrono::high_resolution_clock::now().time_since_epoch().count());
        t ^= static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
        return t ? t : 0x9e3779b97f4a7c15ULL;
    }();
    static std::atomic<uint64_t> counter{0};
    uint64_t x = base + counter.fetch_add(0x9e3779b97f4a7c15ULL, std::memory_order_relaxed);
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

// ---------------------------------------------------------------------------
// JSON serializers

std::string puzzlePlanToJson(const PuzzlePlanInfo& plan) {
    std::ostringstream o;
    o << "{\"ok\":true";
    o << ",\"singleStage\":" << (plan.singleStage ? "true" : "false");
    o << ",\"truncated\":" << (plan.truncated ? "true" : "false");
    o << ",\"requestedStop\":" << jsonString(plan.requestedStop);
    o << ",\"stages\":[";
    for (size_t i = 0; i < plan.stages.size(); ++i) {
        if (i) o << ",";
        o << "{\"id\":" << jsonString(plan.stages[i].id)
          << ",\"name\":" << jsonString(plan.stages[i].name) << "}";
    }
    o << "],\"stopChoices\":[";
    for (size_t i = 0; i < plan.stopChoices.size(); ++i) {
        if (i) o << ",";
        o << "{\"id\":" << jsonString(plan.stopChoices[i].id)
          << ",\"name\":" << jsonString(plan.stopChoices[i].name) << "}";
    }
    o << "]}";
    return o.str();
}

std::string puzzleResultToJson(const PuzzleSolveResult& result, const PuzzlePlanInfo& plan,
                               const PuzzleRunConfig& config, const PuzzleResolution& resolution,
                               const std::string* errorOverride, int exitCode) {
    const PuzzleDescriptor* pd = resolution.descriptor;
    std::string puzzleId = pd ? pd->id : std::string();
    const PuzzleMethodDescriptor* md = nullptr;
    if (pd) {
        std::string wanted = !config.method.empty() ? config.method : result.method;
        if (!wanted.empty()) md = findMethodDescriptor(*pd, wanted);
        if (!md && config.method.empty() && result.method.empty() && !pd->methods.empty())
            md = &pd->methods.front();
    }
    std::string methodId = md ? md->id : (!config.method.empty() ? config.method : result.method);
    bool beta = md ? md->beta : false;
    std::string methodDisplay = md ? md->name : methodId;

    std::ostringstream o;
    bool ok = result.ok && result.verified && !errorOverride;
    o << "{\"ok\":" << (ok ? "true" : "false");
    if (!ok) {
        std::string e = errorOverride ? *errorOverride : result.error;
        if (e.empty()) e = "solve failed";
        o << ",\"error\":" << jsonString(e);
    }
    o << ",\"exitCode\":" << exitCode;
    o << ",\"puzzle\":" << jsonString(puzzleId);
    if (resolution.size != 0) o << ",\"size\":" << resolution.size;
    o << ",\"method\":" << jsonString(methodId);
    o << ",\"methodName\":" << jsonString(methodDisplay);
    o << ",\"beta\":" << (beta ? "true" : "false");
    o << ",\"singleStage\":" << jsonString(config.singleStage);
    o << ",\"stopAfter\":" << jsonString(config.stopAfter);
    o << ",\"inputState\":" << jsonString(result.inputState);
    if (ok) {
        o << ",\"verified\":true";
        o << ",\"solved\":" << (result.solved ? "true" : "false");
        o << ",\"complete\":" << (result.complete ? "true" : "false");
        o << ",\"htm\":" << result.htm;
        o << ",\"qtm\":" << result.qtm;
        o << ",\"stm\":" << result.htm;
        o << ",\"moveCount\":" << result.moves.size();
        o << ",\"elapsedMs\":" << formatJsonDouble(result.elapsedMs);
        o << ",\"nodes\":" << result.nodes;
        o << ",\"solutionsFound\":" << result.solutionsFound;
        o << ",\"nodesPerSec\":"
          << formatJsonDouble(result.elapsedMs > 0
                                  ? static_cast<double>(result.nodes) * 1000.0 / result.elapsedMs
                                  : 0.0);
        o << ",\"solution\":" << jsonString(result.solution);
        o << ",\"plan\":[";
        for (size_t i = 0; i < plan.stages.size(); ++i) {
            if (i) o << ",";
            o << jsonString(plan.stages[i].id);
        }
        o << "],\"stages\":[";
        for (size_t i = 0; i < result.stages.size(); ++i) {
            const PuzzleStageResult& r = result.stages[i];
            if (i) o << ",";
            o << "{";
            o << "\"index\":" << (i + 1);
            o << ",\"id\":" << jsonString(r.id);
            o << ",\"name\":" << jsonString(r.name);
            o << ",\"alg\":" << jsonString(r.alg);
            o << ",\"moves\":[";
            for (size_t j = 0; j < r.moves.size(); ++j) {
                if (j) o << ",";
                o << jsonString(r.moves[j]);
            }
            o << "]";
            o << ",\"moveCount\":" << r.moves.size();
            o << ",\"htm\":" << r.htm;
            o << ",\"qtm\":" << r.qtm;
            o << ",\"case\":" << jsonString(r.caseName);
            o << ",\"fallback\":" << (r.fallback ? "true" : "false");
            o << ",\"note\":" << jsonString(r.note);
            o << ",\"nodes\":" << r.nodes;
            o << ",\"elapsedMs\":" << formatJsonDouble(r.elapsedMs);
            o << "}";
        }
        o << "]";
    }
    o << "}";
    return o.str();
}

std::string puzzleResultToJson(const PuzzleSolveResult& result, const PuzzlePlanInfo& plan,
                               const PuzzleRunConfig& config, const std::string& puzzleId,
                               const std::string* errorOverride, int exitCode) {
    PuzzleResolution res;
    std::string err;
    uint64_t explicitSize = 0;
    if (resolveSizeFromOptions(config, explicitSize, err)) {
        if (!resolvePuzzle(puzzleId, explicitSize, res, &err)) {
            res.descriptor = findDescriptorAny(puzzleId);
            res.size = 0;
        }
    } else {
        res.descriptor = findDescriptorAny(puzzleId);
    }
    if (!res.descriptor) {
        // Fall back to a minimal descriptor-less serialization with the
        // caller-supplied id so error reports remain well-formed.
        const PuzzleMethodDescriptor* md = findMethodDescriptor(puzzleId, config.method);
        std::ostringstream o;
        bool ok = result.ok && result.verified && !errorOverride;
        o << "{\"ok\":" << (ok ? "true" : "false");
        if (!ok) {
            std::string e = errorOverride ? *errorOverride : result.error;
            if (e.empty()) e = "solve failed";
            o << ",\"error\":" << jsonString(e);
        }
        o << ",\"exitCode\":" << exitCode << ",\"puzzle\":" << jsonString(puzzleId)
          << ",\"method\":" << jsonString(md ? md->id : config.method)
          << ",\"methodName\":" << jsonString(md ? md->name : config.method)
          << ",\"beta\":" << ((md && md->beta) ? "true" : "false") << "}";
        return o.str();
    }
    return puzzleResultToJson(result, plan, config, res, errorOverride, exitCode);
}

} // namespace cube
