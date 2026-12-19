#include "cube/puzzle.hpp"

#include "cube/cube.hpp"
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

std::string formatSingleToken(int token) { return formatAlg({token}); }

} // namespace

// ---------------------------------------------------------------------------
// Registry-backed planning

bool buildPuzzlePlan(const std::string& puzzleId, const PuzzleRunConfig& config,
                     PuzzlePlanInfo& out, std::string* errOut) {
    out = PuzzlePlanInfo{};
    std::string err;
    auto fail = [&](const std::string& msg) {
        if (errOut) *errOut = msg;
        return false;
    };
    const PuzzleDescriptor* pdesc = findDescriptorAny(puzzleId);
    if (!pdesc) return fail("unknown puzzle '" + puzzleId + "'");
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

    return fail("puzzle '" + pdesc->id + "' is not implemented yet");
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

std::unique_ptr<PuzzleSession> createPuzzleSession(const std::string& puzzleId, std::string* err) {
    const PuzzleDescriptor* pdesc = findDescriptorAny(puzzleId);
    if (!pdesc) {
        if (err) *err = "unknown puzzle '" + puzzleId + "'";
        return nullptr;
    }
    if (!pdesc->implemented) {
        if (err) *err = "puzzle '" + pdesc->id + "' is not implemented yet";
        return nullptr;
    }
    if (pdesc->id == "3x3") return createCube3Session();
    if (pdesc->id == "sq1") return createSq1Session();
    if (err) *err = "puzzle '" + pdesc->id + "' is not implemented yet";
    return nullptr;
}

// ---------------------------------------------------------------------------
// Parsing helpers and random scrambles

bool parsePuzzleInput(const std::string& puzzleId, std::string_view text, bool allowEmpty,
                      std::string& canonicalState, std::string* errOut,
                      bool* wasCanonicalState) {
    std::string err;
    auto fail = [&](const std::string& msg) {
        if (errOut) *errOut = msg;
        return false;
    };
    const PuzzleDescriptor* pdesc = findDescriptorAny(puzzleId);
    if (!pdesc) return fail("unknown puzzle '" + puzzleId + "'");
    if (!pdesc->implemented) return fail("puzzle '" + pdesc->id + "' is not implemented yet");
    if (pdesc->id == "3x3")
        return parseCube3Input(text, allowEmpty, canonicalState, err, wasCanonicalState) ||
               fail(err);
    if (pdesc->id == "sq1")
        return parseSq1Input(text, allowEmpty, canonicalState, err, wasCanonicalState) ||
               fail(err);
    return fail("puzzle '" + pdesc->id + "' is not implemented yet");
}

bool randomPuzzleScramble(const std::string& puzzleId, int length, std::string& out,
                          std::string* errOut) {
    const PuzzleDescriptor* pdesc = findDescriptorAny(puzzleId);
    if (!pdesc) {
        if (errOut) *errOut = "unknown puzzle '" + puzzleId + "'";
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
                               const PuzzleRunConfig& config, const std::string& puzzleId,
                               const std::string* errorOverride, int exitCode) {
    const PuzzleMethodDescriptor* md = findMethodDescriptor(puzzleId, config.method);
    std::string methodId = md ? md->id : config.method;
    bool beta = md ? md->beta : false;
    std::string methodDisplay = md ? md->name : config.method;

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

} // namespace cube
