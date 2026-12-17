#include "cube/cube.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <queue>
#include <string>
#include <unordered_set>
#include <vector>

using namespace cube;

static int failures = 0;
#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                                  \
        }                                                                                \
    } while (0)

static Cube applySeq(const Cube& start, const std::vector<int>& seq) {
    Cube c = start;
    for (int t : seq) c = applyTransform(c, tokenMove(t));
    return c;
}

static Cube applyAlgStr(const Cube& start, const char* s) {
    std::vector<int> toks;
    std::string err;
    if (!parseAlg(s, toks, &err)) {
        std::fprintf(stderr, "parse error: %s (%s)\n", err.c_str(), s);
        ++failures;
        return start;
    }
    return applySeq(start, toks);
}

static uint64_t packCube(const Cube& c) {
    // compact 64+ bit hash is not needed; use a string key via FNV-1a 64? collisions unlikely
    // but for exact BFS counts use 128-bit pair in unordered_set via two 64-bit hashes? Use bytes string.
    uint64_t h = 1469598103934665603ull;
    auto mix = [&](uint8_t b) { h ^= b; h *= 1099511628211ull; };
    for (auto x : c.cp) mix(x);
    for (auto x : c.co) mix(x);
    for (auto x : c.ep) mix(x);
    for (auto x : c.eo) mix(x);
    for (auto x : c.ce) mix(x);
    return h;
}

static void testFaceletsAndMoves() {
    Facelets solvedF = toFacelets(Cube::solved());
    CHECK(faceletsToString(solvedF) == "UUUUUUUUURRRRRRRRRFFFFFFFFFDDDDDDDDDLLLLLLLLLBBBBBBBBB");
    // Facelet-geometry regression: exact stickers after an F turn. This guards
    // the FL/BL edgeFacelet facelet indices (L-face stickers 41 and 39) that the
    // Speffz BLD maps and facelet I/O depend on.
    {
        Facelets fAfterF = toFacelets(applyAlgStr(Cube::solved(), "F"));
        CHECK(faceletsToString(fAfterF) ==
              "UUUUUULLLURRURRURRFFFFFFFFFRRRDDDDDDLLDLLDLLDBBBBBBBBB");
        CHECK(faceletsToString(toFacelets(applyAlgStr(Cube::solved(), "F'"))) ==
              "UUUUUURRRDRRDRRDRRFFFFFFFFFLLLDDDDDDLLULLULLUBBBBBBBBB");
    }

    Cube c;
    std::string err;
    std::vector<int> seq;
    CHECK(parseAlg("R U R' U'", seq, &err));
    CHECK(seq.size() == 4);
    CHECK(tokenName(seq[0]) == "R" && tokenName(seq[2]) == "R'" && tokenName(seq[3]) == "U'");
    CHECK(parseAlg("Rw Uw' r' u2 M2 E S' x' y z2", seq, &err));
    CHECK(tokenName(seq[0]) == "r" && tokenName(seq[1]) == "u'" && tokenName(seq[2]) == "r'");
    CHECK(parseAlg("this is not an alg", seq, &err) == false);

    // Round-trip on many random sequences
    uint64_t rng = 123456789;
    auto rnd = [&]() { rng = rng * 6364136223846793005ull + 1442695040888963407ull; return rng >> 33; };
    for (int trial = 0; trial < 200; ++trial) {
        Cube s = Cube::solved();
        for (int k = 0; k < 30; ++k) {
            int t = static_cast<int>(rnd() % 54);
            s = applyTransform(s, tokenMove(t));
        }
        CHECK(isValidState(s, &err));
        Facelets f = toFacelets(s);
        Cube back;
        CHECK(fromFacelets(f, back, &err));
        CHECK(back == s);
        // Applying physical token to cube then converting facelets equals extract from transformed facelets.
        int t = static_cast<int>(rnd() % 54);
        Cube moved = applyTransform(s, tokenMove(t));
        Facelets movedF = toFacelets(moved);
        Cube movedBack;
        CHECK(fromFacelets(movedF, movedBack, &err));
        CHECK(movedBack == moved);
    }

    // Inverse transforms
    for (int t = 0; t < 54; ++t) {
        Cube m = tokenMove(t);
        Cube inv = invertTransform(m);
        CHECK(compose(m, inv) == Cube::solved());
        CHECK(compose(inv, m) == Cube::solved());
        Cube twice = compose(m, m);
        if (t % 3 == 1) CHECK(twice == Cube::solved()); // half turns are self-inverse
    }

    // Move order and composition
    for (int base = 0; base < ROTATION_BASE; ++base) {
        Cube a = tokenMove(base * 3);
        Cube b = tokenMove(base * 3 + 1);
        Cube cpow = tokenMove(base * 3 + 2);
        CHECK(compose(a, a) == b);
        CHECK(compose(b, b) == Cube::solved());
        CHECK(compose(a, a) == compose(cpow, cpow));
        CHECK(compose(compose(a, a), a) == cpow);
        CHECK(compose(a, cpow) == Cube::solved());
    }

    // Whole cube rotation equivalences (geometric sanity).
    // x rotation followed by x' is identity; x^4 = identity.
    std::vector<int> nx;
    CHECK(parseAlg("x x x x", nx, &err));
    CHECK(applySeq(Cube::solved(), nx) == Cube::solved());
    CHECK(parseAlg("y y y y", nx, &err));
    CHECK(applySeq(Cube::solved(), nx) == Cube::solved());
    CHECK(parseAlg("z z z z", nx, &err));
    CHECK(applySeq(Cube::solved(), nx) == Cube::solved());

    // Known algorithm: Sune applied 6 times returns solved (order 6).
    std::vector<int> sune;
    CHECK(parseAlg("R U R' U R U2 R'", sune, &err));
    Cube s = Cube::solved();
    for (int i = 0; i < 6; ++i) s = applySeq(s, sune);
    CHECK(s.isSolved());

    // Normalization: rotations removed, and algorithm effects match physical interpretation.
    std::vector<int> norm;
    CHECK(normalizeAlg("R U R' U'", norm, &err));
    CHECK(formatAlg(norm) == "R U R' U'");
    CHECK(normalizeAlg("y R U R' U' y'", norm, &err));
    CHECK(!norm.empty() && norm[0] != tokenBase(16));
    for (int t : norm) CHECK(!isRotationToken(t));
    // A valid Sune with a y regrip in the middle: compare with expected facelet result of applying y physically
    // Formula check: the normalized algorithm is equivalent up to final whole-cube rotation.
    {
        std::vector<int> raw, norm2;
        CHECK(parseAlg("y R U R' U'", raw, &err));
        CHECK(normalizeAlg("y R U R' U'", norm2, &err));
        Cube phys = applySeq(Cube::solved(), raw); // with y as a physical whole-cube rotation
        Cube normC = applySeq(Cube::solved(), norm2);
        Cube y = tokenMove(16 * 3);
        CHECK(compose(normC, y) == phys);
    }
}

static void testPerftBFS() {
    // Count new distinct states at exact HTM depth using all 18 face moves.
    // Known values for the 3x3: 1, 18, 243, 3240, 43239, 574908.
    // BFS with unordered_set of strings is simple and exact; up to depth 4 for test speed.
    auto key = [](const Cube& c) {
        std::string s;
        s.resize(8 + 8 + 12 + 12 + 6);
        int p = 0;
        for (auto x : c.cp) s[p++] = static_cast<char>(x);
        for (auto x : c.co) s[p++] = static_cast<char>(x);
        for (auto x : c.ep) s[p++] = static_cast<char>(x);
        for (auto x : c.eo) s[p++] = static_cast<char>(x);
        for (auto x : c.ce) s[p++] = static_cast<char>(x);
        return s;
    };
    std::unordered_set<std::string> seen;
    seen.insert(key(Cube::solved()));
    std::vector<Cube> frontier{Cube::solved()};
    const long long expected[] = {1, 18, 243, 3240, 43239};
    CHECK(frontier.size() == 1);
    for (int depth = 1; depth <= 4; ++depth) {
        std::vector<Cube> next;
        std::unordered_set<std::string> nextSet;
        for (const Cube& c : frontier) {
            for (int t = 0; t < 18; ++t) {
                Cube n = applyTransform(c, tokenMove(t));
                std::string k = key(n);
                if (seen.count(k)) continue;
                if (nextSet.insert(k).second) next.push_back(n);
            }
        }
        for (const auto& k : nextSet) seen.insert(k);
        frontier.swap(next);
        if (static_cast<long long>(frontier.size()) != expected[depth]) {
            std::fprintf(stderr, "perft-like BFS depth %d: got %zu expected %lld\n", depth, frontier.size(), expected[depth]);
            ++failures;
        }
    }
}

static void testValidation() {
    Facelets f = toFacelets(Cube::solved());
    f[0] = 1; // single sticker change -> illegal counts
    Cube c;
    std::string err;
    CHECK(!fromFacelets(f, c, &err));
    // Swap two stickers of same color? Already counts odd. Swap two edges only -> parity error or impossible.
    Facelets g = toFacelets(Cube::solved());
    // swap UF and UR colors on U face with proper full edge swaps via a move is valid; test a simple U move valid.
    g = toFacelets(applySeq(Cube::solved(), {0}));
    CHECK(fromFacelets(g, c, &err));
    // Invalid edge-only swap of two stickers (UF and UR full edges) creates odd parity
    Facelets h = toFacelets(Cube::solved());
    // swap the two edge sticker pairs UR (5,10) and UF (7,19) directly
    std::swap(h[5], h[7]);
    std::swap(h[10], h[19]);
    // U face now has U at 5 (was U), R at 7 instead of U -> color counts invalid; instead test duplicate colors by swapping corner stickers:
    // Simpler validation errors:
    Facelets bad = toFacelets(Cube::solved());
    bad[0] = 1; bad[9] = 0; // preserves counts
    CHECK(!fromFacelets(bad, c, &err));
}

int main() {
    testFaceletsAndMoves();
    testValidation();
    testPerftBFS();
    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::printf("core tests passed\n");
    return 0;
}
