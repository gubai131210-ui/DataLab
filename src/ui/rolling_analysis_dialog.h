#pragma once

#include <QDialog>

#include <cstddef>
#include <string>
#include <vector>

class QComboBox;
class QDialogButtonBox;
class QDoubleSpinBox;
class QLabel;
class QSpinBox;
class QUndoStack;
class WorksheetModel;

namespace datalab::ui {

class RollingAnalysisDialog final : public QDialog {
public:
    RollingAnalysisDialog(WorksheetModel& model, QUndoStack& undo,
                          std::vector<std::size_t> excluded, int initial_column,
                          QWidget* parent = nullptr);
    QString summary() const { return summary_; }

private:
    void build_form(int initial_column);
    void run();
    void set_running(bool busy);
    void invalidate_input();
    void save_column(std::vector<std::string> values, std::size_t missing);

    WorksheetModel& model_;
    QUndoStack& undo_;
    std::vector<std::size_t> excluded_;
    QComboBox* column_ = nullptr;
    QComboBox* output_ = nullptr;
    QSpinBox* radius_ = nullptr;
    QDoubleSpinBox* threshold_ = nullptr;
    QLabel* message_ = nullptr;
    QDialogButtonBox* buttons_ = nullptr;
    QString summary_;
    bool valid_ = true;
    bool writing_ = false;
};

}  // namespace datalab::ui
