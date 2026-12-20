#pragma once
#include <windows.h>
#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

namespace easy {
namespace fs = std::filesystem;
using std::wstring;
using std::string;
using Progress = std::function<void(const wstring&)>;

wstring wide(const string& utf8);
string narrow(const wstring& value);
wstring trim(wstring value);
wstring githubUrl(wstring address);
bool hasToken();
void saveToken(wstring& token);
void forgetToken();
int handleCredential(const wstring& operation);

struct Request {
    wstring address, folder, branch, message;
    bool newBranch = false;
};
struct Preview {
    wstring destination, branch, parent, files;
    size_t added = 0, changed = 0;
    bool newBranch = false;
};

// Isolated index and object database. The source folder is only read.
class Publish {
public:
    Publish();
    ~Publish();
    Publish(const Publish&) = delete;
    Publish& operator=(const Publish&) = delete;
    Preview prepare(const Request& request, const Progress& status);
    wstring push(const Progress& status);
private:
    fs::path work, git;
    wstring remote, target, commit, expected;
    bool ready = false;
    string run(std::vector<wstring> args, const wstring& source = {});
};
}
