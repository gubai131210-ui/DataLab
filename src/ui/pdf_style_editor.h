#pragma once

#include "infrastructure/pdf_report_writer.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QToolButton;
class QVBoxLayout;
class PdfPageCanvas;

class PdfStyleEditor final : public QWidget {
    Q_OBJECT

public:
    explicit PdfStyleEditor(const datalab::domain::ReportDocument& document, QWidget* parent = nullptr);

    const datalab::infrastructure::PdfReportStyle& report_style() const { return style_; }
    bool can_export() const { return preview_.error.isEmpty(); }
    bool set_report_style(const datalab::infrastructure::PdfReportStyle& style, QString* error);

protected:
    bool eventFilter(QObject* object, QEvent* event) override;

private:
    using Role = datalab::infrastructure::PdfImageRole;

    QWidget* make_settings();
    QWidget* make_proof();
    void add_preview_note(QVBoxLayout* layout);
    void add_image_row(QVBoxLayout* layout, Role role);
    void add_text_fields(QVBoxLayout* layout);
    void add_palette(QVBoxLayout* layout);
    void add_file_actions(QVBoxLayout* layout);
    void choose_image(Role role);
    void apply_image(Role role, const QString& path);
    void choose_style();
    void save_style();
    void update_image_controls();
    void refresh_page();

    datalab::infrastructure::PdfReportPreview preview_;
    datalab::infrastructure::PdfReportStyle style_;
    bool updating_ = false;
    int page_ = 0;
    QLineEdit* organization_ = nullptr;
    QLineEdit* title_ = nullptr;
    QLineEdit* reference_ = nullptr;
    QLineEdit* footer_ = nullptr;
    QComboBox* placement_ = nullptr;
    QCheckBox* first_page_ = nullptr;
    QPushButton* logo_ = nullptr;
    QPushButton* icon_ = nullptr;
    QToolButton* clear_logo_ = nullptr;
    QToolButton* clear_icon_ = nullptr;
    QPushButton* color_ = nullptr;
    PdfPageCanvas* canvas_ = nullptr;
    QLabel* page_label_ = nullptr;
    QToolButton* previous_ = nullptr;
    QToolButton* next_ = nullptr;
};
