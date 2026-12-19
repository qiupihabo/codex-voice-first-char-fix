// CodexVoiceSpace x64. Native helper. Build with build.ps1.
// WM_INPUT is registered only while the verified Codex package has the foreground.
// An input packet other than right Alt is discarded. Only the separate desktop guard synthesizes Escape.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define _WIN32_WINNT 0x0A00
#define WINVER 0x0A00
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <shellapi.h>
#include <appmodel.h>
#include <ole2.h>
#include <initguid.h>
#include <uiautomationclient.h>
#include <stdint.h>
#include <strsafe.h>
#include <cwchar>
#include <tlhelp32.h>

namespace {
constexpr wchar_t one[]=L"Local\\CodexVoiceFirstCharFix_v1";
constexpr wchar_t quitName[]=L"Local\\CodexVoiceFirstCharFix_v1_close";
constexpr wchar_t className[]=L"CodexVoiceFirstCharFix.Native";
constexpr UINT TrayMsg=WM_APP+25, ResultMsg=WM_APP+26;
constexpr wchar_t product[]=L"OpenAI.Codex_2p2nqsd0c76g0";
constexpr wchar_t title[]=L"Codex 输入助手";
constexpr DWORD waits[]={45,80};
template<typename T> struct Com {
    T* p=nullptr;
    Com()=default;
    Com(const Com&)=delete;
    ~Com(){reset();}
    T* operator->() const {return p;}
    T** addr(){reset();return &p;}
    void reset(){if(p)p->Release();p=nullptr;}
};
struct Str {
    BSTR p=nullptr;
    Str()=default; Str(const Str&)=delete;
    ~Str(){SysFreeString(p);}
};
struct Handle {
    HANDLE p=nullptr;
    Handle()=default; Handle(const Handle&)=delete;
    ~Handle(){if(p && p!=INVALID_HANDLE_VALUE)CloseHandle(p);}
};
bool same(const wchar_t* s,const wchar_t* t){return s && wcscmp(s,t)==0;}
bool hasWord(const wchar_t* s,const wchar_t* w){
    if(!s)return false;
    size_t n=wcslen(w);
    while(*s){
        while(*s==L' ')++s;
        const wchar_t* b=s;
        while(*s && *s!=L' ')++s;
        if(size_t(s-b)==n && !wcsncmp(b,w,n))return true;
    }
    return false;
}
bool matches(const wchar_t* label,const wchar_t* cls,const wchar_t* framework,
             const wchar_t* parent,bool editable,bool safe){
    constexpr wchar_t prefix[]=L"ComposerLayoutBody-";
    return editable && safe && same(framework,L"Chrome") &&
        (same(label,L"和 Codex 一起工作") || same(label,L"Work with Codex")) &&
        hasWord(cls,L"ProseMirror") && hasWord(cls,L"ProseMirror-focused") &&
        parent && !wcsncmp(parent,prefix,ARRAYSIZE(prefix)-1);
}
enum class Shape { Empty, Space, Draft, Outside, Focus, Other, Unknown };
enum class Result { Inserted, Missed, Changed, Lost, Composing,
                    KeptSpace, KeptDraft, NotComposer, OtherKey, Unclear, Late, Paused, Ready, Stopped, RegistrationError, KeyObserved, Filtered };
Shape classify(const wchar_t* v,size_t len){
    if(!v)return Shape::Unknown;
    if(!len || (len==1 && v[0]==L'\n'))return Shape::Empty;
    if(v[0]==L' '||v[0]==L'\u00a0')return Shape::Space;
    return Shape::Draft;
}
Result skip(Shape s){
    if(s==Shape::Space)return Result::KeptSpace;
    if(s==Shape::Draft)return Result::KeptDraft;
    if(s==Shape::Unknown)return Result::Unclear;
    return Result::NotComposer;
}
bool physicalRightAlt(const RAWKEYBOARD& k){
    return (k.VKey==VK_RMENU || (k.VKey==VK_MENU && (k.Flags & RI_KEY_E0))) &&
        !(k.Flags&RI_KEY_E1) && (k.MakeCode==0x38 || k.MakeCode==0);
}
struct PressEdge {
    bool down=false, armed=false;
    ULONGLONG began=0,next=0;
    void clear(){down=false;armed=false;}
    void reject(){armed=false;}
    bool change(bool pressed,ULONGLONG now){
        if(pressed){
            if(!down){began=now;armed=(now>=next);down=true;}
            return false;
        }
        bool ok=down && armed && now>=began && now-began<=330;
        clear();
        if(ok)next=now+350;
        return ok;
    }
};
bool keyDown(int v){return (GetAsyncKeyState(v)&0x8000)!=0;}
bool modifiers(){
    return keyDown(VK_SHIFT)||keyDown(VK_CONTROL)||keyDown(VK_LMENU)||
           keyDown(VK_LWIN)||keyDown(VK_RWIN);
}
bool targetWindow(HWND w){
    wchar_t cls[64]={};
    if(!w||!GetClassNameW(w,cls,ARRAYSIZE(cls))||!same(cls,L"Chrome_WidgetWin_1"))return false;
    DWORD pid=0;
    if(!GetWindowThreadProcessId(w,&pid)||!pid)return false;
    Handle proc;proc.p=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(!proc.p)return false;
    wchar_t family[192]={}; UINT32 size=ARRAYSIZE(family);
    if(GetPackageFamilyName(proc.p,&size,family)!=ERROR_SUCCESS||lstrcmpiW(family,product))return false;
    wchar_t exe[1024]={};DWORD n=ARRAYSIZE(exe);
    if(!QueryFullProcessImageNameW(proc.p,0,exe,&n))return false;
    const wchar_t* leaf=wcsrchr(exe,L'\\');
    return leaf && !lstrcmpiW(leaf+1,L"ChatGPT.exe");
}
bool focused(HWND w,DWORD& pid){
    DWORD id=GetWindowThreadProcessId(w,&pid);
    GUITHREADINFO q={};q.cbSize=sizeof(q);
    return w && id && GetForegroundWindow()==w && GetGUIThreadInfo(id,&q)
        && q.hwndActive==w && q.hwndFocus==w && !q.hwndMenuOwner && !q.hwndMoveSize;
}
struct Reader {
    Com<IUIAutomation> ui;
    Com<IUIAutomationTreeWalker> tree;
    bool init(){
        if(ui.p && tree.p)return true;
        return SUCCEEDED(CoCreateInstance(CLSID_CUIAutomation,nullptr,CLSCTX_INPROC_SERVER,
            IID_IUIAutomation,reinterpret_cast<void**>(ui.addr()))) && ui.p &&
            SUCCEEDED(ui->get_RawViewWalker(tree.addr())) && tree.p;
    }
};
struct Press {HWND top; LONG epoch; ULONGLONG start;};
struct Context {
    HWND win=nullptr,subscribed=nullptr;
    Handle finish,work,cancel,worker;
    volatile LONG busy=0,epoch=0;
    Press job={};
    PressEdge edge;
    bool paused=false,quit=false,raw=false;
    HWINEVENTHOOK waveHook=nullptr;
    HWND wave=nullptr;
    ULONGLONG lastJob=0, pendingWave=0, lastHide=0;
    unsigned presses=0,releases=0,taps=0,voices=0,voiceJobs=0,keyJobs=0,filtered=0;
    DWORD activation=0;
    HWINEVENTHOOK fgHook=nullptr;
    NOTIFYICONDATAW icon={};UINT taskbar=0;
} app;
LONG generation(){return InterlockedCompareExchange(&app.epoch,0,0);}
bool alive(const Press& p){
    return generation()==p.epoch && WaitForSingleObject(app.finish.p,0)==WAIT_TIMEOUT &&
           WaitForSingleObject(app.cancel.p,0)==WAIT_TIMEOUT && GetForegroundWindow()==p.top;
}

// The edit must show no composition. Never read its composing text.
enum class Ime { Clear, Active, Unknown };
Ime composition(IUIAutomationElement* el){
    if(!el)return Ime::Unknown;
    Com<IUIAutomationTextEditPattern> edit;
    if(FAILED(el->GetCurrentPatternAs(UIA_TextEditPatternId,IID_IUIAutomationTextEditPattern,
             reinterpret_cast<void**>(edit.addr()))) || !edit.p)return Ime::Unknown;
    Com<IUIAutomationTextRange> active;
    HRESULT hr=edit->GetActiveComposition(active.addr());
    if(FAILED(hr))return Ime::Unknown;
    return active.p ? Ime::Active : Ime::Clear;
}
// The receiver owns keyboard translation. There is no simulated system-wide
// key, WM_CHAR, clipboard, selection reset or replacement of the draft.
bool queueOneSpace(HWND w){
    if(!PostMessageW(w,WM_KEYDOWN,VK_SPACE,0x00390001))return false;
    return PostMessageW(w,WM_KEYUP,VK_SPACE,LPARAM(0xC0390001u))!=FALSE;
}

struct Channel {
    Reader& reader; Press press;
    Com<IUIAutomationElement> anchor;
    Com<IUIAutomationValuePattern> input;
    Channel(Reader& r,Press p):reader(r),press(p){}
    ULONGLONG age(){return GetTickCount64()-press.start;}
    bool stable(){
        DWORD pid=0;BOOL active=FALSE;
        return anchor.p && alive(press) && !modifiers() &&
               SUCCEEDED(anchor->get_CurrentHasKeyboardFocus(&active)) && active &&
               focused(press.top,pid);
    }
    Shape current(){
        Str v;BOOL ro=TRUE;
        if(!input.p||FAILED(input->get_CurrentIsReadOnly(&ro))||ro||
           FAILED(input->get_CurrentValue(&v.p)))return Shape::Unknown;
        return classify(v.p,SysStringLen(v.p));
    }
    Shape read(){
        if(!alive(press)||!targetWindow(press.top))return Shape::Outside;
        DWORD pid=0;
        if(!focused(press.top,pid))return Shape::Focus;
        Com<IUIAutomationElement> e,parent;
        if(!reader.init()||FAILED(reader.ui->GetFocusedElement(e.addr()))||!e.p)return Shape::Unknown;
        int ep=0;CONTROLTYPEID type=0;
        BOOL pass=TRUE,active=FALSE,enabled=FALSE,off=TRUE;
        if(FAILED(e->get_CurrentProcessId(&ep)) || DWORD(ep)!=pid ||
           FAILED(e->get_CurrentControlType(&type)) || type!=UIA_EditControlTypeId ||
           FAILED(e->get_CurrentIsPassword(&pass)) || pass ||
           FAILED(e->get_CurrentHasKeyboardFocus(&active)) || !active ||
           FAILED(e->get_CurrentIsEnabled(&enabled)) || !enabled ||
           FAILED(e->get_CurrentIsOffscreen(&off)) || off)return Shape::Other;
        if(anchor.p){
            BOOL eq=FALSE;
            if(FAILED(reader.ui->CompareElements(anchor.p,e.p,&eq))||!eq)return Shape::Focus;
        }
        Str name,cls,fw,group;
        if(FAILED(e->get_CurrentName(&name.p)) || FAILED(e->get_CurrentClassName(&cls.p)) ||
           FAILED(e->get_CurrentFrameworkId(&fw.p)) ||
           FAILED(reader.tree->GetParentElement(e.p,parent.addr())) || !parent.p ||
           FAILED(parent->get_CurrentClassName(&group.p)) ||
           !matches(name.p,cls.p,fw.p,group.p,true,true))return Shape::Other;
        if(FAILED(e->GetCurrentPatternAs(UIA_ValuePatternId,IID_IUIAutomationValuePattern,
                 reinterpret_cast<void**>(input.addr()))) || !input.p)return Shape::Unknown;
        if(!anchor.p){anchor.p=e.p;anchor.p->AddRef();}
        if(!alive(press))return Shape::Focus;
        return current();
    }
    bool waitBrief(DWORD ms){
        HANDLE ev[]={app.finish.p,app.cancel.p};
        return WaitForMultipleObjects(2,ev,FALSE,ms)==WAIT_TIMEOUT && alive(press);
    }
    bool released(){return !keyDown(VK_RMENU) && !modifiers();}
    Ime ime(){return composition(anchor.p);}
    bool deliver(){
        DWORD pid=0;
        if(age()>180 || !released() || !alive(press) || !focused(press.top,pid))return false;
        return queueOneSpace(press.top);
    }
};

// No retry after the first dispatch. Only read-back is allowed after sending.
template<class T> Result perform(T& c){
    if(!c.waitBrief(12) || !c.released())return Result::OtherKey;
    auto s=c.read();
    if(s!=Shape::Empty)return skip(s);
    if(c.age()>155 || !c.stable())return Result::Late;
    auto ime=c.ime();
    if(ime!=Ime::Clear)return ime==Ime::Active ? Result::Composing : Result::Unclear;
    if(!c.waitBrief(12))return Result::Lost;
    s=c.read();
    if(s!=Shape::Empty)return skip(s);
    if(!c.stable() || !c.released() || c.age()>175)return Result::Late;
    ime=c.ime();
    if(ime!=Ime::Clear)return ime==Ime::Active ? Result::Composing : Result::Unclear;
    s=c.current();
    if(s!=Shape::Empty)return skip(s);
    if(!c.stable() || !c.released() || c.age()>180)return Result::Late;
    if(!c.deliver())return Result::Missed;
    for(DWORD delay: waits){
        if(!c.waitBrief(delay))return Result::Lost;
        s=c.read();
        if(s==Shape::Space)return Result::Inserted;
        if(s!=Shape::Empty)return s==Shape::Draft?Result::Changed:Result::Lost;
    }
    return Result::Missed;
}
const wchar_t* description(Result r){
    switch(r){
    case Result::Inserted:return L"已确认空格";
    case Result::Composing:return L"输入法正在组字，已跳过";
    case Result::Missed:return L"投递后未确认，已停止";
    case Result::Changed:return L"内容已变，不追加";
    case Result::Lost:return L"焦点或控件状态变化，停止";
    case Result::KeptSpace:return L"已有空格，跳过";
    case Result::KeptDraft:return L"已有内容，跳过";
    case Result::NotComposer:return L"非目标输入框，跳过";
    case Result::OtherKey:return L"组合键，跳过";
    case Result::Unclear:return L"无法核实输入框，跳过";
    case Result::Late:return L"超时或焦点已变，跳过";
    case Result::Paused:return L"已暂停";
    case Result::Ready:return L"就绪";
    case Result::KeyObserved:return L"已收到右 Alt 按下";
    case Result::Filtered:return L"已过滤重复信号或非短按";
    case Result::Stopped:return L"已停止";
    case Result::RegistrationError:return L"事件注册失败，已暂停";
    }
    return L"未知状态";
}
wchar_t statusPath[MAX_PATH]={};
struct Counts {
    unsigned verified=0,missed=0,skipped=0;
    const wchar_t* recent=L"尚未尝试";
    void update(Result r){
        if(r==Result::Inserted){
            ++verified;recent=description(r);
        }else if(r<=Result::Lost || r==Result::Late){++missed;recent=description(r);}
        else if(r<=Result::Unclear)++skipped;
    }
} counts;
void report(Result r){
    counts.update(r);
    wchar_t text[580];
    if(FAILED(StringCchPrintfW(text,ARRAYSIZE(text),
       L"\ufeff空框补空格 · 合并版 6\r\n状态　%ls\r\n最近一次空框操作　%ls\r\n"
       L"已确认补入　%u\r\n已尝试未确认　%u\r\n跳过　%u\r\n"
       L"右 Alt 按下 / 松开 / 识别为短按　%u / %u / %u\r\n豆包语音开始　%u\r\n按键触发 / 浮窗触发 / 已过滤　%u / %u / %u\r\n"
       L"只保留本次运行统计，不保存草稿、语音或剪贴板内容。\r\n",
       description(r),counts.recent,counts.verified,counts.missed,counts.skipped,app.presses,app.releases,app.taps,app.voices,app.keyJobs,app.voiceJobs,app.filtered)))return;
    char buf[2048];
    int n=WideCharToMultiByte(CP_UTF8,0,text,-1,buf,sizeof(buf),nullptr,nullptr);
    if(n<=1)return;
    Handle f;f.p=CreateFileW(statusPath,GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(f.p==INVALID_HANDLE_VALUE)return;
    BY_HANDLE_FILE_INFORMATION meta={};
    if(!GetFileInformationByHandle(f.p,&meta) || meta.nNumberOfLinks!=1 ||
        (meta.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)))return;
    DWORD bytes;
    if(WriteFile(f.p,buf,DWORD(n-1),&bytes,nullptr) && bytes==DWORD(n-1))SetEndOfFile(f.p);
}
DWORD WINAPI workLoop(void*){
    if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)))return 1;
    {
        Reader reader;
        HANDLE ev[]={app.finish.p,app.work.p};
        while(WaitForMultipleObjects(2,ev,FALSE,INFINITE)==WAIT_OBJECT_0+1){
            const Press job=app.job;
            Result rc=Result::Unclear;
            if(alive(job)){
                Channel channel(reader,job);
                rc=perform(channel);
            }
            PostMessageW(app.win,ResultMsg,WPARAM(rc),0);
            InterlockedExchange(&app.busy,0);
        }
    }
    CoUninitialize();return 0;
}
void cancel(){
    InterlockedIncrement(&app.epoch);
    SetEvent(app.cancel.p);
    app.edge.clear();
    app.pendingWave=0;app.wave=nullptr;
    if(app.win)KillTimer(app.win,78);
}
bool subscribe(bool on){
    if(on==app.raw)return true;
    RAWINPUTDEVICE device={0x01,0x06,on?DWORD(RIDEV_INPUTSINK):DWORD(RIDEV_REMOVE),on?app.win:nullptr};
    if(!RegisterRawInputDevices(&device,1,sizeof(device)))return false;
    app.raw=on;
    return true;
}
void changeTarget(){
    HWND target=GetForegroundWindow();
    if(app.paused || app.quit || !targetWindow(target))target=nullptr;
    if(target==app.subscribed && app.raw==(target!=nullptr))return;
    cancel();app.subscribed=nullptr;
    if(!subscribe(target!=nullptr)){
        app.paused=true;subscribe(false);report(Result::RegistrationError);return;
    }
    app.subscribed=target;
    if(target){app.activation=GetTickCount();app.edge.clear();app.edge.down=keyDown(VK_RMENU);}
}
void CALLBACK foreground(HWINEVENTHOOK,DWORD,HWND w,LONG,LONG,DWORD,DWORD){
    if(!app.quit){
        if(app.subscribed && w!=app.subscribed){cancel();app.subscribed=nullptr;}
        changeTarget();
    }
}
bool fromDoubao(HWND w){
    wchar_t cls[64]={};
    if(!w || !GetClassNameW(w,cls,ARRAYSIZE(cls)) || !same(cls,L"OimeVoiceWaveWindow"))return false;
    DWORD pid=0,session=0,mine=0;
    if(!GetWindowThreadProcessId(w,&pid) || !pid ||
       !ProcessIdToSessionId(pid,&session)||!ProcessIdToSessionId(GetCurrentProcessId(),&mine)||session!=mine)return false;
    Handle p;p.p=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(p.p){
        wchar_t path[1024]={};DWORD n=ARRAYSIZE(path);
        if(QueryFullProcessImageNameW(p.p,0,path,&n)){
            const wchar_t* leaf=wcsrchr(path,L'\\');
            return leaf && !lstrcmpiW(leaf+1,L"ImeService.exe") &&
                _wcsnicmp(path,L"C:\\Program Files\\DoubaoIME\\",wcslen(L"C:\\Program Files\\DoubaoIME\\"))==0;
        }
    }
    // The protected IME may not expose its full path. Check the same-session image name.
    Handle list;list.p=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    PROCESSENTRY32W e={};e.dwSize=sizeof(e);
    if(list.p!=INVALID_HANDLE_VALUE && Process32FirstW(list.p,&e)){
        do { if(e.th32ProcessID==pid)return !lstrcmpiW(e.szExeFile,L"ImeService.exe"); }
        while(Process32NextW(list.p,&e));
    }
    return false;
}
bool jobAllowed(ULONGLONG now,ULONGLONG previous,bool active,bool busy,bool chord){
    return active && !busy && !chord && (!previous||now-previous>850);
}
void submit(bool voice){
    HWND top=app.subscribed;
    ULONGLONG now=GetTickCount64();
    bool active=top && !app.paused && !app.quit && GetForegroundWindow()==top && targetWindow(top);
    if(!jobAllowed(now,app.lastJob,active,InterlockedCompareExchange(&app.busy,0,0)!=0,modifiers())){
        ++app.filtered;
        if(active && !app.busy)report(Result::Filtered);
        return;
    }
    if(InterlockedCompareExchange(&app.busy,1,0)!=0)return;
    app.lastJob=now;
    if(voice)++app.voiceJobs;else ++app.keyJobs;
    ResetEvent(app.cancel.p);
    app.job=Press{top,generation(),now};
    SetEvent(app.work.p);
}
void tryVoice(){
    KillTimer(app.win,78);
    if(!app.pendingWave || !app.wave || app.paused || app.quit)return;
    auto age=GetTickCount64()-app.pendingWave;
    if(age>185 || !IsWindowVisible(app.wave)){
        app.pendingWave=0;++app.filtered;report(Result::Late);return;
    }
    if(keyDown(VK_RMENU)||modifiers()){
        SetTimer(app.win,78,16,nullptr);return;
    }
    app.pendingWave=0;
    submit(true);
}
void CALLBACK voiceEvent(HWINEVENTHOOK,DWORD event,HWND w,LONG obj,LONG child,DWORD,DWORD stamp){
    if(!w||obj!=OBJID_WINDOW||child!=0 || app.paused || app.quit)return;
    if(event==EVENT_OBJECT_HIDE){
        if(w==app.wave){
            app.wave=nullptr;app.pendingWave=0;app.lastHide=GetTickCount64();
            KillTimer(app.win,78);
        }
        return;
    }
    if(w==app.wave || !app.subscribed || GetForegroundWindow()!=app.subscribed ||
       !fromDoubao(w) || !IsWindowVisible(w) || (DWORD)(GetTickCount()-stamp)>300 ||
       LONG(stamp-app.activation)<0)return;
    app.wave=w;++app.voices;
    app.pendingWave=GetTickCount64();
    // One brief settling period lets the IME release its shortcut.
    SetTimer(app.win,78,18,nullptr);
}
void input(HRAWINPUT h){
    HWND top=app.subscribed;
    if(!top || app.paused || app.quit || GetForegroundWindow()!=top)return;
    RAWINPUT raw={};UINT n=sizeof(raw);
    const UINT got=GetRawInputData(h,RID_INPUT,&raw,&n,sizeof(RAWINPUTHEADER));
    if(got==UINT(-1) || got<sizeof(RAWINPUTHEADER)+sizeof(RAWKEYBOARD) ||
       raw.header.dwType!=RIM_TYPEKEYBOARD)return;
    // An unrelated key can only veto work. Do not store or translate it.
    if(!physicalRightAlt(raw.data.keyboard)){
        if(!(raw.data.keyboard.Flags&RI_KEY_BREAK)){
            app.edge.reject();
            if(app.pendingWave){app.pendingWave=0;KillTimer(app.win,78);++app.filtered;report(Result::OtherKey);}
            if(InterlockedCompareExchange(&app.busy,0,0))SetEvent(app.cancel.p);
        }
        return;
    }
    bool pressed=!(raw.data.keyboard.Flags&RI_KEY_BREAK);
    const ULONGLONG now=GetTickCount64();
    if(pressed && app.edge.down)return;
    if(pressed)++app.presses;else ++app.releases;
    bool tap=app.edge.change(pressed,now);
    if(pressed){
        if(modifiers())app.edge.reject();
        report(Result::KeyObserved);return;
    }
    if(tap)++app.taps;
    if(app.pendingWave){tryVoice();return;}
    if(!tap || modifiers() || app.wave || (app.lastHide && now-app.lastHide<550)){
        ++app.filtered;report(Result::Filtered);return;
    }
    submit(false);
}
#include "DesktopGuard.inc"
constexpr UINT controlMsg=WM_APP+62;
bool registered=false;
void tray(bool create){
    auto& t=app.icon;
    t.cbSize=sizeof(t);t.hWnd=app.win;t.uID=1;
    t.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP;
    t.uCallbackMessage=TrayMsg;
    t.hIcon=LoadIconW(nullptr,(app.paused||desktop::paused)?IDI_WARNING:IDI_INFORMATION);
    StringCchPrintfW(t.szTip,ARRAYSIZE(t.szTip),L"%ls · 补空格%ls · 桌面拼音保护%ls",title,
        app.paused?L"已暂停":L"开启",desktop::paused?L"已暂停":L"开启");
    registered=Shell_NotifyIconW(create?NIM_ADD:NIM_MODIFY,&t)!=FALSE;
    if(!registered)registered=Shell_NotifyIconW(create?NIM_MODIFY:NIM_ADD,&t)!=FALSE;
}
void pauseApp(bool on){
    if(app.paused==on)return;
    app.paused=on;
    changeTarget();
    if(app.paused==on)report(on?Result::Paused:Result::Ready);
}
void control(int cmd){
    if(cmd==1)pauseApp(!app.paused);
    if(cmd==2)desktop::pause(!desktop::paused);
    if(cmd==3){bool on=!app.paused&&!desktop::paused;pauseApp(on);desktop::pause(on);}
    if(cmd==4){SetEvent(app.finish.p);return;}
    if(cmd==5)desktop::pause(true);
    tray(false);
}
void menu(){
    POINT pt={};GetCursorPos(&pt);
    HMENU m=CreatePopupMenu();if(!m)return;
    AppendMenuW(m,MF_STRING|(app.paused?MF_UNCHECKED:MF_CHECKED),1,L"Codex 空框补空格");
    AppendMenuW(m,MF_STRING|(desktop::paused?MF_UNCHECKED:MF_CHECKED),2,L"桌面拼音保护");
    AppendMenuW(m,MF_SEPARATOR,0,nullptr);
    AppendMenuW(m,MF_STRING,3,(app.paused||desktop::paused)?L"恢复全部":L"全部暂停");
    AppendMenuW(m,MF_STRING,4,L"退出助手");
    SetForegroundWindow(app.win);
    int cmd=TrackPopupMenu(m,TPM_RIGHTBUTTON|TPM_RETURNCMD|TPM_NONOTIFY,pt.x,pt.y,0,app.win,nullptr);
    DestroyMenu(m);PostMessageW(app.win,WM_NULL,0,0);
    if(cmd)control(cmd);
}
LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM w,LPARAM l){
    if(msg==controlMsg){
        if(w==5)control(5);
        return 8+(registered?4:0)+(app.paused?0:1)+(desktop::paused?0:2);
    }
    if(msg==WM_TIMER && (w==desktop::fire||w==desktop::verify))return desktop::timer(h,msg,w);
    if(msg==WM_TIMER && w==78){tryVoice();return 0;}
    if(msg==WM_INPUT){input(reinterpret_cast<HRAWINPUT>(l));}
    else if(msg==ResultMsg){
        if(!app.paused && !app.quit && w<=(WPARAM)Result::Late)report(Result(w));
        return 0;
    }else if(msg==TrayMsg){
        if(l==WM_RBUTTONUP||l==WM_CONTEXTMENU)menu();
        return 0;
    }else if(msg==WM_CLOSE||msg==WM_ENDSESSION){
        if(msg==WM_CLOSE || w)SetEvent(app.finish.p);
        return 0;
    }else if(app.taskbar && msg==app.taskbar){tray(true);return 0;}
    return DefWindowProcW(h,msg,w,l);
}
int launch(HINSTANCE inst){
    Handle guard;guard.p=CreateMutexW(nullptr,FALSE,one);
    if(!guard.p)return 11;
    if(GetLastError()==ERROR_ALREADY_EXISTS)return 0;
    Handle second;second.p=CreateMutexW(nullptr,FALSE,desktop::singleton);
    if(!second.p||GetLastError()==ERROR_ALREADY_EXISTS)return 19;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    wchar_t path[MAX_PATH];
    DWORD len=GetModuleFileNameW(nullptr,path,MAX_PATH);
    if(!len || len>=MAX_PATH)return 12;
    wchar_t* cut=wcsrchr(path,L'\\');if(!cut)return 12;cut[1]=0;
    if(FAILED(StringCchPrintfW(statusPath,MAX_PATH,L"%ls语音保护状态.txt",path)))return 12;
    if(FAILED(StringCchPrintfW(desktop::out,MAX_PATH,L"%ls桌面保护状态.txt",path)))return 12;
    app.finish.p=CreateEventW(nullptr,TRUE,FALSE,quitName);
    app.work.p=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    app.cancel.p=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    if(!app.finish.p||!app.work.p||!app.cancel.p)return 13;
    WNDCLASSW wc={};wc.hInstance=inst;wc.lpfnWndProc=proc;wc.lpszClassName=className;
    if(!RegisterClassW(&wc))return 14;
    app.win=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,className,title,WS_POPUP,
                             0,0,0,0,nullptr,nullptr,inst,nullptr);
    if(!app.win)return 15;
    app.taskbar=RegisterWindowMessageW(L"TaskbarCreated");
    app.waveHook=SetWinEventHook(EVENT_OBJECT_SHOW,EVENT_OBJECT_HIDE,nullptr,voiceEvent,0,0,WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS);
    if(!app.waveHook){report(Result::RegistrationError);return 18;}
    app.fgHook=SetWinEventHook(EVENT_SYSTEM_FOREGROUND,EVENT_SYSTEM_FOREGROUND,nullptr,
                               foreground,0,0,WINEVENT_OUTOFCONTEXT);
    if(!app.fgHook){report(Result::RegistrationError);return 16;}
    desktop::host=app.win;desktop::done=app.finish.p;
    desktop::watch=SetWinEventHook(EVENT_OBJECT_SHOW,EVENT_OBJECT_SHOW,nullptr,desktop::shown,0,0,WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS);
    if(!desktop::watch){desktop::report(L"事件注册失败");return 20;}
    desktop::report(desktop::findDesktop()?L"已就绪，已定位桌面图标列表":L"等待桌面图标列表");
    app.worker.p=CreateThread(nullptr,0,workLoop,nullptr,0,nullptr);
    if(!app.worker.p)return 17;
    report(Result::Ready);changeTarget();tray(true);
    HANDLE wake[]={app.finish.p,app.worker.p};
    for(;;){
        DWORD rc=MsgWaitForMultipleObjectsEx(2,wake,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        if(rc!=WAIT_OBJECT_0+2)break;
        MSG m;
        while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){
            if(m.message==WM_QUIT){SetEvent(app.finish.p);break;}
            TranslateMessage(&m);DispatchMessageW(&m);
        }
    }
    app.quit=true;cancel();SetEvent(app.finish.p);
    UnhookWinEvent(app.waveHook);UnhookWinEvent(app.fgHook);subscribe(false);
    UnhookWinEvent(desktop::watch);desktop::report(L"已停止");
    Shell_NotifyIconW(NIM_DELETE,&app.icon);
    WaitForSingleObject(app.worker.p,1200);
    report(Result::Stopped);
    DestroyWindow(app.win);return 0;
}
} // namespace
#ifdef CHECK_ONLY
#include "Checks.inc"
#else
int WINAPI wWinMain(HINSTANCE inst,HINSTANCE,LPWSTR arg,int){
    if(same(arg,L"--stop")){
        Handle signal;signal.p=OpenEventW(EVENT_MODIFY_STATE,FALSE,quitName);
        if(signal.p)SetEvent(signal.p);
        return 0;
    }
    if(same(arg,L"--status")||same(arg,L"--pause-desktop")){
        HWND h=FindWindowW(className,title);DWORD_PTR state=0;
        if(!h||!SendMessageTimeoutW(h,controlMsg,same(arg,L"--status")?0:5,0,SMTO_ABORTIFHUNG,1000,&state))return 1;
        return same(arg,L"--status")?int(state):0;
    }
    return launch(inst);
}
#endif
