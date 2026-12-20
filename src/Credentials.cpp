#include "EasyGit.h"
#include <wincred.h>
#include <algorithm>

namespace easy {
#ifdef EASYGIT_TEST
static constexpr auto vault = L"EasyGIT.test:github.com";
#else
static constexpr auto vault = L"EasyGIT:github.com";
#endif

struct Secret {
    PCREDENTIALW data = nullptr;
    Secret() { CredReadW(vault, CRED_TYPE_GENERIC, 0, &data); }
    ~Secret() {
        if (!data) return;
        SecureZeroMemory(data->CredentialBlob, data->CredentialBlobSize);
        CredFree(data);
    }
};

bool hasToken() { return Secret().data != nullptr; }

void saveToken(wstring& value) {
    struct Wipe {
        wstring& s;
        ~Wipe() { SecureZeroMemory(s.data(), s.size() * sizeof(wchar_t)); s.clear(); }
    } wipe{value};
    const auto first = value.find_first_not_of(L" \r\n\t");
    const auto last = value.find_last_not_of(L" \r\n\t");
    if (first == wstring::npos || last - first + 1 > CRED_MAX_CREDENTIAL_BLOB_SIZE ||
        last - first < 15 || value.find_first_not_of(
            L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-" , first) <= last)
        throw std::runtime_error("Paste a complete GitHub personal access token without internal spaces.");
    string token;
    token.reserve(last - first + 1);
    for (size_t i = first; i <= last; ++i) token.push_back(static_cast<char>(value[i]));
    CREDENTIALW cred{};
    cred.Type = CRED_TYPE_GENERIC;
    cred.TargetName = const_cast<LPWSTR>(vault);
    cred.UserName = const_cast<LPWSTR>(L"x-access-token");
    cred.Persist = CRED_PERSIST_LOCAL_MACHINE;
    cred.CredentialBlob = reinterpret_cast<LPBYTE>(token.data());
    cred.CredentialBlobSize = static_cast<DWORD>(token.size());
    const bool saved = CredWriteW(&cred, 0) != FALSE;
    SecureZeroMemory(token.data(), token.size());
    if (!saved) throw std::runtime_error("Windows Credential Manager could not save the token.");
}

void forgetToken() {
    if (!CredDeleteW(vault, CRED_TYPE_GENERIC, 0) && GetLastError() != ERROR_NOT_FOUND)
        throw std::runtime_error("Windows Credential Manager could not remove the token.");
}

// Git calls the helper over redirected pipes. Never put credentials in a URL,
// a command line, a config file or a diagnostic message.
int handleCredential(const wstring& operation) {
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE), out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (GetFileType(in) != FILE_TYPE_PIPE || GetFileType(out) != FILE_TYPE_PIPE) return 1;
    bool https = false, github = false;
    string line;
    for (size_t i = 0; i < 65536; ++i) {
        char ch = 0;
        DWORD count = 0;
        if (!ReadFile(in, &ch, 1, &count, nullptr) || !count) break;
        if (ch == '\r') continue;
        if (ch != '\n') { line.push_back(ch); continue; }
        if (line.empty()) break;
        if (line.starts_with("protocol=")) https = line == "protocol=https";
        if (line.starts_with("host=")) github = line == "host=github.com";
        SecureZeroMemory(line.data(), line.size());
        line.clear();
    }
    if (operation != L"get") return 0;
    if (!https || !github) return 1;
    Secret token;
    if (!token.data) return 1;
    DWORD n = 0;
    constexpr char header[] = "username=x-access-token\npassword=";
    if (!WriteFile(out, header, sizeof(header)-1, &n, nullptr) ||
        !WriteFile(out, token.data->CredentialBlob, token.data->CredentialBlobSize, &n, nullptr) ||
        !WriteFile(out, "\n\n", 2, &n, nullptr)) return 1;
    return 0;
}
}
