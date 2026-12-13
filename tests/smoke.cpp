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
    // 從預覽中鎖定，再重新開啟並鎖定，檢查延遲回覆是否讓縮圖重新出現。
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
                auto wheel=[view](int delta) {
                    auto *viewport=view->viewport();
                    const QPoint pos(viewport->width()/3,viewport->height()/2);
                    QWheelEvent event(pos,viewport->mapToGlobal(pos),{},QPoint(0,delta),
                                      Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
                    QApplication::sendEvent(viewport,&event);
                };
                const auto initial=view->transform().m11();
                wheel(120);
                QCOMPARE(view->transform().m11(),initial*1.25);
                wheel(-60);
                QVERIFY(view->transform().m11()>initial);
                wheel(-60);
                QCOMPARE(view->transform().m11(),initial);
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
    // 取消確認對話框後，原圖應保留，且不得產生加密檔。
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
    // 尚未選取資料夾時，應能選取資料夾但不能啟動加密。
    void initialState() {
        MainWindow window;
        window.show();
        QTRY_VERIFY(window.isVisible());
        auto *select = window.findChild<QPushButton *>("chooseFolder");
        auto *encrypt = window.findChild<QPushButton *>("encryptImages");
        QVERIFY(select && select->isEnabled());
        QVERIFY(encrypt && !encrypt->isEnabled());
    }

    // 檢查測試環境能否讀取支援的圖片格式，以便辨識缺少的 Qt 外掛。
    void imagePlugins() {
        const auto formats = QImageReader::supportedImageFormats();
        for (const auto *name : {"jpeg", "png", "bmp", "gif", "tiff", "webp"})
            QVERIFY2(formats.contains(name), name);
    }
};

QTEST_MAIN(Smoke)
#include "smoke.moc"
