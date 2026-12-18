#include "cube/report.hpp"

#include "cube/methods.hpp"

#include <cstdio>
#include <sstream>
#include <vector>

namespace cube {

std::string jsonEscape(const std::string& s) {
    std::string o;
    o.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
        case '"': o += "\\\""; break;
        case '\\': o += "\\\\"; break;
        case '\b': o += "\\b"; break;
        case '\f': o += "\\f"; break;
        case '\n': o += "\\n"; break;
        case '\r': o += "\\r"; break;
        case '\t': o += "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                o += buf;
            } else {
                o += static_cast<char>(c);
            }
        }
    }
    return o;
}

std::string jsonString(const std::string& s) { return "\"" + jsonEscape(s) + "\""; }

std::string formatJsonDouble(double v) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.3f", v);
    return buf;
}

std::string progressToJson(const Progress& p) {
    std::ostringstream o;
    o << "{";
    o << "\"type\":\"progress\"";
    o << ",\"kind\":" << jsonString(p.kind);
    o << ",\"stageId\":" << jsonString(p.stageId);
    o << ",\"stageName\":" << jsonString(p.stageName);
    o << ",\"phase\":" << jsonString(p.phase);
    o << ",\"message\":" << jsonString(p.message);
    o << ",\"stageIndex\":" << p.stageIndex;
    o << ",\"stageCount\":" << p.stageCount;
    o << ",\"depth\":" << p.depth;
    o << ",\"bound\":" << p.bound;
    o << ",\"nodes\":" << p.nodes;
    o << ",\"nodesPerSec\":" << formatJsonDouble(p.nodesPerSec);
    o << ",\"elapsedMs\":" << formatJsonDouble(p.elapsedMs);
    o << ",\"tableDone\":" << p.tableDone;
    o << ",\"tableTotal\":" << p.tableTotal;
    o << ",\"solutions\":" << p.solutions;
    o << ",\"done\":" << (p.done ? "true" : "false");
    o << ",\"cancelled\":" << (p.cancelled ? "true" : "false");
    o << "}";
    return o.str();
}

std::string solutionToJson(const Cube& input, const SolveSession& session, const PlanConfig& cfg,
                           const std::string* errorOverride, int exitCode) {
    const Solution& sol = session.solution();
    const Plan& plan = session.plan();
    std::ostringstream o;
    o << "{";
    bool ok = sol.ok && sol.verified && !errorOverride;
    o << "\"ok\":" << (ok ? "true" : "false");
    if (!ok) {
        std::string e = errorOverride ? *errorOverride : session.error();
        o << ",\"error\":" << jsonString(e.empty() ? "solve failed" : e);
    }
    o << ",\"exitCode\":" << exitCode;
    o << ",\"method\":" << jsonString(methodName(cfg.method));
    o << ",\"neutrality\":" << jsonString(neutralityName(cfg.neutrality));
    o << ",\"neutralityLabel\":" << jsonString(neutralityLabel(cfg.neutrality));
    o << ",\"searchDepth\":" << jsonString(searchDepthName(cfg.searchDepth));
    o << ",\"singleStage\":" << jsonString(cfg.singleStage);
    o << ",\"stopAfter\":" << jsonString(cfg.stopAfter);
    o << ",\"inputFacelets\":" << jsonString(faceletsToString(toFacelets(input)));
    if (ok) {
        o << ",\"verified\":true";
        o << ",\"solved\":" << (applyMoves(input, sol.moves).isSolved() ? "true" : "false");
        o << ",\"complete\":" << ((plan.truncated || plan.singleStage) ? "false" : "true");
        o << ",\"htm\":" << sol.htm;
        o << ",\"qtm\":" << sol.qtm;
        o << ",\"stm\":" << sol.htm;
        o << ",\"moveCount\":" << sol.moves.size();
        o << ",\"elapsedMs\":" << formatJsonDouble(sol.elapsedMs);
        o << ",\"nodes\":" << sol.nodes;
        o << ",\"solutionsFound\":" << session.progress().solutions;
        o << ",\"nodesPerSec\":" << formatJsonDouble(sol.elapsedMs > 0 ? sol.nodes * 1000.0 / sol.elapsedMs : 0.0);
        o << ",\"solution\":" << jsonString(formatAlg(sol.moves));
        o << ",\"plan\":[";
        for (size_t i = 0; i < plan.stages.size(); ++i) {
            if (i) o << ",";
            o << jsonString(plan.stages[i].id);
        }
        o << "]";
        o << ",\"stages\":[";
        for (size_t i = 0; i < sol.stages.size(); ++i) {
            const StageReport& r = sol.stages[i];
            if (i) o << ",";
            o << "{";
            o << "\"index\":" << (i + 1);
            o << ",\"id\":" << jsonString(r.id);
            o << ",\"name\":" << jsonString(r.name);
            o << ",\"alg\":" << jsonString(r.alg);
            o << ",\"moves\":[";
            for (size_t j = 0; j < r.moves.size(); ++j) {
                if (j) o << ",";
                o << jsonString(formatAlg({r.moves[j]}));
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
        if (const BldResult* b = session.bldResult()) {
            o << ",\"bld\":{";
            o << "\"method\":" << jsonString(b->method);
            o << ",\"memo\":" << jsonString(b->memo);
            o << ",\"edgeMemo\":" << jsonString(b->edgeMemo);
            o << ",\"cornerMemo\":" << jsonString(b->cornerMemo);
            o << ",\"edgeLetters\":" << b->edgeLetters;
            o << ",\"cornerLetters\":" << b->cornerLetters;
            o << ",\"parity\":" << (b->parity ? "true" : "false");
            o << ",\"groups\":[";
            for (size_t i = 0; i < b->groups.size(); ++i) {
                if (i) o << ",";
                o << jsonString(b->groups[i]);
            }
            o << "]}";
        }
    }
    o << "}";
    return o.str();
}

} // namespace cube
