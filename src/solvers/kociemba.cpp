#include "cube/kociemba.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace cube {

namespace {

constexpr int FACT[9] = {1, 1, 2, 6, 24, 120, 720, 5040, 40320};

uint32_t encodePerm(const uint8_t* p, int n) {
    uint32_t idx = 0;
    for (int i = 0; i < n; ++i) {
        int c = 0;
        for (int j = i + 1; j < n; ++j)
            if (p[j] < p[i]) ++c;
        idx += static_cast<uint32_t>(c) * FACT[n - 1 - i];
    }
    return idx;
}

void decodePerm(uint32_t idx, uint8_t* p, int n) {
    int avail[9];
    for (int i = 0; i < n; ++i) avail[i] = i;
    int m = n;
    for (int i = 0; i < n; ++i) {
        uint32_t f = FACT[n - 1 - i];
        uint32_t k = idx / f;
        idx %= f;
        if (k >= static_cast<uint32_t>(m)) k = static_cast<uint32_t>(m - 1);
        p[i] = static_cast<uint8_t>(avail[k]);
        for (int j = static_cast<int>(k); j + 1 < m; ++j) avail[j] = avail[j + 1];
        --m;
    }
}

struct SliceMasks {
    std::array<uint16_t, 4096> maskToIndex{};
    std::vector<uint16_t> indexToMask;
    SliceMasks() {
        maskToIndex.fill(0xFFFF);
        indexToMask.reserve(495);
        const uint16_t solvedMask = 0x0F00;
        maskToIndex[solvedMask] = 0;
        indexToMask.push_back(solvedMask);
        for (int mask = 0; mask < 4096; ++mask) {
            if (__builtin_popcount(static_cast<unsigned>(mask)) != 4) continue;
            if (mask == solvedMask) continue;
            maskToIndex[static_cast<size_t>(mask)] = static_cast<uint16_t>(indexToMask.size());
            indexToMask.push_back(static_cast<uint16_t>(mask));
        }
    }
};

const SliceMasks& sliceMasks() {
    static const SliceMasks sm;
    return sm;
}

constexpr int PHASE2_MOVES_IMPL[10] = {0, 1, 2, 9, 10, 11, 4, 7, 13, 16};

inline int tokenFace(int t) { return t / 3; }
inline bool isOppositeFace(int a, int b) { return OPPOSITE_FACE[a] == b || OPPOSITE_FACE[b] == a; }

inline bool allowedMove(int face, int prevFace, bool boundaryFromPrevPhase) {
    if (prevFace < 0) return true;
    if (face == prevFace) return false;
    if (boundaryFromPrevPhase) return true;
    if (isOppositeFace(face, prevFace) && face < prevFace) return false;
    return true;
}

} // namespace

uint16_t encodeTwist(const Cube& c) {
    uint16_t t = 0;
    for (int i = 0; i < 7; ++i) t = static_cast<uint16_t>(t * 3 + c.co[i]);
    return t;
}

Cube decodeTwist(uint16_t t) {
    Cube c = Cube::solved();
    int sum = 0;
    for (int i = 6; i >= 0; --i) {
        c.co[i] = static_cast<uint8_t>(t % 3);
        sum += c.co[i];
        t = static_cast<uint16_t>(t / 3);
    }
    c.co[7] = static_cast<uint8_t>((3 - sum % 3) % 3);
    return c;
}

uint16_t encodeFlip(const Cube& c) {
    uint16_t f = 0;
    for (int i = 0; i < 11; ++i) f = static_cast<uint16_t>(f * 2 + c.eo[i]);
    return f;
}

Cube decodeFlip(uint16_t f) {
    Cube c = Cube::solved();
    int sum = 0;
    for (int i = 10; i >= 0; --i) {
        c.eo[i] = static_cast<uint8_t>(f & 1);
        sum += c.eo[i];
        f >>= 1;
    }
    c.eo[11] = static_cast<uint8_t>(sum & 1);
    return c;
}

uint16_t encodeSlice(const Cube& c) {
    int mask = 0;
    for (int i = 0; i < 12; ++i)
        if (c.ep[i] >= 8) mask |= 1 << i;
    return sliceMasks().maskToIndex[static_cast<size_t>(mask)];
}

Cube decodeSlice(uint16_t s) {
    Cube c = Cube::solved();
    const auto& sm = sliceMasks();
    if (s >= sm.indexToMask.size()) throw std::out_of_range("slice coordinate out of range");
    int mask = sm.indexToMask[s];
    int slicePiece = 8, normalPiece = 0;
    for (int pos = 0; pos < 12; ++pos) {
        if (mask & (1 << pos))
            c.ep[pos] = static_cast<uint8_t>(slicePiece++);
        else
            c.ep[pos] = static_cast<uint8_t>(normalPiece++);
    }
    return c;
}

uint32_t encodeCornerPerm(const Cube& c) { return encodePerm(c.cp.data(), 8); }

Cube decodeCornerPerm(uint32_t p) {
    Cube c = Cube::solved();
    decodePerm(p, c.cp.data(), 8);
    return c;
}

uint32_t encodeUDPerm(const Cube& c) {
    uint8_t p[8];
    for (int i = 0; i < 8; ++i) p[i] = c.ep[i];
    return encodePerm(p, 8);
}

Cube decodeUDPerm(uint32_t p) {
    Cube c = Cube::solved();
    uint8_t tmp[8];
    decodePerm(p, tmp, 8);
    for (int i = 0; i < 8; ++i) c.ep[i] = tmp[i];
    for (int i = 0; i < 4; ++i) c.ep[8 + i] = static_cast<uint8_t>(8 + i);
    return c;
}

uint8_t encodeSlicePerm(const Cube& c) {
    uint8_t p[4];
    for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(c.ep[8 + i] - 8);
    return static_cast<uint8_t>(encodePerm(p, 4));
}

Cube decodeSlicePerm(uint8_t s) {
    Cube c = Cube::solved();
    uint8_t tmp[4];
    decodePerm(s, tmp, 4);
    for (int i = 0; i < 4; ++i) c.ep[8 + i] = static_cast<uint8_t>(8 + tmp[i]);
    return c;
}

// ---------------------------------------------------------------------------
// KociembaTables

void KociembaTables::ensureCoords() {
    if (coordsReady) return;
    twistMove.resize(2187);
    flipMove.resize(2048);
    sliceMove.resize(495);
    for (int t = 0; t < 2187; ++t) {
        Cube c = decodeTwist(static_cast<uint16_t>(t));
        for (int m = 0; m < 18; ++m)
            twistMove[static_cast<size_t>(t)][m] = encodeTwist(applyTransform(c, tokenMove(m)));
    }
    for (int f = 0; f < 2048; ++f) {
        Cube c = decodeFlip(static_cast<uint16_t>(f));
        for (int m = 0; m < 18; ++m)
            flipMove[static_cast<size_t>(f)][m] = encodeFlip(applyTransform(c, tokenMove(m)));
    }
    for (int s = 0; s < 495; ++s) {
        Cube c = decodeSlice(static_cast<uint16_t>(s));
        for (int m = 0; m < 18; ++m)
            sliceMove[static_cast<size_t>(s)][m] = encodeSlice(applyTransform(c, tokenMove(m)));
    }
    cpMove.resize(40320);
    epMove.resize(40320);
    spMove.resize(24);
    for (uint32_t p = 0; p < 40320; ++p) {
        Cube c = decodeCornerPerm(p);
        for (int j = 0; j < 10; ++j) {
            Cube c2 = applyTransform(c, tokenMove(PHASE2_MOVES_IMPL[j]));
            cpMove[p][j] = static_cast<uint16_t>(encodeCornerPerm(c2));
        }
        Cube e = decodeUDPerm(p);
        for (int j = 0; j < 10; ++j) {
            Cube e2 = applyTransform(e, tokenMove(PHASE2_MOVES_IMPL[j]));
            epMove[p][j] = static_cast<uint16_t>(encodeUDPerm(e2));
        }
    }
    for (int sp = 0; sp < 24; ++sp) {
        Cube c = decodeSlicePerm(static_cast<uint8_t>(sp));
        for (int j = 0; j < 10; ++j) {
            Cube c2 = applyTransform(c, tokenMove(PHASE2_MOVES_IMPL[j]));
            spMove[static_cast<size_t>(sp)][j] = encodeSlicePerm(c2);
        }
    }
    coordsReady = true;
}

uint64_t KociembaTables::tableStatesTotal() const {
    return 2187ull * 495 + 2048ull * 495 + 40320ull * 24 + 40320ull * 24;
}

uint64_t KociembaTables::tableStatesDone() const {
    uint64_t d = 0;
    if (tsTable.started) d += tsTable.visited;
    if (fsTable.started) d += fsTable.visited;
    if (cpSpTable.started) d += cpSpTable.visited;
    if (epSpTable.started) d += epSpTable.visited;
    return d;
}

uint64_t KociembaTables::stepBuild(uint64_t workBudget) {
    if (tablesReady) return 0;
    ensureCoords();
    uint64_t work = 0;
    while (work < workBudget && buildPhase < 4) {
        uint64_t remaining = workBudget - work;
        switch (buildPhase) {
            case 0: {
                if (!tsTable.started) tsTable.init(2187 * 495, {0});
                auto expand = [&](uint32_t s, uint32_t* out) {
                    uint32_t tw = s / 495;
                    uint32_t sl = s % 495;
                    for (int m = 0; m < 18; ++m)
                        out[m] = static_cast<uint32_t>(twistMove[tw][m]) * 495u + sliceMove[sl][m];
                };
                work += tsTable.step(expand, remaining, 18);
                if (tsTable.done) ++buildPhase;
                break;
            }
            case 1: {
                if (!fsTable.started) fsTable.init(2048 * 495, {0});
                auto expand = [&](uint32_t s, uint32_t* out) {
                    uint32_t fl = s / 495;
                    uint32_t sl = s % 495;
                    for (int m = 0; m < 18; ++m)
                        out[m] = static_cast<uint32_t>(flipMove[fl][m]) * 495u + sliceMove[sl][m];
                };
                work += fsTable.step(expand, remaining, 18);
                if (fsTable.done) ++buildPhase;
                break;
            }
            case 2: {
                if (!cpSpTable.started) cpSpTable.init(40320 * 24, {0});
                auto expand = [&](uint32_t s, uint32_t* out) {
                    uint32_t cp = s / 24;
                    uint32_t sp = s % 24;
                    for (int j = 0; j < 10; ++j)
                        out[j] = static_cast<uint32_t>(cpMove[cp][j]) * 24u + spMove[sp][j];
                };
                work += cpSpTable.step(expand, remaining, 10);
                if (cpSpTable.done) ++buildPhase;
                break;
            }
            case 3: {
                if (!epSpTable.started) epSpTable.init(40320 * 24, {0});
                auto expand = [&](uint32_t s, uint32_t* out) {
                    uint32_t ep = s / 24;
                    uint32_t sp = s % 24;
                    for (int j = 0; j < 10; ++j)
                        out[j] = static_cast<uint32_t>(epMove[ep][j]) * 24u + spMove[sp][j];
                };
                work += epSpTable.step(expand, remaining, 10);
                if (epSpTable.done) ++buildPhase;
                break;
            }
            default: break;
        }
        if (work == 0 && buildPhase < 4) break;
    }
    if (buildPhase >= 4) tablesReady = true;
    totalWork += work;
    return work;
}

// ---------------------------------------------------------------------------
// Binary distance-table cache

namespace {

constexpr char CACHE_MAGIC[8] = {'C', 'B', 'K', 'C', 'A', 'C', 'H', '1'};
constexpr uint32_t CACHE_VERSION = 1;

uint64_t fnv1a(const uint8_t* data, size_t n, uint64_t h = 1469598103934665603ull) {
    for (size_t i = 0; i < n; ++i) {
        h ^= data[i];
        h *= 1099511628211ull;
    }
    return h;
}

bool fillLoadedTable(DistanceTable& t, uint32_t states, std::vector<uint8_t>&& dist) {
    t.numStates = states;
    t.dist = std::move(dist);
    uint32_t visited = 0;
    for (uint8_t d : t.dist)
        if (d != DistanceTable::UNREACHED) ++visited;
    t.visited = visited;
    t.started = true;
    t.done = true;
    t.depth = 0;
    t.cursor = 0;
    t.frontier.clear();
    t.next.clear();
    return true;
}

} // namespace

bool loadKociembaCache(const std::string& path, std::string* err) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) {
        if (err) *err = "cache file not found";
        return false;
    }
    char magic[8];
    uint32_t version = 0;
    uint64_t checksum = 0;
    bool ok = std::fread(magic, 1, 8, f) == 8 && std::fread(&version, 4, 1, f) == 1 &&
              std::fread(&checksum, 8, 1, f) == 1;
    if (!ok || std::memcmp(magic, CACHE_MAGIC, 8) != 0 || version != CACHE_VERSION) {
        std::fclose(f);
        if (err) *err = "invalid Kociemba cache header";
        return false;
    }
    auto tables = kociembaTables();
    tables->ensureCoords();
    const uint32_t expected[4] = {2187u * 495u, 2048u * 495u, 40320u * 24u, 40320u * 24u};
    std::vector<std::vector<uint8_t>> data(4);
    uint64_t h = 1469598103934665603ull;
    for (int i = 0; i < 4; ++i) {
        uint32_t states = 0;
        if (std::fread(&states, 4, 1, f) != 1 || states != expected[i]) {
            std::fclose(f);
            if (err) *err = "invalid Kociemba cache table size";
            return false;
        }
        data[i].resize(states);
        if (std::fread(data[i].data(), 1, states, f) != states) {
            std::fclose(f);
            if (err) *err = "truncated Kociemba cache";
            return false;
        }
        uint8_t lenBytes[4] = {static_cast<uint8_t>(states), static_cast<uint8_t>(states >> 8),
                               static_cast<uint8_t>(states >> 16), static_cast<uint8_t>(states >> 24)};
        h = fnv1a(lenBytes, 4, h);
        h = fnv1a(data[i].data(), data[i].size(), h);
    }
    std::fclose(f);
    if (h != checksum) {
        if (err) *err = "Kociemba cache checksum mismatch";
        return false;
    }
    fillLoadedTable(tables->tsTable, expected[0], std::move(data[0]));
    fillLoadedTable(tables->fsTable, expected[1], std::move(data[1]));
    fillLoadedTable(tables->cpSpTable, expected[2], std::move(data[2]));
    fillLoadedTable(tables->epSpTable, expected[3], std::move(data[3]));
    tables->buildPhase = 4;
    tables->tablesReady = true;
    return true;
}

bool saveKociembaCache(const std::string& path, std::string* err) {
    auto tables = kociembaTables();
    if (!tables->tablesReady) {
        if (err) *err = "tables are not ready";
        return false;
    }
    const DistanceTable* ts[4] = {&tables->tsTable, &tables->fsTable, &tables->cpSpTable,
                                  &tables->epSpTable};
    const uint64_t checksum = [&]() {
        uint64_t h = 1469598103934665603ull;
        for (const DistanceTable* t : ts) {
            uint32_t states = t->numStates;
            uint8_t lenBytes[4] = {static_cast<uint8_t>(states), static_cast<uint8_t>(states >> 8),
                                   static_cast<uint8_t>(states >> 16),
                                   static_cast<uint8_t>(states >> 24)};
            h = fnv1a(lenBytes, 4, h);
            h = fnv1a(t->dist.data(), t->dist.size(), h);
        }
        return h;
    }();
    std::string tmp = path + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) {
        if (err) *err = "cannot write cache file";
        return false;
    }
    bool ok = std::fwrite(CACHE_MAGIC, 1, 8, f) == 8 && std::fwrite(&CACHE_VERSION, 4, 1, f) == 1 &&
              std::fwrite(&checksum, 8, 1, f) == 1;
    for (const DistanceTable* t : ts) {
        uint32_t states = t->numStates;
        ok = ok && std::fwrite(&states, 4, 1, f) == 1 && t->dist.size() == states &&
             std::fwrite(t->dist.data(), 1, states, f) == states;
    }
    if (std::fclose(f) != 0) ok = false;
    if (!ok) {
        std::remove(tmp.c_str());
        if (err) *err = "failed writing Kociemba cache";
        return false;
    }
    if (std::rename(tmp.c_str(), path.c_str()) != 0) {
        std::remove(tmp.c_str());
        if (err) *err = "failed installing Kociemba cache";
        return false;
    }
    return true;
}

int KociembaTables::h1(uint16_t twist, uint16_t flip, uint16_t slice) const {
    size_t idx = static_cast<size_t>(slice);
    uint8_t d1 = tsTable.dist[static_cast<size_t>(twist) * 495 + idx];
    uint8_t d2 = fsTable.dist[static_cast<size_t>(flip) * 495 + idx];
    if (d1 == 255 || d2 == 255) return 1000;
    return d1 > d2 ? d1 : d2;
}

int KociembaTables::h2(uint16_t cp, uint16_t ep, uint8_t sp) const {
    uint8_t d1 = cpSpTable.dist[static_cast<size_t>(cp) * 24 + sp];
    uint8_t d2 = epSpTable.dist[static_cast<size_t>(ep) * 24 + sp];
    if (d1 == 255 || d2 == 255) return 1000;
    return d1 > d2 ? d1 : d2;
}

std::shared_ptr<KociembaTables> kociembaTables() {
    static std::shared_ptr<KociembaTables> t = std::make_shared<KociembaTables>();
    return t;
}

// ---------------------------------------------------------------------------
// KociembaSession

KociembaSession::KociembaSession() = default;

void KociembaSession::start(const Cube& state, const KociembaOption& opt) {
    opt_ = opt;
    tables_ = kociembaTables();
    tablesReady_ = tables_->distReady();
    cancelled_ = false;
    finished_ = false;
    error_.clear();
    nodes_ = 0;
    solution_ = Solution{};
    progress_ = Progress{};
    progress_.kind = "search";
    progress_.stageId = "optimal";
    progress_.stageName = "Optimal";
    progress_.stageCount = 1;
    timer_ = Timer{};
    startCube_ = state;

    p1_.clear();
    p2_.clear();
    p1Path_.clear();
    p2Path_.clear();
    p1Active_ = p2Active_ = false;
    leafPending_ = leafRoot_ = false;
    inPhase2_ = false;
    phase1Started_ = phase2Started_ = false;
    optimalStarted_ = false;
    totalBound_ = -1;
    p1OptimalMode_ = false;
    p2Origin_ = 0;

    std::string err;
    if (!isValidState(state, &err)) {
        error_ = "invalid cube state: " + err;
        finished_ = true;
        return;
    }
    if (!centersSolved(state)) {
        error_ = "optimal solver requires solved centres (standard U/R/F/D/L/B frame)";
        finished_ = true;
        return;
    }
    rootTwist_ = encodeTwist(state);
    rootFlip_ = encodeFlip(state);
    rootSlice_ = encodeSlice(state);
    rootCp_ = static_cast<uint16_t>(encodeCornerPerm(state));
    rootEp_ = static_cast<uint16_t>(encodeUDPerm(state));
    rootSp_ = encodeSlicePerm(state);
    rootInG1_ = (rootTwist_ == 0 && rootFlip_ == 0 && rootSlice_ == 0);
}

void KociembaSession::startP1(uint16_t twist, uint16_t flip, uint16_t slice, int costLimit) {
    p1_.clear();
    p1Path_.clear();
    p1RootNext_ = 0;
    p1DepthLimit_ = costLimit;
    p1RootTw_ = twist;
    p1RootFl_ = flip;
    p1RootSl_ = slice;
    leafPending_ = false;
    leafRoot_ = false;
    p1OptimalMode_ = false;
}

void KociembaSession::startP1Optimal(uint16_t twist, uint16_t flip, uint16_t slice, int totalBudget) {
    p1_.clear();
    p1Path_.clear();
    p1RootNext_ = 0;
    p1DepthLimit_ = totalBudget;
    p1RootTw_ = twist;
    p1RootFl_ = flip;
    p1RootSl_ = slice;
    leafPending_ = false;
    leafRoot_ = false;
    p1OptimalMode_ = true;
}

void KociembaSession::startP2(uint16_t cp, uint16_t ep, uint8_t sp, int costLimit, int prevFace) {
    p2_.clear();
    p2Path_.clear();
    p2RootNext_ = 0;
    p2DepthLimit_ = costLimit;
    p2RootCp_ = cp;
    p2RootEp_ = ep;
    p2RootSp_ = sp;
    p2BoundaryPrevFace_ = prevFace;
}

void KociembaSession::computeLeafPhase2() {
    Cube c = startCube_;
    for (int t : p1Path_) c = applyTransform(c, tokenMove(t));
    leafCp_ = static_cast<uint16_t>(encodeCornerPerm(c));
    leafEp_ = static_cast<uint16_t>(encodeUDPerm(c));
    leafSp_ = encodeSlicePerm(c);
}

void KociembaSession::finishSuccess() {
    std::vector<int> moves;
    moves.reserve(p1Path_.size() + p2Path_.size());
    moves.insert(moves.end(), p1Path_.begin(), p1Path_.end());
    for (uint8_t j : p2Path_) moves.push_back(PHASE2_MOVES_IMPL[j]);

    Cube check = startCube_;
    for (int t : moves) check = applyTransform(check, tokenMove(t));
    bool verified = check.isSolved();

    solution_ = Solution{};
    solution_.ok = true;
    solution_.moves = moves;
    solution_.htm = countHTM(moves);
    solution_.qtm = countQTM(moves);
    solution_.verified = verified;
    solution_.nodes = nodes_;
    solution_.elapsedMs = timer_.ms();
    StageReport st;
    st.id = "optimal";
    st.name = opt_.metric == Metric::HTM ? "Optimal (HTM)" : "Optimal (QTM)";
    st.moves = moves;
    st.alg = formatAlg(moves);
    st.nodes = nodes_;
    st.elapsedMs = solution_.elapsedMs;
    st.htm = solution_.htm;
    st.qtm = solution_.qtm;
    st.note = std::string(opt_.mode == OptimalMode::Fast ? "fast two-phase" : "proven optimal") +
              (opt_.metric == Metric::HTM ? "; metric=HTM" : "; metric=QTM") +
              "; phase1=" + std::to_string(p1Path_.size()) + " phase2=" + std::to_string(p2Path_.size());
    solution_.stages.push_back(st);
    if (!verified) {
        error_ = "internal error: generated solution did not verify";
        solution_.ok = false;
    }
    finished_ = true;
    progress_.done = true;
    progress_.solutions = 1;
    progress_.nodes = nodes_;
    progress_.elapsedMs = solution_.elapsedMs;
    progress_.nodesPerSec = solution_.elapsedMs > 0 ? nodes_ * 1000.0 / solution_.elapsedMs : 0.0;
    progress_.stageIndex = 1;
    progress_.kind = "done";
}

int KociembaSession::runP1(uint64_t& budget, bool& exhausted) {
    exhausted = false;
    if (leafPending_) {
        if (leafRoot_) {
            leafPending_ = false;
            leafRoot_ = false;
            exhausted = true;
            return 0;
        }
        if (p1_.empty()) {
            leafPending_ = false;
            exhausted = true;
            return 0;
        }
        p1_.pop_back();
        if (!p1Path_.empty()) p1Path_.pop_back();
        leafPending_ = false;
    }
    while (true) {
        int depth = static_cast<int>(p1_.size());
        uint16_t curRem = depth == 0 ? static_cast<uint16_t>(p1DepthLimit_) : p1_.back().rem;
        uint16_t curTw = depth == 0 ? p1RootTw_ : p1_.back().twist;
        uint16_t curFl = depth == 0 ? p1RootFl_ : p1_.back().flip;
        uint16_t curSl = depth == 0 ? p1RootSl_ : p1_.back().slice;
        if (p1OptimalMode_) {
            if (depth > 0 && tables_->h1(curTw, curFl, curSl) == 0) {
                leafPending_ = true;
                leafRoot_ = false;
                leafTwist_ = curTw;
                leafFlip_ = curFl;
                leafSlice_ = curSl;
                leafPrevFace_ = tokenFace(p1_.back().move);
                leafRem_ = curRem;
                return 2;
            }
        } else if (curRem == 0) {
            if (tables_->h1(curTw, curFl, curSl) == 0) {
                leafPending_ = true;
                leafRoot_ = (depth == 0);
                leafTwist_ = curTw;
                leafFlip_ = curFl;
                leafSlice_ = curSl;
                leafPrevFace_ = depth == 0 ? -1 : tokenFace(p1_.back().move);
                leafRem_ = 0;
                return 2;
            }
        }
        if (curRem == 0) {
            if (depth == 0) {
                exhausted = true;
                return 0;
            }
            p1_.pop_back();
            if (!p1Path_.empty()) p1Path_.pop_back();
            continue;
        }
        uint8_t* cursor = depth == 0 ? &p1RootNext_ : &p1_.back().nextMove;
        int prevFace = depth == 0 ? -1 : tokenFace(p1_.back().move);
        bool pushed = false;
        while (*cursor < 18) {
            if (budget == 0) return 0;
            int m = (*cursor)++;
            int face = tokenFace(m);
            if (!allowedMove(face, prevFace, false)) continue;
            int cost = moveCost(m);
            if (cost > curRem) continue;
            uint16_t tw2 = tables_->twistMove[curTw][m];
            uint16_t fl2 = tables_->flipMove[curFl][m];
            uint16_t sl2 = tables_->sliceMove[curSl][m];
            --budget;
            ++nodes_;
            uint16_t newRem = static_cast<uint16_t>(curRem - cost);
            int h = tables_->h1(tw2, fl2, sl2);
            if (h > newRem) continue;
            if (p1OptimalMode_) {
                int spent = static_cast<int>(p1DepthLimit_) - static_cast<int>(newRem);
                int cap = (opt_.metric == Metric::HTM) ? 12 : 24;
                if (spent + h > cap) continue;
                if (depth == 0 && rootInG1_ && h == 0) continue;
            } else {
                if (!rootInG1_ && h == 0 && newRem > 0) continue;
            }
            P1Frame nf;
            nf.twist = tw2;
            nf.flip = fl2;
            nf.slice = sl2;
            nf.rem = newRem;
            nf.move = static_cast<uint8_t>(m);
            nf.nextMove = 0;
            p1_.push_back(nf);
            p1Path_.push_back(m);
            pushed = true;
            break;
        }
        if (!pushed) {
            if (depth == 0) {
                exhausted = true;
                return 0;
            }
            p1_.pop_back();
            if (!p1Path_.empty()) p1Path_.pop_back();
            continue;
        }
    }
}

int KociembaSession::runP2(uint64_t& budget, bool& exhausted) {
    exhausted = false;
    while (true) {
        int depth = static_cast<int>(p2_.size());
        uint16_t curRem = depth == 0 ? static_cast<uint16_t>(p2DepthLimit_) : p2_.back().rem;
        uint16_t curCp = depth == 0 ? p2RootCp_ : p2_.back().cp;
        uint16_t curEp = depth == 0 ? p2RootEp_ : p2_.back().ep;
        uint8_t curSp = depth == 0 ? p2RootSp_ : p2_.back().sp;
        if (curRem == 0) {
            if (tables_->h2(curCp, curEp, curSp) == 0) return 1;
            if (depth == 0) {
                exhausted = true;
                return 0;
            }
            p2_.pop_back();
            if (!p2Path_.empty()) p2Path_.pop_back();
            continue;
        }
        uint8_t* cursor = depth == 0 ? &p2RootNext_ : &p2_.back().nextMove;
        int prevFace;
        bool boundaryAtRoot = false;
        if (depth == 0) {
            prevFace = p2BoundaryPrevFace_;
            boundaryAtRoot = (prevFace >= 0);
        } else {
            prevFace = tokenFace(PHASE2_MOVES_IMPL[p2_.back().moveJ]);
        }
        bool pushed = false;
        while (*cursor < 10) {
            if (budget == 0) return 0;
            int j = (*cursor)++;
            int tok = PHASE2_MOVES_IMPL[j];
            int face = tokenFace(tok);
            if (!allowedMove(face, prevFace, boundaryAtRoot)) continue;
            int cost = p2MoveCost(j);
            if (cost > curRem) continue;
            uint16_t cp2 = tables_->cpMove[curCp][j];
            uint16_t ep2 = tables_->epMove[curEp][j];
            uint8_t sp2 = tables_->spMove[curSp][j];
            --budget;
            ++nodes_;
            uint16_t newRem = static_cast<uint16_t>(curRem - cost);
            if (tables_->h2(cp2, ep2, sp2) > newRem) continue;
            P2Frame nf;
            nf.cp = cp2;
            nf.ep = ep2;
            nf.sp = sp2;
            nf.rem = newRem;
            nf.moveJ = static_cast<uint8_t>(j);
            nf.nextMove = 0;
            p2_.push_back(nf);
            p2Path_.push_back(static_cast<uint8_t>(j));
            pushed = true;
            break;
        }
        if (!pushed) {
            if (depth == 0) {
                exhausted = true;
                return 0;
            }
            p2_.pop_back();
            if (!p2Path_.empty()) p2Path_.pop_back();
            continue;
        }
    }
}

SolveStatus KociembaSession::step(uint64_t nodeBudget) {
    if (finished_) return error_.empty() ? SolveStatus::Done : SolveStatus::Error;
    if (cancelled_) {
        finished_ = true;
        error_ = "cancelled";
        progress_.cancelled = true;
        progress_.done = true;
        progress_.kind = "error";
        return SolveStatus::Cancelled;
    }
    if (!tablesReady_) {
        uint64_t work = tables_->stepBuild(nodeBudget);
        progress_.kind = "table";
        progress_.stageName = "Optimal tables";
        progress_.phase = "table generation";
        progress_.tableDone = tables_->tableStatesDone();
        progress_.tableTotal = tables_->tableStatesTotal();
        progress_.elapsedMs = timer_.ms();
        progress_.nodesPerSec = progress_.elapsedMs > 0 ? static_cast<double>(work) * 1000.0 / progress_.elapsedMs : 0.0;
        if (tables_->distReady()) {
            tablesReady_ = true;
            progress_.kind = "search";
            progress_.stageName = "Optimal";
        } else {
            return SolveStatus::Running;
        }
    }

    uint64_t budget = nodeBudget;
    if (opt_.mode == OptimalMode::Fast) {
        if (!phase1Started_ && !phase2Started_) {
            if (rootInG1_) {
                inPhase2_ = true;
                p2RootCp_ = rootCp_;
                p2RootEp_ = rootEp_;
                p2RootSp_ = rootSp_;
                p2BoundaryPrevFace_ = -1;
                p2DepthLimit_ = tables_->h2(rootCp_, rootEp_, rootSp_);
                startP2(rootCp_, rootEp_, rootSp_, p2DepthLimit_, -1);
                p2Active_ = true;
                phase2Started_ = true;
                p2Origin_ = 0;
            } else {
                p1DepthLimit_ = tables_->h1(rootTwist_, rootFlip_, rootSlice_);
                startP1(rootTwist_, rootFlip_, rootSlice_, p1DepthLimit_);
                p1Active_ = true;
                phase1Started_ = true;
            }
        }
        while (budget > 0 && !finished_) {
            if (p2Active_) {
                bool exhausted = false;
                int rc = runP2(budget, exhausted);
                if (rc == 1) {
                    finishSuccess();
                    break;
                }
                if (exhausted) {
                    ++p2DepthLimit_;
                    startP2(p2RootCp_, p2RootEp_, p2RootSp_, p2DepthLimit_, p2BoundaryPrevFace_);
                } else {
                    break;
                }
            } else if (p1Active_) {
                bool exhausted = false;
                int rc = runP1(budget, exhausted);
                if (rc == 2) {
                    computeLeafPhase2();
                    p2RootCp_ = leafCp_;
                    p2RootEp_ = leafEp_;
                    p2RootSp_ = leafSp_;
                    p2BoundaryPrevFace_ = leafPrevFace_;
                    p2DepthLimit_ = tables_->h2(leafCp_, leafEp_, leafSp_);
                    startP2(leafCp_, leafEp_, leafSp_, p2DepthLimit_, leafPrevFace_);
                    p2Active_ = true;
                    p1Active_ = false;
                    p2Origin_ = 0;
                } else if (exhausted) {
                    ++p1DepthLimit_;
                    startP1(rootTwist_, rootFlip_, rootSlice_, p1DepthLimit_);
                } else {
                    break;
                }
            } else {
                break;
            }
        }
    } else {
        if (!optimalStarted_) {
            optimalStarted_ = true;
            int lb = rootInG1_ ? tables_->h2(rootCp_, rootEp_, rootSp_)
                               : tables_->h1(rootTwist_, rootFlip_, rootSlice_);
            totalBound_ = lb;
            if (rootInG1_) {
                startP2(rootCp_, rootEp_, rootSp_, totalBound_, -1);
                p2Active_ = true;
                p1Active_ = false;
                p2Origin_ = 1;
            } else {
                startP1Optimal(rootTwist_, rootFlip_, rootSlice_, totalBound_);
                p1Active_ = true;
                p2Active_ = false;
            }
        }
        while (budget > 0 && !finished_) {
            if (p2Active_) {
                bool exhausted = false;
                int rc = runP2(budget, exhausted);
                if (rc == 1) {
                    finishSuccess();
                    break;
                }
                if (exhausted) {
                    p2Active_ = false;
                    if (p2Origin_ == 1) {
                        startP1Optimal(rootTwist_, rootFlip_, rootSlice_, totalBound_);
                        p1Active_ = true;
                    }
                } else {
                    break;
                }
            } else if (p1Active_) {
                bool exhausted = false;
                int rc = runP1(budget, exhausted);
                if (rc == 2) {
                    computeLeafPhase2();
                    int remaining = leafRem_;
                    if (tables_->h2(leafCp_, leafEp_, leafSp_) <= remaining) {
                        startP2(leafCp_, leafEp_, leafSp_, remaining, leafPrevFace_);
                        p2Active_ = true;
                        p2Origin_ = 2;
                    }
                } else if (exhausted) {
                    p1Active_ = false;
                    ++totalBound_;
                    if (rootInG1_) {
                        startP2(rootCp_, rootEp_, rootSp_, totalBound_, -1);
                        p2Active_ = true;
                        p2Origin_ = 1;
                    } else {
                        startP1Optimal(rootTwist_, rootFlip_, rootSlice_, totalBound_);
                        p1Active_ = true;
                        p2Active_ = false;
                    }
                } else {
                    break;
                }
            } else {
                break;
            }
        }
    }

    progress_.nodes = nodes_;
    progress_.elapsedMs = timer_.ms();
    progress_.nodesPerSec = progress_.elapsedMs > 0 ? nodes_ * 1000.0 / progress_.elapsedMs : 0.0;
    progress_.depth = static_cast<int>(p2Active_ ? p2_.size() : p1_.size());
    progress_.bound = opt_.mode == OptimalMode::Fast
                          ? (p2Active_ ? p2DepthLimit_ : p1DepthLimit_)
                          : totalBound_;
    progress_.phase = p2Active_ ? "phase 2" : (p1Active_ ? "phase 1" : "search");
    progress_.stageName = progress_.phase == "phase 2" ? "Optimal phase 2" : "Optimal phase 1";
    if (finished_) return error_.empty() ? SolveStatus::Done : SolveStatus::Error;
    return SolveStatus::Running;
}

bool solveKociembaSync(const Cube& state, const KociembaOption& opt, std::vector<int>& solution,
                       Solution* outReport, std::string* err) {
    KociembaSession s;
    s.start(state, opt);
    SolveStatus st = SolveStatus::Running;
    while (st == SolveStatus::Running) st = s.step(2000000);
    if (st == SolveStatus::Done && s.solution().ok) {
        solution = s.solution().moves;
        if (outReport) *outReport = s.solution();
        return true;
    }
    if (err) *err = s.error();
    return false;
}

} // namespace cube
