#pragma once

#include <cstddef>

namespace datalab::domain::statistics {

// Results retain every replicate for diagnostics/plots, so this is also a
// hard memory boundary rather than merely a performance recommendation.
inline constexpr std::size_t kMaxBootstrapReplicates = 1'000'000;
inline constexpr std::size_t kMaxMonteCarloPermutations = 1'000'000;
inline constexpr std::size_t kMaxExactPermutationStates = 2'000'000;

}  // namespace datalab::domain::statistics
