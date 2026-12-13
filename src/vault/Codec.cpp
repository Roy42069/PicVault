#include "Codec.h"
#include <QBuffer>
#include <QImageReader>
#include <QScopeGuard>
#include <QtEndian>
#include <openssl/evp.h>
#include <openssl/rand.h>

namespace {
// PICE0001 固定了 scrypt 參數。隨機鹽值也用來區分保險箱。
const QByteArray magic("PICE0001");
// 識別區含 8 位元組版本、16 位元組鹽值和 60 位元組加密主金鑰。
constexpr int prefix = 24, identitySize = prefix + 60;
// 圖片檔頭另含兩個 32 位元區段長度，以及加密後的檔案金鑰。
constexpr int overhead = 28, fileHeader = identitySize + 8 + 60;
const QString invalid = "密碼錯誤、保險箱不符或資料損壞";
void wipe(QByteArray &a) { OPENSSL_cleanse(a.data(), size_t(a.size())); }
auto bytes(const QByteArray &a) { return reinterpret_cast<const uchar *>(a.constData()); }
auto output(QByteArray &a) { return reinterpret_cast<uchar *>(a.data()); }

QByteArray randomData(int length) {
    QByteArray data(length, Qt::Uninitialized);
    require(RAND_bytes(output(data), length) == 1, "無法產生安全亂數");
    return data;
}

QByteArray derive(const QByteArray &password, const QByteArray &salt) {
    QByteArray key(32, Qt::Uninitialized);
    require(!password.isEmpty() && EVP_PBE_scrypt(password.constData(), password.size(),
        bytes(salt), salt.size(), 131072, 8, 1, 160ULL << 20, output(key), 32) == 1,
        "無法衍生金鑰，請檢查密碼與可用記憶體");
    return key;
}

// 每段依序存放 12 位元組 nonce、密文及 16 位元組驗證標籤。
QByteArray gcm(bool seal, const QByteArray &key, const QByteArray &aad, const QByteArray &data) {
    require(key.size() == 32 && (seal || data.size() >= overhead), invalid);
    const auto nonce = seal ? randomData(12) : data.left(12);
    std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)> ctx(
        EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
    auto *c = ctx.get();
    int n = 0, tail = 0;
    const int size = int(data.size()) - (seal ? 0 : overhead);
    QByteArray out(size + 16, Qt::Uninitialized);
    require(c && EVP_CipherInit_ex(c, EVP_aes_256_gcm(), nullptr, bytes(key), bytes(nonce), seal) == 1
        && EVP_CipherUpdate(c, nullptr, &n, bytes(aad), int(aad.size())) == 1
        && EVP_CipherUpdate(c, output(out), &n, bytes(data) + (seal ? 0 : 12), size) == 1, invalid);
    auto tag = data.right(16);
    if (!seal)
        require(EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_SET_TAG, 16, tag.data()) == 1, invalid);
    // 解密到這一步才知道標籤是否相符，失敗時必須清除暫存明文。
    if (EVP_CipherFinal_ex(c, output(out) + n, &tail) != 1) {
        wipe(out);
        throw invalid;
    }
    out.resize(n + tail);
    if (!seal) return out;
    require(EVP_CIPHER_CTX_ctrl(c, EVP_CTRL_GCM_GET_TAG, 16, tag.data()) == 1, invalid);
    return nonce + out + tag;
}
}

Vault::~Vault() { wipe(master); }

Vault::Ptr Vault::create(QByteArray password) {
    auto clean = qScopeGuard([&]{ wipe(password); });
    auto v = std::shared_ptr<Vault>(new Vault);
    auto salt = randomData(16);
    auto key = derive(password, salt);
    auto clear = qScopeGuard([&]{ wipe(key); });
    // 密碼衍生的金鑰只用來保護主金鑰，每張圖片另有獨立金鑰。
    v->master = randomData(32);
    v->identity = magic + salt;
    v->identity += gcm(true, key, v->identity, v->master);
    return v;
}

Vault::Ptr Vault::unlock(QIODevice &file, QByteArray password) {
    auto clean = qScopeGuard([&]{ wipe(password); });
    auto v = std::shared_ptr<Vault>(new Vault);
    require(file.seek(0), invalid);
    v->identity = file.read(identitySize);
    require(v->identity.size() == identitySize && v->identity.startsWith(magic), invalid);
    auto key = derive(password, v->identity.mid(8,16));
    auto clear = qScopeGuard([&]{ wipe(key); });
    v->master = gcm(false, key, v->identity.left(prefix), v->identity.mid(prefix));
    return v;
}

QImage decode(const QByteArray &data, bool small) {
    QBuffer buffer;
    buffer.setData(data);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    reader.setAutoTransform(true);
    const auto format = reader.format().toLower();
    const auto size = reader.size();
    // 壓縮檔很小也可能解出巨幅圖片，先以 64 位元計算像素總數。
    require(QList<QByteArray>{"jpeg","png","gif","webp","bmp","tiff"}.contains(format)
        && !size.isEmpty() && qint64(size.width()) * size.height() <= 64000000,
        "格式不支援、圖片損壞或超過 6400 萬像素");
    if (small && size.expandedTo({256,256}) != QSize(256,256))
        reader.setScaledSize(size.scaled(256,256,Qt::KeepAspectRatio));
    auto image = reader.read();
    require(!image.isNull(), "無法解碼圖片");
    return image;
}

QByteArray Vault::encode(const QByteArray &original) const {
    require(original.size() <= Limit, "超過 100 MiB");
    QBuffer thumb;
    thumb.open(QIODevice::WriteOnly);
    require(decode(original,true).save(&thumb,"PNG"), "縮圖失敗");
    auto key = randomData(32);
    auto clear = qScopeGuard([&]{ wipe(key); });
    QByteArray head = identity;
    // 長度包含各段的 nonce 與標籤，讀取時須沿用 QDataStream 的大端序。
    QDataStream stream(&head, QIODevice::Append);
    stream << quint32(thumb.size()+overhead) << quint32(original.size()+overhead);
    head += gcm(true,master,head,key);
    // 將檔頭與 T 或 F 一起納入驗證，避免縮圖和原圖密文被對調。
    return head + gcm(true,key,head+"T",thumb.data()) + gcm(true,key,head+"F",original);
}

QByteArray Vault::read(QIODevice &file, bool thumbnail) const {
    require(file.seek(0), invalid);
    const auto head = file.read(fileHeader);
    require(head.size() == fileHeader && head.startsWith(identity), invalid);
    auto key = gcm(false,master,head.left(identitySize+8),head.right(60));
    auto clear = qScopeGuard([&]{ wipe(key); });
    const auto t = qFromBigEndian<quint32>(bytes(head)+identitySize);
    const auto f = qFromBigEndian<quint32>(bytes(head)+identitySize+4);
    // 先核對長度上限與實際檔案大小，再依檔頭指定的長度讀取。
    require(t > overhead && t < 1048576 && f > overhead && f <= Limit + overhead
        && file.size() == fileHeader + t + f, invalid);
    if (!thumbnail) require(file.seek(fileHeader+t), invalid);
    const auto length = thumbnail ? t : f;
    const auto block = file.read(length);
    require(block.size() == length, invalid);
    return gcm(false,key,head+(thumbnail ? "T" : "F"),block);
}
