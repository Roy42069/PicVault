#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <iostream>

int main() {
    std::cout << OpenSSL_version(OPENSSL_VERSION) << '\n';
    unsigned char salt[16], key[32];
    if (RAND_bytes(salt, sizeof salt) != 1)
        return 1;
    if (EVP_PBE_scrypt("probe", 5, salt, sizeof salt, 32768, 8, 1,
                       64ULL << 20, key, sizeof key) != 1)
        return 2;
    EVP_CIPHER *cipher = EVP_CIPHER_fetch(nullptr, "AES-256-GCM", nullptr);
    OPENSSL_cleanse(key, sizeof key);
    if (!cipher)
        return 3;
    EVP_CIPHER_free(cipher);
    return 0;
}
