#include "cube/methods.hpp"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

using namespace cube;

static int failures = 0;
#define CHECK(cond)                                                                        \
    do {                                                                                   \
        if (!(cond)) {                                                                     \
            std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                                    \
        }                                                                                  \
    } while (0)

int main() {
    uint64_t rng = 0x9e3779b97f4a7c15ull;
    auto rnd = [&]() {
        rng ^= rng << 13;
        rng ^= rng >> 7;
        rng ^= rng << 17;
        return rng;
    };

    for (int mode = 0; mode < 2; ++mode) {
        bool m2 = (mode == 1);
        const char* name = m2 ? "M2/OP" : "Old Pochmann";
        CHECK(solveBlindfolded(Cube::solved(), m2).ok);
        int parityCount = 0;
        constexpr int N = 400;
        for (int trial = 0; trial < N; ++trial) {
            Cube c = Cube::solved();
            int len = 4 + static_cast<int>(rnd() % 32);
            for (int k = 0; k < len; ++k)
                c = applyTransform(c, tokenMove(static_cast<int>(rnd() % 18)));
            BldResult r = solveBlindfolded(c, m2);
            if (!r.ok) {
                std::fprintf(stderr, "%s trial %d failed: %s\n", name, trial, r.error.c_str());
                ++failures;
                break;
            }
            CHECK(r.method == name);
            Cube after = applyMoves(c, r.moves);
            CHECK(after.isSolved());
            CHECK(centersSolved(after));
            CHECK(static_cast<int>(r.edgeMemo.size()) == r.edgeLetters);
            CHECK(static_cast<int>(r.cornerMemo.size()) == r.cornerLetters);
            CHECK(r.parity == (r.edgeLetters % 2 == 1));
            CHECK(r.edgeLetters <= 24 && r.cornerLetters <= 24);
            CHECK(r.memo.find("Edges") != std::string::npos);
            CHECK(r.memo.find("Corners") != std::string::npos);
            if (!c.isSolved()) CHECK(!r.groups.empty());
            else CHECK(r.groups.empty());
            parityCount += r.parity;
        }
        CHECK(parityCount > 0 && parityCount < N);
    }

    // Blindfolded scope is centre-solved 3x3 states only.
    {
        Cube rotated = Cube::solved();
        std::vector<int> xTok;
        std::string err;
        CHECK(parseAlg("x", xTok, &err));
        rotated = applyMoves(rotated, xTok); // x is a whole-cube rotation: centres moved
        rotated = Cube::solved();
        rotated.ce[0] = 1; rotated.ce[1] = 0; // invalid centre state
        BldResult r = solveBlindfolded(rotated, false);
        CHECK(!r.ok);
        CHECK(!r.error.empty());
    }

    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::printf("bld tests passed\n");
    return 0;
}
