#include "EasyGit.h"
#include <objbase.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <gdiplus.h>
#include <memory>
#include <thread>
#include <cmath>
#include <algorithm>

using namespace easy;

namespace {
constexpr int width=748, height=706;
// GitHub Primer Dark Default. The tinted selections are composited over the panel.
constexpr COLORREF paper=RGB(13,17,23), panel=RGB(21,27,35), ink=RGB(240,246,252),
    muted=RGB(145,152,161), line=RGB(61,68,77), green=RGB(63,185,80),
    mint=RGB(23,47,34), white=RGB(255,255,255), accent=RGB(68,147,248),
    selectedBg=RGB(25,38,57), buttonBg=RGB(33,40,48), primaryBg=RGB(35,134,54),
    primaryHover=RGB(41,144,59), danger=RGB(248,81,73);
HBRUSH fieldBrush;
HWND hovered=nullptr;
constexpr UINT progressMsg=WM_APP+1, finishMsg=WM_APP+2;
enum Id { Repo=101, Token, Save, Forget, Folder, Browse, Merge, Create, Branch, Message, Files, Back, Action };
enum Font { Normal, Medium, Title, Small, Mono, Section };
HWND window;
HINSTANCE instance;
HFONT fonts[6]{};
HICON icon;
float scale=1;
bool busy=false, review=false, saved=false, newBranch=false, success=false;
wstring notice;
std::unique_ptr<Publish> upload;
Preview preview;
std::thread worker;
struct Outcome {
    std::unique_ptr<Publish> job;
    Preview info;
    wstring hash, error;
};
int px(int n) {return (int)std::lround(n*scale);}
RECT box(int x,int y,int w,int h){return {px(x),px(y),px(x+w),px(y+h)};}
HWND ctrl(int id){return GetDlgItem(window, id);}
wstring value(int id) {
    HWND item=ctrl(id);
    wstring s(GetWindowTextLengthW(item)+1, L'\0');
    int n=GetWindowTextW(item,s.data(),(int)s.size());
    s.resize(n);
    return s;
}
void set(int id,const wstring& text){SetWindowTextW(ctrl(id),text.c_str());}
void hint(int id,const wchar_t* s);
void refresh(){InvalidateRect(window,nullptr,FALSE);}
void alert(const wstring& message) {
    MessageBoxW(window,message.c_str(),L"EasyGIT",MB_OK|MB_ICONINFORMATION);
}
void move(int id,int x,int y,int w,int h){
    MoveWindow(ctrl(id),px(x),px(y),px(x+w)-px(x),px(y+h)-px(y),TRUE);
}
void drawText(HDC dc,const wstring& s,RECT r,Font f=Normal,COLORREF color=ink,UINT alignment=DT_LEFT) {
    auto old=SelectObject(dc,fonts[f]);
    SetTextColor(dc,color);
    SetBkMode(dc,TRANSPARENT);
    DrawTextW(dc,s.c_str(),(int)s.size(),&r,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX|alignment);
    SelectObject(dc,old);
}
Gdiplus::Color colorOf(COLORREF c) {return Gdiplus::Color(255,GetRValue(c),GetGValue(c),GetBValue(c));}
void pad(HDC dc,RECT r,int radius,COLORREF bg,COLORREF border) {
    using namespace Gdiplus;
    Graphics g(dc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    GraphicsPath path;
    int d=px(radius)*2;
    path.AddArc(r.left+1,r.top+1,d,d,180,90);
    path.AddArc(r.right-d-2,r.top+1,d,d,270,90);
    path.AddArc(r.right-d-2,r.bottom-d-2,d,d,0,90);
    path.AddArc(r.left+1,r.bottom-d-2,d,d,90,90);
    path.CloseFigure();
    SolidBrush fill(colorOf(bg));
    Pen stroke(colorOf(border),std::max(1.0f,scale));
    g.FillPath(&fill,&path);
    g.DrawPath(&stroke,&path);
}
void label(HDC dc,const wstring& s,int x,int y,int w,Font font=Medium,COLORREF c=ink,int h=24) {
    drawText(dc,s,box(x,y,w,h),font,c);
}
void field(HDC dc,int id,int x,int y,int w,int h=40) {
    pad(dc,box(x,y,w,h),7,paper,GetFocus()==ctrl(id)?accent:line);
}
void paint(HDC dc) {
    auto r=box(0,0,width,height);
    auto paperBrush=CreateSolidBrush(paper);
    FillRect(dc,&r,paperBrush);
    DeleteObject(paperBrush);
    DrawIconEx(dc,px(30),px(22),icon,px(46),px(46),0,nullptr,DI_NORMAL);
    label(dc,L"EasyGIT",89,16,300,Title,ink,32);
    label(dc,review?L"Review your upload":L"Publish a folder to GitHub",90,46,380,Normal,muted);
    pad(dc,box(548,28,170,33),15,saved?mint:panel,saved?mint:line);
    drawText(dc,saved?L"●  Token saved":L"○  No token saved",box(548,28,170,33),Medium,saved?green:muted,DT_CENTER);
    if (!review) {
        pad(dc,box(28,85,692,193),12,panel,line);
        label(dc,L"GitHub repository",49,100,400);
        field(dc,Repo,48,130,652);
        label(dc,L"Personal access token",49,180,220);
        drawText(dc,L"Windows Credential Manager",box(307,180,391,24),Small,muted,DT_RIGHT);
        field(dc,Token,48,210,433);
        pad(dc,box(28,290,692,119),12,panel,line);
        label(dc,L"Local folder",49,302,320);
        drawText(dc,L"Drop a folder anywhere in this window",box(303,302,395,24),Small,muted,DT_RIGHT);
        field(dc,Folder,48,333,528);
        label(dc,L"Folder contents go to the repository root. Remote-only files are kept.",49,376,645,Small,muted);
        pad(dc,box(28,421,692,205),12,panel,line);
        label(dc,L"Upload mode",49,434,288);
        label(dc,newBranch?L"New branch name":L"Target branch",378,434,310);
        field(dc,Branch,377,463,323);
        label(dc,newBranch ? L"Starts from the current default branch. The original branch stays unchanged."
                          : L"Adds new files and replaces matching paths on the selected branch.",49,506,649,Small,muted);
        label(dc,L"Commit message",49,536,400);
        field(dc,Message,48,565,652);
    } else {
        pad(dc,box(28,85,692,541),12,panel,line);
        label(dc,preview.destination,49,101,650,Section);
        label(dc,(preview.newBranch?L"Create branch  ":L"Merge into  ")+preview.branch+
                 (preview.newBranch && !preview.parent.empty()?L"   from   "+preview.parent:L""),49,133,650,Medium,green);
        label(dc,value(Message),49,162,650,Normal,muted);
        pad(dc,box(47,198,654,38),7,mint,mint);
        label(dc,std::to_wstring(preview.added)+L" added        "+std::to_wstring(preview.changed)+
              L" updated        0 deleted",61,204,600,Medium,green);
        field(dc,Files,48,248,652,325);
        label(dc,L"Check the list for private files. Push sends the reviewed snapshot to GitHub.",49,583,648,Small,muted);
    }
    label(dc,notice.empty()?(review?L"Ready to push":L"Review files before pushing."):notice,
          31,651,review?360:484,Normal,success?green:muted,30);
}
void paintButton(const DRAWITEMSTRUCT& item) {
    int id=item.CtlID;
    bool selected=(id==Merge&&!newBranch)||(id==Create&&newBranch);
    bool primary=id==Action;
    bool disabled=(item.itemState&ODS_DISABLED)!=0;
    bool pressed=(item.itemState&ODS_SELECTED)!=0;
    bool hot=hovered==item.hwndItem;
    auto bg=disabled?panel:primary?(pressed?RGB(46,154,64):hot?primaryHover:primaryBg):
        selected?selectedBg:pressed?line:hot?RGB(42,49,60):buttonBg;
    auto border=disabled?line:primary?bg:selected?accent:line;
    auto fg=disabled?muted:primary?white:selected?accent:id==Forget?danger:ink;
    HBRUSH brush=CreateSolidBrush(id==Action||id==Back?paper:panel);
    FillRect(item.hDC,&item.rcItem,brush);
    DeleteObject(brush);
    pad(item.hDC,item.rcItem,8,bg,border);
    drawText(item.hDC,(selected?L"✓  ":L"")+value(id),item.rcItem,Medium,fg,DT_CENTER);
    if ((item.itemState&ODS_FOCUS) && !(item.itemState&ODS_NOFOCUSRECT)) {
        RECT focus=item.rcItem;
        InflateRect(&focus,-px(5),-px(5));
        DrawFocusRect(item.hDC,&focus);
    }
}
void layout() {
    constexpr int sizes[]={15,15,25,13,14,18};
    for(int i=0;i<6;++i) {
        auto old=fonts[i];
        fonts[i]=CreateFontW(-px(sizes[i]),0,0,0,i==Medium||i==Section?600:i==Title?700:400,0,0,0,
            DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,
            i==Mono?L"Consolas":L"Segoe UI");
        if(old) DeleteObject(old);
    }
    for(int id=Repo;id<=Action;++id)
        SendMessageW(ctrl(id),WM_SETFONT,(WPARAM)fonts[id==Files?Mono:Normal],TRUE);
    move(Repo,61,140,625,24);
    move(Token,61,220,408,24);
    move(Save,489,210,115,40);
    move(Forget,611,210,89,40);
    move(Folder,61,343,502,24);
    move(Browse,584,333,116,40);
    move(Merge,48,463,142,40);
    move(Create,195,463,163,40);
    move(Branch,390,473,295,24);
    move(Message,61,575,625,24);
    move(Files,60,259,630,302);
    move(Back,398,642,107,48);
    move(Action,515,642,205,48);
    refresh();
}
void update() {
    for(int id=Repo;id<Action;++id){
        ShowWindow(ctrl(id), (review==(id==Files||id==Back))?SW_SHOW:SW_HIDE);
        EnableWindow(ctrl(id),!busy && (id!=Forget||saved));
    }
    ShowWindow(ctrl(Action),SW_SHOW);
    EnableWindow(ctrl(Action),!busy);
    set(Action,busy?(review?L"Pushing…":L"Preparing…"):review?L"Push to GitHub":L"Review changes");
    set(Save,saved?L"Replace":L"Save token");
    hint(Token,saved?L"Saved securely  •  Paste a replacement here":L"Paste your GitHub token");
    hint(Branch,newBranch?L"e.g. feature/new-map":L"Default branch (auto)");
    RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
}
LRESULT CALLBACK hoverProc(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR) {
    if(msg==WM_MOUSEMOVE && hovered!=h){
        hovered=h;
        TRACKMOUSEEVENT watch{sizeof(watch),TME_LEAVE,h,0};
        TrackMouseEvent(&watch);
        InvalidateRect(h,nullptr,FALSE);
    }
    if(msg==WM_MOUSELEAVE && hovered==h) {hovered=nullptr;InvalidateRect(h,nullptr,FALSE);}
    if(msg==WM_NCDESTROY) RemoveWindowSubclass(h,hoverProc,1);
    return DefSubclassProc(h,msg,wp,lp);
}
// Windows uses a low-contrast system gray for standard edit cues on dark backgrounds.
LRESULT CALLBACK cueProc(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data) {
    if(msg==WM_NCDESTROY) RemoveWindowSubclass(h,cueProc,1);
    auto result=DefSubclassProc(h,msg,wp,lp);
    if(msg==WM_PAINT && GetWindowTextLengthW(h)==0) {
        auto dc=GetDC(h);
        RECT r{};
        GetClientRect(h,&r);
        r.left+=px(3);
        drawText(dc,reinterpret_cast<LPCWSTR>(data),r,Normal,muted);
        ReleaseDC(h,dc);
    }
    return result;
}
void hint(int id,const wchar_t* literal) {
    SetWindowSubclass(ctrl(id),cueProc,1,reinterpret_cast<DWORD_PTR>(literal));
    InvalidateRect(ctrl(id),nullptr,TRUE);
}
void controls() {
    auto add=[](int id,bool edit,const wchar_t* caption,DWORD flags=0) {
        auto h=CreateWindowExW(0,edit?L"EDIT":L"BUTTON",caption,WS_CHILD|WS_TABSTOP|
            (edit?ES_AUTOHSCROLL:BS_OWNERDRAW)|flags,0,0,0,0,window,(HMENU)(INT_PTR)id,instance,nullptr);
        if(!edit) SetWindowSubclass(h,hoverProc,1,0);
        if(edit) SendMessageW(h,EM_SETLIMITTEXT,id==Files?50000000:id==Folder?32767:id==Token?2560:512,0);
    };
    add(Repo,true,L""); add(Token,true,L"",ES_PASSWORD);
    add(Save,false,L"Save token"); add(Forget,false,L"Forget");
    add(Folder,true,L""); add(Browse,false,L"Browse…");
    add(Merge,false,L"Merge"); add(Create,false,L"New branch");
    add(Branch,true,L""); add(Message,true,L"Upload project files");
    add(Files,true,L"",ES_READONLY|ES_MULTILINE|WS_VSCROLL|WS_HSCROLL);
    add(Back,false,L"Back"); add(Action,false,L"Review changes");
    hint(Repo,L"https://github.com/owner/repository");
    hint(Folder,L"Select a project folder");
    saved=hasToken();
    layout();
    update();
    DragAcceptFiles(window,TRUE);
}


void choose(const wstring& path) {
    std::error_code ec;
    if (!fs::is_directory(path,ec)) { alert(L"Drop a single folder."); return; }
    set(Folder,path);
    static wstring lastAuto=L"Upload project files";
    if (value(Message)==lastAuto) {
        lastAuto=L"Upload "+fs::path(path).filename().wstring();
        set(Message,lastAuto);
    }
    notice.clear(); success=false; refresh();
}
void browse() {
    IFileOpenDialog* dialog=nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog)))) {
        alert(L"Could not open the folder picker. Drop a folder or paste its path."); return;
    }
    DWORD flags=0;
    dialog->GetOptions(&flags);
    dialog->SetOptions(flags|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST);
    dialog->SetTitle(L"Select a folder to upload");
    if (SUCCEEDED(dialog->Show(window))) {
        IShellItem* item=nullptr;
        if (SUCCEEDED(dialog->GetResult(&item))) {
            PWSTR path=nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH,&path))) {choose(path); CoTaskMemFree(path);}
            item->Release();
        }
    }
    dialog->Release();
}
void start() {
    Request req;
    if (!review) {
        if (GetWindowTextLengthW(ctrl(Token))) {alert(L"Click Save token or Replace before continuing."); return;}
        req={value(Repo),trim(value(Folder)),value(Branch),value(Message),newBranch};
        if(req.folder.size()>1 && req.folder.front()==L'"' && req.folder.back()==L'"')
            req.folder=req.folder.substr(1,req.folder.size()-2);
        githubUrl(req.address);
        if(!saved){alert(L"Paste and save a GitHub personal access token first.");return;}
        if(req.folder.empty()){alert(L"Select a local folder first.");return;}
    }
    busy=true; success=false; notice=review?L"Pushing…":L"Preparing changes…";
    update();
    worker=std::thread([req, pushing=review, job=std::move(upload)]() mutable {
        auto result=std::make_unique<Outcome>();
        auto report=[](const wstring& text) {PostMessageW(window,progressMsg,0,(LPARAM)new wstring(text));};
        try {
            if(pushing) result->hash=job->push(report);
            else {
                result->job=std::make_unique<Publish>();
                result->info=result->job->prepare(req,report);
            }
        } catch(const std::exception& e) {result->error=wide(e.what());}
        job.reset();
        PostMessageW(window,finishMsg,0,(LPARAM)result.release());
    });
}
void finish(Outcome& result) {
    worker.join();
    busy=false;
    review=false;
    if(!result.error.empty()){
        notice=L"Review the details and try again.";
        update();
        alert(result.error);
    } else if(!result.hash.empty()){
        notice=L"Pushed to "+preview.branch+L"  ·  "+result.hash.substr(0,8);
        success=true;
        if(newBranch){newBranch=false;set(Branch,preview.branch);}
        preview={}; set(Files,L"");
        update();
        SetFocus(ctrl(Repo));
    } else {
        review=true;
        notice.clear();
        preview=std::move(result.info);
        upload=std::move(result.job);
        set(Files,preview.files);
        SendMessageW(ctrl(Files),EM_SETSEL,0,0);
        update();
        SetFocus(ctrl(Back));
    }
}
void command(int id) {
    if(busy) return;
    if(id==Action){start();return;}
    if(id==Back) {
        review=false; upload.reset(); preview={}; set(Files,L""); notice.clear(); update();
        SetFocus(ctrl(Message));return;
    }
    if(review) return;
    notice.clear(); success=false;
    switch(id) {
    case Save: {
        auto token=value(Token);
        saveToken(token);
        set(Token,L""); SendMessageW(ctrl(Token),EM_EMPTYUNDOBUFFER,0,0);
        saved=true; notice=L"Token saved for this Windows user.";
        SetFocus(ctrl(Folder)); break;
    }
    case Forget:
        if (MessageBoxW(window,L"Remove the saved EasyGIT token from this PC?",L"Forget token",MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)==IDYES) {
            forgetToken(); saved=false; notice=L"Saved token removed.";
        }
        break;
    case Merge: case Create:
        if(newBranch!=(id==Create)){newBranch=id==Create;set(Branch,L"");}
        SetFocus(ctrl(Branch)); break;
    case Browse: browse(); break;
    }
    update();
}
RECT windowRect(UINT dpi, HMONITOR monitor) {
    MONITORINFO mi{};mi.cbSize=sizeof(mi);
    GetMonitorInfoW(monitor,&mi);
    auto bounds=mi.rcWork;
    int w=bounds.right-bounds.left,h=bounds.bottom-bounds.top;
    scale=std::min({float(dpi)/96.f,float(h-64*dpi/96)/height,float(w-26*dpi/96)/width});
    RECT r=box(0,0,width,height);
    AdjustWindowRectExForDpi(&r,WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,FALSE,0,dpi);
    int rw=r.right-r.left,rh=r.bottom-r.top;
    int x=bounds.left+(w-rw)/2,y=bounds.top+(h-rh)/2;
    return {x,y,x+rw,y+rh};
}
LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    switch(msg) {
    case WM_CREATE: window=h;controls();return 0;
    case WM_DPICHANGED: {
        auto proposed=*(RECT*)lp;
        auto r=windowRect(HIWORD(wp),MonitorFromRect(&proposed,MONITOR_DEFAULTTONEAREST));
        SetWindowPos(h,nullptr,proposed.left,proposed.top,r.right-r.left,r.bottom-r.top,SWP_NOZORDER|SWP_NOACTIVATE);
        layout();return 0;
    }
    case WM_ERASEBKGND:return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        auto dc=BeginPaint(h,&ps);
        auto mem=CreateCompatibleDC(dc);
        auto bitmap=CreateCompatibleBitmap(dc,px(width),px(height));
        auto old=SelectObject(mem,bitmap);
        paint(mem);
        BitBlt(dc,0,0,px(width),px(height),mem,0,0,SRCCOPY);
        SelectObject(mem,old);DeleteObject(bitmap);DeleteDC(mem);
        EndPaint(h,&ps);return 0;
    }
    case WM_DRAWITEM:paintButton(*reinterpret_cast<DRAWITEMSTRUCT*>(lp));return TRUE;
    case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:
        SetBkColor((HDC)wp,paper); SetTextColor((HDC)wp,ink);
        return (LRESULT)fieldBrush;
    case WM_DROPFILES:{
        HDROP drop=(HDROP)wp;
        auto count=DragQueryFileW(drop,0xffffffff,nullptr,0);
        wstring p(32768,L'\0');
        if(count==1)p.resize(DragQueryFileW(drop,0,p.data(),(UINT)p.size()));
        DragFinish(drop);
        if(!busy&&!review){if(count==1)choose(p);else alert(L"Drop one folder at a time.");}
        return 0;
    }
    case WM_COMMAND:
        if(HIWORD(wp)==EN_CHANGE && LOWORD(wp)!=Files) InvalidateRect((HWND)lp,nullptr,TRUE);
        if(HIWORD(wp)==EN_SETFOCUS||HIWORD(wp)==EN_KILLFOCUS) refresh();
        if(HIWORD(wp)==BN_CLICKED) {
            try {command(LOWORD(wp));}
            catch(const std::exception& e){busy=false;update();alert(wide(e.what()));}
        }
        return 0;
    case progressMsg: {
        std::unique_ptr<wstring> progress((wstring*)lp);notice=*progress;refresh();return 0;
    }
    case finishMsg: {
        std::unique_ptr<Outcome> result((Outcome*)lp);finish(*result);return 0;
    }
    case WM_CLOSE:
        if(busy){alert(L"Wait for the Git operation to finish before closing.");return 0;}
        DestroyWindow(h);return 0;
    case WM_DESTROY:PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(h,msg,wp,lp);
}
}

int WINAPI wWinMain(HINSTANCE module,HINSTANCE,LPWSTR,int show) {
    int argc=0;
    auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    if(argc>=2 && wstring(argv[1])==L"--credential") {
        int code=argc==3?handleCredential(argv[2]):1;
        LocalFree(argv);return code;
    }
    instance=module;
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 1;
    INITCOMMONCONTROLSEX cc{sizeof(cc),ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&cc);
    Gdiplus::GdiplusStartupInput options;
    ULONG_PTR gdip=0;
    Gdiplus::GdiplusStartup(&gdip,&options,nullptr);
    icon=(HICON)LoadImageW(instance,MAKEINTRESOURCEW(101),IMAGE_ICON,256,256,LR_DEFAULTCOLOR);
    WNDCLASSW cls{};
    cls.lpszClassName=L"EasyGITWindow";
    cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    cls.hInstance=instance;
    cls.hIcon=icon;
    cls.lpfnWndProc=proc;
    fieldBrush=CreateSolidBrush(paper);
    RegisterClassW(&cls);
    auto r=windowRect(GetDpiForSystem(),MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY));
    window=CreateWindowExW(0,cls.lpszClassName,L"EasyGIT",WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_CLIPCHILDREN,
        r.left,r.top,r.right-r.left,r.bottom-r.top,nullptr,nullptr,instance,nullptr);
    if(!window) return 1;
    BOOL dark=TRUE;
    DwmSetWindowAttribute(window,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof(dark));
    DwmSetWindowAttribute(window,DWMWA_CAPTION_COLOR,&paper,sizeof(paper));
    DwmSetWindowAttribute(window,DWMWA_TEXT_COLOR,&ink,sizeof(ink));
    if(argc==2) choose(argv[1]);
    LocalFree(argv);
    ShowWindow(window,show);
    SetFocus(ctrl(Repo));
    MSG message{};
    while(GetMessageW(&message,nullptr,0,0)>0){
        if(message.message==WM_KEYDOWN && message.wParam==VK_ESCAPE && review&&!busy){command(Back);continue;}
        if(message.message==WM_KEYDOWN && message.wParam==VK_RETURN){
            HWND focus=GetFocus();
            int id=GetDlgCtrlID(focus);
            if(id==Token) id=Save;
            else if(id!=Merge && id!=Create && id!=Save && id!=Forget && id!=Browse && id!=Back && id!=Action){
                if(review)continue;
                id=Action;
            }
            SendMessageW(window,WM_COMMAND,MAKEWPARAM(id,BN_CLICKED),0); continue;
        }
        if(!IsDialogMessageW(window,&message)){TranslateMessage(&message);DispatchMessageW(&message);}
    }
    if(worker.joinable())worker.join();
    upload.reset();
    for(auto f:fonts)DeleteObject(f);
    DeleteObject(fieldBrush);
    DestroyIcon(icon);
    Gdiplus::GdiplusShutdown(gdip);
    CoUninitialize();
    return 0;
}
