#pragma once
#include "Codec.h"
#include <QBuffer>

namespace Store {
// File::write must flush before returning. Neither file may be replaced
// between the write and disposition of the verified source.
template<class File>
void verifiedWrite(File &source,File &dest,Vault::Ptr key,
                   const QByteArray &original,QByteArray encoded) {
    dest.write(encoded);
    encoded.clear();
    QBuffer disk;
    disk.setData(dest.read());
    disk.open(QIODevice::ReadOnly);
    decode(key->read(disk,true));
    require(key->read(disk,false)==original,"驗證失敗，保留原圖");
    require(source.read()==original,"原圖內容已變更");
    source.removeVerifiedSource();
}
}
