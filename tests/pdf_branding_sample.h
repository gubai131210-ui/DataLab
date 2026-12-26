#pragma once

#include "application/analysis_service.h"
#include "application/interpretation_service.h"
#include "application/report_assembly_service.h"
#include "application/report_localization.h"

#include <utility>

namespace datalab::test {

// Frozen synthetic measurements and timestamp for comparing PDF layout changes.
struct CapabilitySample {
    domain::DataTable table;
    domain::OutputPage result;
};

inline CapabilitySample capability_data()
{
    domain::DataTable table;
    table.name = "Shaft-07";
    table.source_path = "Shaft-07.csv";
    table.columns = {"Diameter (mm)"};
    unsigned seed = 137;
    for (int i = 0; i < 100; ++i) {
        int offset = -30;
        for (int j = 0; j < 6; ++j) {
            seed = 1664525u * seed + 1013904223u;
            offset += static_cast<int>((seed >> 16) % 11);
        }
        table.rows.push_back({std::to_string(20.0 + offset * 0.001)});
    }
    domain::AnalysisConfiguration config;
    config.variable_columns = {0};
    config.control.subgroup_size = 1;
    config.specifications.lower = 19.965;
    config.specifications.upper = 20.035;
    auto capability = application::AnalysisService::capability(table, config);
    application::InterpretationService::enrich(capability);
    return {std::move(table), std::move(capability)};
}

inline domain::ReportDocument pdf_sample(domain::ReportTemplateKind kind, const char* language)
{
    static const auto data = capability_data();
    application::ReportAssemblyOptions options;
    options.generated_at_utc = "2026-12-26T08:30:00Z";
    options.software_version = "DataLab";
    auto profile = domain::make_report_profile(kind);
    profile.locale.language_tag = language;
    auto document = application::build_report_document(data.table, {data.result}, profile, options);
    return application::localize_report_document(document).document;
}

}  // namespace datalab::test
