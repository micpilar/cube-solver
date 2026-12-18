#pragma once

#include "cube/cube.hpp"
#include "cube/pipeline.hpp"
#include "cube/search.hpp"

#include <string>

namespace cube {

// JSON string escaping helpers shared by the CLI and WASM bridge.
std::string jsonEscape(const std::string& s);
std::string jsonString(const std::string& s);
std::string formatJsonDouble(double v);

// Structured progress event as a single-line JSON object.
std::string progressToJson(const Progress& p);

// Final solve result as JSON. Includes verification, plan, stage breakdown,
// counts, timing/nodes, BLD memo/groups when present, and an error field on
// failure. The schema is shared by the CLI and web app.
std::string solutionToJson(const Cube& input, const SolveSession& session, const PlanConfig& cfg,
                           const std::string* errorOverride = nullptr, int exitCode = 0);

} // namespace cube
