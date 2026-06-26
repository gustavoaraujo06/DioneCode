#include "core/secret_store.h"
#include "core/paths.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincrypt.h> // CryptProtectData / CryptUnprotectData

#include <fstream>
#include <vector>

namespace fs = std::filesystem;

namespace dione::core {
namespace {

std::vector<unsigned char> ReadFileBytes(const fs::path& p)
{
    std::ifstream f(p, std::ios::binary);
    if (!f) return {};
    return std::vector<unsigned char>((std::istreambuf_iterator<char>(f)),
                                       std::istreambuf_iterator<char>());
}

bool WriteFileBytes(const fs::path& p, const unsigned char* data, size_t len)
{
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(len));
    return static_cast<bool>(f);
}

} // namespace

bool SaveApiKey(const SecureString& key)
{
    const fs::path path = KeyPath();
    if (key.empty())
    {
        std::error_code ec;
        fs::remove(path, ec);
        return true;
    }

    DATA_BLOB in{ static_cast<DWORD>(key.size()),
                  reinterpret_cast<BYTE*>(const_cast<char*>(key.data())) };
    DATA_BLOB out{};
    if (!CryptProtectData(&in, L"DioneCode API key", nullptr, nullptr, nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN, &out))
        return false;

    bool ok = WriteFileBytes(path, out.pbData, out.cbData);
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return ok;
}

SecureString LoadApiKey()
{
    auto bytes = ReadFileBytes(KeyPath());
    if (bytes.empty()) return SecureString();

    DATA_BLOB in{ static_cast<DWORD>(bytes.size()), bytes.data() };
    DATA_BLOB out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &out))
    {
        SecureZeroMemory(bytes.data(), bytes.size());
        return SecureString();
    }

    SecureString key(reinterpret_cast<char*>(out.pbData), out.cbData);
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    SecureZeroMemory(bytes.data(), bytes.size());
    return key;
}

} // namespace dione::core