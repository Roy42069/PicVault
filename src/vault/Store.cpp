#include "Store.h"
#include "VerifiedWrite.h"
#include <QDir>
#include <QDateTime>
#include <QScopeGuard>
#include <QThreadPool>
#include <QElapsedTimer>
#include <deque>
#include <future>
#include <qt_windows.h>

namespace Store {
QString marker(const QString &root) { return QDir(root).filePath(".picvault"); }
bool regular(const QString &path, bool directory) {
    auto a = GetFileAttributesW(qUtf16Printable(QDir::toNativeSeparators(path)));
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_REPARSE_POINT)
        && bool(a & FILE_ATTRIBUTE_DIRECTORY) == directory;
}
bool picture(const QString &path) {
    static const QStringList types = {"jpg","jpeg","png","gif","webp","bmp","tif","tiff"};
    return types.contains(QFileInfo(path).suffix().toLower());
}

Listing list(const QString &dir) {
    require(regular(dir,true),"無法開啟資料夾");
    Listing result;
    WIN32_FIND_DATAW data{};
    auto pattern=QDir::toNativeSeparators(dir+"/*");
    HANDLE search=FindFirstFileExW(qUtf16Printable(pattern),FindExInfoBasic,&data,
                                   FindExSearchNameMatch,nullptr,FIND_FIRST_EX_LARGE_FETCH);
    if(search==INVALID_HANDLE_VALUE && GetLastError()==ERROR_FILE_NOT_FOUND) return result;
    require(search!=INVALID_HANDLE_VALUE,"無法列出資料夾內容");
    auto close=qScopeGuard([&]{FindClose(search);});
    do {
        // 跳過重新解析點，避免沿著連結瀏覽其他位置。
        if(data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
        auto name=QString::fromWCharArray(data.cFileName);
        if(name=="." || name=="..") continue;
        auto path=dir+"/"+name;
        if(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if(!QFileInfo::exists(marker(path))) result.dirs<<path;
        } else if(name.endsWith(".pice",Qt::CaseInsensitive)) result.encrypted<<path;
        else if(picture(name)) result.plain<<path;
    } while(FindNextFileW(search,&data));
    require(GetLastError()==ERROR_NO_MORE_FILES,"無法完整列出資料夾內容");
    result.dirs.sort(Qt::CaseInsensitive);
    result.encrypted.sort(Qt::CaseInsensitive);
    result.plain.sort(Qt::CaseInsensitive);
    return result;
}

Plan scan(const QString &root, bool recursive, Vault::Ptr key, const std::atomic_bool *cancel) {
    Plan plan;
    QStringList todo{root};
    while (!todo.isEmpty()) {
        auto dir = todo.takeLast();
        if (!regular(dir,true) || !QDir(dir).isReadable()) {
            plan.issues << dir + " — 無法讀取或為連結";
            continue;
        }
        if (dir != root && QFileInfo::exists(marker(dir))) {
            plan.issues << dir + " — 獨立保險箱";
            continue;
        }
        const auto files = QDir(dir).entryInfoList(QDir::AllEntries | QDir::Hidden |
            QDir::System | QDir::NoDotAndDotDot,QDir::NoSort);
        QList<QFileInfo> local;
        // 先暫存本層候選檔，確認沒有未知保險箱後再併入計畫。
        bool foreign = false;
        for (auto &file : files) {
            if (cancel && cancel->load()) return {};
            const auto path = file.absoluteFilePath();
            if (file.isDir()) continue;
            if (file.suffix().compare("pice",Qt::CaseInsensitive)==0) {
                // 缺少識別檔時，既有密文可能是復原原保險箱的唯一線索。
                if (!key) foreign = true;
                // 已解鎖時，既有密文留到開啟時才驗證所屬保險箱。
                // 這樣增量掃描就不必逐一讀取舊檔的檔頭。
            } else if (picture(path)) {
                if (!regular(path,false) || file.size()>Vault::Limit ||
                    QFileInfo::exists(path+".pice"))
                    plan.issues << path + " — 連結、過大或同名衝突";
                else local << file;
            }
        }
        if (foreign) {
            plan.unknown = true;
            plan.issues << dir + " — 發現其他或未知保險箱";
            continue;
        }
        plan.items += local;
        if (recursive) for (auto &file:files)
            if (file.isDir() && regular(file.filePath(),true)) todo << file.absoluteFilePath();
    }
    return plan;
}

Vault::Ptr unlock(const QString &file, QByteArray password) {
    QFile f(file);
    require(regular(file,false) && f.open(QIODevice::ReadOnly|QIODevice::Unbuffered),
            "無法讀取保險箱識別資料");
    return Vault::unlock(f,std::move(password));
}

QImage load(const QString &path, Vault::Ptr key, bool thumbnail) {
    QFile f(path);
    require(key && regular(path,false) && f.open(QIODevice::ReadOnly|QIODevice::Unbuffered),
            "無法讀取圖片");
    return decode(key->read(f,thumbnail));
}

// 從讀寫到驗證結束都獨占檔案，避免其他程序在途中替換來源或輸出。
class Exclusive {
    HANDLE h;
public:
    Exclusive(const Exclusive &) = delete;
    explicit Exclusive(const QString &path, bool create) {
        h = CreateFileW(qUtf16Printable(QDir::toNativeSeparators(path)), GENERIC_READ |
            (create ? GENERIC_WRITE : DELETE), 0, nullptr, create ? CREATE_NEW : OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        require(h != INVALID_HANDLE_VALUE, create ? "無法新增或已有同名檔案" : "來源被占用或無刪除權限");
    }
    ~Exclusive() { CloseHandle(h); }
    QByteArray read() {
        BY_HANDLE_FILE_INFORMATION info{};
        require(GetFileInformationByHandle(h,&info) && info.nNumberOfLinks==1 &&
            !(info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY))
            && !info.nFileSizeHigh && info.nFileSizeLow <= Vault::Limit + 2*1024*1024,
            "拒絕連結、目錄或超大檔案");
        QByteArray data(info.nFileSizeLow,Qt::Uninitialized);
        DWORD n=0;
        require(SetFilePointerEx(h,{},nullptr,FILE_BEGIN) &&
            ReadFile(h,data.data(),info.nFileSizeLow,&n,nullptr) && n==info.nFileSizeLow,
            "檔案讀取失敗");
        return data;
    }
    // 寫入完成後還要同步檔案緩衝區，失敗時不可進入刪除流程。
    void write(const QByteArray &data) {
        DWORD n=0;
        require(WriteFile(h,data.constData(),DWORD(data.size()),&n,nullptr)
            && n==data.size() && FlushFileBuffers(h), "寫入或同步失敗，請檢查磁碟空間");
    }
    // 透過原本的控制代碼標記刪除，避免重新依路徑尋找來源。
    void removeVerifiedSource() {
        FILE_DISPOSITION_INFO flag{TRUE};
        require(SetFileInformationByHandle(h,FileDispositionInfo,&flag,sizeof flag),
                "加密成功，但無法刪除原圖");
    }
};

void initialize(const QString &root,Vault::Ptr key) {
    require(key && regular(root,true) && !QDir(root).isRoot(),"請選擇一般資料夾");
    Exclusive out(marker(root),true);
    out.write(key->header());
    require(out.read()==key->header(),"識別檔驗證失敗");
}

static void checkPath(const QString &root,const QFileInfo &item,Vault::Ptr key) {
    const auto path = item.absoluteFilePath();
    const auto base = QFileInfo(root).canonicalFilePath();
    QFileInfo now(path);
    require(key && !base.isEmpty() && !QDir(root).isRoot() && regular(root,true)
        && regular(path,false) && picture(path)
        && now.canonicalFilePath().startsWith(base+"/",Qt::CaseInsensitive),
        "檔案不在保險箱內或為連結");
    // 掃描到確認之間，父目錄可能已變成連結或獨立保險箱。
    for (auto parent=now.absolutePath(); parent!=root; parent=QFileInfo(parent).absolutePath())
        require(parent.startsWith(root+"/") && regular(parent,true)
            && !QFileInfo::exists(marker(parent)), "目錄已變更或為獨立保險箱");
    // 多讀一個位元組，連識別檔尾端多出的資料也能偵測。
    QFile id(marker(root));
    require(regular(id.fileName(),false) && id.open(QIODevice::ReadOnly)
        && id.read(key->header().size()+1)==key->header(),"保險箱識別資料已變更");
}

// 一張圖片從讀取到驗證都持有相同的獨占控制代碼。每個階段只交給一個執行緒。
struct Transfer {
    QFileInfo item;
    std::unique_ptr<Exclusive> source, dest;
    QByteArray original, encoded;

    void read(const QString &root,Vault::Ptr key) {
        checkPath(root,item,key);
        source=std::make_unique<Exclusive>(item.absoluteFilePath(),false);
        QFileInfo now(item.absoluteFilePath());
        require(now.size()==item.size() && now.lastModified()==item.lastModified()
            && now.size()<=Vault::Limit,"掃描後來源已變更");
        original=source->read();
    }
    void write(const QString &root,Vault::Ptr key) {
        // 排隊期間目錄或識別檔可能已變更。
        checkPath(root,item,key);
        dest=std::make_unique<Exclusive>(item.absoluteFilePath()+".pice",true);
        writeSynced(*dest,encoded);
    }
    void verify(Vault::Ptr key) {
        verifyAndRemove(*source,*dest,key,original);
    }
};

void protect(const QString &root,const QFileInfo &item,Vault::Ptr key) {
    Transfer file;
    file.item=item;
    file.read(root,key);
    file.encoded=key->encode(file.original);
    file.write(root,key);
    file.verify(key);
}

// 每個階段依相同順序入列。上游的取消或例外經由 future 傳遞到收集端。
template<class Work>
static std::future<bool> schedule(QThreadPool &pool,Work work) {
    auto task=std::make_shared<std::packaged_task<bool()>>(std::move(work));
    auto result=task->get_future();
    pool.start([task]{ (*task)(); });
    return result;
}

BatchResult protectBatch(const QString &root,const QList<QFileInfo> &items,Vault::Ptr key,
                         const std::atomic_bool &cancel,std::function<void(int)> progress) {
    constexpr qint64 budget=32*1024*1024;
    constexpr size_t capacity=4;
    struct Job : Transfer {
        std::future<bool> encryption, writing, finished;
        qint64 readNs=0, encodeNs=0, writeNs=0, verifyNs=0;
    };
    std::deque<Job> pending;
    // 反向解構時先等待上游結束，最後才釋放 pending。
    QThreadPool verifier, writer, encoder;
    for(auto pool:{&encoder,&writer,&verifier}) pool->setMaxThreadCount(1);
    BatchResult result;
    qint64 bytes=0;
    int processed=0;
    auto collect=[&] {
        auto &job=pending.front();
        bool completed=true;
        try {
            completed=job.finished.get();
            if(completed) {
                ++result.done;
                result.readNs+=job.readNs;
                result.encodeNs+=job.encodeNs;
                result.writeNs+=job.writeNs;
                result.verifyNs+=job.verifyNs;
            }
        } catch(const QString &why) {
            result.errors<<job.item.filePath()+" — "+why;
        } catch(...) {
            result.errors<<job.item.filePath()+" — 處理圖片時發生例外";
        }
        bytes-=job.item.size();
        pending.pop_front();
        if(completed && progress) progress(++processed);
    };
    for(const auto &item:items) {
        while(!pending.empty() && (pending.size()>=capacity || bytes+item.size()>budget))
            collect();
        if(cancel.load()) break;
        auto &job=pending.emplace_back();
        job.item=item;
        bytes+=item.size();
        try {
            QElapsedTimer timer;
            timer.start();
            job.read(root,key);
            job.readNs=timer.nsecsElapsed();
        } catch(...) {
            std::promise<bool> failed;
            failed.set_exception(std::current_exception());
            job.finished=failed.get_future();
            continue;
        }
        job.encryption=schedule(encoder,[&] {
            if(cancel.load()) return false;
            QElapsedTimer timer;
            timer.start();
            job.encoded=key->encode(job.original);
            job.encodeNs=timer.nsecsElapsed();
            return true;
        });
        job.writing=schedule(writer,[&] {
            if(!job.encryption.get() || cancel.load()) return false;
            QElapsedTimer timer;
            timer.start();
            job.write(root,key);
            job.writeNs=timer.nsecsElapsed();
            return true;
        });
        job.finished=schedule(verifier,[&] {
            if(!job.writing.get()) return false;
            QElapsedTimer timer;
            timer.start();
            job.verify(key);
            job.verifyNs=timer.nsecsElapsed();
            return true;
        });
    }
    while(!pending.empty()) collect();
    return result;
}
}
