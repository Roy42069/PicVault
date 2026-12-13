#include "vault/Codec.h"
#include <QtTest>

class RoundTrip : public QObject {
    Q_OBJECT
private slots:
    // 從圖片檔頭重新解鎖，確認原始位元組與等比例縮圖都能取回。
    void reopen() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto name = dir.filePath("原圖.png");
        QImage image(512, 128, QImage::Format_RGB32);
        image.fill(Qt::cyan);
        QVERIFY(image.save(name));
        QFile source(name);
        QVERIFY(source.open(QIODevice::ReadOnly));
        const auto original = source.readAll();
        auto key = Vault::create("example");
        auto encrypted = key->encode(original);
        QVERIFY(!encrypted.contains(original));
        key.reset();
        QBuffer file(&encrypted);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY_THROWS_EXCEPTION(QString,Vault::unlock(file,"wrong"));
        auto reopened = Vault::unlock(file,"example");
        QCOMPARE(reopened->read(file,false), original);
        QCOMPARE(QImage::fromData(reopened->read(file,true)).size(), QSize(256,64));
        const auto thumbEnd=file.pos();
        // 讀完縮圖後的位置應落在原圖區段起點，原圖另含 28 位元組的驗證開銷。
        QCOMPARE(thumbEnd,encrypted.size()-original.size()-28);
        auto badThumb=encrypted;
        badThumb[thumbEnd-1]^=1;
        QBuffer damaged(&badThumb);
        damaged.open(QIODevice::ReadOnly);
        // 兩段各自驗證，縮圖受損時仍應能取回完整原圖。
        QVERIFY_THROWS_EXCEPTION(QString,reopened->read(damaged,true));
        QCOMPARE(reopened->read(damaged,false),original);
        QVERIFY(source.exists());
        auto second = reopened->encode(original);
        auto changed = encrypted;
        for (int offset : {0, 45, 110, int(encrypted.size()-1)}) {
            changed = encrypted;
            changed[offset] ^= 1;
            QBuffer broken(&changed);
            broken.open(QIODevice::ReadOnly);
            QVERIFY_THROWS_EXCEPTION(QString,reopened->read(broken,false));
        }
        changed = encrypted.chopped(1);
        QBuffer truncated(&changed);
        truncated.open(QIODevice::ReadOnly);
        QVERIFY_THROWS_EXCEPTION(QString,reopened->read(truncated,false));
        changed = encrypted.chopped(original.size()+28) + second.right(original.size()+28);
        QVERIFY_THROWS_EXCEPTION(QString,reopened->read(truncated,false));
    }
};
QTEST_GUILESS_MAIN(RoundTrip)
#include "roundtrip.moc"
