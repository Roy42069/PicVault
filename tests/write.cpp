#include "vault/VerifiedWrite.h"
#include <QtTest>

// 用可控制的模擬檔案重現寫入、同步、資料損壞及刪除權限等錯誤。
struct TestFile {
    QByteArray contents;
    QString fault;
    bool removed=false;
    void write(const QByteArray &data) {
        contents=data;
        if(fault=="disk-full") {
            contents.resize(8);
            throw QString("disk full");
        }
        if(fault=="interrupt") throw QString("flush interrupted");
        if(fault=="corrupt") contents.back()^=1;
    }
    QByteArray read() const { return contents; }
    void removeVerifiedSource() {
        if(fault=="denied") throw QString("permission denied");
        removed=true;
    }
};

class WriteTest : public QObject {
    Q_OBJECT
private slots:
    void preserveSource() {
        auto key=Vault::create("synthetic");
        QImage img(128,128,QImage::Format_RGB32);
        img.fill(Qt::blue);
        QBuffer b;
        b.open(QIODevice::WriteOnly);
        QVERIFY(img.save(&b,"PNG"));
        const auto packet=key->encode(b.data());
        // 每種故障都走正式的驗證流程，確認即使部分密文已寫出也不會刪除原圖。
        for(auto fault:{"disk-full","interrupt","corrupt","changed","denied"}) {
            auto encrypted=packet;
            TestFile dest{{},fault};
            TestFile source{b.data(),fault};
            if(source.fault=="changed") source.contents.append('x');
            QVERIFY_THROWS_EXCEPTION(QString,
                (Store::writeSynced(dest,encrypted), Store::verifyAndRemove(source,dest,key,b.data())));
            QVERIFY(!source.removed);
            QVERIFY(source.contents.startsWith(b.data()));
        }
    }
};
QTEST_GUILESS_MAIN(WriteTest)
#include "write.moc"
