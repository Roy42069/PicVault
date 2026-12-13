#include "ui/MainWindow.h"
#include <QApplication>
#include <QBuffer>
#include <QImageReader>

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setApplicationName("PicVault");
    MainWindow window;
    window.show();
    if (app.arguments().contains("--self-test")) {
        app.processEvents();
        if (!window.isVisible()) return 1;
        QImage img(40,30,QImage::Format_RGB32);
        img.fill(Qt::cyan);
        try {
            auto session=Vault::create("test-only");
            for (auto format: {"PNG","JPEG","BMP","GIF","TIFF","WEBP"}) {
                QBuffer b;
                b.open(QIODevice::WriteOnly);
                if (QByteArray(format)=="GIF")
                    b.write(QByteArray::fromBase64("R0lGODlhAQABAIAAAAAAAP///ywAAAAAAQABAAACAUwAOw=="));
                else if (!img.save(&b,format)) return 2;
                auto bytes=session->encode(b.data());
                QBuffer disk(&bytes);
                disk.open(QIODevice::ReadOnly);
                if (session->read(disk,false)!=b.data()) return 3;
                decode(session->read(disk,true));
            }
        } catch (...) { return 4; }
        return 0;
    }
    return app.exec();
}
