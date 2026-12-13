#pragma once
#include "Codec.h"
#include <QFileInfo>
#include <atomic>

namespace Store {
struct Plan {
    QList<QFileInfo> items;
    QStringList issues;
    bool unknown = false;
};
QString marker(const QString &root);
bool regular(const QString &path, bool directory);
bool picture(const QString &path);
struct Listing { QStringList dirs, encrypted, plain; };
Listing list(const QString &dir);
Plan scan(const QString &root, bool recursive, Vault::Ptr key,
          const std::atomic_bool *cancel = nullptr);
void initialize(const QString &root, Vault::Ptr key);
void protect(const QString &root, const QFileInfo &item, Vault::Ptr key);
Vault::Ptr unlock(const QString &file, QByteArray password);
QImage load(const QString &path, Vault::Ptr key, bool small);
}
