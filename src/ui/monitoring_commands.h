#pragma once

#include "ui/analysis_commands.h"

class AnalysisSetupDialog;

namespace analysis_commands {

AnalysisCommand historical_t2_command();
AnalysisCommand mean_shift_command();

void setup_monitoring(AnalysisSetupDialog& dialog, const QString& id,
                      const datalab::domain::DataTable& table,
                      const datalab::domain::AnalysisConfiguration& defaults);
void collect_monitoring(const AnalysisSetupDialog& dialog,
                        const datalab::domain::DataTable& table,
                        datalab::application::AnalysisIntent& intent);
QString load_baseline(AnalysisSetupDialog& dialog, const datalab::domain::DataTable& table,
                      const QString& path);
QString save_baseline(const QString& path, const std::string& model_json);

}  // namespace analysis_commands
