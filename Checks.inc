// Offline checks with a disposable test control.
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
namespace {
int tests=0;
#define REQUIRE(a) do {++tests;if(!(a)){printf("FAILED at %d\n",__LINE__);return 1;}}while(false)
using S=Shape;
using R=Result;
struct Fake {
    S first=S::Empty,second=S::Empty,final=S::Empty,post1=S::Space,post2=S::Empty;
    Ime comp1=Ime::Clear,comp2=Ime::Clear;
    bool up=true,focus=true,ok=true;
    int n=0,nc=0,writes=0,nwait=0,failWait=0;
    ULONGLONG t=0;
    ULONGLONG age(){return t;}
    bool waitBrief(DWORD ms){t+=ms;return ++nwait!=failWait;}
    bool released(){return up;}
    bool stable(){return focus;}
    Ime ime(){return nc++?comp2:comp1;}
    S read(){int i=n++;return i==0?first:i==1?second:i==2?post1:post2;}
    S current(){return final;}
    bool deliver(){++writes;return ok;}
};
// Exercise delivery only on a disposable control in this test executable. No foreground change.
bool testDelivery(){
    HWND host=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,L"STATIC",L"",WS_POPUP,0,0,160,50,
                                nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!host)return false;
    HWND ed=CreateWindowExW(0,L"EDIT",L"",WS_CHILD,0,0,135,22,host,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!ed){DestroyWindow(host);return false;}
    bool ok=!IsWindowVisible(ed)&&queueOneSpace(ed);
    MSG msg;
    while(PeekMessageW(&msg,ed,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}
    wchar_t v[4]={};
    ok=ok&&GetWindowTextW(ed,v,4)==1&&v[0]==L' ';
    DestroyWindow(host);
    return ok;
}
}
int wmain(){

    const wchar_t *n=L"和 Codex 一起工作",*c=L"ProseMirror ProseMirror-focused",
        *group=L"ComposerLayoutBody-uBBf1A ClippedBody-DZpZgs";
    REQUIRE(desktop::geometry(RECT{0,0,86,44}));
    REQUIRE(!desktop::geometry(RECT{90,0,176,44}));
    REQUIRE(!desktop::geometry(RECT{0,0,86,200}));
    REQUIRE(matches(n,c,L"Chrome",group,true,true));
    REQUIRE(matches(L"Work with Codex",c,L"Chrome",group,true,true));
    for(auto v:{L"ChatGPT",L"搜索",L"和 Codex 一起工作 ",L"输入框",L""})
        REQUIRE(!matches(v,c,L"Chrome",group,true,true));
    REQUIRE(!matches(n,c,L"Chrome",L"other",true,true));
    REQUIRE(!matches(n,L"ProseMirror",L"Chrome",group,true,true));
    REQUIRE(!matches(n,L"ProseMirror ProseMirror-focusedXXX",L"Chrome",group,true,true));
    REQUIRE(!matches(n,c,L"Chrome",group,true,false));
    REQUIRE(!matches(n,c,L"Chrome",group,false,true));
    REQUIRE(!matches(n,c,L"Edge",group,true,true));
    for(auto v:{L" ",L"\n\n",L" \n",L"我",L"我我",L"好好说话",L"\t",L"\u200b",L"\u3000",L"A",L"\r\n",L"\u00a0"})
        REQUIRE(classify(v,wcslen(v))!=S::Empty);
    REQUIRE(classify(nullptr,0)==S::Unknown);
    REQUIRE(classify(L"",0)==S::Empty);
    REQUIRE(classify(L"\n",1)==S::Empty);
    REQUIRE(classify(L" \n",2)==S::Space);
    REQUIRE(classify(L"有内容",3)==S::Draft);
    PressEdge edge;
    REQUIRE(!edge.change(false,0));REQUIRE(!edge.change(true,1));
    REQUIRE(!edge.change(true,30));REQUIRE(edge.change(false,80));
    REQUIRE(!edge.change(false,90));REQUIRE(!edge.change(true,91));
    REQUIRE(!edge.change(false,125));
    REQUIRE(!edge.change(true,800));REQUIRE(!edge.change(false,1600));
    REQUIRE(!edge.change(true,1900));edge.reject();REQUIRE(!edge.change(false,2000));
    REQUIRE(!edge.change(true,2800));edge.clear();REQUIRE(!edge.change(false,2850));
    edge.down=true;REQUIRE(!edge.change(false,3400));
    REQUIRE(!edge.change(true,3900));REQUIRE(edge.change(false,3999));
    RAWKEYBOARD k={};k.MakeCode=0x38;k.VKey=VK_MENU;
    REQUIRE(!physicalRightAlt(k));k.Flags=RI_KEY_E0;REQUIRE(physicalRightAlt(k));
    k.Flags|=RI_KEY_BREAK;REQUIRE(physicalRightAlt(k));k.VKey=VK_LMENU;REQUIRE(!physicalRightAlt(k));
    k.VKey=VK_RMENU;REQUIRE(physicalRightAlt(k));k.MakeCode=1;REQUIRE(!physicalRightAlt(k));
    k.VKey='A';REQUIRE(!physicalRightAlt(k));
    for(auto s:{S::Draft,S::Space,S::Unknown,S::Outside,S::Focus,S::Other}){
        Fake f;f.first=s;perform(f);REQUIRE(f.writes==0);
        f=Fake();f.second=s;perform(f);REQUIRE(f.writes==0);
        f=Fake();f.final=s;perform(f);REQUIRE(f.writes==0);
        f=Fake();f.post1=s;perform(f);REQUIRE(f.writes==1);
        f=Fake();f.post1=S::Empty;f.post2=s;perform(f);REQUIRE(f.writes==1);
    }
    for(auto comp:{Ime::Active,Ime::Unknown}){
        Fake f;f.comp1=comp;perform(f);REQUIRE(f.writes==0);
        f=Fake();f.comp2=comp;perform(f);REQUIRE(f.writes==0);
    }
    Fake f;
    f.t=212;REQUIRE(perform(f)==R::Late&&f.writes==0);
    f=Fake();f.focus=false;REQUIRE(perform(f)==R::Late&&f.writes==0);
    f=Fake();f.up=false;REQUIRE(perform(f)==R::OtherKey&&f.writes==0);
    f=Fake();f.ok=false;REQUIRE(perform(f)==R::Missed&&f.writes==1);
    f=Fake();f.post1=S::Empty;REQUIRE(perform(f)==R::Missed&&f.writes==1);
    f=Fake();f.post1=S::Empty;f.post2=S::Space;REQUIRE(perform(f)==R::Inserted&&f.writes==1);
    f=Fake();f.post1=S::Draft;REQUIRE(perform(f)==R::Changed&&f.writes==1);
    f=Fake();REQUIRE(perform(f)==R::Inserted&&f.writes==1);
    for(int w=1;w<=4;++w){
        f=Fake();f.failWait=w;f.post1=S::Empty;perform(f);REQUIRE(f.writes==(w<3?0:1));
    }
    Counts ct;ct.update(R::Inserted);ct.update(R::KeptDraft);ct.update(R::Stopped);
    REQUIRE(ct.verified==1 && ct.skipped==1 && ct.missed==0);
    REQUIRE(same(ct.recent,description(R::Inserted)));
    REQUIRE(testDelivery());
    REQUIRE(jobAllowed(400,0,true,false,false));
    REQUIRE(!jobAllowed(950,390,true,false,false));
    REQUIRE(!jobAllowed(2000,200,false,false,false));
    REQUIRE(!jobAllowed(2000,200,true,true,false));
    REQUIRE(!jobAllowed(2000,200,true,false,true));
    REQUIRE(jobAllowed(2000,200,true,false,false));
    REQUIRE(!fromDoubao(nullptr));
    printf("passed %d checks\n",tests);
    return 0;
}
