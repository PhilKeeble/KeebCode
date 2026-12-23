// puzzle_solver.cpp -- independent solver for the 8x8 Latin constraint puzzle.
//
// The puzzle: fill an 8x8 grid with digits 1..8 so that every row and every
// column is a permutation of 1..8 (Latin rule) and 19 extra constraints hold.
// Coordinates in comments are 1-based (row, column); internally 0-based.
//
//   * 6 WEIGHTED:  sum_k w_k * g[cell_k] == T, weights (1, 2, 3) in order.
//   * 2 THERMO:    values strictly increase along the listed order.
//   * 6 CAGE:      plain sum of the listed cells == T.
//   * 3 KNIGHT:    |g[a] - g[b]| == T.
//   * 1 STRIP:     (sum of first 4 listed cells) - (sum of last 4) == 0.
//   * 1 DIAG:      g[first] < g[second].
//   * 1 SKY:       number of left-to-right maxima (records) along the listed
//                  order == 2.
//
// Algorithm: exact-cover style constraint propagation over bitmask domains
// (bit v-1 set iff digit v is still possible), combined with MRV backtracking.
//   - Latin: singleton elimination + hidden singles, both rows and columns.
//   - CAGE / WEIGHTED / STRIP: exact subset enumeration over the (at most 8)
//     cells of the constraint.  For each cell, keep only the values that occur
//     in at least one fully consistent completion of the constraint.
//   - THERMO: forward/backward dynamic programming over (position, previous
//     value) states; a value survives iff it lies on some strictly increasing
//     path respecting the current domains.
//   - KNIGHT / DIAG: pairwise arc consistency.
//   - SKY: subset DP over the set of digits used so far, tracking the number
//     of records so far; a value survives iff it lies on some path that ends
//     with exactly the required visibility.
//
// Propagation is iterated to a fixpoint.  When no cell has a singleton domain,
// the most constrained cell (fewest candidates) is branched on.  The search
// enumerates *all* solutions, so uniqueness is established by counting them
// (the search stops after finding two, which proves non-uniqueness).
//
// Only the C++ standard library is used.  Build with CMake (see CMakeLists.txt)
// or directly:  g++ -std=c++20 -O2 -o solver src/puzzle_solver.cpp

#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr int N = 8;                 // grid dimension
constexpr int CELLS = N * N;         // 64
constexpr std::uint32_t FULL = 0xFFu;  // all digits 1..8 possible

using Domain = std::array<std::uint32_t, CELLS>;

constexpr int idx(int r, int c) { return r * N + c; }  // 0-based row, column

struct Cell {
    int r, c;  // 0-based
};

enum class Kind : int { Cage, Thermo, Sky, Knight, Strip, Weighted, Diag };

struct Constraint {
    Kind kind;
    std::vector<Cell> cells;    // in the order given by the puzzle
    int target;                 // sum / absdiff / first4-last4 / visibility
    std::vector<int> weights;   // WEIGHTED only, aligned with cells
};

// The 19 constraints, transcribed from `./puzzle --constraints` (verified
// against the binary's stored data; see analysis.md).  Coordinates below are
// 0-based.
const std::vector<Constraint> kConstraints = {
    // WEIGHTED (weights 1, 2, 3 in listed order)
    {Kind::Weighted, {{0, 6}, {1, 1}, {4, 6}}, 32, {1, 2, 3}},
    {Kind::Weighted, {{0, 3}, {5, 3}, {5, 6}}, 35, {1, 2, 3}},
    {Kind::Weighted, {{3, 0}, {4, 5}, {7, 0}}, 19, {1, 2, 3}},
    {Kind::Weighted, {{0, 1}, {2, 5}, {6, 5}}, 27, {1, 2, 3}},
    {Kind::Weighted, {{0, 1}, {3, 5}, {6, 3}}, 34, {1, 2, 3}},
    {Kind::Weighted, {{0, 0}, {1, 4}, {7, 2}}, 33, {1, 2, 3}},
    // THERMO (strictly increasing along the listed order)
    {Kind::Thermo, {{5, 1}, {6, 1}, {7, 1}}, 0, {}},
    {Kind::Thermo, {{6, 6}, {7, 6}, {7, 7}}, 0, {}},
    // CAGE (plain sum)
    {Kind::Cage, {{3, 4}, {4, 4}, {5, 4}}, 14, {}},
    {Kind::Cage, {{0, 0}, {1, 0}}, 9, {}},
    {Kind::Cage, {{0, 3}, {1, 3}, {2, 3}}, 11, {}},
    {Kind::Cage, {{5, 7}, {6, 7}}, 10, {}},
    {Kind::Cage, {{5, 4}, {6, 4}}, 11, {}},
    // KNIGHT (|a - b| == target)
    {Kind::Knight, {{1, 2}, {2, 4}}, 5, {}},
    {Kind::Knight, {{3, 5}, {4, 3}}, 1, {}},
    {Kind::Knight, {{3, 0}, {4, 2}}, 0, {}},
    // STRIP (first 4 minus last 4 == 0)
    {Kind::Strip,
     {{5, 0}, {5, 1}, {5, 2}, {5, 3}, {5, 4}, {5, 5}, {5, 6}, {5, 7}}, 0, {}},
    // DIAG (first < second)
    {Kind::Diag, {{1, 5}, {2, 6}}, 0, {}},
    // SKY (visibility == 2, viewed from the first listed cell)
    {Kind::Sky,
     {{7, 5}, {6, 5}, {5, 5}, {4, 5}, {3, 5}, {2, 5}, {1, 5}, {0, 5}}, 2, {}},
};

inline bool isSingleton(std::uint32_t d) { return d != 0 && (d & (d - 1)) == 0; }
inline int popcount(std::uint32_t d) { return __builtin_popcount(d); }
inline int lowestDigit(std::uint32_t d) { return __builtin_ctz(d) + 1; }  // d != 0
inline int highestDigit(std::uint32_t d) { return 31 - __builtin_clz(d) + 1; }

// ---------------------------------------------------------------------------
// Propagation helpers.  Each returns false on contradiction and sets
// `changed` when it shrinks some domain.  All of them are exact: they only
// remove values that provably cannot appear in any solution of the partial
// assignment, and (for the enumerated constraint types) keep exactly the
// values that do appear in some completion of that constraint.
// ---------------------------------------------------------------------------

// Latin: singleton elimination + hidden singles over one 8-cell line.
bool propagateLatinLine(Domain &dom, const std::array<int, N> &line, bool &changed) {
    for (int i : line) {
        if (dom[i] == 0) return false;
    }
    // Singleton elimination: a fixed digit is impossible for the other cells.
    for (int i : line) {
        if (!isSingleton(dom[i])) continue;
        const int bit = dom[i];
        for (int j : line) {
            if (j == i || !(dom[j] & bit)) continue;
            dom[j] &= ~bit;
            if (dom[j] == 0) return false;
            changed = true;
        }
    }
    // Hidden singles: a digit that fits in only one cell of the line is forced.
    for (int v = 1; v <= N; ++v) {
        int places = 0, last = -1;
        for (int i : line) {
            if (dom[i] & (1u << (v - 1))) {
                ++places;
                last = i;
            }
        }
        if (places == 0) return false;
        if (places == 1 && dom[last] != (1u << (v - 1))) {
            dom[last] = 1u << (v - 1);
            changed = true;
        }
    }
    return true;
}

bool propagateLatin(Domain &dom, bool &changed) {
    for (int r = 0; r < N; ++r) {
        std::array<int, N> line{};
        for (int c = 0; c < N; ++c) line[c] = idx(r, c);
        if (!propagateLatinLine(dom, line, changed)) return false;
    }
    for (int c = 0; c < N; ++c) {
        std::array<int, N> line{};
        for (int r = 0; r < N; ++r) line[r] = idx(r, c);
        if (!propagateLatinLine(dom, line, changed)) return false;
    }
    return true;
}

// CAGE: enumerate every assignment of the (<= 8) cells meeting the sum and
// the current domains; a value survives iff it is used by some such assignment.
// (A digit may be reused inside a cage: the cells need not be in one row/col.
// The Latin rule is handled separately.)
bool propagateSumConstraint(Domain &dom, const Constraint &con, bool &changed) {
    const int n = static_cast<int>(con.cells.size());
    std::vector<int> ids(n);
    for (int i = 0; i < n; ++i) ids[i] = idx(con.cells[i].r, con.cells[i].c);
    std::array<std::uint32_t, 8> support{};
    support.fill(0);
    std::array<int, 8> assign{};
    bool found = false;

    // Depth-first enumeration with min/max remaining-sum pruning.
    // suffixMin/suffixMax bound the sum of cells k..n-1 (independent of the
    // actual Latin distinctness, which only makes the true bound tighter).
    std::array<int, 9> suffixMin{}, suffixMax{};
    for (int k = n - 1; k >= 0; --k) {
        suffixMin[k] = suffixMin[k + 1] + lowestDigit(dom[ids[k]]);
        suffixMax[k] = suffixMax[k + 1] + highestDigit(dom[ids[k]]);
    }
    auto rec = [&](auto &&self, int k, int sum) -> void {
        if (sum + suffixMin[k] > con.target || sum + suffixMax[k] < con.target) return;
        if (k == n) {
            if (sum == con.target) {
                found = true;
                for (int i = 0; i < n; ++i) support[i] |= 1u << (assign[i] - 1);
            }
            return;
        }
        std::uint32_t d = dom[ids[k]];
        while (d != 0) {
            const int v = lowestDigit(d);
            d &= d - 1;
            assign[k] = v;
            self(self, k + 1, sum + v);
        }
    };
    rec(rec, 0, 0);
    if (!found) return false;
    for (int i = 0; i < n; ++i) {
        const std::uint32_t nd = dom[ids[i]] & support[i];
        if (nd == 0) return false;
        if (nd != dom[ids[i]]) {
            dom[ids[i]] = nd;
            changed = true;
        }
    }
    return true;
}

// WEIGHTED: same enumeration, with weight_k * digit_k in place of digit_k.
bool propagateWeighted(Domain &dom, const Constraint &con, bool &changed) {
    const int n = static_cast<int>(con.cells.size());
    std::vector<int> ids(n);
    for (int i = 0; i < n; ++i) ids[i] = idx(con.cells[i].r, con.cells[i].c);
    std::array<std::uint32_t, 8> support{};
    support.fill(0);
    std::array<int, 8> assign{};
    bool found = false;

    std::array<int, 9> suffixMin{}, suffixMax{};
    for (int k = n - 1; k >= 0; --k) {
        suffixMin[k] = suffixMin[k + 1] + con.weights[k] * lowestDigit(dom[ids[k]]);
        suffixMax[k] = suffixMax[k + 1] + con.weights[k] * highestDigit(dom[ids[k]]);
    }
    auto rec = [&](auto &&self, int k, int sum) -> void {
        if (sum + suffixMin[k] > con.target || sum + suffixMax[k] < con.target) return;
        if (k == n) {
            if (sum == con.target) {
                found = true;
                for (int i = 0; i < n; ++i) support[i] |= 1u << (assign[i] - 1);
            }
            return;
        }
        std::uint32_t d = dom[ids[k]];
        while (d != 0) {
            const int v = lowestDigit(d);
            d &= d - 1;
            assign[k] = v;
            self(self, k + 1, sum + con.weights[k] * v);
        }
    };
    rec(rec, 0, 0);
    if (!found) return false;
    for (int i = 0; i < n; ++i) {
        const std::uint32_t nd = dom[ids[i]] & support[i];
        if (nd == 0) return false;
        if (nd != dom[ids[i]]) {
            dom[ids[i]] = nd;
            changed = true;
        }
    }
    return true;
}

// STRIP: (sum of first half) - (sum of second half) == target.  Enumerate
// both halves independently (4 cells each) and combine their sum supports.
bool propagateStrip(Domain &dom, const Constraint &con, bool &changed) {
    const int n = static_cast<int>(con.cells.size());
    const int half = n / 2;
    if (n != 8 || half != 4) return true;  // only instance is the 8-cell row
    std::vector<int> ids(n);
    for (int i = 0; i < n; ++i) ids[i] = idx(con.cells[i].r, con.cells[i].c);

    // support[side][sum] = bitmask over positions k in that half of the values
    // appearing in some assignment of that half with exactly that sum.
    struct HalfResult {
        std::array<std::vector<std::uint32_t>, 33> bySum;  // sums 4..32
    };
    auto solveHalf = [&](int first, int count) {
        HalfResult res;
        for (auto &v : res.bySum) v.assign(4, 0);
        std::array<int, 4> assign{};
        auto rec = [&](auto &&self, int k, int sum) -> void {
            if (k == count) {
                for (int i = 0; i < count; ++i) {
                    res.bySum[sum][i] |= 1u << (assign[i] - 1);
                }
                return;
            }
            std::uint32_t d = dom[ids[first + k]];
            while (d != 0) {
                const int v = lowestDigit(d);
                d &= d - 1;
                assign[k] = v;
                self(self, k + 1, sum + v);
            }
        };
        rec(rec, 0, 0);
        return res;
    };
    HalfResult first = solveHalf(0, half);
    HalfResult second = solveHalf(half, half);
    bool found = false;
    std::array<std::uint32_t, 8> support{};
    support.fill(0);
    for (int s1 = 4; s1 <= 32; ++s1) {
        for (int s2 = 4; s2 <= 32; ++s2) {
            if (s1 - s2 != con.target) continue;
            if (first.bySum[s1].empty() && second.bySum[s2].empty()) continue;
            // An empty entry means "no assignment has this sum".
            bool any1 = false, any2 = false;
            for (auto m : first.bySum[s1]) any1 |= m != 0;
            for (auto m : second.bySum[s2]) any2 |= m != 0;
            if (!any1 || !any2) continue;
            found = true;
            for (int i = 0; i < half; ++i) support[i] |= first.bySum[s1][i];
            for (int i = 0; i < half; ++i) support[half + i] |= second.bySum[s2][i];
        }
    }
    if (!found) return false;
    for (int i = 0; i < n; ++i) {
        const std::uint32_t nd = dom[ids[i]] & support[i];
        if (nd == 0) return false;
        if (nd != dom[ids[i]]) {
            dom[ids[i]] = nd;
            changed = true;
        }
    }
    return true;
}

// THERMO: strictly increasing chain.  forward[k][v] = some strictly increasing
// assignment of cells 0..k ends with digit v at cell k (respecting domains);
// backward likewise from the end.  Keep v at cell k iff both hold.
bool propagateThermo(Domain &dom, const Constraint &con, bool &changed) {
    const int n = static_cast<int>(con.cells.size());
    if (n < 2) return true;
    std::vector<int> ids(n);
    for (int i = 0; i < n; ++i) ids[i] = idx(con.cells[i].r, con.cells[i].c);
    // fwd[k] = bitmask of digits usable at cell k as the end of a chain prefix.
    std::vector<std::uint32_t> fwd(n, 0), bwd(n, 0);
    for (int v = 1; v <= N; ++v) {
        if (dom[ids[0]] & (1u << (v - 1))) fwd[0] |= 1u << (v - 1);
    }
    for (int k = 1; k < n; ++k) {
        std::uint32_t mask = 0;
        for (int v = 1; v <= N; ++v) {
            if (!(dom[ids[k]] & (1u << (v - 1)))) continue;
            const std::uint32_t below = fwd[k - 1] & ((1u << (v - 1)) - 1);
            if (below != 0) mask |= 1u << (v - 1);
        }
        fwd[k] = mask;
    }
    for (int v = 1; v <= N; ++v) {
        if (dom[ids[n - 1]] & (1u << (v - 1))) bwd[n - 1] |= 1u << (v - 1);
    }
    for (int k = n - 2; k >= 0; --k) {
        std::uint32_t mask = 0;
        for (int v = 1; v <= N; ++v) {
            if (!(dom[ids[k]] & (1u << (v - 1)))) continue;
            const std::uint32_t above = bwd[k + 1] & (~((1u << v) - 1));
            if (above != 0) mask |= 1u << (v - 1);
        }
        bwd[k] = mask;
    }
    for (int k = 0; k < n; ++k) {
        const std::uint32_t nd = dom[ids[k]] & fwd[k] & bwd[k];
        if (nd == 0) return false;
        if (nd != dom[ids[k]]) {
            dom[ids[k]] = nd;
            changed = true;
        }
    }
    return true;
}

// KNIGHT: pairwise arc consistency for |a - b| == target.
bool propagateKnight(Domain &dom, const Constraint &con, bool &changed) {
    if (con.cells.size() != 2) return true;
    const int a = idx(con.cells[0].r, con.cells[0].c);
    const int b = idx(con.cells[1].r, con.cells[1].c);
    std::uint32_t na = 0, nb = 0;
    for (int v = 1; v <= N; ++v) {
        if (!(dom[a] & (1u << (v - 1)))) continue;
        for (int u = 1; u <= N; ++u) {
            if ((dom[b] & (1u << (u - 1))) && (v > u ? v - u : u - v) == con.target) {
                na |= 1u << (v - 1);
            }
        }
    }
    for (int u = 1; u <= N; ++u) {
        if (!(dom[b] & (1u << (u - 1)))) continue;
        for (int v = 1; v <= N; ++v) {
            if ((dom[a] & (1u << (v - 1))) && (v > u ? v - u : u - v) == con.target) {
                nb |= 1u << (u - 1);
            }
        }
    }
    if (na == 0 || nb == 0) return false;
    if (na != dom[a]) {
        dom[a] = na;
        changed = true;
    }
    if (nb != dom[b]) {
        dom[b] = nb;
        changed = true;
    }
    return true;
}

// DIAG: pairwise arc consistency for first < second.
bool propagateDiag(Domain &dom, const Constraint &con, bool &changed) {
    if (con.cells.size() != 2) return true;
    const int a = idx(con.cells[0].r, con.cells[0].c);
    const int b = idx(con.cells[1].r, con.cells[1].c);
    std::uint32_t na = 0, nb = 0;
    for (int v = 1; v <= N; ++v) {
        if (!(dom[a] & (1u << (v - 1)))) continue;
        for (int u = v + 1; u <= N; ++u) {
            if (dom[b] & (1u << (u - 1))) na |= 1u << (v - 1);
        }
    }
    for (int u = 1; u <= N; ++u) {
        if (!(dom[b] & (1u << (u - 1)))) continue;
        for (int v = 1; v < u; ++v) {
            if (dom[a] & (1u << (v - 1))) nb |= 1u << (u - 1);
        }
    }
    if (na == 0 || nb == 0) return false;
    if (na != dom[a]) {
        dom[a] = na;
        changed = true;
    }
    if (nb != dom[b]) {
        dom[b] = nb;
        changed = true;
    }
    return true;
}

// SKY: subset DP over the set of digits used so far.  Because the cells of a
// skyline constraint form a single column, digits on the path are distinct
// (enforced by the Latin rule), so "used set" + "position = popcount(used)"
// fully describes a partial path.  F[mask] = bitmask of record counts
// achievable reaching `mask`; B[mask] = bitmask of additional record counts
// achievable completing from `mask`.  A value survives iff it lies on a path
// whose total record count equals the target.
bool propagateSky(Domain &dom, const Constraint &con, bool &changed) {
    const int n = static_cast<int>(con.cells.size());
    if (n != N) return true;  // only the 8-cell skyline instance
    std::vector<int> ids(n);
    for (int i = 0; i < n; ++i) ids[i] = idx(con.cells[i].r, con.cells[i].c);

    // maxDigit[mask] = largest digit in the set (0 for the empty set).
    std::array<int, 256> maxDigit{};
    for (int mask = 1; mask < 256; ++mask) {
        const int b = __builtin_ctz(mask);
        maxDigit[mask] = std::max(maxDigit[mask & ~(1 << b)], b + 1);
    }
    // F[mask]: record counts achievable by assigning the first popcount(mask)
    // cells exactly the digits of `mask`, in some order consistent with domains.
    std::array<std::uint16_t, 256> F{};
    F[0] = 1;  // 0 records so far
    for (int mask = 0; mask < 256; ++mask) {
        if (F[mask] == 0) continue;
        const int p = popcount(static_cast<std::uint32_t>(mask));
        if (p >= n) continue;
        for (int v = 1; v <= N; ++v) {
            if (mask & (1 << (v - 1))) continue;
            if (!(dom[ids[p]] & (1u << (v - 1)))) continue;
            const int add = (v > maxDigit[mask]) ? 1 : 0;
            F[mask | (1 << (v - 1))] |= static_cast<std::uint16_t>(F[mask] << add);
        }
    }
    if (!(F[255] & (1u << con.target))) return false;

    // B[mask]: additional record counts achievable completing the remaining
    // cells from state `mask`.
    std::array<std::uint16_t, 256> B{};
    B[255] = 1;  // no further records
    for (int mask = 254; mask >= 0; --mask) {
        const int p = popcount(static_cast<std::uint32_t>(mask));
        if (p >= n) continue;
        std::uint16_t acc = 0;
        for (int v = 1; v <= N; ++v) {
            if (mask & (1 << (v - 1))) continue;
            if (!(dom[ids[p]] & (1u << (v - 1)))) continue;
            const std::uint16_t sub = B[mask | (1 << (v - 1))];
            if (sub != 0) acc |= static_cast<std::uint16_t>(sub << ((v > maxDigit[mask]) ? 1 : 0));
        }
        B[mask] = acc;
    }
    for (int p = 0; p < n; ++p) {
        std::uint32_t support = 0;
        for (int v = 1; v <= N; ++v) {
            if (!(dom[ids[p]] & (1u << (v - 1)))) continue;
            const int bit = 1 << (v - 1);
            bool ok = false;
            for (int mask = 0; mask < 256 && !ok; ++mask) {
                if (popcount(static_cast<std::uint32_t>(mask)) != p || (mask & bit)) continue;
                const int inc = (v > maxDigit[mask]) ? 1 : 0;
                for (int r1 = 0; r1 <= con.target; ++r1) {
                    if (!(F[mask] & (1u << r1))) continue;
                    const int r2 = con.target - r1 - inc;
                    if (r2 >= 0 && (B[mask | bit] & (1u << r2))) {
                        ok = true;
                        break;
                    }
                }
            }
            if (ok) support |= 1u << (v - 1);
        }
        if (support == 0) return false;
        if (support != dom[ids[p]]) {
            dom[ids[p]] = support;
            changed = true;
        }
    }
    return true;
}

bool propagateConstraint(Domain &dom, const Constraint &con, bool &changed) {
    switch (con.kind) {
        case Kind::Cage:     return propagateSumConstraint(dom, con, changed);
        case Kind::Weighted: return propagateWeighted(dom, con, changed);
        case Kind::Strip:    return propagateStrip(dom, con, changed);
        case Kind::Thermo:   return propagateThermo(dom, con, changed);
        case Kind::Knight:   return propagateKnight(dom, con, changed);
        case Kind::Diag:     return propagateDiag(dom, con, changed);
        case Kind::Sky:      return propagateSky(dom, con, changed);
    }
    return true;
}

// Iterate propagation to a fixpoint; false on contradiction.
bool propagate(Domain &dom) {
    bool changed = true;
    while (changed) {
        changed = false;
        if (!propagateLatin(dom, changed)) return false;
        for (const Constraint &con : kConstraints) {
            if (!propagateConstraint(dom, con, changed)) return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// Search
// ---------------------------------------------------------------------------
struct SearchStats {
    std::uint64_t nodes = 0;      // search() calls (after propagation attempt)
    std::uint64_t propagations = 0;  // propagate() calls
    std::uint64_t backtracks = 0;  // branch values tried
    std::size_t solutions = 0;
};

Domain g_firstSolution{};
bool g_haveFirst = false;

void search(Domain dom, SearchStats &stats) {
    ++stats.propagations;
    if (!propagate(dom)) return;
    ++stats.nodes;

    // MRV: pick the unassigned cell with the fewest candidates.
    int best = -1, bestCount = N + 1;
    for (int i = 0; i < CELLS; ++i) {
        const int c = popcount(dom[i]);
        if (c > 1 && c < bestCount) {
            bestCount = c;
            best = i;
        }
    }
    if (best < 0) {
        // All domains are singletons: a complete grid, and propagation has
        // already verified every constraint exactly (enumerations / DP are
        // exact on singletons, and Latin lines are all permutations).
        ++stats.solutions;
        if (!g_haveFirst) {
            g_firstSolution = dom;
            g_haveFirst = true;
        }
        return;
    }
    std::uint32_t d = dom[best];
    while (d != 0) {
        const int v = lowestDigit(d);
        d &= d - 1;
        ++stats.backtracks;
        Domain child = dom;
        child[best] = 1u << (v - 1);
        search(child, stats);
        // Stop early once two solutions are known: uniqueness is refuted.
        if (stats.solutions >= 2) return;
    }
}

std::string gridToString(const Domain &dom) {
    std::string out;
    out.reserve(CELLS);
    for (int i = 0; i < CELLS; ++i) out.push_back(static_cast<char>('0' + lowestDigit(dom[i])));
    return out;
}

void printGrid(const Domain &dom) {
    for (int r = 0; r < N; ++r) {
        for (int c = 0; c < N; ++c) {
            std::cout << lowestDigit(dom[idx(r, c)]);
        }
        std::cout << '\n';
    }
}

}  // namespace

int main(int argc, char **argv) {
    bool verbose = false;
    if (argc > 1 && std::string(argv[1]) == "--verbose") verbose = true;

    const auto start = std::chrono::steady_clock::now();
    Domain dom;
    dom.fill(FULL);
    SearchStats stats;
    search(dom, stats);
    const auto finish = std::chrono::steady_clock::now();
    const double seconds = std::chrono::duration<double>(finish - start).count();

    if (stats.solutions == 0) {
        std::cout << "NO SOLUTION\n";
        return 1;
    }
    if (verbose) {
        std::cout << "solutions found: " << stats.solutions << '\n';
        std::cout << "search nodes: " << stats.nodes << '\n';
        std::cout << "propagation calls: " << stats.propagations << '\n';
        std::cout << "branch attempts: " << stats.backtracks << '\n';
        std::cout << "elapsed: " << seconds << " s\n";
        std::cout << "unique: " << (stats.solutions == 1 ? "yes" : "no") << '\n';
    }
    printGrid(g_firstSolution);
    std::cout << gridToString(g_firstSolution) << '\n';
    return 0;
}