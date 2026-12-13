#pragma once
#include "Codec.h"
#include <QFileInfo>
#include <atomic>

namespace Store {
// 掃描只建立候選清單，實際寫入前會再次核對每個來源。
struct Plan {
    QList<QFileInfo> items;
    QStringList issues;
    // 尚未取得金鑰卻發現密文時，阻止在同一批目錄中另建保險箱。
    bool unknown = false;
};
QString marker(const QString &root);
// directory 指定預期類型，兩種類型都排除 Windows 重新解析點。
bool regular(const QString &path, bool directory);
bool picture(const QString &path);
struct Listing { QStringList dirs, encrypted, plain; };
// 列出目前這一層供圖庫使用，略過有獨立識別檔的子目錄。
Listing list(const QString &dir);
// recursive 決定是否深入子目錄，收到取消要求時捨棄部分結果。
Plan scan(const QString &root, bool recursive, Vault::Ptr key,
          const std::atomic_bool *cancel = nullptr);
// 只建立新的識別檔，寫完後讀回比對。
void initialize(const QString &root, Vault::Ptr key);
// 每次處理一張圖片，密文回讀驗證成功後才要求刪除來源。
void protect(const QString &root, const QFileInfo &item, Vault::Ptr key);
Vault::Ptr unlock(const QString &file, QByteArray password);
// small 為真時只讀取已加密的縮圖區段。
QImage load(const QString &path, Vault::Ptr key, bool small);
}
