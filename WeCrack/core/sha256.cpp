#include "sha256.h"
#include <stdexcept>
#include <windows.h>
#include <bcrypt.h>

#ifndef NT_SUCCESS
#define NT_SUCCESS(s) (((NTSTATUS)(s)) >= 0)
#endif

namespace wc {
namespace {

// RAII wrapper around a CNG SHA256 hash object. Re-usable across chunks.
class Sha256 {
  public:
    Sha256() {
        if (!NT_SUCCESS(BCryptOpenAlgorithmProvider(&alg_, BCRYPT_SHA256_ALGORITHM, nullptr, 0)))
            throw std::runtime_error("SHA256: BCryptOpenAlgorithmProvider failed");
        DWORD objLen = 0, cb = 0;
        if (!NT_SUCCESS(BCryptGetProperty(alg_, BCRYPT_OBJECT_LENGTH, (PUCHAR)&objLen, sizeof(objLen), &cb, 0)))
            throw std::runtime_error("SHA256: object length query failed");
        obj_.resize(objLen);
        if (!NT_SUCCESS(BCryptCreateHash(alg_, &hash_, obj_.data(), objLen, nullptr, 0, 0)))
            throw std::runtime_error("SHA256: BCryptCreateHash failed");
    }
    ~Sha256() {
        if (hash_)
            BCryptDestroyHash(hash_);
        if (alg_)
            BCryptCloseAlgorithmProvider(alg_, 0);
    }
    void update(const uint8_t* data, size_t len) {
        if (len == 0)
            return;
        if (!NT_SUCCESS(BCryptHashData(hash_, (PUCHAR)data, (ULONG)len, 0)))
            throw std::runtime_error("SHA256: BCryptHashData failed");
    }
    std::string finish() {
        uint8_t digest[32];
        if (!NT_SUCCESS(BCryptFinishHash(hash_, digest, sizeof(digest), 0)))
            throw std::runtime_error("SHA256: BCryptFinishHash failed");
        static const char* hex = "0123456789abcdef";
        std::string out(64, '0');
        for (int i = 0; i < 32; ++i) {
            out[i * 2] = hex[digest[i] >> 4];
            out[i * 2 + 1] = hex[digest[i] & 0xF];
        }
        return out;
    }

  private:
    BCRYPT_ALG_HANDLE alg_ = nullptr;
    BCRYPT_HASH_HANDLE hash_ = nullptr;
    std::vector<uint8_t> obj_;
};

} // namespace

std::string sha256_hex(const uint8_t* data, size_t len) {
    Sha256 h;
    h.update(data, len);
    return h.finish();
}

std::string sha256_hex(const std::vector<uint8_t>& data) {
    return sha256_hex(data.data(), data.size());
}

std::string sha256_hex_file(const std::wstring& path) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        throw std::runtime_error("SHA256: cannot open file");
    Sha256 h;
    std::vector<uint8_t> buf(1 << 20);
    DWORD read = 0;
    for (;;) {
        if (!ReadFile(f, buf.data(), (DWORD)buf.size(), &read, nullptr)) {
            CloseHandle(f);
            throw std::runtime_error("SHA256: read failed");
        }
        if (read == 0)
            break;
        h.update(buf.data(), read);
    }
    CloseHandle(f);
    return h.finish();
}

} // namespace wc
