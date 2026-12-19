namespace desktop {
constexpr wchar_t singleton[]=L"Local\\CodexVoiceFirstCharFix.Desktop";


constexpr UINT_PTR fire=51,verify=52;
HWND host=nullptr,pending=nullptr,checking=nullptr;
HANDLE done=nullptr;
HWINEVENTHOOK watch=nullptr;
bool paused=false;
unsigned attempts=0,closed=0,missed=0,skips=0;
ULONGLONG last=0,deadline=0;
wchar_t out[MAX_PATH]={};


bool type(HWND w,const wchar_t* expected){
    wchar_t cls[100];
    return w && GetClassNameW(w,cls,100)>0 && !wcscmp(cls,expected);
}
DWORD owner(HWND w){
    DWORD pid=0;if(w)GetWindowThreadProcessId(w,&pid);return pid;
}
HWND findDesktop(){
    HWND shell=GetShellWindow();
    DWORD pid=owner(shell);
    HWND view=FindWindowExW(shell,nullptr,L"SHELLDLL_DefView",nullptr);
    if(!view)for(HWND w=nullptr;(w=FindWindowExW(nullptr,w,L"WorkerW",nullptr));){
        if(owner(w)==pid && (view=FindWindowExW(w,nullptr,L"SHELLDLL_DefView",nullptr)))break;
    }
    HWND list=view?FindWindowExW(view,nullptr,L"SysListView32",nullptr):nullptr;
    return pid && owner(list)==pid?list:nullptr;
}
bool geometry(const RECT& b){
    return b.left>=-4 && b.left<=6 && b.top>=-4 && b.top<=6 &&
           b.right-b.left>=30 && b.right-b.left<=1300 &&
           b.bottom-b.top>=16 && b.bottom-b.top<=155;
}
bool whiteBox(HWND box){
    if(!type(box,L"CiceroUIWndFrame")||!IsWindowVisible(box))return false;
    HWND own=GetWindow(box,GW_OWNER);
    if(!type(own,L"MSCTFIME UI") || owner(own)!=owner(box))return false;
    RECT b={};return GetWindowRect(box,&b)&&geometry(b);
}
bool desktopFocus(HWND box){
    if(paused||!whiteBox(box))return false;
    DWORD pid=0;DWORD tid=GetWindowThreadProcessId(box,&pid);
    HWND fg=GetForegroundWindow();
    DWORD fgpid=0;DWORD ft=GetWindowThreadProcessId(fg,&fgpid);
    if(!tid||ft!=tid||!pid||pid!=fgpid||pid!=owner(GetShellWindow()))return false;
    if(!type(fg,L"Progman")&&!type(fg,L"WorkerW"))return false;
    GUITHREADINFO g={};g.cbSize=sizeof(g);
    if(!GetGUIThreadInfo(tid,&g)||g.hwndActive!=fg||!g.hwndFocus||g.hwndMenuOwner||
        g.hwndCapture||g.hwndMoveSize||g.hwndCaret||g.flags&0x1e)return false;
    HWND list=g.hwndFocus;
    return type(list,L"SysListView32") && type(GetParent(list),L"SHELLDLL_DefView") &&
        GetAncestor(list,GA_ROOT)==fg && list==findDesktop() && owner(list)==pid &&
        GetForegroundWindow()==fg;
}
bool held(){
    const int keys[]={VK_SHIFT,VK_CONTROL,VK_MENU,VK_LWIN,VK_RWIN,VK_ESCAPE,VK_LBUTTON,VK_RBUTTON};
    for(int k:keys)if(GetAsyncKeyState(k)&0x8000)return true;
    return false;
}
void report(const wchar_t* status){
    wchar_t buf[560];SYSTEMTIME t;GetLocalTime(&t);
    StringCchPrintfW(buf,560,L"\ufeff桌面拼音保护 · %02u:%02u:%02u\r\n状态　%ls\r\n尝试取消　%u\r\n复核已消失　%u\r\n未能确认　%u\r\n条件变化跳过　%u\r\n只处理桌面图标列表中的左上角绿色箭头框。\r\n",
        t.wHour,t.wMinute,t.wSecond,status,attempts,closed,missed,skips);
    char b[1600];int n=WideCharToMultiByte(CP_UTF8,0,buf,-1,b,sizeof(b),nullptr,nullptr);
    if(n<2)return;
    HANDLE file=CreateFileW(out,GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_ALWAYS,
      FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(file==INVALID_HANDLE_VALUE)return;
    BY_HANDLE_FILE_INFORMATION fi={};DWORD written=0;
    if(GetFileInformationByHandle(file,&fi)&&fi.nNumberOfLinks==1&&
       !(fi.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))&&
       WriteFile(file,b,DWORD(n-1),&written,nullptr)&&written==DWORD(n-1))SetEndOfFile(file);
    CloseHandle(file);
}
void CALLBACK shown(HWINEVENTHOOK,DWORD event,HWND w,LONG obj,LONG child,DWORD,DWORD eventTime){
    if(paused||event!=EVENT_OBJECT_SHOW||obj!=OBJID_WINDOW||child!=0||!w||
       checking||pending||!type(w,L"CiceroUIWndFrame")||DWORD(GetTickCount()-eventTime)>400)return;
    if(!desktopFocus(w))return;
    pending=w;deadline=GetTickCount64()+240;
    if(!SetTimer(host,fire,24,nullptr))pending=nullptr;
}
void testAndCancel(){
    KillTimer(host,fire);HWND w=pending;pending=nullptr;
    if(!w||paused||WaitForSingleObject(done,0)!=WAIT_TIMEOUT)return;
    ULONGLONG t=GetTickCount64();
    if(t>deadline||t-last<220||!desktopFocus(w)||held()){++skips;report(L"未满足取消条件");return;}
    INPUT pair[2]={};pair[0].type=pair[1].type=INPUT_KEYBOARD;
    pair[0].ki.wVk=pair[1].ki.wVk=VK_ESCAPE;pair[1].ki.dwFlags=KEYEVENTF_KEYUP;
    if(!desktopFocus(w)||GetTickCount64()>deadline||held())return;
    last=t;attempts++;
    if(SendInput(2,pair,sizeof(INPUT))!=2){++missed;report(L"取消未送达");return;}
    checking=w;
    if(!SetTimer(host,verify,160,nullptr)){checking=nullptr;++missed;report(L"无法复核");}
}
LRESULT timer(HWND h,UINT msg,WPARAM wp){
    if(msg==WM_TIMER && wp==fire){testAndCancel();return 0;}
    if(msg==WM_TIMER && wp==verify){
        KillTimer(h,verify);HWND w=checking;checking=nullptr;
        if(w && (!IsWindowVisible(w)||!type(w,L"CiceroUIWndFrame"))){closed++;report(paused?L"已暂停":L"原小框已消失");}
        else {++missed;report(L"小框仍在，未重复发送");}
        return 0;
    }
    return 0;
}
void pause(bool on){
    if(paused==on)return;
    paused=on;pending=checking=nullptr;
    KillTimer(host,fire);KillTimer(host,verify);
    report(on?L"已暂停":L"已就绪");
}
}
