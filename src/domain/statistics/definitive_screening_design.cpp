#include "domain/statistics/definitive_screening_design.h"

#include <algorithm>
#include <numeric>
#include <random>
#include <utility>

namespace datalab::domain::statistics {
namespace {

void add_diagnostic(
    std::vector<DiagnosticMessage>& diagnostics,
    DiagnosticMessage::Severity severity,
    const char* code,
    const char* message)
{
    diagnostics.push_back({severity, code, message});
}

// Paley conference matrices C_m (even m in {4, 6, 8, 10, 12, 14}) satisfying
// diag(C_m) = 0, off-diag in {-1, +1}, and C_m^T C_m = (m - 1) I_m.
int legendre_prime(int value, int prime)
{
    const int r = ((value % prime) + prime) % prime;
    if (r == 0) {
        return 0;
    }
    // Euler's criterion: r^((p-1)/2) mod p
    int result = 1;
    int base = r;
    int exp = (prime - 1) / 2;
    while (exp > 0) {
        if ((exp & 1) != 0) {
            result = (result * base) % prime;
        }
        base = (base * base) % prime;
        exp >>= 1;
    }
    return result == 1 ? 1 : -1;
}

int quadratic_character_gf9(int i, int j)
{
    const int ai = i / 3;
    const int bi = i % 3;
    const int aj = j / 3;
    const int bj = j % 3;
    const int da = ((ai - aj) % 3 + 3) % 3;
    const int db = ((bi - bj) % 3 + 3) % 3;
    if (da == 0 && db == 0) {
        return 0;
    }
    // In GF(9) = F_3[i]/(i^2 + 1), nonzero squares are precisely elements with da == 0 or db == 0.
    return (da == 0 || db == 0) ? 1 : -1;
}

std::vector<std::vector<int>> conference_matrix(std::size_t m)
{
    if (m != 4 && m != 6 && m != 8 && m != 10 && m != 12 && m != 14) {
        return {};
    }
    const int q = static_cast<int>(m - 1);
    const int first_col_sign = (q % 4 == 3) ? -1 : 1;
    std::vector<std::vector<int>> c(m, std::vector<int>(m, 0));
    for (std::size_t col = 1; col < m; ++col) {
        c[0][col] = 1;
    }
    for (std::size_t row = 1; row < m; ++row) {
        c[row][0] = first_col_sign;
        for (std::size_t col = 1; col < m; ++col) {
            const int i = static_cast<int>(row - 1);
            const int j = static_cast<int>(col - 1);
            c[row][col] = (q == 9)
                ? quadratic_character_gf9(i, j)
                : legendre_prime(i - j, q);
        }
    }
    return c;
}

std::vector<std::vector<int>> build_dsd_matrix(std::size_t k)
{
    const bool odd = (k % 2) == 1;
    const std::size_t m = odd ? k + 1 : k;
    auto c = conference_matrix(m);
    if (c.empty()) {
        return {};
    }

    std::vector<std::vector<int>> design;
    design.reserve(2 * m + 1);
    for (const auto& row : c) {
        design.push_back(row);
    }
    for (const auto& row : c) {
        std::vector<int> neg;
        neg.reserve(row.size());
        for (int value : row) {
            neg.push_back(-value);
        }
        design.push_back(std::move(neg));
    }
    design.emplace_back(std::vector<int>(m, 0));

    // For odd k (Jones & Nachtsheim 2011; Xiao, Lin & Bai 2012), drop the last column
    // of the even (k+1)-factor foldover design while keeping all 2(k+1)+1 runs
    // (preserving foldover symmetry, orthogonality, and the center run).
    if (odd || design.back().size() > k) {
        for (auto& row : design) {
            row.resize(k);
        }
    }

    return design;
}

std::string level_label(const DefinitiveScreeningFactor& factor, int coded)
{
    if (coded < 0) {
        return factor.low_level;
    }
    if (coded > 0) {
        return factor.high_level;
    }
    return factor.center_level;
}

}  // namespace

DefinitiveScreeningDesignResult generate_definitive_screening_design(
    const DefinitiveScreeningDesignOptions& options)
{
    DefinitiveScreeningDesignResult result;
    result.factors = options.factors;
    result.center_replicates = options.center_replicates;
    result.random_seed = options.random_seed;
    result.randomized = options.randomize;

    const std::size_t k = options.factors.size();
    if (k < 4 || k > 12) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                       "dsd_factor_count", "DSD 需要 4～12 个因子。");
        return result;
    }
    if (options.center_replicates > 4) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                       "dsd_center_replicates", "中心复制数须在 0～4。");
        return result;
    }

    const auto matrix = build_dsd_matrix(k);
    if (matrix.empty()) {
        add_diagnostic(result.diagnostics, DiagnosticMessage::Severity::error,
                       "dsd_matrix_failed", "会议矩阵构造失败。");
        return result;
    }

    result.factor_count = k;
    for (const auto& factor : options.factors) {
        result.factor_names.push_back(factor.name);
    }

    std::size_t standard_order = 1;
    for (const auto& coded : matrix) {
        DefinitiveScreeningDesignRun run;
        run.standard_order = standard_order++;
        run.run_order = run.standard_order;
        run.point_type = "DSD";
        run.coded_levels = coded;
        run.factor_levels.resize(k);
        for (std::size_t index = 0; index < k; ++index) {
            run.factor_levels[index] =
                level_label(options.factors[index], coded[index]);
        }
        result.runs.push_back(std::move(run));
    }

    for (std::size_t rep = 0; rep < options.center_replicates; ++rep) {
        DefinitiveScreeningDesignRun run;
        run.standard_order = standard_order++;
        run.run_order = run.standard_order;
        run.point_type = "Center";
        run.coded_levels.assign(k, 0);
        run.factor_levels.resize(k);
        for (std::size_t index = 0; index < k; ++index) {
            run.factor_levels[index] = options.factors[index].center_level;
        }
        result.runs.push_back(std::move(run));
    }

    result.run_count = result.runs.size();

    if (options.randomize && result.runs.size() > 1) {
        std::mt19937_64 rng(options.random_seed);
        std::vector<std::size_t> order(result.runs.size());
        std::iota(order.begin(), order.end(), 0);
        std::shuffle(order.begin(), order.end(), rng);
        for (std::size_t index = 0; index < order.size(); ++index) {
            result.runs[order[index]].run_order = index + 1;
        }
    }

    return result;
}

}  // namespace datalab::domain::statistics
