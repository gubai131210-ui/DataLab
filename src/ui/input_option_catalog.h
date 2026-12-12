#pragma once

#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>

#include <optional>

class QComboBox;
class QWidget;

struct InputOptionChoice {
    QString value;
    QString label_zh;
    QString label_en;
};

struct InputOptionSet {
    QString id;
    QString label_zh;
    QString label_en;
    QVector<InputOptionChoice> choices;
    QString default_value;
};

struct InputOptionCatalog {
    QString catalog_version;
    QString last_reviewed;
    QVector<InputOptionSet> option_sets;
};

class InputOptionCatalogLoader {
public:
    static InputOptionCatalog load_from_resource(
        const QString& resource_path = QStringLiteral(":/ui/input_option_catalog.json"));
    static const InputOptionCatalog& instance();

    static bool validate(const InputOptionCatalog& catalog, QString* error_message = nullptr);
    static std::optional<InputOptionSet> find_set(
        const InputOptionCatalog& catalog, const QString& set_id);
    static bool contains(const InputOptionCatalog& catalog, const QString& set_id);
    static bool is_valid(
        const InputOptionCatalog& catalog, const QString& set_id, const QString& value);
    static QString localized_choice_label(const InputOptionChoice& choice);
    static QComboBox* make_choice_combo(
        const InputOptionCatalog& catalog,
        const QString& set_id,
        const QString& default_value,
        QWidget* parent);
};
