#include "EasyGit.h"
#include <algorithm>
#include <objbase.h>
#include <fstream>
#include <cwctype>
#include <map>
#include <memory>
#include <sstream>

namespace easy {
using Args = std::vector<wstring>;
using Error = std::runtime_error;

wstring wide(const string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    wstring out(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n);
    return out;
}
string narrow(const wstring& s) {
    if (s.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    if (!n) throw Error("Invalid characters in the supplied text.");
    string out(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n, nullptr, nullptr);
    return out;
}
wstring trim(wstring s) {
    auto pos = s.find_first_not_of(L" \t\r\n");
    return pos == wstring::npos ? L"" : s.substr(pos, s.find_last_not_of(L" \t\r\n") - pos + 1);
}
static wstring lower(wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c){return (wchar_t)towlower(c);});
    return s;
}
wstring githubUrl(wstring s) {
    s = trim(s);
    auto invalid = []{return Error("Use https://github.com/owner/repo or owner/repo. Do not include credentials or a branch URL.");};
    for (const wstring prefix : {L"https://github.com/", L"git@github.com:", L"github.com/"}) {
        if (lower(s).starts_with(prefix)) { s.erase(0, prefix.size()); break; }
    }
    if (s.ends_with(L"/")) s.pop_back();
    if (s.ends_with(L".git")) s.resize(s.size()-4);
    auto slash = s.find(L'/');
    if (!slash || slash == wstring::npos || slash > 39 || slash == s.size()-1 ||
        s.find(L'/', slash+1) != wstring::npos || s.size()-slash-1 > 100) throw invalid();
    const auto owner = s.substr(0, slash), repo = s.substr(slash+1);
    if (owner.starts_with(L"-") || owner.ends_with(L"-") || owner.find_first_of(L"._") != wstring::npos ||
        repo == L"." || repo == L".." || s.find_first_not_of(
            L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._/") != wstring::npos) throw invalid();
    return L"https://github.com/" + s + L".git";
}

static fs::path findGit() {
    wchar_t location[32768]{};
    for (auto hive : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) {
        DWORD bytes = sizeof(location);
        if (RegGetValueW(hive, L"SOFTWARE\\GitForWindows", L"InstallPath", RRF_RT_REG_SZ, nullptr, location, &bytes) == ERROR_SUCCESS) {
            auto git = fs::path(location) / L"cmd/git.exe";
            if (fs::is_regular_file(git)) return git;
        }
    }
    for (auto key : {L"ProgramFiles", L"LOCALAPPDATA"}) {
        DWORD n = GetEnvironmentVariableW(key, location, 32768);
        if (n && n < 32768) for (auto suffix : {L"Git/cmd/git.exe", L"Programs/Git/cmd/git.exe"}) {
            auto git = fs::path(location) / suffix;
            if (fs::is_regular_file(git)) return git;
        }
    }
    throw Error("Install Git for Windows and reopen EasyGIT.");
}

static wstring quote(const wstring& argument) {
    wstring out = L"\"";
    size_t slashes = 0;
    for (auto c : argument) {
        if (c == L'\\') { ++slashes; continue; }
        out.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        slashes = 0;
        out += c;
    }
    return out.append(slashes * 2, L'\\') + L"\"";
}

static std::vector<wchar_t> gitEnvironment() {
    std::map<wstring, wstring> vars;
    auto block = GetEnvironmentStringsW();
    if (!block) throw Error("Cannot prepare Git environment.");
    for (auto p = block; *p; p += wcslen(p)+1) {
        wstring line = p;
        auto eq = line.find(L'=');
        if (!eq || eq == wstring::npos) continue;
        auto key = line.substr(0, eq);
        std::transform(key.begin(), key.end(), key.begin(), [](wchar_t c){return (wchar_t)towupper(c);});
        if (key == L"SYSTEMROOT" || key == L"WINDIR" || key == L"USERPROFILE" || key == L"PROGRAMDATA" ||
            key == L"PROGRAMFILES" || key == L"PROGRAMFILES(X86)" || key == L"APPDATA" || key == L"LOCALAPPDATA" ||
            key == L"PATH" || key == L"PATHEXT" || key == L"TEMP" || key == L"TMP" || key == L"COMSPEC" ||
            key == L"HTTPS_PROXY" || key == L"NO_PROXY" || key == L"SYSTEMDRIVE")
            vars[key] = line.substr(eq+1);
    }
    FreeEnvironmentStringsW(block);
    wchar_t exe[32768]{};
    if (!GetModuleFileNameW(nullptr, exe, 32768)) throw Error("Cannot find EasyGIT.");
    vars[L"EASYGIT_HELPER"] = fs::path(exe).generic_wstring();
    vars[L"GIT_CONFIG_NOSYSTEM"] = L"1";
    vars[L"GIT_CONFIG_GLOBAL"] = L"NUL";
    vars[L"GIT_TERMINAL_PROMPT"] = L"0";
    vars[L"GCM_INTERACTIVE"] = L"never";
    vars[L"GIT_ALLOW_PROTOCOL"] = L"https";
#ifdef EASYGIT_TEST
    vars[L"GIT_ALLOW_PROTOCOL"] = L"file";
#endif
    vars[L"LC_ALL"] = L"C";
    std::vector<wchar_t> env;
    for (const auto& [k,v] : vars) {
        auto item = k + L"=" + v;
        env.insert(env.end(), item.begin(), item.end());
        env.push_back(0);
    }
    env.push_back(0);
    return env;
}
struct Handle {
    HANDLE h = nullptr;
    ~Handle() { close(); }
    void close() { if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h); h = nullptr; }
};

Publish::Publish() : git(findGit()) {
    GUID id{};
    wchar_t guid[48]{};
    if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, guid, 48)) throw Error("Cannot allocate a work folder.");
    work = fs::temp_directory_path() / (wstring(L"EasyGIT-") + guid);
    if (!fs::create_directory(work)) throw Error("Cannot create a temporary work folder.");
}
Publish::~Publish() {
    std::error_code ec;
    fs::remove_all(work, ec);
}

// Run git.exe directly. Keep stdout (including NUL-separated paths) separate from diagnostics.
string Publish::run(Args args, const wstring& source) {
    wstring command = quote(git.wstring());
    Args options = {L"-c", L"credential.helper=", L"-c", L"credential.helper=!\"$EASYGIT_HELPER\" --credential",
        L"-c", L"http.followRedirects=false", L"-c", L"http.sslBackend=schannel", L"-c", L"core.autocrlf=false",
        L"-c", L"core.longpaths=true", L"-c", L"core.quotepath=false", L"-c", L"user.name=EasyGIT",
        L"-c", L"user.email=easygit@localhost", L"-c", L"http.lowSpeedLimit=1", L"-c", L"http.lowSpeedTime=90"};
    if (!source.empty()) {
        options.push_back(L"--git-dir=" + (work / L".git").wstring());
        options.push_back(L"--work-tree=" + source);
        options.push_back(L"--literal-pathspecs");
    }
    for (auto& a : options) command += L" " + quote(a);
    for (auto& a : args) command += L" " + quote(a);
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    Handle input, output, diagnostics, proc, thread;
    auto file = [&](const fs::path& p, DWORD access, DWORD how) {
        auto h = CreateFileW(p.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, how, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) throw Error("Cannot open temporary Git streams.");
        return h;
    };
    input.h = file(L"NUL", GENERIC_READ, OPEN_EXISTING);
    output.h = file(work/L"output", GENERIC_WRITE, CREATE_ALWAYS);
    diagnostics.h = file(work/L"errors", GENERIC_WRITE, CREATE_ALWAYS);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = input.h;
    si.hStdOutput = output.h;
    si.hStdError = diagnostics.h;
    PROCESS_INFORMATION pi{};
    auto env = gitEnvironment();
    if (!CreateProcessW(git.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT,
        env.data(), work.c_str(), &si, &pi)) throw Error("Could not start Git for Windows.");
    proc.h = pi.hProcess;
    thread.h = pi.hThread;
    WaitForSingleObject(proc.h, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(proc.h, &code);
    output.close();
    diagnostics.close();
    std::ifstream f(work/(code ? L"errors" : L"output"), std::ios::binary);
    string data{std::istreambuf_iterator<char>(f), {}};
    if (!code) return data;
    if (data.find("Authentication failed") != string::npos || data.find("could not read Username") != string::npos ||
        data.find("403") != string::npos || data.find("Repository not found") != string::npos)
        throw Error("GitHub denied access. Check the repository URL, token expiry and Contents read/write permission.");
    if (data.find("stale info") != string::npos || data.find("non-fast-forward") != string::npos)
        throw Error("The remote branch changed during review. Review the latest version and try again.");
    if (data.find("protected branch") != string::npos || data.find("GH013") != string::npos)
        throw Error("GitHub branch rules rejected this push. Try a new branch and check the repository rules.");
    if (data.find("github_pat_") != string::npos || data.find("ghp_") != string::npos)
        throw Error("Git rejected the operation. Check the selected files and repository permissions.");
    throw Error(data.empty() ? "Git could not complete the operation." : data.substr(0, 1400));
}


static std::vector<string> splitZero(const string& s) {
    std::vector<string> items;
    for (size_t i = 0; i < s.size();) {
        auto end = s.find('\0', i);
        if (end == string::npos) throw Error("Incomplete file list from Git.");
        items.push_back(s.substr(i, end - i));
        i = end + 1;
    }
    return items;
}

Preview Publish::prepare(const Request& request, const Progress& status) {
    ready = false;
    Preview result;
#ifdef EASYGIT_TEST
    remote = fs::canonical(request.address).wstring();
#else
    remote = githubUrl(request.address);
    if (!hasToken()) throw Error("Save your GitHub token before reviewing the upload.");
#endif
    if (request.folder.empty() || !fs::is_directory(request.folder)) throw Error("Select an existing project folder.");
    const auto folder = fs::canonical(request.folder);
    if (folder == folder.root_path()) throw Error("Select a project folder instead of an entire drive.");
    auto relative = work.lexically_relative(folder);
    if (!relative.empty() && *relative.begin() != L"..") throw Error("Select a folder that does not contain the Windows temp folder.");
    result.destination = remote;
    result.newBranch = request.newBranch;
    target = trim(request.branch);
    auto message = trim(request.message);
    if (message.empty()) throw Error("Enter a commit message.");
    if (request.newBranch && target.empty()) throw Error("Enter a name for the new branch.");
    status(L"Checking repository…");
    run({L"init", L"-q", L"--template=", L"--initial-branch=main"});
    if (!target.empty()) {
        if (target[0] == L'-' || target == L"HEAD" || target.starts_with(L"refs/") || target.find(L"@{") != wstring::npos)
            throw Error("Enter a short branch name such as feature/art.");
        try { run({L"check-ref-format", L"--branch", target}); }
        catch (...) { throw Error("Invalid branch name. Try a name such as feature/art."); }
    }
    auto refs = run({L"ls-remote", L"--symref", remote, L"HEAD", L"refs/heads/*"});
    std::map<wstring,wstring> branches;
    wstring primary;
    std::istringstream lines(refs);
    string line;
    while (std::getline(lines, line)) {
        auto tab = line.find('\t');
        if (tab == string::npos) continue;
        auto key = trim(wide(line.substr(tab+1))), val = wide(line.substr(0,tab));
        if (key == L"HEAD" && val.starts_with(L"ref: refs/heads/")) primary = val.substr(16);
        if (key.starts_with(L"refs/heads/")) branches[key.substr(11)] = val;
    }
    if (primary.empty() && !branches.empty() && (request.newBranch || target.empty()))
        throw Error("GitHub did not report a default branch. Choose an existing branch explicitly.");
    if (target.empty()) target = primary.empty() ? L"main" : primary;
    if (request.newBranch && branches.contains(target)) throw Error("That branch already exists. Choose another name or use Merge.");
    if (!request.newBranch && !branches.empty() && !branches.contains(target))
        throw Error("The target branch does not exist. Select New branch to create it.");
    auto base = request.newBranch ? primary : target;
    result.branch = target;
    if (!branches.empty()) {
        result.parent = base;
        status(L"Reading branch " + base + L"…");
        run({L"fetch", L"--quiet", L"--depth=1", L"--no-tags", remote, L"refs/heads/" + base});
        expected = trim(wide(run({L"rev-parse", L"FETCH_HEAD"})));
        if (expected != branches.at(base)) throw Error("Remote changes arrived. Review again.");
    }
    status(L"Scanning project files…");
    // Command-line exclusions outrank negated rules in the project's .gitignore.
    auto entries = splitZero(run({L"ls-files", L"-z", L"--others", L"--exclude-standard",
        L"--exclude=.git/", L"--exclude=.vs/", L"--exclude=__pycache__/", L"--exclude=*.py[co]",
        L"--exclude=node_modules/", L"--exclude=.venv/", L"--exclude=.DS_Store", L"--exclude=Thumbs.db"
    }, folder.wstring()));
    auto manifest = work / L".git/paths";
    std::ofstream list(manifest, std::ios::binary);
    size_t count = 0;
    for (const auto& entry : entries) {
        if (entry.empty() || entry.ends_with("/")) continue;
        auto path = folder / wide(entry);
        // Apply this filter after Git's own ignore rules, including for previously tracked paths.
        const auto name = lower(path.filename().wstring());
        if (name == L".env" || (name.starts_with(L".env.") && name != L".env.example") ||
            name.ends_with(L".pem") || name.ends_with(L".pfx") || name.ends_with(L".p12") ||
            name.ends_with(L".key") || name == L"id_rsa" || name == L"id_ed25519" ||
            name == L".git-credentials" || name == L".npmrc") continue;
        auto attr = GetFileAttributesW(path.c_str());
        if (attr == INVALID_FILE_ATTRIBUTES) throw Error("Cannot read " + entry);
        if (attr & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) continue;
        if (fs::file_size(path) > 100ull * 1024 * 1024)
            throw Error("File exceeds 100 MiB. Exclude it in .gitignore or use Git LFS separately.\n\n" + entry);
        list.write(entry.c_str(), entry.size()+1);
        ++count;
    }
    list.close();
    if (!list) throw Error("Cannot write the temporary file list.");
    if (!count) throw Error("No eligible files. Check your folder and .gitignore rules.");
    if (!expected.empty()) run({L"read-tree", expected});
    status(L"Preparing " + std::to_wstring(count) + L" files…");
    run({L"add", L"--ignore-removal", L"--pathspec-from-file=" + manifest.wstring(), L"--pathspec-file-nul"}, folder.wstring());
    Args diff = {L"diff", L"--cached", L"--name-status", L"-z", L"--no-renames"};
    if (!expected.empty()) diff.push_back(expected);
    auto items = splitZero(run(diff));
    if (items.size()%2) throw Error("Unexpected Git change list.");
    for (size_t i=0; i<items.size(); i+=2) {
        if (items[i] == "A") { ++result.added; result.files += L"+   "; }
        else if (items[i] == "M") { ++result.changed; result.files += L"~   "; }
        else throw Error("A file conflicts with a remote directory, link or other tracked item. Nothing was pushed.\n\n" + items[i+1]);
        result.files += wide(items[i+1]) + L"\r\n";
    }
    if (!result.added && !result.changed) throw Error("The selected files already match the repository. Nothing to push.");
    wstring tree = trim(wide(run({L"write-tree"})));
    Args cmd{L"commit-tree", tree, L"-m", message};
    if (!expected.empty()) { cmd.push_back(L"-p"); cmd.push_back(expected); }
    commit = trim(wide(run(cmd)));
    if (request.newBranch) expected.clear();
    ready = true;
    return result;
}

wstring Publish::push(const Progress& status) {
    if (!ready) throw Error("Review your changes first.");
    ready = false;
    status(L"Pushing to " + target + L"…");
    const auto ref = L"refs/heads/" + target;
    // Compare-and-swap only. For updates the reviewed commit must be a direct
    // child of the expected tip. An empty lease requires the ref to be absent.
    if (!expected.empty() && trim(wide(run({L"rev-parse", commit + L"^"}))) != expected)
        throw Error("The reviewed history changed. Nothing was pushed.");
    run({L"push", L"--porcelain", L"--force-with-lease=" + ref + L":" + expected, remote, commit + L":" + ref});
    status(L"Verifying the remote commit…");
    auto check = run({L"ls-remote", L"--refs", remote, ref});
    if (!check.starts_with(narrow(commit) + "\t"))
        throw Error("Git accepted the push but the branch tip could not be verified. Check the remote before retrying.");
    return commit;
}
}
