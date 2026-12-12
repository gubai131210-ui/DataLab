#include "ui/input_option_catalog.h"

#include "ui/app_ui_tr.h"

#include <QComboBox>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QSet>

namespace {

InputOptionChoice parse_choice(const QJsonObject& object)
{
    InputOptionChoice choice;
    choice.value = object.value(QStringLiteral("value")).toString();
    choice.label_zh = object.value(QStringLiteral("label_zh")).toString();
    choice.label_en = object.value(QStringLiteral("label_en")).toString();
    return choice;
}

InputOptionSet parse_option_set(const QJsonObject& object)
{
    InputOptionSet set;
    set.id = object.value(QStringLiteral("id")).toString();
    const QJsonObject labels = object.value(QStringLiteral("labels")).toObject();
    set.label_zh = labels.value(QStringLiteral("zh")).toString();
    set.label_en = labels.value(QStringLiteral("en")).toString();
    set.default_value = object.value(QStringLiteral("default")).toString();
    const QJsonArray choices = object.value(QStringLiteral("choices")).toArray();
    for (const QJsonValue& value : choices) {
        set.choices.push_back(parse_choice(value.toObject()));
    }
    return set;
}

}  // namespace

// G7_INPUT_PRESET_CATALOG — marker for verify_g7_input_preset_track.py

InputOptionCatalog InputOptionCatalogLoader::load_from_resource(const QString& resource_path)
{
    InputOptionCatalog catalog;
    QFile file(resource_path);
    if (!file.open(QIODevice::ReadOnly)) {
        return catalog;
    }
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    const QJsonObject root = document.object();
    catalog.catalog_version = root.value(QStringLiteral("catalog_version")).toString();
    catalog.last_reviewed = root.value(QStringLiteral("last_reviewed")).toString();
    const QJsonArray option_sets = root.value(QStringLiteral("option_sets")).toArray();
    for (const QJsonValue& value : option_sets) {
        catalog.option_sets.push_back(parse_option_set(value.toObject()));
    }
    return catalog;
}

const InputOptionCatalog& InputOptionCatalogLoader::instance()
{
    static const InputOptionCatalog catalog =
        InputOptionCatalogLoader::load_from_resource();
    return catalog;
}

bool InputOptionCatalogLoader::validate(const InputOptionCatalog& catalog, QString* error_message)
{
    if (catalog.catalog_version.isEmpty()) {
        if (error_message != nullptr) {
            *error_message = QStringLiteral("catalog_version is empty");
        }
        return false;
    }
    if (catalog.option_sets.size() < 25) {
        if (error_message != nullptr) {
            *error_message =
                QStringLiteral("expected at least 25 option_sets, got %1")
                    .arg(catalog.option_sets.size());
        }
        return false;
    }

    QSet<QString> ids;
    for (const InputOptionSet& set : catalog.option_sets) {
        if (set.id.isEmpty()) {
            if (error_message != nullptr) {
                *error_message = QStringLiteral("option_set id is empty");
            }
            return false;
        }
        if (ids.contains(set.id)) {
            if (error_message != nullptr) {
                *error_message =
                    QStringLiteral("duplicate option_set id: %1").arg(set.id);
            }
            return false;
        }
        ids.insert(set.id);
        if (set.label_zh.isEmpty() || set.label_en.isEmpty()) {
            if (error_message != nullptr) {
                *error_message =
                    QStringLiteral("option_set %1 missing bilingual labels").arg(set.id);
            }
            return false;
        }
        if (set.choices.isEmpty()) {
            if (error_message != nullptr) {
                *error_message =
                    QStringLiteral("option_set %1 has no choices").arg(set.id);
            }
            return false;
        }

        QSet<QString> values;
        bool default_found = set.default_value.isEmpty();
        for (const InputOptionChoice& choice : set.choices) {
            if (choice.label_zh.isEmpty() || choice.label_en.isEmpty()) {
                if (error_message != nullptr) {
                    *error_message = QStringLiteral("option_set %1 choice missing labels")
                                         .arg(set.id);
                }
                return false;
            }
            if (values.contains(choice.value)) {
                if (error_message != nullptr) {
                    *error_message =
                        QStringLiteral("option_set %1 duplicate value %2")
                            .arg(set.id, choice.value);
                }
                return false;
            }
            values.insert(choice.value);
            if (choice.value == set.default_value) {
                default_found = true;
            }
        }
        if (!default_found) {
            if (error_message != nullptr) {
                *error_message =
                    QStringLiteral("option_set %1 default %2 not in choices")
                        .arg(set.id, set.default_value);
            }
            return false;
        }
    }
    return true;
}

std::optional<InputOptionSet> InputOptionCatalogLoader::find_set(
    const InputOptionCatalog& catalog, const QString& set_id)
{
    for (const InputOptionSet& set : catalog.option_sets) {
        if (set.id == set_id) {
            return set;
        }
    }
    return std::nullopt;
}

bool InputOptionCatalogLoader::contains(const InputOptionCatalog& catalog, const QString& set_id)
{
    return find_set(catalog, set_id).has_value();
}

bool InputOptionCatalogLoader::is_valid(
    const InputOptionCatalog& catalog, const QString& set_id, const QString& value)
{
    const std::optional<InputOptionSet> set = find_set(catalog, set_id);
    if (!set.has_value()) {
        return false;
    }
    for (const InputOptionChoice& choice : set->choices) {
        if (choice.value == value) {
            return true;
        }
    }
    return false;
}

QString InputOptionCatalogLoader::localized_choice_label(const InputOptionChoice& choice)
{
    if (QLocale().language() == QLocale::English && !choice.label_en.isEmpty()) {
        return choice.label_en;
    }
    return datalab::ui::ui_tr(choice.label_zh);
}

QComboBox* InputOptionCatalogLoader::make_choice_combo(
    const InputOptionCatalog& catalog,
    const QString& set_id,
    const QString& default_value,
    QWidget* parent)
{
    const std::optional<InputOptionSet> set = find_set(catalog, set_id);
    if (!set.has_value()) {
        return nullptr;
    }

    auto* combo = new QComboBox(parent);
    for (const InputOptionChoice& choice : set->choices) {
        combo->addItem(localized_choice_label(choice), choice.value);
    }

    const QString effective_default =
        default_value.isEmpty() ? set->default_value : default_value;
    const int index = combo->findData(effective_default);
    combo->setCurrentIndex(index >= 0 ? index : 0);
    combo->setProperty("defaultIndex", combo->currentIndex());
    return combo;
}
