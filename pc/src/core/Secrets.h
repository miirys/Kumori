#pragma once

#include <QByteArray>
#include <QCoroTask>

namespace kumori::secrets {

// The sign-in, in the desktop's own keyring (Secret Service, KWallet, Windows Credential Manager).
// A desktop without one gets a file only this user can read.
QCoro::Task<QByteArray> load();
QCoro::Task<void> save(QByteArray value); // empty forgets it

} // namespace kumori::secrets
