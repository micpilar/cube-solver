// Plain C ABI for the WebAssembly build. The JavaScript worker loads this
// module, validates input, starts a SolveSession, calls cs_step in short slices
// and polls progress JSON between slices so the UI stays responsive and Cancel
// is handled between slices.

#include "cube/pipeline.hpp"
#include "cube/report.hpp"
#include "cube/cube.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define CS_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define CS_EXPORT
#endif

using namespace cube;

namespace {

struct ActiveSession {
    std::unique_ptr<SolveSession> session;
    Cube input;
    PlanConfig cfg;
};

std::vector<std::unique_ptr<ActiveSession>> g_sessions;
std::string g_lastError;
std::string g_tmp;

std::string trimCopy(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string lowerCopy(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

void copyOut(char* dst, int cap, const std::string& src) {
    if (!dst || cap <= 0) return;
    size_t n = std::min(static_cast<size_t>(cap - 1), src.size());
    if (n) std::memcpy(dst, src.data(), n);
    dst[n] = '\0';
}

void setError(char* err, int cap, const std::string& msg) {
    copyOut(err, cap, msg);
}

int copyResult(char* dst, int cap, const std::string& src, char* err, int errCap) {
    if (!dst || cap <= 0) {
        setError(err, errCap, "output buffer is too small");
        return 0;
    }
    if (static_cast<int>(src.size()) + 1 > cap) {
        setError(err, errCap, "output buffer is too small");
        return 0;
    }
    copyOut(dst, cap, src);
    return 1;
}

bool parseBool(const std::string& v, bool& out) {
    std::string l = lowerCopy(v);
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

bool parseU64(const std::string& v, uint64_t& out) {
    if (v.empty()) return false;
    uint64_t x = 0;
    for (char c : v) {
        if (c < '0' || c > '9') return false;
        uint64_t nx = x * 10 + static_cast<uint64_t>(c - '0');
        if (nx < x) return false;
        x = nx;
    }
    out = x;
    return true;
}

bool parseConfig(const char* text, PlanConfig& cfg, std::string& err) {
    cfg = PlanConfig{};
    if (!text) return true;
    std::string s(text);
    size_t pos = 0;
    while (pos < s.size()) {
        size_t amp = s.find('&', pos);
        if (amp == std::string::npos) amp = s.size();
        std::string pair = s.substr(pos, amp - pos);
        pos = amp + 1;
        if (pair.empty()) continue;
        size_t eq = pair.find('=');
        if (eq == std::string::npos) {
            err = "invalid config entry '" + pair + "'";
            return false;
        }
        std::string key = lowerCopy(pair.substr(0, eq));
        std::string val = pair.substr(eq + 1);
        std::string low = lowerCopy(val);
        if (key == "method") {
            if (!parseMethodName(val, cfg.method)) {
                err = "unknown method '" + val + "'";
                return false;
            }
        } else if (key == "neutrality") {
            if (!parseNeutralityName(val, cfg.neutrality)) {
                err = "unknown neutrality mode '" + val + "'";
                return false;
            }
        } else if (key == "searchdepth") {
            if (!parseSearchDepthName(val, cfg.searchDepth)) {
                err = "unknown search depth '" + val + "'";
                return false;
            }
        } else if (key == "rouxrightblock") {
            if (!parseBool(val, cfg.rouxRightBlock)) { err = "invalid boolean for " + key; return false; }
        } else if (key == "metric") {
            if (low == "htm" || low == "stm") cfg.metric = Metric::HTM;
            else if (low == "qtm") cfg.metric = Metric::QTM;
            else { err = "unknown metric '" + val + "'"; return false; }
        } else if (key == "optimalmode" || key == "mode") {
            if (low == "fast" || low == "first") cfg.optimalMode = OptimalMode::Fast;
            else if (low == "optimal" || low == "proven" || low == "proven-optimal")
                cfg.optimalMode = OptimalMode::ProvenOptimal;
            else { err = "unknown optimal mode '" + val + "'"; return false; }
        } else if (key == "llplan") {
            cfg.llPlan = val;
        } else if (key == "olllooks") {
            uint64_t v = 0;
            if (!parseU64(val, v)) { err = "invalid ollLooks"; return false; }
            cfg.ollLooks = static_cast<int>(v);
        } else if (key == "plllooks") {
            uint64_t v = 0;
            if (!parseU64(val, v)) { err = "invalid pllLooks"; return false; }
            cfg.pllLooks = static_cast<int>(v);
        } else if (key == "customchain") {
            cfg.customChain = val;
        } else if (key == "zzcross") {
            if (!parseBool(val, cfg.zzCross)) { err = "invalid boolean for " + key; return false; }
        } else if (key == "rouxeolr") {
            if (!parseBool(val, cfg.rouxEolr)) { err = "invalid boolean for " + key; return false; }
        } else if (key == "stopafter") {
            cfg.stopAfter = val;
        } else if (key == "singlestage") {
            cfg.singleStage = val;
        } else if (key == "bldm2edges") {
            if (!parseBool(val, cfg.bldM2Edges)) { err = "invalid boolean for " + key; return false; }
        } else if (key == "timelimitms") {
            if (!parseU64(val, cfg.timeLimitMs)) { err = "invalid timeLimitMs"; return false; }
        } else if (key == "nodelimit") {
            if (!parseU64(val, cfg.nodeLimit)) { err = "invalid nodeLimit"; return false; }
        } else {
            err = "unknown config key '" + key + "'";
            return false;
        }
    }
    return true;
}

ActiveSession* active(int handle) {
    int idx = handle - 1;
    if (idx < 0 || idx >= static_cast<int>(g_sessions.size())) return nullptr;
    return g_sessions[static_cast<size_t>(idx)].get();
}

bool parseFaceletsStrict(const std::string& text, Cube& cube, std::string& err, std::string* normalized) {
    std::string compact;
    for (char c : text)
        if (!std::isspace(static_cast<unsigned char>(c))) compact.push_back(c);
    if (compact.size() != 54) {
        err = "facelet string must contain exactly 54 letters (got " + std::to_string(compact.size()) + ")";
        return false;
    }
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
    std::string verr;
    if (!isValidState(cube, &verr)) {
        err = "invalid cube state: " + verr;
        return false;
    }
    if (normalized) *normalized = faceletsToString(toFacelets(cube));
    return true;
}

} // namespace

extern "C" {

CS_EXPORT const char* cs_version() { return "0.1.0"; }

CS_EXPORT const char* cs_describe_methods_json() {
    static const std::string json = describeMethodsJson();
    return json.c_str();
}

CS_EXPORT const char* cs_last_error() { return g_lastError.c_str(); }

// Validates a config and returns the resolved plan (stage ids/names), available
// stop-after choices and compatibility errors as JSON.
CS_EXPORT const char* cs_plan_json(const char* configText) {
    PlanConfig cfg;
    std::string err;
    if (!parseConfig(configText, cfg, err)) {
        g_tmp = std::string("{\"ok\":false,\"error\":") + jsonString(err) + "}";
        return g_tmp.c_str();
    }
    Plan plan;
    if (!buildPlan(cfg, plan, &err)) {
        g_tmp = std::string("{\"ok\":false,\"error\":") + jsonString(err) + "}";
        return g_tmp.c_str();
    }
    std::vector<std::pair<std::string, std::string>> stops;
    if (cfg.singleStage.empty()) {
        PlanConfig fullCfg = cfg;
        fullCfg.stopAfter.clear();
        Plan full;
        std::string ferr;
        if (buildPlan(fullCfg, full, &ferr)) {
            for (const auto& st : full.stages) stops.emplace_back(st.id, st.name);
            auto findId = [&](const std::string& id) {
                for (size_t i = 0; i < stops.size(); ++i)
                    if (stops[i].first == id) return i;
                return stops.size();
            };
            if (cfg.method == Method::CFOP && findId("cross") == stops.size())
                stops.insert(stops.begin(), {"cross", "Cross"});
            if (findId("f2l") == stops.size() && findId("f2l3") != stops.size()) {
                size_t idx = findId("f2l3");
                stops.insert(stops.begin() + static_cast<std::ptrdiff_t>(idx) + 1,
                             {"f2l", "F2L (complete)"});
            }
        }
    }
    std::string out = "{\"ok\":true";
    out += ",\"singleStage\":" + std::string(cfg.singleStage.empty() ? "false" : "true");
    out += ",\"truncated\":" + std::string(plan.truncated ? "true" : "false");
    out += ",\"requestedStop\":" + jsonString(plan.requestedStop);
    out += ",\"stages\":[";
    for (size_t i = 0; i < plan.stages.size(); ++i) {
        if (i) out += ",";
        out += "{\"id\":" + jsonString(plan.stages[i].id) +
               ",\"name\":" + jsonString(plan.stages[i].name) + "}";
    }
    out += "],\"stopChoices\":[";
    for (size_t i = 0; i < stops.size(); ++i) {
        if (i) out += ",";
        out += "{\"id\":" + jsonString(stops[i].first) +
               ",\"name\":" + jsonString(stops[i].second) + "}";
    }
    out += "]}";
    g_tmp = std::move(out);
    return g_tmp.c_str();
}

// Parses a scramble (empty = solved) and writes the canonical 54-char facelet
// state. Returns 1 on success, 0 on error (see err buffer / cs_last_error).
CS_EXPORT int cs_parse_scramble(const char* text, char* outFacelets, int outCap, char* err, int errCap) {
    std::string raw = text ? trimCopy(text) : std::string();
    if (raw.empty()) {
        copyOut(outFacelets, outCap, faceletsToString(toFacelets(Cube::solved())));
        return 1;
    }
    std::vector<int> norm;
    std::string perr;
    if (!normalizeAlg(raw, norm, &perr)) {
        std::string msg = "could not parse scramble: " + perr;
        g_lastError = msg;
        setError(err, errCap, msg);
        return 0;
    }
    Cube cube = applyMoves(Cube::solved(), norm);
    std::string verr;
    if (!isValidState(cube, &verr)) {
        std::string msg = "scramble produced an invalid state: " + verr;
        g_lastError = msg;
        setError(err, errCap, msg);
        return 0;
    }
    std::string f = faceletsToString(toFacelets(cube));
    if (!copyResult(outFacelets, outCap, f, err, errCap)) {
        g_lastError = "output buffer too small";
        return 0;
    }
    return 1;
}

// Validates a 54-character facelet string and writes the normalized uppercase
// URFDLB string. Returns 1 on success, 0 on error.
CS_EXPORT int cs_parse_facelets(const char* text, char* outFacelets, int outCap, char* err, int errCap) {
    Cube cube;
    std::string normalized, perr;
    std::string raw = text ? std::string(text) : std::string();
    if (!parseFaceletsStrict(raw, cube, perr, &normalized)) {
        g_lastError = perr;
        setError(err, errCap, perr);
        return 0;
    }
    if (!copyResult(outFacelets, outCap, normalized, err, errCap)) {
        g_lastError = "output buffer too small";
        return 0;
    }
    return 1;
}

// Starts a solve from a canonical 54-char facelet string and a '&'-separated
// key=value config string. Returns a positive handle or 0 on error.
CS_EXPORT int cs_start(const char* facelets, const char* configText) {
    Cube cube;
    std::string perr;
    if (!parseFaceletsStrict(facelets ? std::string(facelets) : std::string(), cube, perr, nullptr)) {
        g_lastError = perr;
        return 0;
    }
    PlanConfig cfg;
    std::string cerr;
    if (!parseConfig(configText, cfg, cerr)) {
        g_lastError = cerr;
        return 0;
    }
    auto slot = std::make_unique<ActiveSession>();
    slot->session = std::make_unique<SolveSession>();
    slot->input = cube;
    slot->cfg = cfg;
    // State the callback-free progress path; the worker polls after each slice.
    if (!slot->session->start(cube, cfg, &perr)) {
        g_lastError = perr;
        return 0;
    }
    int handle = 0;
    for (size_t i = 0; i < g_sessions.size(); ++i) {
        if (!g_sessions[i]) {
            g_sessions[i] = std::move(slot);
            handle = static_cast<int>(i) + 1;
            break;
        }
    }
    if (!handle) {
        g_sessions.push_back(std::move(slot));
        handle = static_cast<int>(g_sessions.size());
    }
    return handle;
}

// status: 0 = running, 1 = done, 2 = cancelled, 3 = error.
CS_EXPORT int cs_step(int handle, unsigned int workBudget) {
    ActiveSession* a = active(handle);
    if (!a) return 3;
    uint64_t budget = workBudget ? static_cast<uint64_t>(workBudget) : 1ull;
    SolveStatus st = a->session->step(budget);
    return static_cast<int>(st);
}

CS_EXPORT void cs_cancel(int handle) {
    ActiveSession* a = active(handle);
    if (a) a->session->cancel();
}

CS_EXPORT void cs_free(int handle) {
    int idx = handle - 1;
    if (idx >= 0 && idx < static_cast<int>(g_sessions.size())) g_sessions[static_cast<size_t>(idx)].reset();
}

CS_EXPORT const char* cs_progress_json(int handle) {
    ActiveSession* a = active(handle);
    if (!a) {
        g_lastError = "invalid session handle";
        return "{}";
    }
    g_tmp = progressToJson(a->session->progress());
    return g_tmp.c_str();
}

CS_EXPORT const char* cs_result_json(int handle) {
    ActiveSession* a = active(handle);
    if (!a) {
        g_lastError = "invalid session handle";
        return "{}";
    }
    const SolveSession& s = *a->session;
    const std::string* err = nullptr;
    std::string errMsg;
    int code = 0;
    SolveStatus finalStatus = a->session->step(0); // no-op unless not started; finished returns cached
    if (finalStatus == SolveStatus::Done) {
        code = 0;
    } else if (finalStatus == SolveStatus::Cancelled) {
        errMsg = "cancelled";
        err = &errMsg;
        code = 4;
    } else {
        errMsg = s.error().empty() ? "solve failed" : s.error();
        err = &errMsg;
        code = 4;
    }
    g_tmp = solutionToJson(a->input, s, a->cfg, err, code);
    return g_tmp.c_str();
}

} // extern "C"
