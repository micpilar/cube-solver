#include "cube/algs.hpp"
#include "cube/algs_data.hpp"
#include "cube/cube.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <functional>
#include <numeric>
#include <string>
#include <vector>

using namespace cube;

namespace {

Cube applyMoves(Cube c, const std::vector<int>& mv) {
    for (int t : mv) c = applyTransform(c, tokenMove(t));
    return c;
}

bool topCornersOriented(const Cube& c) {
    for (int i = 0; i < 4; ++i) if (c.co[i] != 0) return false;
    return true;
}
bool topEdgesOriented(const Cube& c) {
    for (int i = 0; i < 4; ++i) if (c.eo[i] != 0) return false;
    return true;
}
bool cornersSolved(const Cube& c) {
    for (int i = 0; i < 8; ++i) if (c.cp[i] != i || c.co[i] != 0) return false;
    return true;
}
bool blocks(const Cube& c) {
    for (int i : {4, 6, 8, 9, 10, 11}) if (c.ep[i] != i || c.eo[i] != 0) return false;
    return true;
}
bool cleanLL(const Cube& c) { return f2lSolved(c) && centersSolved(c); }

struct Failure { Cube c; std::string detail; };

int testLookup(const char* name, const std::vector<Cube>& states,
               const std::function<AlgMatch(const Cube&)>& lookup,
               const std::function<bool(const Cube&)>& goal, int maxFailures = 3) {
    int found = 0, skipped = 0, badGoal = 0, miss = 0;
    std::vector<Failure> failures;
    for (const Cube& c : states) {
        AlgMatch m = lookup(c);
        if (!m.found) {
            ++miss;
            if ((int)failures.size() < maxFailures) failures.push_back({c, "no match"});
            continue;
        }
        Cube res = applyMoves(c, m.moves);
        if (!goal(res)) {
            ++badGoal;
            if ((int)failures.size() < maxFailures)
                failures.push_back({c, "goal not met: " + m.alg + " -> " + formatAlg(m.moves)});
            continue;
        }
        ++found;
        if (m.skipped) ++skipped;
    }
    std::printf("%-8s total=%6zu found=%6d skipped=%5d miss=%5d badGoal=%4d%s\n", name,
                states.size(), found, skipped, miss, badGoal,
                failures.empty() ? "  OK" : "  FAIL");
    for (const auto& f : failures)
        std::printf("    fail (%s) facelets=%s\n", f.detail.c_str(), faceletsToString(toFacelets(f.c)).c_str());
    return miss + badGoal;
}

std::vector<std::array<int, 4>> permutations4() {
    std::vector<std::array<int, 4>> out;
    std::array<int, 4> p{0, 1, 2, 3};
    do { out.push_back(p); } while (std::next_permutation(p.begin(), p.end()));
    return out;
}
int parity4(const std::array<int, 4>& p) {
    int inv = 0;
    for (int i = 0; i < 4; ++i)
        for (int j = i + 1; j < 4; ++j) inv += p[i] > p[j];
    return inv & 1;
}

std::vector<Cube> makeLLStates() {
    auto perms = permutations4();
    std::vector<std::array<int, 4>> cos, eos;
    for (int a = 0; a < 3; ++a)
        for (int b = 0; b < 3; ++b)
            for (int c = 0; c < 3; ++c)
                for (int d = 0; d < 3; ++d)
                    if ((a + b + c + d) % 3 == 0) cos.push_back({a, b, c, d});
    for (int m = 0; m < 16; ++m) {
        std::array<int, 4> e{(m >> 0) & 1, (m >> 1) & 1, (m >> 2) & 1, (m >> 3) & 1};
        if ((e[0] + e[1] + e[2] + e[3]) % 2 == 0) eos.push_back(e);
    }
    std::vector<Cube> out;
    out.reserve(62208);
    for (const auto& cp : perms)
        for (const auto& co : cos)
            for (const auto& ep : perms) {
                if (parity4(cp) != parity4(ep)) continue;
                for (const auto& eo : eos) {
                    Cube c = Cube::solved();
                    for (int i = 0; i < 4; ++i) {
                        c.cp[i] = cp[i]; c.co[i] = co[i];
                        c.ep[i] = ep[i]; c.eo[i] = eo[i];
                    }
                    out.push_back(c);
                }
            }
    return out;
}

// Valid state with FR pair (corner 4, edge 8) in the requested positions and
// orientations; other bottom slots solved.
bool makePairState(int p4, int co4, int p8, int eo8, Cube& out) {
    // Filler permutations of the remaining top pieces for parity control.
    auto perms = permutations4();
    auto buildCorner = [&](int wantParity, Cube& c) -> bool {
        // Choose full permutation of pieces {0,1,2,3,4} over positions {0,1,2,3,4}
        // with piece 4 at p4, then compute remaining permutation parity.
        if (p4 == 4) {
            // position 4 has piece 4; remaining top pieces permute among 0..3.
            for (const auto& p : perms) {
                if (parity4(p) != wantParity) continue;
                for (int i = 0; i < 4; ++i) { c.cp[i] = p[i]; c.co[i] = 0; }
                c.cp[4] = 4; c.co[4] = 0;
                return true;
            }
            return false;
        }
        c.cp[p4] = 4; c.co[p4] = co4;
        // Pieces 0..3 fill the 4 other positions in {0..4}\{p4}.
        std::vector<int> pos, pcs;
        for (int i = 0; i < 5; ++i) if (i != p4) pos.push_back(i);
        for (int i = 0; i < 4; ++i) pcs.push_back(i);
        do {
            std::array<int, 8> perm{};
            for (int i = 0; i < 8; ++i) perm[i] = i;
            for (int k = 0; k < 4; ++k) perm[pos[k]] = pcs[k];
            int inv = 0;
            for (int i = 0; i < 8; ++i)
                for (int j = i + 1; j < 8; ++j) inv += perm[i] > perm[j];
            if ((inv & 1) != wantParity) continue;
            for (int k = 0; k < 4; ++k) {
                c.cp[pos[k]] = pcs[k]; c.co[pos[k]] = 0;
            }
            return true;
        } while (std::next_permutation(pcs.begin(), pcs.end()));
        return false;
    };
    auto buildEdge = [&](int wantParity, Cube& c) -> bool {
        if (p8 == 8) {
            for (const auto& p : perms) {
                if (parity4(p) != wantParity) continue;
                for (int i = 0; i < 4; ++i) { c.ep[i] = p[i]; c.eo[i] = 0; }
                c.ep[8] = 8; c.eo[8] = 0;
                return true;
            }
            return false;
        }
        c.ep[p8] = 8; c.eo[p8] = eo8;
        std::vector<int> pos, pcs;
        for (int i = 0; i < 12; ++i)
            if (i < 4 || i == 8) { if (i != p8) pos.push_back(i); }
        for (int i = 0; i < 4; ++i) pcs.push_back(i);
        do {
            std::array<int, 12> perm{};
            for (int i = 0; i < 12; ++i) perm[i] = i;
            for (int k = 0; k < 4; ++k) perm[pos[k]] = pcs[k];
            int inv = 0;
            for (int i = 0; i < 12; ++i)
                for (int j = i + 1; j < 12; ++j) inv += perm[i] > perm[j];
            if ((inv & 1) != wantParity) continue;
            for (int k = 0; k < 4; ++k) { c.ep[pos[k]] = pcs[k]; c.eo[pos[k]] = 0; }
            return true;
        } while (std::next_permutation(pcs.begin(), pcs.end()));
        return false;
    };
    for (int cornerParity = 0; cornerParity < 2; ++cornerParity) {
        Cube c = Cube::solved();
        if (!buildCorner(cornerParity, c)) continue;
        if (!buildEdge(cornerParity, c)) continue;
        out = c;
        return true;
    }
    return false;
}

std::vector<Cube> makePairStates() {
    std::vector<Cube> out;
    for (int p4 = 0; p4 < 5; ++p4)
        for (int co4 = 0; co4 < (p4 == 4 ? 1 : 3); ++co4)
            for (int p8 = 0; p8 < 5; ++p8)
                for (int eo8 = 0; eo8 < (p8 == 4 ? 1 : 2); ++eo8) {
                    int ep8 = (p8 == 4) ? 8 : p8;
                    Cube c;
                    if (makePairState(p4, co4, ep8, eo8, c)) out.push_back(c);
                }
    return out;
}

} // namespace

std::vector<std::vector<int>> localRotationPaths() {
    std::vector<std::vector<int>> out(numRotations());
    std::vector<int> seen(numRotations(), -1), queue;
    seen[0] = 0;
    queue.push_back(0);
    for (size_t qi = 0; qi < queue.size(); ++qi) {
        int o = queue[qi];
        for (int base = ROTATION_BASE; base < ROTATION_BASE + 3; ++base)
            for (int p = 1; p <= 3; ++p) {
                int tok = makeToken(base, p);
                int no = nextOrientation(o, tok);
                if (seen[no] >= 0) continue;
                seen[no] = o;
                out[no] = out[o];
                out[no].push_back(tok);
                queue.push_back(no);
            }
    }
    return out;
}

std::vector<int> localNormalizeRaw(const char* alg) {
    std::vector<int> norm;
    std::string err;
    if (!normalizeAlg(alg, norm, &err)) return {};
    norm = simplifyAlg(norm);
    static const auto paths = localRotationPaths();
    for (const auto& path : paths) {
        std::vector<int> cand = norm;
        cand.insert(cand.end(), path.begin(), path.end());
        cand = simplifyAlg(cand);
        if (centersSolved(applyMoves(Cube::solved(), cand))) return cand;
    }
    return {};
}

std::vector<int> localInverse(const std::vector<int>& mv) {
    std::vector<int> out;
    out.reserve(mv.size());
    for (auto it = mv.rbegin(); it != mv.rend(); ++it) out.push_back(inverseToken(*it));
    return out;
}

int yOrientationTest(int k) {
    int o = 0;
    for (int i = 0; i < k; ++i) o = nextOrientation(o, makeToken(16, 1)); // y
    return o;
}

std::vector<int> rotateTest(const std::vector<int>& moves, int orientation) {
    std::vector<int> out;
    out.reserve(moves.size());
    for (int t : moves) {
        if (isRotationToken(t)) {
            const Cube& v = rotationTransform(orientation);
            Cube vinv = invertTransform(v);
            Cube conj = compose(compose(v, tokenMove(t)), vinv);
            int found = t;
            for (int k = ROTATION_BASE * 3; k < NUM_MOVE_TOKENS; ++k) {
                if (tokenMove(k) == conj) {
                    found = k;
                    break;
                }
            }
            out.push_back(found);
        } else {
            out.push_back(orientationMapToken(orientation, t));
        }
    }
    return simplifyAlg(out);
}

int testRawSet(const char* setName, const std::function<AlgMatch(const Cube&)>& lookup,
               const std::function<bool(const Cube&)>& goal, int minFound, int maxMiss) {
    int raw = 0, found = 0, miss = 0, bad = 0;
    for (int i = 0; i < algs_data::RAW_ALGS_COUNT; ++i) {
        const auto& r = algs_data::RAW_ALGS[i];
        if (std::string(r.set) != setName) continue;
        ++raw;
        auto v = localNormalizeRaw(r.alg);
        if (v.empty()) {
            ++bad;
            continue;
        }
        Cube c = applyMoves(Cube::solved(), localInverse(v));
        AlgMatch m = lookup(c);
        if (!m.found && std::string(setName) == "WVLS") {
            // Some imported WVLS alternatives are written in a rotated
            // last-slot frame; the builder canonicalises them to the FR slot
            // by conjugating about U.  Check the same canonical states here.
            for (int k = 1; k < 4 && !m.found; ++k) {
                auto rv = rotateTest(v, yOrientationTest(k));
                Cube rc = applyMoves(Cube::solved(), localInverse(rv));
                AlgMatch rm = lookup(rc);
                if (!rm.found) continue;
                if (!goal(applyMoves(rc, rm.moves))) continue;
                c = rc;
                m = rm;
            }
        }
        if (!m.found) {
            ++miss;
            if (miss <= 6) std::printf("  raw miss %s/%s alg=%s\n", setName, r.caseName, r.alg);
            continue;
        }
        Cube after = applyMoves(c, m.moves);
        if (!goal(after)) {
            ++bad;
            if (bad <= 4)
                std::printf("  raw bad goal %s/%s -> %s (%s)\n", setName, r.caseName,
                            m.alg.c_str(), formatAlg(m.moves).c_str());
            continue;
        }
        ++found;
    }
    bool pass = bad == 0 && found >= minFound && miss <= maxMiss;
    std::printf("%-8s raw=%4d found=%4d miss=%3d bad=%3d  %s\n", setName, raw, found, miss, bad,
                pass ? "OK" : "FAIL");
    return pass ? 0 : 1;
}

int main() {
    auto ll = makeLLStates();
    std::vector<Cube> edgesOriented, allOriented, cornersSolvedStates, ellStates;
    for (const Cube& c : ll) {
        bool eo = topEdgesOriented(c), co = topCornersOriented(c);
        if (eo) edgesOriented.push_back(c);
        if (eo && co) {
            allOriented.push_back(c);
            if (cornersSolved(c)) cornersSolvedStates.push_back(c);
        }
        if (cornersSolved(c) && co) ellStates.push_back(c);
    }
    std::printf("states: LL=%zu EO=%zu oriented=%zu cornersSolved=%zu ell=%zu\n", ll.size(),
                edgesOriented.size(), allOriented.size(), cornersSolvedStates.size(), ellStates.size());

    int fails = 0;
    auto ensure = [](bool ok) { return ok; };
    fails += testLookup("OLL", ll, lookupOLL, [&](const Cube& c) {
        return cleanLL(c) && topCornersOriented(c) && topEdgesOriented(c);
    });
    fails += testLookup("EOLL", ll, lookupEOLL, [&](const Cube& c) {
        return cleanLL(c) && topEdgesOriented(c);
    });
    fails += testLookup("OCLL", edgesOriented, lookupOCLL, [&](const Cube& c) {
        return cleanLL(c) && topCornersOriented(c);
    });
    fails += testLookup("PLL", allOriented, lookupPLL, [&](const Cube& c) { return c.isSolved(); });
    fails += testLookup("CPLL", allOriented, lookupCPLL, [&](const Cube& c) {
        return cleanLL(c) && cornersSolved(c);
    });
    fails += testLookup("EPLL", cornersSolvedStates, lookupEPLL, [&](const Cube& c) { return c.isSolved(); });
    fails += testLookup("OLLCP", ll, lookupOLLCP, [&](const Cube& c) {
        return cleanLL(c) && cornersSolved(c) && topEdgesOriented(c);
    });
    fails += testLookup("COLL", edgesOriented, lookupCOLL, [&](const Cube& c) {
        return cleanLL(c) && cornersSolved(c) && topEdgesOriented(c);
    });
    fails += testLookup("ELL", ellStates, lookupELL, [&](const Cube& c) { return c.isSolved(); });
    fails += testLookup("CMLL", ll, lookupCMLL, [&](const Cube& c) {
        return cornersSolved(c) && blocks(c);
    });
    fails += testLookup("ZBLL", edgesOriented, lookupZBLL, [&](const Cube& c) { return c.isSolved(); });
    auto pairStates = makePairStates();
    std::printf("pair states=%zu\n", pairStates.size());
    fails += testLookup("F2L", pairStates, lookupF2LPair, [&](const Cube& c) {
        return cleanLL(c);
    });
    fails += testRawSet("WVLS", lookupWVLS, [](const Cube& c) {
        return f2lSolved(c) && allCornersOriented(c) && allEdgesOriented(c) && centersSolved(c);
    }, 88, 0);
    fails += testRawSet("ZBLS", lookupZBLS, [](const Cube& c) {
        return f2lSolved(c) && allEdgesOriented(c) && centersSolved(c);
    }, 598, 0);
    fails += testRawSet("VHLS", lookupVHLS, [](const Cube& c) {
        return f2lSolved(c) && allEdgesOriented(c) && centersSolved(c);
    }, 34, 0);
    std::printf("%s\n", fails == 0 ? "alg tests passed" : "alg tests FAILED");
    return fails == 0 ? 0 : 1;
}
