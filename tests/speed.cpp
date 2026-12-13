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
#include <QScopeGuard>
#include <qt_windows.h>

// 合成來源直接寫入磁碟，降低建立測試檔時預先填滿 Windows 檔案快取的影響。
static void writeFixture(const QString &path,const QByteArray &data) {
    auto handle=CreateFileW(qUtf16Printable(QDir::toNativeSeparators(path)),GENERIC_WRITE,
        0,nullptr,CREATE_NEW,FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH,nullptr);
    require(handle!=INVALID_HANDLE_VALUE,"fixture open failed");
    auto close=qScopeGuard([&]{CloseHandle(handle);});
    auto memory=VirtualAlloc(nullptr,data.size(),MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    require(memory!=nullptr,"fixture allocation failed");
    auto release=qScopeGuard([&]{VirtualFree(memory,0,MEM_RELEASE);});
    memcpy(memory,data.constData(),data.size());
    DWORD written=0;
    require(WriteFile(handle,memory,DWORD(data.size()),&written,nullptr) &&
        written==data.size(),"fixture write failed");
}

// 加密成功會刪除來源，因此只傳入本測試在暫存目錄建立的合成圖片。
static void benchmark(Vault::Ptr session, int width, int height, int quality, int count, bool pipeline) {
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
    auto data=jpg.data();
    const bool direct=QCoreApplication::arguments().contains("--hdd");
    if(direct) data.append(QByteArray((4096-data.size()%4096)%4096,0));
    Store::initialize(tmp.path(),session);
    for(int i=0;i<count;++i) {
        QFile out(tmp.filePath(QString::number(i)+".jpg"));
        if(direct) {
            writeFixture(out.fileName(),data);
            continue;
        }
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
    // 分開計時，區分記憶體內編碼與包含磁碟同步、回讀驗證的完整流程。
    for(int i=0;i<count;++i) session->encode(data);
    const double encodeMs=clock.nsecsElapsed()/1e6/count;
    clock.restart();
    Store::BatchResult result;
    if(pipeline) {
        const std::atomic_bool cancel=false;
        result=Store::protectBatch(tmp.path(),plan.items,session,cancel);
        require(result.done==count,"pipeline failed");
    } else {
        for(auto &item:plan.items) Store::protect(tmp.path(),item,session);
    }
    const double totalMs=clock.nsecsElapsed()/1e6/count;
    for(auto &item:plan.items) {
        QFile f(item.filePath()+".pice");
        require(!QFile::exists(item.filePath()) && f.open(QIODevice::ReadOnly) &&
                session->read(f,false)==data,"round trip failed");
    }
    QTextStream output(stdout);
    output<<(pipeline?"pipeline ":"serial ")<<width<<"x"<<height<<" n="<<count<<" bytes="<<data.size()
        <<" AES_ms="<<aesMs<<" encode_ms="<<encodeMs<<" full_ms="<<totalMs;
    if(pipeline) output<<" read_ms="<<result.readNs/1e6/count<<" encode_stage_ms="<<result.encodeNs/1e6/count
        <<" write_ms="<<result.writeNs/1e6/count<<" verify_ms="<<result.verifyNs/1e6/count;
    output<<" images/s="<<1000/totalMs<<" min_18279="<<totalMs*18279/60000<<Qt::endl;
}

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    try {
        auto session=Vault::create("synthetic speed test");
        if(app.arguments().contains("--hdd")) {
            for(bool pipeline:{false,true,true,false})
                benchmark(session,3000,2200,85,48,pipeline);
            return 0;
        }
        for(bool pipeline:{false,true}) {
            benchmark(session,320,240,83,200,pipeline);
            benchmark(session,1920,1080,83,32,pipeline);
            benchmark(session,4000,3000,85,12,pipeline);
            benchmark(session,6000,4000,88,8,pipeline);
        }
    } catch(const QString &e) {
        QTextStream(stderr)<<e<<Qt::endl;
        return 1;
    }
}
