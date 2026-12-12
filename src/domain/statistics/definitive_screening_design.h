#pragma once

#include "domain/quality_types.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace datalab::domain::statistics {

struct DefinitiveScreeningFactor {
    std::string name;
    std::string low_level = "-1";
    std::string center_level = "0";
    std::string high_level = "+1";
};

struct DefinitiveScreeningDesignOptions {
    std::vector<DefinitiveScreeningFactor> factors;
    std::size_t center_replicates = 0;  // 0–4 extra center runs
    bool randomize = true;
    std::uint64_t random_seed = 1;
};

struct DefinitiveScreeningDesignRun {
    std::size_t standard_order = 0;
    std::size_t run_order = 0;
    std::string point_type = "Factorial";
    std::vector<int> coded_levels;
    std::vector<std::string> factor_levels;
};

struct DefinitiveScreeningDesignResult {
    std::vector<DefinitiveScreeningFactor> factors;
    std::vector<std::string> factor_names;
    std::size_t factor_count = 0;
    std::vector<DefinitiveScreeningDesignRun> runs;
    std::size_t run_count = 0;
    std::size_t center_replicates = 0;
    bool randomized = false;
    std::uint64_t random_seed = 0;
    std::string algorithm_id = "definitive_screening_design_conference";
    std::string evidence_type = "formula_reference";
    std::vector<DiagnosticMessage> diagnostics;
};

DefinitiveScreeningDesignResult generate_definitive_screening_design(
    const DefinitiveScreeningDesignOptions& options);

}  // namespace datalab::domain::statistics
