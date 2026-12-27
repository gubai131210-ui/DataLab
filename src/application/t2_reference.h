#pragma once

#include "domain/statistics/historical_t2.h"

namespace datalab::application {

inline constexpr std::size_t reference_byte_limit = 128 * 1024;

struct T2Reference {
    domain::statistics::T2Baseline model;
    std::vector<std::string> columns;
    std::string label;
    std::size_t skipped = 0;
    std::string id;
    std::string error;
};

// No file access here. Loading a project must not follow paths in its settings.
T2Reference decode_t2_reference(const std::string& bytes);
std::string encode_t2_reference(const T2Reference& reference);
std::string reference_validation_error(const T2Reference& reference);

}  // namespace datalab::application
