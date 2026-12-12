#pragma once

#include "domain/quality_types.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace datalab::domain::statistics {

struct MixtureLinearConstraint {
    std::vector<double> coefficients;  // length q
    double lower = 0.0;
    double upper = 1.0;
};

struct MixtureExtremeVerticesDesignOptions {
    std::size_t component_count = 3;  // q = 3..5
    std::vector<std::string> component_names;
    std::vector<double> lower_bounds;
    std::vector<double> upper_bounds;
    std::vector<MixtureLinearConstraint> linear_constraints;  // 0..3
    std::size_t degree = 2;  // 1..3
    bool randomize = false;
    std::uint64_t random_seed = 1;
};

struct MixtureExtremeVerticesRun {
    std::size_t standard_order = 0;
    std::size_t run_order = 0;
    std::vector<double> proportions;
    std::string point_kind = "vertex";  // vertex | centroid
};

struct MixtureExtremeVerticesDesign {
    std::size_t component_count = 0;
    std::size_t vertex_count = 0;
    std::size_t run_count = 0;
    std::size_t degree = 2;
    std::string design_kind = "extreme_vertices";
    std::vector<std::string> component_names;
    std::vector<MixtureExtremeVerticesRun> runs;
    std::string algorithm_id = "mixture_extreme_vertices_xvert";
    std::string evidence_type = "formula_reference";
    std::vector<DiagnosticMessage> diagnostics;
};

MixtureExtremeVerticesDesign generate_mixture_extreme_vertices_design(
    const MixtureExtremeVerticesDesignOptions& options);

}  // namespace datalab::domain::statistics
