#pragma once

#include "ui/analysis_commands.h"
#include "ui/analysis_dialog_snapshot.h"

#include <QDialog>
#include <QStringList>

#include <functional>
#include <optional>
#include <vector>

class QDialogButtonBox;
class QListWidget;
class QLineEdit;
class QFormLayout;
class QLabel;
class QPushButton;
class QWidget;
class QToolButton;

class AnalysisSetupDialog final : public QDialog {
    Q_OBJECT

public:
    AnalysisSetupDialog(
        const QString& title,
        const QStringList& column_labels,
        QWidget* parent = nullptr,
        const QString& icon_resource = QStringLiteral(":/icons/Q_MES.ico"),
        const std::vector<datalab::domain::ColumnType>& column_types = {});

    void add_role(const QString& id, const QString& label, bool multi, bool optional);
    void add_role(const analysis_commands::RoleSpec& spec);
    QWidget* add_input(const analysis_commands::InputSpec& spec);
    void add_action_row(QWidget* actions);
    void set_input_visible(const QString& id, bool visible);
    QWidget* add_line_edit(const QString& id, const QString& label, const QString& placeholder = {});
    QList<int> role_indices(const QString& id) const;
    int first_role_index(const QString& id) const;
    QString line_text(const QString& id) const;
    std::optional<double> line_number(const QString& id) const;
    std::optional<int> line_int(const QString& id) const;
    void set_accept_validator(std::function<bool(QString*, QString*)> validator);
    void set_field_error(const QString& id, const QString& message);
    void clear_errors();
    void reset_defaults();
    // 指定这个对话框对应的帮助条目（分析命令 id）：按钮栏出现“帮助”按钮，F1 也能打开。
    void set_help_entry(const QString& entry_id);
    // 以下三项供“数据”“计算”菜单的整理命令复用本对话框：它们不是分析，文字要相应改掉。
    void set_run_button_text(const QString& text);
    void set_settings_title(const QString& text);
    // 在设置区顶部显示一段用法说明；空串则隐藏。
    void set_description(const QString& text);
    // 对话框没有角色框时，双击左侧的列（或点“插入 >”）把 text_for_column(列号)
    // 插入到 input_id 这个输入框的光标处，用于写表达式。
    void set_column_insert_target(
        const QString& input_id, std::function<QString(int)> text_for_column);

    // 记住 / 恢复一次输入，用于“下次打开同一分析时沿用上次的设置”。
    AnalysisDialogSnapshot snapshot() const;
    void restore(const AnalysisDialogSnapshot& snapshot);
    // 把工作表里选中的列预填到第一个角色框；该角色只收一列时只填第一列。
    void preselect_columns(const QList<int>& columns);
    // 不显示对话框，直接按当前内容走一遍“运行分析”的校验。
    // 通过时返回 true（外部校验器已被调用过一次）；不通过时错误写在 error_text() 里。
    bool try_accept();
    QString error_text() const;

private:
    void add_column_to_role(QListWidget* target, int column);
    void set_input_text(const QString& id, const QString& text);
    void enable_column_panel();
    void showEvent(QShowEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void update_role_status();
    void select_into_role();
    void insert_selected_column();
    void remove_from_role();
    void set_active_role(QListWidget* list);
    QListWidget* role_list(const QString& id) const;
    void validate_and_accept();
    void open_help();

    QStringList column_labels_;
    std::vector<datalab::domain::ColumnType> column_types_;
    QWidget* column_panel_ = nullptr;
    QLineEdit* column_search_ = nullptr;
    QLabel* role_status_ = nullptr;
    QListWidget* available_ = nullptr;
    QFormLayout* roles_layout_ = nullptr;
    QFormLayout* advanced_layout_ = nullptr;
    QWidget* advanced_panel_ = nullptr;
    QToolButton* advanced_toggle_ = nullptr;
    QListWidget* active_role_ = nullptr;
    QLabel* error_banner_ = nullptr;
    QDialogButtonBox* button_box_ = nullptr;
    QLabel* settings_title_ = nullptr;
    QLabel* description_ = nullptr;
    QLabel* usage_hint_ = nullptr;
    QPushButton* select_button_ = nullptr;
    QPushButton* remove_button_ = nullptr;
    QString insert_target_id_;
    std::function<QString(int)> insert_text_for_column_;
    QString help_entry_id_;
    QStringList role_ids_;
    QStringList input_ids_;
    std::function<bool(QString*, QString*)> accept_validator_;
};
