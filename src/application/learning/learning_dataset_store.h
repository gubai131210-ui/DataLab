#pragma once

#include "application/learning/learning_types.h"
#include "domain/quality_types.h"

#include <QString>

#include <memory>
#include <optional>
#include <vector>

class QSqlDatabase;

namespace datalab::application::learning {

class LearningDatabaseSession final {
public:
    enum class Storage { PreferEmbedded, TemporaryCopy };

    explicit LearningDatabaseSession(QString* error_message = nullptr,
                                     Storage storage = Storage::PreferEmbedded);
    ~LearningDatabaseSession();
    LearningDatabaseSession(const LearningDatabaseSession&) = delete;
    LearningDatabaseSession& operator=(const LearningDatabaseSession&) = delete;

    [[nodiscard]] bool is_open() const;
    [[nodiscard]] QString path() const;
    QSqlDatabase& database();

private:
    struct State;
    std::unique_ptr<State> state_;
};

class LearningDatasetStore {
public:
    static constexpr const char* kResourcePath = ":/help/learning_center.sqlite";
    static constexpr const char* kExpectedCatalogVersion = "learning-center-v2";

    static QString catalog_version(QString* error_message = nullptr);
    static std::vector<LearningDatasetSummary> list_datasets(QString* error_message = nullptr);
    static std::optional<domain::DataTable> load_dataset(
        const QString& dataset_id, QString* error_message = nullptr);
};

}  // namespace datalab::application::learning
