#include "md5_signer.h"

#include <QCryptographicHash>

QString Md5Signer::sign(const QString& input) {
    if (input.isEmpty()) {
        return {};
    }
    const QByteArray digest = QCryptographicHash::hash(
        input.toUtf8(), QCryptographicHash::Md5);
    return QString::fromLatin1(digest.toHex().toUpper());
}
