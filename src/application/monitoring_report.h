#pragma once

#include "domain/report_types.h"

#include <optional>

namespace datalab::application {

std::string monitoring_message(const std::string& code, bool english = false);
bool describe_monitoring(domain::OutputPage& page);
bool localize_monitoring(domain::ReportPageView& view);
std::optional<domain::StatisticTable> monitoring_preview(const domain::OutputPage& page,
                                                       const domain::StatisticTable& table,
                                                       std::size_t limit);

}  // namespace datalab::application
