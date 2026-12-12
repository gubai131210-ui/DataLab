#include "infrastructure/license/machine_identity.h"

#include <QHostInfo>
#include <QNetworkInterface>

namespace datalab::infrastructure::license {

datalab::domain::license::MachineIdentityInput collect_machine_identity()
{
    datalab::domain::license::MachineIdentityInput identity;
    identity.host_name = QHostInfo::localHostName().toStdString();

    for (const QNetworkInterface& iface : QNetworkInterface::allInterfaces()) {
        const QNetworkInterface::InterfaceFlags flags = iface.flags();
        if ((flags & QNetworkInterface::IsUp) == 0
            || (flags & QNetworkInterface::IsRunning) == 0
            || (flags & QNetworkInterface::IsLoopBack) != 0) {
            continue;
        }
        const QString mac = iface.hardwareAddress();
        if (mac.isEmpty() || mac == QStringLiteral("00:00:00:00:00:00")) {
            continue;
        }
        identity.mac_address = mac.toStdString();
        break;
    }

    if (identity.mac_address.empty()) {
        identity.mac_address = "UNKNOWN-MAC";
    }
    if (identity.host_name.empty()) {
        identity.host_name = "unknown-host";
    }
    return identity;
}

}  // namespace datalab::infrastructure::license
