#pragma once
#include <QImage>
#include <QIODevice>
#include <memory>

class Vault {
public:
    using Ptr = std::shared_ptr<const Vault>;
    static constexpr int Limit = 100 * 1024 * 1024;
    static Ptr create(QByteArray password);
    static Ptr unlock(QIODevice &file, QByteArray password);
    QByteArray encode(const QByteArray &original) const;
    QByteArray read(QIODevice &file, bool thumbnail) const;
    QByteArray header() const { return identity; }
    ~Vault();
private:
    Vault() = default;
    QByteArray identity, master;
};

QImage decode(const QByteArray &data, bool small = false);
inline void require(bool ok, const QString &message) {
    if (!ok) throw message;
}
