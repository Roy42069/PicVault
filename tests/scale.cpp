#include "ui/MainWindow.h"
#include "gallery/Gallery.h"
#include <QtTest>
#include <qt_windows.h>
#include <psapi.h>

class Scale : public QObject {
    Q_OBJECT
private slots:
    void run() {
        auto key=Vault::create("test only");
        QImage image(96,64,QImage::Format_RGB32);
        image.fill(Qt::darkCyan);
        QBuffer buf;
        buf.open(QIODevice::WriteOnly);
        QVERIFY(image.save(&buf,"PNG"));
        MEMORYSTATUSEX mem{};
        mem.dwLength=sizeof(mem);
        GlobalMemoryStatusEx(&mem);
        qInfo()<<"RAM MiB"<<(mem.ullTotalPhys>>20)<<"PNG bytes"<<buf.size();
        // 固定圖片總數，比較集中在單一目錄與分散存放時的載入成本。
        for(int groups:{1,100}) {
            QTemporaryDir dir(QDir::currentPath()+"/scale-XXXXXX");
            QVERIFY(dir.isValid());
            auto root=dir.path();
            Store::initialize(root,key);
            QMap<QString,QByteArray> hashes;
            QStringList dirs{root};
            for(int j=1;j<groups;j++) {
                auto sub=root+QString("/set/%1").arg(j);
                QVERIFY(QDir().mkpath(sub));
                dirs<<sub;
            }
            for(int i=0;i<18279;i++) {
                QString path=dirs[i%groups]+QString("/%1.png.pice").arg(i);
                QFile out(path);
                QVERIFY(out.open(QIODevice::WriteOnly|QIODevice::NewOnly));
                auto bytes=key->encode(buf.data());
                QCOMPARE(out.write(bytes),bytes.size());
                hashes[path]=QCryptographicHash::hash(bytes,QCryptographicHash::Sha256);
            }
            for(int pass=1;pass<=2;pass++) {
                MainWindow w;
                w.show();
                auto view=static_cast<Gallery*>(w.findChild<QListView*>("gallery"));
                QVERIFY(view);
                IO_COUNTERS before{},after{};
                GetProcessIoCounters(GetCurrentProcess(),&before);
                QElapsedTimer t;
                t.start();
                w.openFolder(root,key);
                // 以前 16 張縮圖可用的時間衡量首次顯示延遲。
                auto ready=[view]{
                    for(int i=0;i<16;++i) if(!view->thumbnail(i)) return false;
                    return true;
                };
                QTRY_VERIFY_WITH_TIMEOUT(ready(),30000);
                auto ms=t.restart();
                GetProcessIoCounters(GetCurrentProcess(),&after);
                auto big=Store::load(hashes.firstKey(),key,false);
                QVERIFY(!big.isNull());
                PROCESS_MEMORY_COUNTERS_EX p{};
                GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&p),sizeof(p));
                qInfo()<<groups<<pass<<"first16 ms"<<ms<<"read bytes"<<after.ReadTransferCount-before.ReadTransferCount
                    <<"full us"<<t.nsecsElapsed()/1000<<"peak WS MiB"<<(p.PeakWorkingSetSize>>20)
                    <<"private MiB"<<(p.PrivateUsage>>20);
            }
            for(int i=0;i<5;i++) QVERIFY(image.save(dirs[i%groups]+QString("/new%1.png").arg(i)));
            auto plan=Store::scan(root,true,key);
            QCOMPARE(plan.items.size(),5);
            const std::atomic_bool cancel=false;
            QCOMPARE(Store::protectBatch(root,plan.items,key,cancel).done,5);
            QCOMPARE(Store::scan(root,true,key).items.size(),0);
            // 逐檔比對原先的雜湊值，確認增量加密沒有改寫既有密文。
            for(auto it=hashes.begin();it!=hashes.end();++it) {
                QFile f(it.key());
                QVERIFY(f.open(QIODevice::ReadOnly));
                QCOMPARE(QCryptographicHash::hash(f.readAll(),QCryptographicHash::Sha256),it.value());
            }
            qInfo()<<"verified"<<hashes.size();
        }
    }
};
QTEST_MAIN(Scale)
#include "scale.moc"
