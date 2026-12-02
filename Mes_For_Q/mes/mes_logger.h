#pragma once

#include <QString>

class MesLogger final {
public:
    explicit MesLogger(QString directory);
    void trace(const QString& message) const;
    void error(const QString& location, const QString& message) const;

private:
    void write(const QString& folder_format, const QString& file_suffix,
               const QString& message) const;
    QString directory_;
};
