#include "vault/Store.h"
#include <QtTest>
class Incremental : public QObject {
    Q_OBJECT
private slots:
    // 比較本層與遞迴掃描，確認重掃不會重複加密，也不會跨入子保險箱。
    void batch() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        auto root = tmp.path();
        QDir d(root);
        QVERIFY(d.mkpath("子/B"));
        auto key = Vault::create("test");
        auto other = Vault::create("test");
        Store::initialize(root+"/子/B",other);
        QImage img(32,24,QImage::Format_RGB32);
        img.fill(Qt::red);
        QVERIFY(img.save(d.filePath("子/B/ignore.png")));
        QVERIFY(img.save(d.filePath("子/one.png")));
        auto plan = Store::scan(root,true,{});
        QCOMPARE(plan.items.size(),1);
        Store::initialize(root,key);
        Store::protect(root,plan.items.first(),key);
        QVERIFY(!d.exists("子/one.png"));
        QFile copy(d.filePath("子/one.png.pice"));
        QVERIFY(copy.open(QIODevice::ReadOnly));
        auto reopened = Vault::unlock(copy,"test");
        QCOMPARE(QImage::fromData(reopened->read(copy,false)).size(),img.size());
        for (int i=0;i<5;i++)
            QVERIFY(img.save(d.filePath(QString("子/%1.png").arg(i))));
        QCOMPARE(Store::scan(root,false,key).items.size(),0);
        plan = Store::scan(root,true,key);
        QCOMPARE(plan.items.size(),5);
        for (auto &item:plan.items) Store::protect(root,item,key);
        QCOMPARE(Store::scan(root,true,key).items.size(),0);
        QVERIFY(d.exists("子/B/ignore.png"));
    }
    // 模擬掃描後才出現的同名輸出及來源變更，兩種情況都要保留原圖。
    void failures() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        auto root = tmp.path();
        auto key = Vault::create("test");
        Store::initialize(root,key);
        auto name = tmp.filePath("a.png");
        QImage img(24,24,QImage::Format_RGB32);
        img.fill(Qt::green);
        QVERIFY(img.save(name));
        auto item = Store::scan(root,false,key).items.first();
        QFile collision(name+".pice");
        QVERIFY(collision.open(QIODevice::NewOnly|QIODevice::WriteOnly));
        collision.write("existing");
        collision.close();
        QVERIFY_THROWS_EXCEPTION(QString, Store::protect(root,item,key));
        QVERIFY(QFile::exists(name));
        QCOMPARE(collision.size(),8);
        QVERIFY(collision.remove());
        QFile changed(name);
        QVERIFY(changed.open(QIODevice::Append));
        changed.write("new");
        changed.close();
        QVERIFY_THROWS_EXCEPTION(QString, Store::protect(root,item,key));
        QVERIFY(QFile::exists(name));
        QVERIFY(!collision.exists());
    }
};
QTEST_GUILESS_MAIN(Incremental)
#include "incremental.moc"
