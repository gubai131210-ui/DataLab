#pragma once

#include "domain/quality_types.h"

#include <map>
#include <vector>

namespace datalab::domain::statistics {

struct ClassMetrics {
    std::size_t support = 0;
    std::size_t predicted = 0;
    std::size_t correct = 0;
    double recall = 0.0;
    double f1 = 0.0;
};

struct ValidatedClassifier {
    ClassificationScore score;
    std::vector<std::size_t> predictions;
    std::vector<ClassMetrics> classes;
    // Sparse counts keyed by (actual, predicted). Never allocate C² for ID-like columns.
    std::map<std::pair<std::size_t, std::size_t>, std::size_t> confusion;
};

struct ClassificationValidation {
    std::vector<std::size_t> fold;
    std::vector<ValidatedClassifier> models;
    // Populated only by nested K selection, indexed by outer fold.
    std::vector<std::size_t> selected_neighbors;
    std::vector<DiagnosticMessage> diagnostics;
};

// Rows must be complete. Use fixed dense class IDs independent of worksheet order.
// Batches, when supplied, are kept intact. All transforms are fitted within a fold.
ClassificationValidation validate_classifiers(
    const std::vector<std::vector<double>>& predictors,
    const std::vector<std::size_t>& classes,
    const std::vector<std::size_t>& batches,
    const DiscriminantConfiguration& options);

}  // namespace datalab::domain::statistics
