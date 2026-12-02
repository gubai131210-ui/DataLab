#pragma once

#include <QString>

class Md5Signer final {
public:
    static QString sign(const QString& input);
};
