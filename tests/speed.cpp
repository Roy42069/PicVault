#include "vault/Store.h"
#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QTextStream>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <random>

// Only synthetic fixtures created by this process are passed to Store::protect.
static void benchmark(Vault::Ptr session, int width, int height, int quality, int count) {
    QTemporaryDir tmp(QCoreApplication::applicationDirPath()+"/bench-XXXXXX");
    require(tmp.isValid(),"temporary directory failed");
    QImage pixels(width,height,QImage::Format_RGB32);
    std::mt19937 rng(42);
    for(int y=0;y<height;++y) {
        auto line=reinterpret_cast<QRgb*>(pixels.scanLine(y));
        for(int x=0;x<width;++x) {
            int v=64+(x*64/width)+(y*64/height);
            line[x]=qRgb(v+rng()%96-48,v+rng()%96-48,v+rng()%96-48);
        }
    }
    QBuffer jpg;
    jpg.open(QIODevice::WriteOnly);
    require(pixels.save(&jpg,"JPEG",quality),"jpeg failed");
    const auto data=jpg.data();
    Store::initialize(tmp.path(),session);
    for(int i=0;i<count;++i) {
        QFile out(tmp.filePath(QString::number(i)+".jpg"));
        require(out.open(QIODevice::WriteOnly|QIODevice::NewOnly) &&
                out.write(data)==data.size() && out.flush(),"fixture failed");
    }
    const auto plan=Store::scan(tmp.path(),true,session);
    require(plan.items.size()==count,"fixture count");
    unsigned char key[32],nonce[12],tag[16];
    require(RAND_bytes(key,32)==1,"rng failed");
    QByteArray dst(data.size()+16,Qt::Uninitialized);
    QElapsedTimer clock;
    clock.start();
    for(int i=0;i<100;++i) {
        std::unique_ptr<EVP_CIPHER_CTX,decltype(&EVP_CIPHER_CTX_free)> ctx(
            EVP_CIPHER_CTX_new(),EVP_CIPHER_CTX_free);
        int written=0,finalSize=0;
        auto out=reinterpret_cast<uchar*>(dst.data());
        require(ctx && RAND_bytes(nonce,12)==1 &&
                EVP_EncryptInit_ex(ctx.get(),EVP_aes_256_gcm(),nullptr,key,nonce)==1 &&
                EVP_EncryptUpdate(ctx.get(),out,&written,
                    reinterpret_cast<const uchar*>(data.constData()),int(data.size()))==1 &&
                EVP_EncryptFinal_ex(ctx.get(),out+written,&finalSize)==1 &&
                EVP_CIPHER_CTX_ctrl(ctx.get(),EVP_CTRL_GCM_GET_TAG,16,tag)==1,"aes failed");
    }
    const double aesMs=clock.nsecsElapsed()/1e8;
    clock.restart();
    for(int i=0;i<count;++i) session->encode(data);
    const double encodeMs=clock.nsecsElapsed()/1e6/count;
    clock.restart();
    for(auto &item:plan.items) Store::protect(tmp.path(),item,session);
    const double totalMs=clock.nsecsElapsed()/1e6/count;
    for(auto &item:plan.items) {
        QFile f(item.filePath()+".pice");
        require(!QFile::exists(item.filePath()) && f.open(QIODevice::ReadOnly) &&
                session->read(f,false)==data,"round trip failed");
    }
    QTextStream(stdout)<<width<<"x"<<height<<" n="<<count<<" bytes="<<data.size()
        <<" AES_ms="<<aesMs<<" encode_ms="<<encodeMs<<" full_ms="<<totalMs
        <<" images/s="<<1000/totalMs<<" min_18279="<<totalMs*18279/60000<<Qt::endl;
}

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    try {
        auto session=Vault::create("synthetic speed test");
        benchmark(session,1920,1080,83,16);
        benchmark(session,4000,3000,85,10);
        benchmark(session,6000,4000,88,5);
    } catch(const QString &e) {
        QTextStream(stderr)<<e<<Qt::endl;
        return 1;
    }
}
