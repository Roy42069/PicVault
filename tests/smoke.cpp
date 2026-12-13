#include "ui/MainWindow.h"
#include <QImageReader>
#include <QPushButton>
#include <QListView>
#include <QTreeView>
#include <QGraphicsView>
#include <QMessageBox>
#include "gallery/Gallery.h"
#include "vault/Store.h"
#include <QtTest>

class Smoke : public QObject {
    Q_OBJECT
private slots:
    void galleryAndLock() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto key = Vault::create("test");
        Store::initialize(dir.path(),key);
        QImage photo(80,40,QImage::Format_RGB32);
        photo.fill(Qt::red);
        QVERIFY(photo.save(dir.filePath("test.png")));
        Store::protect(dir.path(),Store::scan(dir.path(),false,key).items.first(),key);
        MainWindow w;
        w.show();
        w.openFolder(dir.path(),key);
        auto *grid = w.findChild<QListView*>("gallery");
        QVERIFY(grid);
        QTRY_COMPARE(grid->model()->rowCount(),1);
        auto *lock = w.findChild<QPushButton*>("lock");
        QVERIFY(lock && lock->isEnabled());
        auto *gallery=static_cast<Gallery*>(grid);
        QTRY_VERIFY(gallery->thumbnail(0));
        bool displayed=false;
        QTimer probe;
        connect(&probe,&QTimer::timeout,&w,[&]{
            auto *dialog=w.findChild<QDialog*>();
            if (!dialog) return;
            auto *view=dialog->findChild<QGraphicsView*>();
            if(view && !view->scene()->items().isEmpty()) {
                displayed=true;
                probe.stop();
                lock->click();
            }
        });
        probe.start(10);
        QTimer::singleShot(3000,&w,[&]{if(auto dlg=w.findChild<QDialog*>()) dlg->reject();});
        gallery->preview(0);
        QVERIFY(displayed);
        QTRY_COMPARE(grid->model()->rowCount(),0);
        w.openFolder(dir.path(),key);
        QTRY_COMPARE(grid->model()->rowCount(),1);
        lock->click();
        QTest::qWait(100);
        QCOMPARE(grid->model()->rowCount(),0);
        QVERIFY(!gallery->thumbnail(0));
    }
    void cancelScan() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        auto key=Vault::create("test");
        Store::initialize(tmp.path(),key);
        QImage image(40,24,QImage::Format_RGB32);
        image.fill(Qt::cyan);
        QVERIFY(image.save(tmp.filePath("a.png")));
        MainWindow w;
        w.show();
        w.openFolder(tmp.path(),key);
        auto *scan=w.findChild<QPushButton*>("encryptImages");
        QTRY_VERIFY(scan->isEnabled());
        bool cancelled=false;
        QTimer timer;
        connect(&timer,&QTimer::timeout,&w,[&]{
            if(auto *box=w.findChild<QMessageBox*>()) {
                cancelled=true;
                box->reject();
            }
        });
        timer.start(10);
        scan->click();
        QTRY_VERIFY(cancelled);
        QVERIFY(QFile::exists(tmp.filePath("a.png")));
        QVERIFY(!QFile::exists(tmp.filePath("a.png.pice")));
    }
    void initialState() {
        MainWindow window;
        window.show();
        QTRY_VERIFY(window.isVisible());
        auto *select = window.findChild<QPushButton *>("chooseFolder");
        auto *encrypt = window.findChild<QPushButton *>("encryptImages");
        QVERIFY(select && select->isEnabled());
        QVERIFY(encrypt && !encrypt->isEnabled());
    }

    void imagePlugins() {
        const auto formats = QImageReader::supportedImageFormats();
        for (const auto *name : {"jpeg", "png", "bmp", "gif", "tiff", "webp"})
            QVERIFY2(formats.contains(name), name);
    }
};

QTEST_MAIN(Smoke)
#include "smoke.moc"
