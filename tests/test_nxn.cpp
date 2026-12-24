// Engine, model, notation and validity tests for the arbitrary NxN cube
// family, including 3x3x3 parity with the legacy cube engine and a 2x2x2
// canonical-state BFS check.
#include "cube/cube.hpp"
#include "cube/methods.hpp"
#include "cube/nxn.hpp"
#include "cube/nxn_model.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <unordered_set>
#include <vector>

using namespace cube;

namespace {

int gFails = 0;
void check(bool cond, const std::string& msg) {
    if (!cond) {
        ++gFails;
        std::printf("  FAIL: %s\n", msg.c_str());
    }
}

uint64_t rndState = 0x243f6a8885a308d3ULL;
uint64_t rnd() {
    rndState ^= rndState << 13;
    rndState ^= rndState >> 7;
    rndState ^= rndState << 17;
    return rndState;
}

void testSizesAndGeometry() {
    std::string err;
    check(!nxn::validateSize(0, &err) && !err.empty(), "size 0 rejected");
    check(!nxn::validateSize(1, &err) && !err.empty(), "size 1 rejected");
    check(!nxn::validateSize(std::numeric_limits<uint64_t>::max(), &err),
          "overflowing size rejected");
    check(nxn::geometryFor(0) == nullptr, "geometryFor(0) null");
    check(nxn::geometryFor(1) == nullptr, "geometryFor(1) null");

    for (int N : {2, 3, 4, 5, 6, 7, 8, 10, 11}) {
        check(nxn::validateSize(static_cast<uint64_t>(N)), "valid size " + std::to_string(N));
        const nxn::Geometry* g = nxn::geometryFor(static_cast<uint64_t>(N));
        check(g != nullptr, "geometry exists for N=" + std::to_string(N));
        if (!g) continue;
        check(nxn::geometryFor(static_cast<uint64_t>(N)) == g, "geometry cached for N=" +
                                                                       std::to_string(N));
        check(g->N == N, "geometry N field");
        check(g->facelets == 6 * N * N, "geometry facelet count");
        check(static_cast<int>(g->stickers.size()) == g->facelets, "geometry sticker count");
        for (int i = 0; i < g->facelets; ++i) {
            const auto& st = g->stickers[static_cast<size_t>(i)];
            check(st.face == static_cast<uint8_t>(i / (N * N)), "sticker face order");
            check(g->stickerIndex(st.pos, st.normal) == static_cast<uint32_t>(i),
                  "stickerIndex finds every sticker");
            int normals = (st.normal.x != 0) + (st.normal.y != 0) + (st.normal.z != 0);
            check(normals == 1, "sticker normal is an axis");
            check(std::abs(st.pos.x) <= N - 1 && std::abs(st.pos.y) <= N - 1 &&
                      std::abs(st.pos.z) <= N - 1,
                  "sticker position within cube");
        }

        nxn::State solved = nxn::State::solved(N);
        check(nxn::isValidState(solved), "solved state valid for N=" + std::to_string(N));
        check(solved.isSolved(), "solved state isSolved");
        check(solved.isSolvedForSize(), "solved state isSolvedForSize");
        std::string str = nxn::stateToString(solved);
        check(str.size() == static_cast<size_t>(6 * N * N), "canonical state length");
        const char faces[] = "URFDLB";
        bool charsOk = true;
        for (int f = 0; f < 6; ++f)
            for (int i = 0; i < N * N; ++i)
                if (str[static_cast<size_t>(f * N * N + i)] != faces[f]) charsOk = false;
        check(charsOk, "canonical solved string URFDLB blocks");
        nxn::State back;
        std::string perr;
        check(nxn::parseState(str, N, back, &perr), "parseState round-trip: " + perr);
        check(back == solved, "parseState returns solved state");
        // Case-insensitive / colour-alias parsing.
        std::string lower = str;
        for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        nxn::State back2;
        check(nxn::parseState(lower, N, back2, &perr), "parseState accepts lowercase");
        check(back2 == solved, "lowercase parse matches");
        std::string spaced;
        for (char c : str) {
            spaced.push_back(c);
            spaced.push_back(' ');
        }
        nxn::State back3;
        check(nxn::parseState(spaced, N, back3, &perr), "parseState ignores whitespace");
        check(back3 == solved, "spaced parse matches");
    }

    // State validation rejects malformed inputs for every size.
    for (int N : {2, 3, 4, 5}) {
        std::string str = nxn::stateToString(nxn::State::solved(N));
        nxn::State bad;
        std::string perr;
        check(!nxn::parseState(str.substr(0, str.size() - 1), N, bad, &perr),
              "parseState rejects short string");
        check(!nxn::parseState(str + "U", N, bad, &perr), "parseState rejects long string");
        std::string badChar = str;
        badChar[0] = 'X';
        check(!nxn::parseState(badChar, N, bad, &perr), "parseState rejects bad char");
        std::string badCount = str;
        badCount[0] = (N == 2 ? 'R' : (badCount[0] == 'U' ? 'R' : 'U'));
        // Ensure the count is actually perturbed (index 0 is always U on solved).
        check(!nxn::parseState(badCount, N, bad, &perr) || !nxn::isValidState(bad, &perr),
              "invalid colour count rejected");
        // Direct state with a single changed color must fail validation.
        nxn::State st = nxn::State::solved(N);
        st.f[0] = 1;
        check(!nxn::isValidState(st, &perr) && !perr.empty(), "color count mismatch rejected");
        st = nxn::State::solved(N);
        st.f[0] = 6;
        check(!nxn::isValidState(st, &perr), "out-of-range colour rejected");
        nxn::State wrong;
        wrong.N = N;
        wrong.f.assign(54, 0);
        check(!nxn::isValidState(wrong, &perr), "wrong facelet array length rejected");
    }

    // Corner twist sum invariant: twisting a single corner violates legality.
    for (int N : {2, 3, 5}) {
        const nxn::Model& m = nxn::modelRef(N);
        nxn::State st = nxn::State::solved(N);
        int a = m.cornerSticker[0][0];
        int b = m.cornerSticker[0][1];
        int c = m.cornerSticker[0][2];
        uint8_t ca = st.f[static_cast<size_t>(a)];
        uint8_t cb = st.f[static_cast<size_t>(b)];
        uint8_t cc = st.f[static_cast<size_t>(c)];
        st.f[static_cast<size_t>(a)] = cb;
        st.f[static_cast<size_t>(b)] = cc;
        st.f[static_cast<size_t>(c)] = ca;
        std::string verr;
        check(!nxn::isValidState(st, &verr), "single corner twist rejected for N=" +
                                                    std::to_string(N));
        check(verr.find("corner") != std::string::npos, "corner twist error message");
    }

    // 2x2 solved is rotation-invariant (face-uniform), larger cubes are not.
    nxn::State s2 = nxn::State::solved(2);
    std::vector<nxn::Move> rot;
    check(nxn::parseMoves("x", 2, rot), "parse rotation x on 2x2");
    nxn::State rotated2 = nxn::applyMoves(s2, rot);
    check(!rotated2.isSolved(), "rotated 2x2 not exact solved");
    check(rotated2.isFaceUniform(), "rotated 2x2 is face-uniform");
    check(rotated2.isSolvedForSize(), "rotated 2x2 treated as solved for size");
    nxn::State s3 = nxn::State::solved(3);
    std::vector<nxn::Move> rot3;
    check(nxn::parseMoves("x", 3, rot3), "parse rotation x on 3x3");
    nxn::State rotated3 = nxn::applyMoves(s3, rot3);
    check(!rotated3.isSolved() && !rotated3.isSolvedForSize(),
          "rotated 3x3 is not solved");
}

void testModelStructure() {
    check(nxn::modelFor(1) == nullptr, "modelFor(1) null");
    for (int N : {2, 3, 4, 5, 6, 7, 10}) {
        const nxn::Model* mp = nxn::modelFor(N);
        check(mp != nullptr, "model exists for N=" + std::to_string(N));
        if (!mp) continue;
        const nxn::Model& m = *mp;
        check(nxn::modelFor(N) == mp, "model cached");
        check(m.N == N, "model N");
        check(m.facelets == 6 * N * N, "model facelet count");
        check(m.generators.size() == static_cast<size_t>(9 * N), "model generator count");
        for (size_t gi = 0; gi < m.generators.size(); ++gi) {
            nxn::Move out;
            int idx = -1;
            check(nxn::modelMoveToGenerator(m, m.generators[gi], out, idx),
                  "generator maps to generator");
            check(idx == static_cast<int>(gi), "generator index round-trip");
            check(m.generatorIndex(m.generators[gi]) == static_cast<int>(gi),
                  "generatorIndex round-trip");
            check(out == m.generators[gi], "generator move round-trip");
        }
        nxn::Move notGen;
        notGen.kind = nxn::Move::Kind::Layer;
        notGen.face = 1;
        notGen.depth = 1;
        notGen.width = 2;
        notGen.power = 1;
        nxn::Move dummy;
        int dummyIdx = -1;
        check(!nxn::modelMoveToGenerator(m, notGen, dummy, dummyIdx),
              "wide move is not a single-layer generator");

        if (N >= 3) {
            check(m.wingSlots.size() == static_cast<size_t>(12 * (N - 2)),
                  "wing slot count N=" + std::to_string(N));
            check(m.centerSlots.size() == static_cast<size_t>(6 * (N - 2) * (N - 2)),
                  "centre slot count N=" + std::to_string(N));
            int midgeExpected = (N % 2 == 1) ? 12 : 0;
            int midges = 0;
            for (const auto& ws : m.wingSlots)
                if (ws.midge) ++midges;
            check(midges == midgeExpected, "midge slot count N=" + std::to_string(N));
            std::vector<int> wingSeen(m.wingSlots.size(), 0);
            for (const auto& orb : m.wingOrbits) {
                check(!orb.slots.empty(), "wing orbit non-empty");
                for (int sl : orb.slots) {
                    check(sl >= 0 && sl < static_cast<int>(m.wingSlots.size()),
                          "wing orbit slot range");
                    if (sl >= 0 && sl < static_cast<int>(wingSeen.size())) ++wingSeen[sl];
                    check(m.wingSlots[static_cast<size_t>(sl)].orbit ==
                              static_cast<int>(&orb - m.wingOrbits.data()),
                          "wing slot orbit id");
                }
            }
            for (int c : wingSeen)
                check(c == 1, "every wing slot in exactly one orbit");
            std::vector<int> centerSeen(m.centerSlots.size(), 0);
            for (size_t oi = 0; oi < m.centerOrbits.size(); ++oi) {
                const auto& orb = m.centerOrbits[oi];
                check(!orb.slots.empty(), "centre orbit non-empty");
                int sum = 0;
                for (int c : orb.targetCounts) sum += c;
                check(sum == static_cast<int>(orb.slots.size()), "centre target count sum");
                for (int sl : orb.slots) {
                    check(sl >= 0 && sl < static_cast<int>(m.centerSlots.size()),
                          "centre orbit slot range");
                    if (sl >= 0 && sl < static_cast<int>(centerSeen.size())) ++centerSeen[sl];
                    check(m.centerSlots[static_cast<size_t>(sl)].orbit ==
                              static_cast<int>(oi),
                          "centre slot orbit id");
                }
            }
            for (int c : centerSeen)
                check(c == 1, "every centre slot in exactly one orbit");
            if (N % 2 == 1) {
                check(m.fixedCenterOrbit >= 0 &&
                          m.fixedCenterOrbit < static_cast<int>(m.centerOrbits.size()),
                      "odd cube has fixed centre orbit");
                if (m.fixedCenterOrbit >= 0)
                    check(m.centerOrbits[static_cast<size_t>(m.fixedCenterOrbit)].fixed &&
                              m.centerOrbits[static_cast<size_t>(m.fixedCenterOrbit)].slots.size() ==
                                  6,
                          "fixed centre orbit has six slots");
            } else {
                check(m.fixedCenterOrbit == -1, "even cube has no fixed centre orbit");
                for (const auto& orb : m.centerOrbits)
                    check(!orb.fixed, "even centre orbit not fixed");
            }
            int expectedBits = 1 + static_cast<int>(m.wingOrbits.size()) +
                               (m.fixedCenterOrbit >= 0 ? 1 : 0);
            check(m.parityBits == expectedBits, "parity bit count");
            check(!m.parityBasis.empty() && m.parityBasis.size() <= static_cast<size_t>(expectedBits),
                  "parity basis size");
            check(m.parityBasis.size() == m.parityPivots.size(), "parity basis/pivots aligned");
            for (size_t k = 0; k < m.parityBasis.size(); ++k) {
                check(m.parityPivots[k] >= 0 && m.parityPivots[k] < expectedBits,
                      "parity pivot in range");
                check(static_cast<int>(m.parityBasis[k].size()) == expectedBits,
                      "parity basis row width");
            }

            // Orbit permutations from single-layer generators are bijections.
            for (size_t oi = 0; oi < m.wingOrbits.size(); ++oi) {
                const size_t S = m.wingOrbits[oi].slots.size();
                for (size_t gi = 0; gi < m.generators.size(); gi += 5) {
                    const auto& perm = m.wingGenPerm[gi];
                    std::vector<int> local(S, 0);
                    for (size_t k = 0; k < S; ++k) {
                        int oldGlobal = perm[static_cast<size_t>(m.wingOrbits[oi].slots[k])];
                        local[k] = m.wingSlots[static_cast<size_t>(oldGlobal)].orbitPos;
                    }
                    std::vector<int> sorted = local;
                    std::sort(sorted.begin(), sorted.end());
                    bool ok = true;
                    for (size_t k = 0; k < S; ++k)
                        if (sorted[k] != static_cast<int>(k)) ok = false;
                    check(ok, "wing orbit generator permutation is a bijection");
                }
            }
            for (size_t oi = 0; oi < m.centerOrbits.size(); ++oi) {
                const size_t S = m.centerOrbits[oi].slots.size();
                for (size_t gi = 0; gi < m.generators.size(); gi += 5) {
                    const auto& perm = m.centerGenPerm[gi];
                    std::vector<int> local(S, 0);
                    for (size_t k = 0; k < S; ++k) {
                        int oldGlobal = perm[static_cast<size_t>(m.centerOrbits[oi].slots[k])];
                        local[k] = m.centerSlots[static_cast<size_t>(oldGlobal)].orbitPos;
                    }
                    std::vector<int> sorted = local;
                    std::sort(sorted.begin(), sorted.end());
                    bool ok = true;
                    for (size_t k = 0; k < S; ++k)
                        if (sorted[k] != static_cast<int>(k)) ok = false;
                    check(ok, "centre orbit generator permutation is a bijection");
                }
            }
        }
        if (N == 3) {
            check(m.wingSlots.size() == 12, "3x3 has twelve midge slots");
            std::vector<int> edgeSeen(12, 0);
            for (const auto& ws : m.wingSlots) {
                check(ws.midge, "3x3 wing slot is a midge");
                check(ws.legacyEdge >= 0 && ws.legacyEdge < 12, "midge legacy edge id");
                if (ws.legacyEdge >= 0) ++edgeSeen[static_cast<size_t>(ws.legacyEdge)];
            }
            for (int c : edgeSeen) check(c == 1, "midge legacy edge ids cover 0..11");
            check(m.centerSlots.size() == 6, "3x3 six centres");
            for (const auto& cs : m.centerSlots)
                check(cs.sticker % 9 == 4, "3x3 centre facelet index");
        }
    }

    // Permutation parity helper sanity.
    check(nxn::permParity(std::vector<int>{0, 1, 2}) == 0, "identity parity even");
    check(nxn::permParity(std::vector<int>{1, 0, 2}) == 1, "transposition parity odd");
    check(nxn::permParity(std::vector<int>{1, 2, 0}) == 0, "3-cycle parity even");
    check(nxn::permParity(std::vector<int>{2, 0, 1}) == 0, "3-cycle inverse parity even");
}

void testParserAndFormatter() {
    for (int N : {2, 3, 4, 5, 6, 7, 10}) {
        std::vector<nxn::Move> ms;
        std::string err;
        const std::string base = "R U2 F' D L2 B'";
        check(nxn::parseMoves(base, N, ms, &err), "parse base moves N=" + std::to_string(N) +
                                                       ": " + err);
        check(ms.size() == 6, "base move count");
        check(nxn::formatMoves(ms) == base, "format base moves canonical");
        std::vector<nxn::Move> ms2;
        check(nxn::parseMoves(nxn::formatMoves(ms), N, ms2, &err),
              "reparse formatted moves");
        check(ms == ms2, "move parse/format round-trip");

        // Wide, inner and range layer notation.
        std::vector<nxn::Move> a, b;
        check(nxn::parseMoves("r", N, a, &err) && nxn::parseMoves("Rw", N, b, &err),
              "parse r/Rw");
        check(a == b, "lowercase wide equals Rw");
        check(nxn::parseMoves("u2", N, a, &err) && nxn::parseMoves("Uw2", N, b, &err),
              "parse u2/Uw2");
        check(a == b, "lowercase wide with half turn");
        std::string depthStr = std::to_string(N) + "R";
        check(nxn::parseMoves(depthStr, N, a, &err), "parse deepest single layer " + depthStr);
        check(a.size() == 1 && a[0].depth == static_cast<uint32_t>(N) && a[0].width == 1,
              "deepest layer shape");
        check(nxn::formatMove(a[0]) == depthStr, "deepest layer format round-trip");

        // Whole-cube rotation tokens.
        check(nxn::parseMoves("x y' z2", N, a, &err), "parse rotations");
        check(a.size() == 3, "rotation count");
        check(a[0].kind == nxn::Move::Kind::Rotation && a[0].face == 1 &&
                  a[0].power == 1,
              "x rotation encoding");
        check(a[1].kind == nxn::Move::Kind::Rotation && a[1].face == 0 &&
                  a[1].power == 3,
              "y' rotation encoding");
        check(a[2].kind == nxn::Move::Kind::Rotation && a[2].face == 2 &&
                  a[2].power == 2,
              "z2 rotation encoding");
        check(nxn::formatMove(a[0]) == "x" && nxn::formatMove(a[1]) == "y'" &&
                  nxn::formatMove(a[2]) == "z2",
              "rotation formatting");

        // Out-of-range layer notation is rejected.
        std::string tooDeep = std::to_string(N + 1) + "R";
        check(!nxn::parseMoves(tooDeep, N, a, &err) && !err.empty(),
              "out-of-range depth rejected N=" + std::to_string(N));
        std::string tooWide = std::to_string(N + 1) + "Rw";
        check(!nxn::parseMoves(tooWide, N, a, &err), "out-of-range width rejected");
        check(!nxn::parseMoves("0R", N, a, &err), "zero depth rejected");
        check(!nxn::parseMoves("2-1Rw", N, a, &err), "reversed layer range rejected");
        check(!nxn::parseMoves("2R3", N, a, &err), "invalid move suffix rejected");
        check(!nxn::parseMoves("2x", N, a, &err), "numbered rotation rejected");
        check(!nxn::parseMoves("/", N, a, &err), "slash rejected");
        check(!nxn::parseMoves("?", N, a, &err), "unknown token rejected");

        // Ranges and wide moves for sufficiently large cubes.
        if (N >= 5) {
            check(nxn::parseMoves("2-3Rw", N, a, &err), "parse range 2-3Rw");
            check(a.size() == 1 && a[0].depth == 2 && a[0].width == 2, "range layer shape");
            check(nxn::formatMove(a[0]) == "2-3Rw", "range format");
            check(nxn::parseMoves("3Rw", N, b, &err), "parse 3Rw");
            check(b.size() == 1 && b[0].depth == 1 && b[0].width == 3, "3Rw shape");
            check(nxn::formatMove(b[0]) == "3Rw", "3Rw format");
        }
        // Empty and noisy input parses as an empty sequence.
        check(nxn::parseMoves("", N, a, &err) && a.empty(), "empty move string");
        check(nxn::parseMoves("  // comment\n R (U) [F'] ; ", N, a, &err) && a.size() == 3,
              "noise and comments ignored");
    }

    // M/E/S slice notation only on 3x3.
    std::vector<nxn::Move> m3, ref;
    std::string err;
    check(nxn::parseMoves("M E S", 3, m3, &err), "M/E/S parsed on 3x3");
    check(m3.size() == 3, "three slice moves");
    check(m3[0].face == 4 && m3[0].depth == 2 && m3[0].width == 1 && m3[0].power == 1,
          "M maps to second layer from L");
    check(m3[1].face == 3 && m3[1].depth == 2 && m3[1].width == 1 && m3[1].power == 1,
          "E maps to second layer from D");
    check(m3[2].face == 2 && m3[2].depth == 2 && m3[2].width == 1 && m3[2].power == 1,
          "S maps to second layer from F");
    check(nxn::parseMoves("2L", 3, ref, &err) && ref.size() == 1 && ref[0] == m3[0],
          "M equals 2L");
    check(nxn::parseMoves("2D", 3, ref, &err) && ref[0] == m3[1], "E equals 2D");
    check(nxn::parseMoves("2F", 3, ref, &err) && ref[0] == m3[2], "S equals 2F");
    for (int N : {2, 4, 5}) {
        check(!nxn::parseMoves("M", N, ref, &err) && !err.empty(),
              "M rejected outside 3x3 N=" + std::to_string(N));
        check(!nxn::parseMoves("E", N, ref, &err), "E rejected outside 3x3");
        check(!nxn::parseMoves("S", N, ref, &err), "S rejected outside 3x3");
    }

    // normalizeAlg removes rotations and produces physical layer moves only.
    std::vector<nxn::Move> raw, norm;
    for (int N : {2, 3, 5}) {
        check(nxn::parseMoves("x R U y' F2 z", N, raw, &err), "parse rotated alg");
        check(nxn::normalizeAlg("x R U y' F2 z", N, norm, &err), "normalize rotated alg");
        bool hasRotation = false;
        for (const auto& mv : norm)
            if (mv.kind == nxn::Move::Kind::Rotation) hasRotation = true;
        check(!hasRotation, "normalizeAlg removes rotations");
        check(norm.size() == 3, "normalizeAlg keeps layer move count");
        check(nxn::formatMoves(norm) != "", "normalized sequence formats");

        // parseScramble agrees with normalizeAlg + applyMoves.
        nxn::State fromScramble, fromNorm;
        check(nxn::parseScramble("x R U y' F2 z", N, fromScramble, nullptr, &err),
              "parseScramble rotated alg");
        fromNorm = nxn::applyMoves(nxn::State::solved(N), norm);
        check(fromScramble == fromNorm, "parseScramble equals normalized apply");

        // Rotations are legal in parseMoves and physically move all layers.
        std::vector<nxn::Move> rotMove;
        check(nxn::parseMoves("x", N, rotMove, &err) && rotMove.size() == 1 &&
                  rotMove[0].kind == nxn::Move::Kind::Rotation,
              "raw rotation parse");
        nxn::State rotated = nxn::applyMoves(nxn::State::solved(N), rotMove);
        check(!rotated.isSolved(), "raw rotation changes state");
        check(nxn::isValidState(rotated), "raw rotated state valid");
        std::vector<nxn::Move> cubeLayer;
        check(nxn::parseMoves(std::to_string(N) + "Rw", N, cubeLayer, &err),
              "parse full-width layer rotation");
        check(nxn::applyMoves(nxn::State::solved(N), cubeLayer) == rotated,
              "full-width layer turn equals whole-cube rotation geometry");
    }
}

void testAlgebra() {
    for (int N : {2, 3, 4, 5, 6, 7, 10}) {
        const std::string name = "N=" + std::to_string(N);
        nxn::State solved = nxn::State::solved(N);
        std::vector<nxn::Move> seq;
        std::string err;
        std::string alg = "R U2 F' D L2 B' Rw Uw' 2R 2L' 2U2";
        if (N >= 5) alg += " 3Rw 2-3Lw";
        check(nxn::parseMoves(alg, N, seq, &err), "parse algebra sequence " + name + ": " + err);
        nxn::State moved = nxn::applyMoves(solved, seq);
        check(!moved.isSolved(), "sequence scrambles cube " + name);
        check(nxn::isValidState(moved), "scrambled state valid " + name);
        nxn::State back = nxn::applyMoves(moved, nxn::inverseMoves(seq));
        check(back == solved, "inverse sequence restores solved " + name);
        nxn::State back2 = nxn::applyMoves(back, seq);
        check(back2 == moved, "inverseMoves is exact inverse order " + name);

        // Every legal move has order dividing 4, and half turns have order 2.
        for (const auto& mv : seq) {
            nxn::State s = solved;
            bool ok = nxn::applyMovesRepeated(s, {mv}, 4, &err);
            check(ok && s == solved, "move fourth power is identity " + name);
            if (mv.power == 2) {
                nxn::State t = nxn::applyMoves(solved, {mv, mv});
                check(t == solved, "half turn squared is identity " + name);
            }
        }
        std::string repErr;
        nxn::State rs = solved;
        check(!nxn::applyMovesRepeated(rs, seq, -1, &repErr) && !repErr.empty(),
              "negative repeat count rejected");
        check(nxn::applyMovesRepeated(rs, seq, 0, &repErr) && rs == solved,
              "zero repeats leaves state unchanged");
        check(nxn::applyMovesRepeated(rs, seq, 2, &repErr) &&
                  rs == nxn::applyMoves(moved, seq),
              "two repeats equals applying twice");

        // simplifyMoves cancels inverse moves and merges powers.
        std::vector<nxn::Move> ab, ba;
        check(nxn::parseMoves("R R'", N, ab, &err), "parse R R'");
        check(nxn::simplifyMoves(ab).empty(), "simplify cancels inverse");
        check(nxn::parseMoves("R R", N, ab, &err), "parse R R");
        check(nxn::parseMoves("R2", N, ba, &err), "parse R2");
        check(nxn::simplifyMoves(ab) == ba, "simplify merges same-face powers");
        check(nxn::applyMoves(solved, ab) == nxn::applyMoves(solved, ba),
              "simplified sequence equivalent");
        check(nxn::parseMoves("R U R", N, ab, &err), "parse R U R");
        check(nxn::simplifyMoves(ab) == ab, "non-adjacent same-face moves untouched");

        // Wide move decompositions and opposite-face commutation.
        auto stateOf = [&](const std::string& s) {
            nxn::State out;
            std::string perr;
            bool ok = nxn::parseScramble(s, N, out, nullptr, &perr);
            check(ok, "parse relation sequence '" + s + "' " + name + ": " + perr);
            return out;
        };
        check(stateOf("Rw") == stateOf("R 2R"), "Rw = R + 2R " + name);
        if (N >= 3) {
            check(stateOf("3Rw") == stateOf("R 2R 3R"), "3Rw = R + 2R + 3R " + name);
            check(stateOf("2-3Rw") == stateOf("2R 3R"), "2-3Rw = 2R + 3R " + name);
        }
        check(stateOf("R L") == stateOf("L R"), "R and L commute " + name);
        check(stateOf("U D") == stateOf("D U"), "U and D commute " + name);
        check(stateOf("F B") == stateOf("B F"), "F and B commute " + name);
        check(stateOf("R R' U") == stateOf("U"), "inverse cancellation relation " + name);
        if (N >= 4) {
            check(stateOf("Rw Lw") == stateOf("Lw Rw"), "wide opposite faces commute " + name);
        }

        // Random scrambles parse to valid states and invert cleanly.
        std::string scramble = nxn::randomScramble(N, 0, 0x1234ULL + static_cast<uint64_t>(N));
        check(!scramble.empty(), "random scramble non-empty " + name);
        std::vector<nxn::Move> smoves;
        check(nxn::parseMoves(scramble, N, smoves, &err),
              "random scramble parses " + name + ": " + err);
        nxn::State rs1, rs2;
        std::string perr;
        check(nxn::parseScramble(scramble, N, rs1, &smoves, &perr),
              "parseScramble random " + name);
        rs2 = nxn::applyMoves(solved, smoves);
        check(rs1 == rs2, "parseScramble matches move application " + name);
        check(nxn::isValidState(rs1, &perr), "random scramble state valid " + name);
        check(!rs1.isSolved(), "random scramble is not solved " + name);
        nxn::State undone = nxn::applyMoves(rs1, nxn::inverseMoves(smoves));
        check(undone == solved, "random scramble inverse restores solved " + name);
        std::string formatted = nxn::formatMoves(smoves);
        std::vector<nxn::Move> reparsed;
        check(nxn::parseMoves(formatted, N, reparsed, &err),
              "formatted random scramble reparses " + name);
        check(reparsed == smoves, "random scramble format round-trip " + name);

        // Distinct seeds give distinct states for a reasonable length.
        nxn::State other;
        check(nxn::parseScramble(nxn::randomScramble(N, 0, 0x9999ULL + static_cast<uint64_t>(N)),
                                 N, other, nullptr, &perr),
              "second random scramble parses " + name);
        check(other != rs1, "different seeds produce different states " + name);
    }

    check(nxn::randomScramble(1, 10, 1).empty(), "randomScramble rejects size 1");
    check(nxn::randomScramble(0, 10, 1).empty(), "randomScramble rejects size 0");
    check(!nxn::randomScramble(4, -3, 7).empty(), "randomScramble default length for N=4");
    check(!nxn::randomScramble(2, -3, 7).empty(), "randomScramble default length for N=2");
}

void testCube3LegacyParity() {
    const std::string fixedAlgs[] = {
        "R U R' U' F2 L D B' R2 U2",
        "r U2 f'",
        "M E S",
        "x y z",
        "R x U",
        "R U R' U' R' F R2 U' R' U' R U R' F'",
        "M2 E2 S2 x' y2 z'",
        "Rw U Rw' F2",
    };
    for (const std::string& alg : fixedAlgs) {
        std::vector<int> legacy;
        std::string lerr;
        bool lok = cube::normalizeAlg(alg, legacy, &lerr);
        std::vector<nxn::Move> nm;
        std::string nerr;
        bool nok = nxn::normalizeAlg(alg, 3, nm, &nerr);
        check(lok == nok, "legacy/nxn parser agreement on '" + alg + "': " + lerr + nerr);
        if (!lok || !nok) continue;
        Cube lc = applyMoves(Cube::solved(), legacy);
        nxn::State ns = nxn::applyMoves(nxn::State::solved(3), nm);
        check(faceletsToString(toFacelets(lc)) == nxn::stateToString(ns),
              "legacy/nxn 3x3 state parity on '" + alg + "'");
        check(nxn::isValidState(ns), "nxn 3x3 state valid on '" + alg + "'");
    }

    // A small deterministic fuzz over the notation supported by both engines.
    const char* tokens[] = {
        "U", "U'", "U2", "R", "R'", "R2", "F", "F'", "F2", "D", "D'", "D2",
        "L", "L'", "L2", "B", "B'", "B2", "u", "u'", "u2", "r", "r'", "r2",
        "f", "f'", "f2", "d", "d'", "d2", "l", "l'", "l2", "b", "b'", "b2",
        "M", "M'", "M2", "E", "E'", "E2", "S", "S'", "S2", "x", "x'", "x2",
        "y", "y'", "y2", "z", "z'", "z2", "Rw", "Rw'", "Rw2", "Uw'", "Fw2",
    };
    constexpr int nTokens = static_cast<int>(sizeof(tokens) / sizeof(tokens[0]));
    for (int trial = 0; trial < 120; ++trial) {
        int len = 3 + static_cast<int>(rnd() % 18);
        std::string alg;
        for (int i = 0; i < len; ++i) {
            if (i) alg.push_back(' ');
            alg += tokens[rnd() % static_cast<uint64_t>(nTokens)];
        }
        std::vector<int> legacy;
        std::string lerr;
        bool lok = cube::normalizeAlg(alg, legacy, &lerr);
        std::vector<nxn::Move> nm;
        std::string nerr;
        bool nok = nxn::normalizeAlg(alg, 3, nm, &nerr);
        check(lok == nok, "fuzz parser agreement '" + alg + "': " + lerr + nerr);
        if (!lok || !nok) continue;
        Cube lc = applyMoves(Cube::solved(), legacy);
        nxn::State ns = nxn::applyMoves(nxn::State::solved(3), nm);
        check(faceletsToString(toFacelets(lc)) == nxn::stateToString(ns),
              "fuzz 3x3 state parity on '" + alg + "'");
    }

    // Exact facelet layout parity on the solved face and a known scramble.
    nxn::State s3;
    std::string err;
    check(nxn::parseScramble("R U R' U' F2 L D B' R2 U2", 3, s3, nullptr, &err),
          "parse known 3x3 scramble");
    check(nxn::stateToString(s3) ==
              "UDRUUBFLBDLBURLBRLUDRUFRRBDDULDDFFRDLFRDLLUBFUFBFBRFBL",
          "known 3x3 canonical facelets match legacy layout");
}

void testCube2Bfs() {
    nxn::State solved = nxn::State::solved(2);
    const char* moveNames[] = {"U", "U2", "U'", "R", "R2", "R'", "F", "F2", "F'"};
    std::vector<nxn::Move> moves;
    std::string err;
    for (const char* m : moveNames) {
        std::vector<nxn::Move> one;
        check(nxn::parseMoves(m, 2, one, &err), std::string("parse 2x2 move ") + m);
        if (!one.empty()) moves.push_back(one[0]);
    }
    check(moves.size() == 9, "nine 2x2 face generators");
    const size_t expected[] = {1, 9, 54, 321, 1847};
    std::unordered_set<std::string> seen;
    std::vector<nxn::State> frontier{solved};
    seen.insert(nxn::stateToString(solved));
    for (int depth = 0; depth <= 4; ++depth) {
        check(frontier.size() == expected[depth],
              "2x2 BFS level " + std::to_string(depth) + " count " +
                  std::to_string(frontier.size()) + " expected " +
                  std::to_string(expected[depth]));
        if (depth == 4) break;
        std::vector<nxn::State> next;
        for (const auto& s : frontier) {
            for (const auto& mv : moves) {
                nxn::State ns = nxn::applyMove(s, mv);
                std::string key = nxn::stateToString(ns);
                if (seen.insert(key).second) next.push_back(ns);
            }
        }
        frontier = std::move(next);
    }
    // Every discovered state is face-uniform? No: only solved is; all are
    // valid 2x2 states.
    for (const auto& s : frontier)
        check(nxn::isValidState(s, &err), "BFS frontier state valid");
    nxn::State afterMove = nxn::applyMoves(solved, moves);
    check(nxn::isValidState(afterMove, &err), "2x2 move application preserves validity");
}

} // namespace

int main() {
    testSizesAndGeometry();
    testModelStructure();
    testParserAndFormatter();
    testAlgebra();
    testCube3LegacyParity();
    testCube2Bfs();
    if (gFails == 0) std::printf("nxn tests passed\n");
    else std::printf("nxn tests FAILED (%d failures)\n", gFails);
    return gFails == 0 ? 0 : 1;
}
