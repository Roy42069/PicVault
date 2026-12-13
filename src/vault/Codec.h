#pragma once
#include <QImage>
#include <QIODevice>
#include <memory>

// 每個解鎖中的保險箱共用一份主金鑰，最後一個持有者釋放時才清除。
class Vault {
public:
    using Ptr = std::shared_ptr<const Vault>;
    static constexpr int Limit = 100 * 1024 * 1024;
    // 建立記憶體中的保險箱，識別檔由 Store 另行寫入。
    static Ptr create(QByteArray password);
    // 從識別檔或加密圖片的開頭解鎖，裝置必須支援定位。
    static Ptr unlock(QIODevice &file, QByteArray password);
    // 傳入原始檔案位元組，回傳包含檔頭、縮圖和原圖的完整密文。
    QByteArray encode(const QByteArray &original) const;
    // 只驗證並解密指定區段，thumbnail 為真時回傳 PNG 縮圖。
    QByteArray read(QIODevice &file, bool thumbnail) const;
    QByteArray header() const { return identity; }
    ~Vault();
private:
    Vault() = default;
    QByteArray identity, master;
};

// small 會將過大的圖片等比例縮至 256 × 256 範圍內。
QImage decode(const QByteArray &data, bool small = false);
// 用 QString 傳遞可直接顯示的錯誤，讓呼叫端在操作邊界統一處理。
inline void require(bool ok, const QString &message) {
    if (!ok) throw message;
}
