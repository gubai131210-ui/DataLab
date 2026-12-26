#include "ui/pdf_style_editor.h"

#include "ui/app_ui_tr.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

using datalab::infrastructure::PdfReportPreview;
using datalab::infrastructure::PdfReportStyle;
using datalab::infrastructure::PdfReportWriter;
using datalab::ui::ui_tr;

namespace {

QPushButton* button(const QString& label, const char* name)
{
    auto* control = new QPushButton(label);
    control->setObjectName(QLatin1String(name));
    control->setAutoDefault(false);
    control->setMinimumHeight(29);
    return control;
}

QLabel* heading(const QString& text)
{
    auto* label = new QLabel(text);
    label->setObjectName(QStringLiteral("pdfSectionTitle"));
    auto font = label->font();
    font.setWeight(QFont::DemiBold);
    label->setFont(font);
    return label;
}

QIcon swatch(const QColor& color)
{
    QPixmap mark(32, 32);
    mark.fill(Qt::transparent);
    QPainter pen(&mark);
    pen.setRenderHint(QPainter::Antialiasing);
    pen.setBrush(color);
    pen.setPen(QColor(0, 0, 0, 48));
    pen.drawRoundedRect(QRectF(1, 1, 30, 30), 6, 6);
    pen.end();
    return QIcon(mark);
}

QString style_filter()
{
    return ui_tr("DataLab PDF 样式 (*.dlstyle)");
}

}  // namespace

class PdfPageCanvas final : public QWidget {
public:
    explicit PdfPageCanvas(QWidget* parent) : QWidget(parent)
    {
        setObjectName(QStringLiteral("pdfPageCanvas"));
        setAccessibleName(ui_tr("报告页面预览"));
    }

    void set_page(QImage image)
    {
        page_ = std::move(image);
        update();
    }

    void set_zoom(bool zoom)
    {
        setMinimumSize(zoom ? page_.size() + QSize(32, 32) : QSize(180, 140));
        updateGeometry();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), QColor("#e3eaf0"));
        if (page_.isNull()) return;
        const auto size = page_.size().scaled(this->size() - QSize(32, 32), Qt::KeepAspectRatio);
        QRect sheet(QPoint(), size);
        sheet.moveCenter(rect().center());
        painter.fillRect(sheet.translated(2, 3), QColor("#c3d0db"));
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(sheet, page_);
    }

private:
    QImage page_;
};

PdfStyleEditor::PdfStyleEditor(const datalab::domain::ReportDocument& document, QWidget* parent)
    : QWidget(parent), preview_(PdfReportWriter::preview(document))
{
    setObjectName(QStringLiteral("pdfStyleEditor"));
    setStyleSheet(QStringLiteral(
        "#pdfStyleEditor QLabel#pdfSectionTitle { color: #146b73; font-weight: 600; }"
        "#pdfStyleEditor QPushButton, #pdfStyleEditor QToolButton {"
        " background: palette(base); color: palette(text); border: 1px solid #bccdd6;"
        " border-radius: 5px; padding: 3px 6px; }"
        "#pdfStyleEditor QToolButton { padding: 0; }"
        "#pdfStyleEditor QPushButton:hover, #pdfStyleEditor QToolButton:hover {"
        " background: #e5f4f4; color: #145962; border-color: #5b9aa1; }"
        "#pdfStyleEditor QPushButton:focus, #pdfStyleEditor QToolButton:focus,"
        "#pdfStyleEditor QLineEdit:focus { border: 1px solid #127e86; }"
        "#pdfStyleEditor QPushButton:disabled, #pdfStyleEditor QToolButton:disabled {"
        " background: palette(window); color: #97a7ac; border-color: #d4dde0; }"
        "#pdfStyleEditor QLineEdit { border: 1px solid #bccdd6; border-radius: 4px;"
        " padding: 2px 5px; background: palette(base); color: palette(text); }"));
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(8, 8, 8, 8);
    row->setSpacing(12);
    row->addWidget(make_settings());
    row->addWidget(make_proof(), 1);
    set_report_style({}, nullptr);
}

QWidget* PdfStyleEditor::make_settings()
{
    auto* scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("pdfStylePanel"));
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    auto* panel = new QWidget(scroll);
    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(6, 4, 10, 6);
    layout->setSpacing(8);
    layout->addWidget(heading(ui_tr("企业标识")));
    add_image_row(layout, Role::logo);
    add_image_row(layout, Role::icon);
    placement_ = new QComboBox;
    placement_->setObjectName(QStringLiteral("pdfLogoPosition"));
    placement_->addItems({ui_tr("LOGO 在页眉左侧"), ui_tr("LOGO 在页眉右侧")});
    layout->addWidget(placement_);
    first_page_ = new QCheckBox(ui_tr("仅首页显示两处图片"));
    first_page_->setObjectName(QStringLiteral("pdfFirstPageOnly"));
    layout->addWidget(first_page_);
    connect(placement_, &QComboBox::currentIndexChanged, this, [this](int index) {
        style_.logo_on_right = index == 1;
        refresh_page();
    });
    connect(first_page_, &QCheckBox::toggled, this, [this](bool first) {
        style_.first_page_only = first;
        refresh_page();
    });
    add_text_fields(layout);
    add_palette(layout);
    add_file_actions(layout);
    layout->addStretch();
    scroll->setWidget(panel);
    scroll->setFixedWidth(std::max(300, panel->minimumSizeHint().width() + 28));
    return scroll;
}

void PdfStyleEditor::add_image_row(QVBoxLayout* layout, Role role)
{
    const bool logo = role == Role::logo;
    auto* row = new QHBoxLayout;
    auto* choose = button(logo ? ui_tr("选择页眉 LOGO…") : ui_tr("选择页脚图标…"),
                          logo ? "pdfLogo" : "pdfIcon");
    choose->setToolTip(ui_tr("点击或拖入本地图片，支持 PNG、JPEG、ICO 和静态 SVG"));
    choose->setAcceptDrops(true);
    choose->installEventFilter(this);
    choose->setIconSize(QSize(54, 23));
    auto* remove = new QToolButton;
    remove->setObjectName(logo ? QStringLiteral("pdfClearLogo") : QStringLiteral("pdfClearIcon"));
    remove->setText(QStringLiteral("×"));
    remove->setAccessibleName(logo ? ui_tr("移除页眉 LOGO") : ui_tr("移除页脚图标"));
    remove->setToolTip(remove->accessibleName());
    remove->setFixedSize(29, 29);
    (logo ? logo_ : icon_) = choose;
    (logo ? clear_logo_ : clear_icon_) = remove;
    connect(choose, &QPushButton::clicked, this, [this, role] { choose_image(role); });
    connect(remove, &QToolButton::clicked, this, [this, logo] {
        (logo ? style_.logo : style_.icon) = {};
        update_image_controls();
        refresh_page();
    });
    row->addWidget(choose, 1);
    row->addWidget(remove);
    layout->addLayout(row);
}

void PdfStyleEditor::add_text_fields(QVBoxLayout* layout)
{
    layout->addSpacing(4);
    layout->addWidget(heading(ui_tr("报告文字")));
    auto* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setVerticalSpacing(7);
    const auto field = [&](const char* name, const QString& label, const QString& hint, int max,
                           QString PdfReportStyle::* member) {
        auto* edit = new QLineEdit;
        edit->setObjectName(QLatin1String(name));
        edit->setPlaceholderText(hint);
        edit->setMaxLength(max);
        edit->setClearButtonEnabled(true);
        edit->setMinimumHeight(27);
        form->addRow(label, edit);
        connect(edit, &QLineEdit::textChanged, this, [this, member](const QString& value) {
            style_.*member = value;
            refresh_page();
        });
        return edit;
    };
    organization_ = field("pdfOrganization", ui_tr("单位"), ui_tr("公司或部门名称"),
                          PdfReportStyle::kOrganizationLength, &PdfReportStyle::organization);
    title_ = field("pdfTitle", ui_tr("标题"), ui_tr("使用报告默认标题"),
                   PdfReportStyle::kTitleLength, &PdfReportStyle::title);
    reference_ = field("pdfReference", ui_tr("编号"), ui_tr("如 QA-2026-001"),
                       PdfReportStyle::kReferenceLength, &PdfReportStyle::reference);
    footer_ = field("pdfFooter", ui_tr("页脚"), ui_tr("如 仅供内部评审"),
                    PdfReportStyle::kFooterLength, &PdfReportStyle::footer);
    layout->addLayout(form);
}

void PdfStyleEditor::add_palette(QVBoxLayout* layout)
{
    layout->addSpacing(4);
    layout->addWidget(heading(ui_tr("页眉强调色")));
    auto* row = new QHBoxLayout;
    row->setSpacing(5);
    for (const auto* hex : {"#156588", "#08796f", "#5a50a0", "#b55a20", "#334457"}) {
        auto* item = new QToolButton;
        item->setFixedSize(28, 29);
        const QColor shade(hex);
        item->setIcon(swatch(shade));
        item->setAccessibleName(ui_tr("页眉强调色") + " " + shade.name());
        item->setToolTip(shade.name());
        row->addWidget(item);
        connect(item, &QToolButton::clicked, this, [this, shade] {
            style_.accent = shade;
            refresh_page();
        });
    }
    color_ = button(ui_tr("自定义…"), "pdfCustomColor");
    row->addWidget(color_, 1);
    layout->addLayout(row);
    connect(color_, &QPushButton::clicked, this, [this] {
        const QColor shade = QColorDialog::getColor(style_.accent, this, ui_tr("页眉强调色"));
        if (!shade.isValid()) return;
        style_.accent = shade;
        refresh_page();
    });
}

void PdfStyleEditor::add_file_actions(QVBoxLayout* layout)
{
    layout->addSpacing(6);
    auto* row = new QHBoxLayout;
    auto* load = button(ui_tr("载入样式…"), "pdfLoadStyle");
    auto* save = button(ui_tr("保存样式…"), "pdfSaveStyle");
    auto* reset = button(ui_tr("恢复默认版式"), "pdfResetStyle");
    row->addWidget(load);
    row->addWidget(save);
    layout->addLayout(row);
    layout->addWidget(reset);
    auto* note = new QLabel(ui_tr("样式含图片和填写的文字。分享前请核对编号与保密说明。"));
    note->setWordWrap(true);
    layout->addWidget(note);
    connect(load, &QPushButton::clicked, this, &PdfStyleEditor::choose_style);
    connect(save, &QPushButton::clicked, this, &PdfStyleEditor::save_style);
    connect(reset, &QPushButton::clicked, this, [this] { set_report_style({}, nullptr); });
}

QWidget* PdfStyleEditor::make_proof()
{
    auto* panel = new QWidget(this);
    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* nav = new QHBoxLayout;
    nav->addWidget(heading(ui_tr("A4 横向")));
    nav->addStretch();
    const auto arrow = [&](Qt::ArrowType direction, const QString& label, const char* name) {
        auto* control = new QToolButton;
        control->setArrowType(direction);
        control->setToolTip(label);
        control->setAccessibleName(label);
        control->setObjectName(QLatin1String(name));
        control->setFixedSize(30, 29);
        nav->addWidget(control);
        return control;
    };
    previous_ = arrow(Qt::LeftArrow, ui_tr("上一页"), "pdfPreviousPage");
    page_label_ = new QLabel;
    page_label_->setObjectName(QStringLiteral("pdfPageNumber"));
    page_label_->setAlignment(Qt::AlignCenter);
    page_label_->setMinimumWidth(60);
    nav->addWidget(page_label_);
    next_ = arrow(Qt::RightArrow, ui_tr("下一页"), "pdfNextPage");
    nav->addStretch();
    auto* zoom = button(ui_tr("放大查看"), "pdfZoom");
    zoom->setCheckable(true);
    nav->addWidget(zoom);
    layout->addLayout(nav);
    auto* page_area = new QScrollArea;
    page_area->setFrameShape(QFrame::NoFrame);
    page_area->setWidgetResizable(true);
    canvas_ = new PdfPageCanvas(page_area);
    page_area->setWidget(canvas_);
    layout->addWidget(page_area, 1);
    add_preview_note(layout);
    connect(previous_, &QToolButton::clicked, this, [this] { --page_; refresh_page(); });
    connect(next_, &QToolButton::clicked, this, [this] { ++page_; refresh_page(); });
    connect(zoom, &QPushButton::toggled, this, [this, zoom](bool on) {
        canvas_->set_zoom(on);
        zoom->setText(on ? ui_tr("适应窗口") : ui_tr("放大查看"));
    });
    return panel;
}

void PdfStyleEditor::add_preview_note(QVBoxLayout* layout)
{
    if (can_export() && !preview_.more) return;
    auto* message = new QLabel;
    message->setTextFormat(Qt::PlainText);
    message->setWordWrap(true);
    message->setObjectName(QStringLiteral("pdfPreviewNote"));
    message->setText(can_export()
        ? ui_tr("仅预览前 %1 页，导出包含全部页面。").arg(PdfReportPreview::kPageLimit)
        : preview_.error);
    layout->addWidget(message);
}

void PdfStyleEditor::choose_image(Role role)
{
    const auto path = QFileDialog::getOpenFileName(
        this, role == Role::logo ? ui_tr("选择页眉 LOGO…") : ui_tr("选择页脚图标…"),
        {}, ui_tr("标识图片 (*.png *.jpg *.jpeg *.ico *.svg)"));
    if (!path.isEmpty()) apply_image(role, path);
}

bool PdfStyleEditor::eventFilter(QObject* object, QEvent* event)
{
    if ((object != logo_ && object != icon_)
        || (event->type() != QEvent::DragEnter && event->type() != QEvent::Drop)) {
        return QWidget::eventFilter(object, event);
    }
    auto* drop = static_cast<QDropEvent*>(event);
    const auto files = drop->mimeData()->urls();
    if (files.size() != 1 || !files.front().isLocalFile()
        || !drop->possibleActions().testFlag(Qt::CopyAction)) {
        drop->ignore();
        return true;
    }
    drop->setDropAction(Qt::CopyAction);
    drop->accept();
    if (event->type() == QEvent::Drop) {
        apply_image(object == logo_ ? Role::logo : Role::icon, files.front().toLocalFile());
    }
    return true;
}

void PdfStyleEditor::apply_image(Role role, const QString& path)
{
    QString error;
    auto& image = role == Role::logo ? style_.logo : style_.icon;
    if (!load_pdf_image(path, role, image, &error)) {
        QMessageBox::warning(this, ui_tr("无法使用图片"), error);
        return;
    }
    update_image_controls();
    refresh_page();
}

void PdfStyleEditor::choose_style()
{
    const auto path = QFileDialog::getOpenFileName(this, ui_tr("载入样式…"), {}, style_filter());
    if (path.isEmpty()) return;
    PdfReportStyle loaded;
    QString error;
    if (!load_pdf_style(path, loaded, &error) || !set_report_style(loaded, &error)) {
        QMessageBox::warning(this, ui_tr("无法载入样式"), error);
    }
}

void PdfStyleEditor::save_style()
{
    QFileDialog dialog(this, ui_tr("保存样式…"), {}, style_filter());
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix(QStringLiteral("dlstyle"));
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty()) return;
    QString error;
    if (!save_pdf_style(dialog.selectedFiles().front(), style_, &error)) {
        QMessageBox::warning(this, ui_tr("无法保存样式"), error);
    }
}

bool PdfStyleEditor::set_report_style(const PdfReportStyle& style, QString* error)
{
    if (!validate_pdf_style(style, error)) return false;
    updating_ = true;
    style_ = style;
    organization_->setText(style_.organization);
    title_->setText(style_.title);
    reference_->setText(style_.reference);
    footer_->setText(style_.footer);
    for (auto* edit : {organization_, title_, reference_, footer_}) {
        edit->setCursorPosition(0);
    }
    placement_->setCurrentIndex(style_.logo_on_right ? 1 : 0);
    first_page_->setChecked(style_.first_page_only);
    update_image_controls();
    updating_ = false;
    refresh_page();
    return true;
}

void PdfStyleEditor::update_image_controls()
{
    const auto update_image = [](const QImage& image, QPushButton* choose, QToolButton* remove) {
        remove->setEnabled(!image.isNull());
        choose->setIcon(image.isNull() ? QIcon() : QIcon(QPixmap::fromImage(
            image.scaled(QSize(108, 46), Qt::KeepAspectRatio, Qt::SmoothTransformation))));
    };
    update_image(style_.logo, logo_, clear_logo_);
    update_image(style_.icon, icon_, clear_icon_);
    placement_->setEnabled(!style_.logo.isNull());
    first_page_->setEnabled(!style_.logo.isNull() || !style_.icon.isNull());
}

void PdfStyleEditor::refresh_page()
{
    if (updating_) return;
    const auto count = preview_.bodies.size();
    previous_->setEnabled(page_ > 0);
    next_->setEnabled(page_ + 1 < count);
    page_label_->setText(QStringLiteral("%1 / %2%3")
        .arg(count ? page_ + 1 : 0).arg(count).arg(preview_.more ? "+" : ""));
    color_->setIcon(swatch(style_.accent));
    color_->setToolTip(style_.accent.name());
    canvas_->set_page(preview_.page_image(page_, style_));
}
