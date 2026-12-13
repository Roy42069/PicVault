#pragma once
#include "Codec.h"
#include <QBuffer>

namespace Store {
// File 的 write 必須先同步到磁碟才可返回，驗證期間也須防止兩個檔案被替換。
// 正式程式與故障測試共用這段流程，任一步驟拋出例外就中止後續操作。
template<class File>
void writeSynced(File &dest,QByteArray &encoded) {
    dest.write(encoded);
    encoded.clear();
}

template<class File>
void verifyAndRemove(File &source,File &dest,Vault::Ptr key,const QByteArray &original) {
    // 從目的檔重新讀取，才能檢查實際寫出的資料。
    QBuffer disk;
    disk.setData(dest.read());
    disk.open(QIODevice::ReadOnly);
    // 縮圖必須能解碼，原圖則須逐位元組相同，包含影像中繼資料。
    decode(key->read(disk,true));
    require(key->read(disk,false)==original,"驗證失敗，保留原圖");
    // 刪除前最後一次確認來源仍與加密時的內容相同。
    require(source.read()==original,"原圖內容已變更");
    source.removeVerifiedSource();
}
}
