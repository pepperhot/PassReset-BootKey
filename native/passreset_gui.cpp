// passreset_gui.cpp — GUI Win32 NATIVE, theme "hacker" vert sur noir.
// Aucune dependance .NET/HTA/WSH : seulement user32/gdi32/kernel32 (WinPE de base).
// Modules : reset/unlock SAM, cle produit (DigitalProductId), infos systeme,
//           activation du compte Administrateur integre.
// Visuel volontairement tres visible (dissuasion : un usage malveillant se repere).
//
// Compile : g++ -O2 -static -static-libgcc -static-libstdc++ -mwindows passreset_gui.cpp -o passreset_gui.exe -lgdi32 -luser32

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <setupapi.h>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <cpuid.h>

// ===================== MOTEUR : ruche de registre =====================
struct Hive {
    std::vector<uint8_t> d; std::string path;
    bool load(const std::string& p){ path=p;
        HANDLE h=CreateFileA(p.c_str(),GENERIC_READ,FILE_SHARE_READ,0,OPEN_EXISTING,0,0);
        if(h==INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER sz; GetFileSizeEx(h,&sz); d.resize((size_t)sz.QuadPart);
        DWORD rd=0; BOOL ok=ReadFile(h,d.data(),(DWORD)d.size(),&rd,0); CloseHandle(h); return ok&&rd==d.size(); }
    bool save(){ HANDLE h=CreateFileA(path.c_str(),GENERIC_WRITE,0,0,OPEN_EXISTING,0,0);
        if(h==INVALID_HANDLE_VALUE) return false; DWORD wr=0; BOOL ok=WriteFile(h,d.data(),(DWORD)d.size(),&wr,0);
        CloseHandle(h); return ok&&wr==d.size(); }
    uint16_t u16(size_t p){uint16_t v;memcpy(&v,&d[p],2);return v;}
    uint32_t u32(size_t p){uint32_t v;memcpy(&v,&d[p],4);return v;}
    int32_t  i32(size_t p){int32_t v;memcpy(&v,&d[p],4);return v;}
    void put16(size_t p,uint16_t v){memcpy(&d[p],&v,2);}
    void put32(size_t p,uint32_t v){memcpy(&d[p],&v,4);}
    size_t rec(int32_t off){return 0x1000+(size_t)off+4;}
    size_t root(){return rec(i32(0x24));}
    std::string nkName(size_t nk){ uint16_t len=u16(nk+0x48),fl=u16(nk+0x02); std::string s;
        if(fl&0x20) s.assign((const char*)&d[nk+0x4C],len);
        else for(uint16_t i=0;i<len;i+=2) s.push_back((char)d[nk+0x4C+i]); return s; }
    void walk(size_t list,std::vector<size_t>&o){ char id[3]={(char)d[list],(char)d[list+1],0}; uint16_t c=u16(list+2);
        if(!strcmp(id,"lf")||!strcmp(id,"lh")) for(uint16_t i=0;i<c;i++) o.push_back(rec(i32(list+4+i*8)));
        else if(!strcmp(id,"li")) for(uint16_t i=0;i<c;i++) o.push_back(rec(i32(list+4+i*4)));
        else if(!strcmp(id,"ri")) for(uint16_t i=0;i<c;i++) walk(rec(i32(list+4+i*4)),o); }
    void subs(size_t nk,std::vector<size_t>&o){ int32_t n=i32(nk+0x14),off=i32(nk+0x1C); if(n<=0||off==-1) return; walk(rec(off),o); }
    bool ieq(const std::string&a,const std::string&b){ if(a.size()!=b.size())return false;
        for(size_t i=0;i<a.size();i++) if(tolower((unsigned char)a[i])!=tolower((unsigned char)b[i])) return false; return true; }
    size_t findSub(size_t nk,const std::string&n){ std::vector<size_t> ks; subs(nk,ks);
        for(size_t k:ks) if(ieq(nkName(k),n)) return k; return (size_t)-1; }
    size_t path4(const char*a,const char*b,const char*c,const char*e){ size_t x=root();
        const char* p[]={a,b,c,e}; for(int i=0;i<4;i++){ x=findSub(x,p[i]); if(x==(size_t)-1) return x; } return x; }
    bool value(size_t nk,const std::string&name,size_t&pos,size_t&len){ int32_t n=i32(nk+0x24),vl=i32(nk+0x28);
        if(n<=0||vl==-1) return false; size_t vlist=rec(vl);
        for(int32_t i=0;i<n;i++){ size_t vk=rec(i32(vlist+i*4)); uint16_t nl=u16(vk+0x02),fl=u16(vk+0x10); std::string vn;
            if(fl&1) vn.assign((const char*)&d[vk+0x14],nl); else for(uint16_t j=0;j<nl;j+=2) vn.push_back((char)d[vk+0x14+j]);
            if(!ieq(vn,name)) continue; uint32_t raw=u32(vk+0x04),off=u32(vk+0x08); len=raw&0x7FFFFFFF;
            if(raw&0x80000000u){ pos=vk+0x08; return true; } pos=rec((int32_t)off); return true; }
        return false; }
    std::wstring strValue(size_t nk,const std::string&name){ size_t p,l; if(!value(nk,name,p,l)||l<2) return L"";
        std::wstring s((const wchar_t*)&d[p], l/2); while(!s.empty()&&s.back()==0) s.pop_back(); return s; }
};
static const size_t V_NAME_OFF=0x0C,V_NAME_LEN=0x10,V_LM=0xA0,V_NT=0xAC,V_HDR=0xCC,F_ACB=0x38;
static const uint16_t ACB_DISABLED=0x0001,ACB_AUTOLOCK=0x0400,ACB_PWNOEXP=0x0200;
static const size_t F_PWDLASTSET=0x18;

struct UserRow { unsigned rid; std::string key; std::wstring name; bool admin; std::wstring state; };
struct Install { std::string sam; std::wstring label; };

static bool isRid(const std::string&s){ if(s.size()!=8) return false; for(char c:s) if(!isxdigit((unsigned char)c)) return false; return true; }
static std::string softPath(const std::string& sam){ // ...\config\SAM -> ...\config\SOFTWARE
    std::string s=sam; size_t p=s.rfind("SAM"); if(p!=std::string::npos) s=s.substr(0,p)+"SOFTWARE"; return s; }
static std::string sysPath(const std::string& sam){ std::string s=sam; size_t p=s.rfind("SAM"); if(p!=std::string::npos) s=s.substr(0,p)+"SYSTEM"; return s; }

static std::vector<Install> scanInstalls(){ std::vector<Install> v; DWORD m=GetLogicalDrives();
    for(char L='A';L<='Z';L++){ if(!(m&(1u<<(L-'A')))) continue; if(L=='X') continue;
        char sam[64]; wsprintfA(sam,"%c:\\Windows\\System32\\config\\SAM",L);
        DWORD a=GetFileAttributesA(sam); if(a==INVALID_FILE_ATTRIBUTES||(a&FILE_ATTRIBUTE_DIRECTORY)) continue;
        Install in; in.sam=sam; wchar_t lb[80]; wsprintfW(lb,L"%C:   (%S)",L,sam); in.label=lb; v.push_back(in); }
    return v; }

static std::vector<UserRow> listUsers(const std::string& sam, std::wstring& err){ std::vector<UserRow> v; Hive h;
    if(!h.load(sam)){ err=L"Lecture SAM impossible"; return v; }
    size_t u=h.path4("SAM","Domains","Account","Users"); if(u==(size_t)-1){ err=L"Users introuvable"; return v; }
    std::vector<size_t> ks; h.subs(u,ks);
    for(size_t k:ks){ std::string key=h.nkName(k); if(!isRid(key)) continue;
        UserRow r; r.rid=strtoul(key.c_str(),0,16); r.key=key; r.name=L"(inconnu)"; r.admin=(r.rid==500); r.state=L"actif";
        size_t vp,vl; if(h.value(k,"V",vp,vl)){ uint32_t off=h.u32(vp+V_NAME_OFF),len=h.u32(vp+V_NAME_LEN);
            if(len>0&&len<512) r.name.assign((const wchar_t*)&h.d[vp+V_HDR+off], len/2); }
        size_t fp,fl; if(h.value(k,"F",fp,fl)){ uint16_t acb=h.u16(fp+F_ACB); bool di=acb&ACB_DISABLED,lo=acb&ACB_AUTOLOCK;
            if(di&&lo) r.state=L"OFF+LOCK"; else if(di) r.state=L"DESACTIVE"; else if(lo) r.state=L"VERROUILLE"; }
        v.push_back(r); }
    return v; }

static bool blankPw(const std::string& sam,const std::string& key,std::wstring& msg){ Hive h; if(!h.load(sam)){msg=L"lecture SAM";return false;}
    size_t u=h.path4("SAM","Domains","Account","Users"); if(u==(size_t)-1){msg=L"Users introuvable";return false;}
    size_t nk=h.findSub(u,key); if(nk==(size_t)-1){msg=L"compte introuvable";return false;}
    size_t vp,vl; if(!h.value(nk,"V",vp,vl)){msg=L"valeur V introuvable";return false;}
    h.put32(vp+V_LM,0); h.put32(vp+V_NT,0); if(!h.save()){msg=L"ecriture SAM echouee";return false;}
    msg=L"Mot de passe mis a blanc"; return true; }
static bool unlockAcc(const std::string& sam,const std::string& key,std::wstring& msg){ Hive h; if(!h.load(sam)){msg=L"lecture SAM";return false;}
    size_t u=h.path4("SAM","Domains","Account","Users"); if(u==(size_t)-1){msg=L"Users introuvable";return false;}
    size_t nk=h.findSub(u,key); if(nk==(size_t)-1){msg=L"compte introuvable";return false;}
    size_t fp,fl; if(!h.value(nk,"F",fp,fl)){msg=L"valeur F introuvable";return false;}
    uint16_t acb=h.u16(fp+F_ACB),b=acb; acb&=~(ACB_DISABLED|ACB_AUTOLOCK); h.put16(fp+F_ACB,acb);
    if(!h.save()){msg=L"ecriture SAM echouee";return false;}
    wchar_t m[96]; wsprintfW(m,L"ACB 0x%04X -> 0x%04X (actif)",b,acb); msg=m; return true; }
static bool neverExpire(const std::string& sam,const std::string& key,std::wstring& msg){ Hive h; if(!h.load(sam)){msg=L"lecture SAM";return false;}
    size_t u=h.path4("SAM","Domains","Account","Users"); if(u==(size_t)-1){msg=L"Users introuvable";return false;}
    size_t nk=h.findSub(u,key); if(nk==(size_t)-1){msg=L"compte introuvable";return false;}
    size_t fp,fl; if(!h.value(nk,"F",fp,fl)){msg=L"valeur F introuvable";return false;}
    uint16_t acb=h.u16(fp+F_ACB),b=acb; acb&=~(ACB_DISABLED|ACB_AUTOLOCK); acb|=ACB_PWNOEXP; h.put16(fp+F_ACB,acb);
    uint64_t pls; memcpy(&pls,&h.d[fp+F_PWDLASTSET],8);               // "doit changer a la prochaine connexion" : pwdLastSet==0
    if(pls==0){ FILETIME ft; GetSystemTimeAsFileTime(&ft); uint64_t now=((uint64_t)ft.dwHighDateTime<<32)|ft.dwLowDateTime; memcpy(&h.d[fp+F_PWDLASTSET],&now,8); }
    if(!h.save()){msg=L"ecriture SAM echouee";return false;}
    wchar_t m[112]; wsprintfW(m,L"ACB 0x%04X -> 0x%04X (verrou leve, mdp sans expiration)",b,acb); msg=m; return true; }

// ---- MODULE : cle produit (DigitalProductId) ----
static std::wstring decodeKey(const uint8_t* dpid,size_t len){
    if(len<67) return L"(non trouvee)";
    const char* ch="BCDFGHJKMPQRTVWXY2346789"; int pid[15]; for(int i=0;i<15;i++) pid[i]=dpid[52+i];
    int isWin8=(pid[14]/6)&1; pid[14]=(pid[14]&0xF7)|((isWin8&2)<<2);
    std::string out; int last=0;
    for(int i=24;i>=0;--i){ int c=0; for(int j=14;j>=0;--j){ c=c*256+pid[j]; pid[j]=c/24; c%=24; } out=std::string(1,ch[c])+out; last=c; }
    if(isWin8){ out.erase(0,1); out=out.substr(0,last)+"N"+out.substr(last); }
    std::string k; for(size_t i=0;i<out.size();++i){ if(i&&i%5==0) k+='-'; k+=out[i]; }
    return std::wstring(k.begin(),k.end()); }
static std::wstring productKey(const std::string& sam){ Hive h; if(!h.load(softPath(sam))) return L"SOFTWARE illisible";
    size_t cv=h.path4("Microsoft","Windows NT","CurrentVersion",0); // path4 ignore le 4e si 0 ? non -> gerer
    (void)cv; return L""; }

// ===================== GUI =====================
#define ID_WINS   1001
#define ID_SCAN   1002
#define ID_USERS  1003
#define ID_BLANK  1004
#define ID_UNLOCK 1005
#define ID_ALL    1006
#define ID_KEY    1011
#define ID_SYSINFO 1012
#define ID_ADMIN  1013
#define ID_SPEC   1014
#define ID_NOEXP  1015
#define ID_REPORT 1016
#define ID_SETPW  1017
#define ID_RCMD   1007
#define ID_REBOOT 1008
#define ID_OFF    1009
#define ID_LOG    1010

// couleurs theme hacker
static const COLORREF BG=RGB(2,10,4), PANEL=RGB(0,8,2), GREEN=RGB(0,255,65), DIM=RGB(0,160,70), REDC=RGB(255,70,50);
static HWND hWins,hUsers,hLog,hStatus;
static std::vector<Install> g_inst; static std::vector<UserRow> g_users;
static HBRUSH hbrBg,hbrPanel; static HFONT hMono,hBig;

static void logln(const std::wstring& s){ int n=GetWindowTextLengthW(hLog); SendMessageW(hLog,EM_SETSEL,n,n);
    std::wstring l=s+L"\r\n"; SendMessageW(hLog,EM_REPLACESEL,FALSE,(LPARAM)l.c_str()); }
static void setStatus(const std::wstring& s){ SetWindowTextW(hStatus,s.c_str()); }

static void doScan(){ SendMessageW(hWins,CB_RESETCONTENT,0,0); g_inst=scanInstalls();
    for(auto&i:g_inst) SendMessageW(hWins,CB_ADDSTRING,0,(LPARAM)i.label.c_str());
    if(!g_inst.empty()){ SendMessageW(hWins,CB_SETCURSEL,0,0); logln(L"[+] Cible(s): "+std::to_wstring(g_inst.size())); }
    else logln(L"[!] Aucune installation Windows."); }
static std::string curSam(){ int i=(int)SendMessageW(hWins,CB_GETCURSEL,0,0); if(i<0||i>=(int)g_inst.size()) return ""; return g_inst[i].sam; }

static void doList(){ std::string sam=curSam(); if(sam.empty()) return; SendMessageW(hUsers,LB_RESETCONTENT,0,0);
    std::wstring err; g_users=listUsers(sam,err); if(!err.empty()){ logln(L"[!] "+err); return; }
    for(auto&u:g_users){ wchar_t line[256]; wsprintfW(line,L"%-6u  %-22s  %-6s  %s",u.rid,u.name.c_str(),u.admin?L"ADMIN":L"",u.state.c_str());
        SendMessageW(hUsers,LB_ADDSTRING,0,(LPARAM)line); }
    logln(L"[+] "+std::to_wstring(g_users.size())+L" compte(s)."); setStatus(std::to_wstring(g_users.size())+L" COMPTE(S) // SELECTIONNE PUIS ACTION"); }

static UserRow* selUser(){ int i=(int)SendMessageW(hUsers,LB_GETCURSEL,0,0); if(i<0||i>=(int)g_users.size()) return 0; return &g_users[i]; }

static void doAction(bool blank,bool unlock,const wchar_t* what){ std::string sam=curSam(); if(sam.empty()){ MessageBoxW(0,L"Choisis une cible.",L"",MB_OK); return; }
    UserRow* u=selUser(); if(!u){ MessageBoxW(0,L"Choisis un compte.",L"",MB_OK); return; }
    std::wstring q=std::wstring(L"Appliquer : ")+what+L"\nsur \""+u->name+L"\" ?"; if(MessageBoxW(0,q.c_str(),L"Confirmer",MB_YESNO|MB_ICONWARNING)!=IDYES) return;
    std::wstring msg; bool ok=true;
    if(blank){ ok&=blankPw(sam,u->key,msg); logln(L"    > "+msg); }
    if(unlock){ ok&=unlockAcc(sam,u->key,msg); logln(L"    > "+msg); }
    logln(std::wstring(L"[")+(ok?L"OK":L"KO")+L"] "+what+L" : "+u->name); doList(); }

static void doAdmin(){ std::string sam=curSam(); if(sam.empty()){ MessageBoxW(0,L"Choisis une cible.",L"",MB_OK); return; }
    if(MessageBoxW(0,L"Activer + vider le mdp du compte Administrateur integre (RID 500) ?",L"Confirmer",MB_YESNO|MB_ICONWARNING)!=IDYES) return;
    std::wstring m1,m2; bool ok=blankPw(sam,"000001F4",m1); ok&=unlockAcc(sam,"000001F4",m2);
    logln(L"    > "+m1); logln(L"    > "+m2); logln(std::wstring(L"[")+(ok?L"OK":L"KO")+L"] Administrateur integre active"); doList(); }

static void doKey(){ std::string sam=curSam(); if(sam.empty()){ MessageBoxW(0,L"Choisis une cible.",L"",MB_OK); return; }
    Hive h; if(!h.load(softPath(sam))){ logln(L"[!] SOFTWARE illisible"); return; }
    size_t cv=h.findSub(h.findSub(h.findSub(h.root(),"Microsoft"),"Windows NT"),"CurrentVersion");
    if(cv==(size_t)-1){ logln(L"[!] CurrentVersion introuvable"); return; }
    std::wstring prod=h.strValue(cv,"ProductName");
    size_t p,l; std::wstring key=L"(non trouvee)";
    if(h.value(cv,"DigitalProductId",p,l)) key=decodeKey(&h.d[p],l);
    logln(L"[KEY] "+(prod.empty()?L"Windows":prod)); logln(L"      "+key); }

static void doSysInfo(){ std::string sam=curSam(); if(sam.empty()){ MessageBoxW(0,L"Choisis une cible.",L"",MB_OK); return; }
    Hive h; if(!h.load(softPath(sam))){ logln(L"[!] SOFTWARE illisible"); return; }
    size_t cv=h.findSub(h.findSub(h.findSub(h.root(),"Microsoft"),"Windows NT"),"CurrentVersion");
    if(cv==(size_t)-1){ logln(L"[!] CurrentVersion introuvable"); return; }
    logln(L"[SYS] "+h.strValue(cv,"ProductName"));
    std::wstring b=h.strValue(cv,"CurrentBuild"); if(b.empty()) b=h.strValue(cv,"CurrentBuildNumber");
    logln(L"      Build   : "+b);
    logln(L"      Edition : "+h.strValue(cv,"EditionID"));
    logln(L"      Owner   : "+h.strValue(cv,"RegisteredOwner")); }

// ---- MODULE : specs materiel de la machine (natif : CPUID, SMBIOS, memoire, disques) ----
static std::wstring A2W(const char* s){ if(!s||!*s) return L""; int n=MultiByteToWideChar(CP_ACP,0,s,-1,0,0); std::wstring w(n>0?n-1:0,0); if(n>0) MultiByteToWideChar(CP_ACP,0,s,-1,&w[0],n); return w; }
static std::wstring goStr(unsigned long long by){ unsigned long long mb=by>>20; unsigned gb=(unsigned)(mb>>10); unsigned t=(unsigned)(((mb%1024)*10)>>10); wchar_t b[32]; wsprintfW(b,L"%u.%u Go",gb,t); return b; }
static std::wstring cpuBrand(){ unsigned a,b,c,d; char buf[49]={0};
    if(!__get_cpuid(0x80000000,&a,&b,&c,&d)||a<0x80000004) return L"(CPU inconnu)";
    unsigned* p=(unsigned*)buf; __get_cpuid(0x80000002,&p[0],&p[1],&p[2],&p[3]);
    __get_cpuid(0x80000003,&p[4],&p[5],&p[6],&p[7]); __get_cpuid(0x80000004,&p[8],&p[9],&p[10],&p[11]);
    char* s=buf; while(*s==' ') s++;
    std::string cl(s); size_t q;                       // nettoyage : (R) (TM) espaces doubles
    while((q=cl.find("(R)"))!=std::string::npos) cl.erase(q,3);
    while((q=cl.find("(TM)"))!=std::string::npos) cl.erase(q,4);
    while((q=cl.find("  "))!=std::string::npos) cl.erase(q,1);
    while(!cl.empty()&&cl.back()==' ') cl.pop_back();
    return A2W(cl.c_str()); }
struct Smb{ std::wstring manuf,product,biosV,biosVer; };
static Smb readSMBIOS(){ Smb r; UINT sz=GetSystemFirmwareTable('RSMB',0,0,0); if(sz<8) return r;
    std::vector<BYTE> buf(sz); if(GetSystemFirmwareTable('RSMB',0,buf.data(),sz)!=sz) return r;
    DWORD tlen; memcpy(&tlen,&buf[4],4); BYTE* p=&buf[8]; BYTE* end=&buf[0]+sz;
    if((size_t)8+tlen<=sz) end=&buf[8]+tlen;
    while(p+4<=end){ BYTE type=p[0],len=p[1]; if(len<4) break; BYTE* strs=p+len;
        auto gs=[&](int idx)->std::wstring{ if(idx==0) return L""; BYTE* s=strs; int i=1; while(s<end&&*s){ if(i==idx) return A2W((char*)s); s+=strlen((char*)s)+1; i++; } return L""; };
        if(type==0){ r.biosV=gs(p[4]); r.biosVer=gs(p[5]); } else if(type==1){ r.manuf=gs(p[4]); r.product=gs(p[5]); }
        BYTE* s=strs; while(s<end-1&&(s[0]||s[1])) s++; s+=2; p=s; if(type==127) break; }
    return r; }
static std::wstring gpuName(){ // SetupAPI : nom materiel reel (marche meme en WinPE, sans pilote)
    const GUID disp={0x4d36e968,0xe325,0x11ce,{0xbf,0xc1,0x08,0x00,0x2b,0xe1,0x03,0x18}};
    HDEVINFO h=SetupDiGetClassDevsW(&disp,0,0,DIGCF_PRESENT); if(h==INVALID_HANDLE_VALUE) return L"?";
    SP_DEVINFO_DATA d; d.cbSize=sizeof d; std::wstring res;
    for(DWORD i=0; SetupDiEnumDeviceInfo(h,i,&d); i++){ wchar_t b[256]=L"";
        if(SetupDiGetDeviceRegistryPropertyW(h,&d,SPDRP_FRIENDLYNAME,0,(PBYTE)b,sizeof b,0)||SetupDiGetDeviceRegistryPropertyW(h,&d,SPDRP_DEVICEDESC,0,(PBYTE)b,sizeof b,0))
            if(b[0]){ if(!res.empty()) res+=L" / "; res+=b; } }
    SetupDiDestroyDeviceInfoList(h); return res.empty()?L"?":res; }
static void netLines(std::vector<std::wstring>& out){ // IP Helper : nom + MAC + IPv4
    ULONG sz=0, fl=GAA_FLAG_SKIP_DNS_SERVER|GAA_FLAG_SKIP_MULTICAST|GAA_FLAG_SKIP_ANYCAST;
    GetAdaptersAddresses(AF_UNSPEC,fl,0,0,&sz); if(!sz) return;
    std::vector<BYTE> buf(sz); IP_ADAPTER_ADDRESSES* a=(IP_ADAPTER_ADDRESSES*)buf.data();
    if(GetAdaptersAddresses(AF_UNSPEC,fl,0,a,&sz)!=NO_ERROR) return;
    for(; a; a=a->Next){ if(a->IfType==IF_TYPE_SOFTWARE_LOOPBACK||a->PhysicalAddressLength==0) continue;
        wchar_t mac[48]=L""; for(ULONG i=0;i<a->PhysicalAddressLength;i++){ wchar_t hx[8]; wsprintfW(hx,i?L"-%02X":L"%02X",a->PhysicalAddress[i]); wcscat(mac,hx); }
        std::wstring ip; for(IP_ADAPTER_UNICAST_ADDRESS* u=a->FirstUnicastAddress;u;u=u->Next)
            if(u->Address.lpSockaddr->sa_family==AF_INET){ BYTE* o=(BYTE*)&((sockaddr_in*)u->Address.lpSockaddr)->sin_addr; wchar_t ib[32]; wsprintfW(ib,L"%u.%u.%u.%u",o[0],o[1],o[2],o[3]); ip=ib; break; }
        std::wstring nm=a->FriendlyName?a->FriendlyName:L"?";
        std::wstring line=L"     "+nm+L"  MAC "+mac; if(!ip.empty()) line+=L"  IP "+ip; else if(a->OperStatus!=IfOperStatusUp) line+=L"  (hors ligne)";
        out.push_back(line); } }
static void doSpec(){
    logln(L"");
    logln(L"  +----------------------------------------------------------+");
    logln(L"  |  SPEC PC   //   machine ou la cle est bootee              |");
    logln(L"  +----------------------------------------------------------+");
    wchar_t cn[256]=L""; DWORD cl=256; GetComputerNameW(cn,&cl);
    Smb sm=readSMBIOS();
    typedef BOOL(WINAPI* PGFT)(int*); PGFT gft=(PGFT)GetProcAddress(GetModuleHandleW(L"kernel32"),"GetFirmwareType");
    int ft=0; const wchar_t* fw=L"?"; if(gft&&gft(&ft)) fw=ft==2?L"UEFI":ft==1?L"BIOS (Legacy)":L"?";
    SYSTEM_INFO si; GetNativeSystemInfo(&si);
    const wchar_t* arch=si.wProcessorArchitecture==9?L"x64":si.wProcessorArchitecture==12?L"ARM64":si.wProcessorArchitecture==0?L"x86":L"?";
    MEMORYSTATUSEX ms; ms.dwLength=sizeof ms; GlobalMemoryStatusEx(&ms);
    logln(std::wstring(L"   Nom      : ")+cn);
    if(!(sm.manuf.empty()&&sm.product.empty())) logln(L"   Machine  : "+sm.manuf+L" "+sm.product);
    if(!sm.biosV.empty()) logln(L"   BIOS     : "+sm.biosV+L" "+sm.biosVer+L"  ("+fw+L")"); else logln(std::wstring(L"   Firmware : ")+fw);
    wchar_t cpu[200]; wsprintfW(cpu,L"   CPU      : %s  (%u threads, %s)",cpuBrand().c_str(),si.dwNumberOfProcessors,arch); logln(cpu);
    logln(L"   GPU      : "+gpuName());
    logln(L"   RAM      : "+goStr(ms.ullTotalPhys));
    std::vector<std::wstring> nets; netLines(nets);
    logln(L"   Reseau   :"); if(nets.empty()) logln(L"     (aucune carte active)"); else for(auto& n:nets) logln(n);
    logln(L"   Disques  :"); DWORD m=GetLogicalDrives();
    for(char Lx='A';Lx<='Z';Lx++){ if(!(m&(1u<<(Lx-'A')))) continue;
        wchar_t root[4]={(wchar_t)Lx,L':',L'\\',0}; UINT dt=GetDriveTypeW(root);
        if(dt!=DRIVE_FIXED&&dt!=DRIVE_REMOVABLE) continue;
        ULARGE_INTEGER tot={}, fre={}; GetDiskFreeSpaceExW(root,0,&tot,&fre);
        if(tot.QuadPart==0 && dt==DRIVE_REMOVABLE) continue; // lecteur amovible sans media
        wchar_t lab[64]=L"",fs[16]=L""; GetVolumeInformationW(root,lab,64,0,0,0,fs,16);
        std::wstring line=L"     "; line+=(wchar_t)Lx; line+=L":  "+goStr(tot.QuadPart)+L"  "+(fs[0]?fs:L"?")+L"  (libre "+goStr(fre.QuadPart)+L")";
        if(lab[0]) line+=std::wstring(L"  [")+lab+L"]"; if(dt==DRIVE_REMOVABLE) line+=L"  (amovible)";
        logln(line); }
    logln(L"  +----------------------------------------------------------+");
}

// ---- MODULE : lever verrouillage + mot de passe sans expiration ----
static void doNeverExpire(){ std::string sam=curSam(); if(sam.empty()){ MessageBoxW(0,L"Choisis une cible.",L"",MB_OK); return; }
    UserRow* usr=selUser(); if(!usr){ MessageBoxW(0,L"Choisis un compte.",L"",MB_OK); return; }
    if(MessageBoxW(0,(std::wstring(L"Lever le verrou + mot de passe sans expiration sur \"")+usr->name+L"\" ?").c_str(),L"Confirmer",MB_YESNO|MB_ICONWARNING)!=IDYES) return;
    std::wstring m; bool ok=neverExpire(sam,usr->key,m); logln(L"    > "+m);
    logln(std::wstring(L"[")+(ok?L"OK":L"KO")+L"] anti-expiration : "+usr->name); doList(); }

// ---- MODULE : export du rapport (.txt) sur la cle ----
static std::string reportDir(){ DWORD m=GetLogicalDrives();        // 1er lecteur amovible avec media, sinon dossier de l'exe
    for(char L='A';L<='Z';L++){ if(!(m&(1u<<(L-'A')))) continue; char r[4]={L,':','\\',0};
        if(GetDriveTypeA(r)==DRIVE_REMOVABLE){ ULARGE_INTEGER t={},f={}; if(GetDiskFreeSpaceExA(r,0,&t,&f)&&t.QuadPart>0) return std::string(r); } }
    char ex[MAX_PATH]; GetModuleFileNameA(0,ex,MAX_PATH); std::string s=ex; size_t p=s.rfind('\\'); return p==std::string::npos?std::string(".\\"):s.substr(0,p+1); }
static void doReport(){ SYSTEMTIME st; GetLocalTime(&st);
    char fn[128]; wsprintfA(fn,"PassReset-rapport-%04u%02u%02u-%02u%02u%02u.txt",st.wYear,st.wMonth,st.wDay,st.wHour,st.wMinute,st.wSecond);
    std::string full=reportDir()+fn;
    std::wstring body=L"==== PASSWORD RESET BOOTKEY - RAPPORT ====\r\n";
    wchar_t when[80]; wsprintfW(when,L"Date : %04u-%02u-%02u %02u:%02u:%02u\r\n\r\n",st.wYear,st.wMonth,st.wDay,st.wHour,st.wMinute,st.wSecond); body+=when;
    body+=L"----- COMPTES (cible courante) -----\r\n";
    if(g_users.empty()) body+=L"(aucun / lancer SCAN)\r\n";
    else for(auto& usr:g_users){ wchar_t l[300]; wsprintfW(l,L"RID %-6u  %-24s  %-6s  %s\r\n",usr.rid,usr.name.c_str(),usr.admin?L"ADMIN":L"",usr.state.c_str()); body+=l; }
    body+=L"\r\n----- JOURNAL -----\r\n";
    int n=GetWindowTextLengthW(hLog); std::wstring jr(n,0); if(n>0) GetWindowTextW(hLog,&jr[0],n+1); body+=jr; body+=L"\r\n";
    int u=WideCharToMultiByte(CP_UTF8,0,body.c_str(),-1,0,0,0,0); std::string utf(u>0?u-1:0,0); if(u>0) WideCharToMultiByte(CP_UTF8,0,body.c_str(),-1,&utf[0],u,0,0);
    HANDLE hf=CreateFileA(full.c_str(),GENERIC_WRITE,0,0,CREATE_ALWAYS,0,0);
    if(hf==INVALID_HANDLE_VALUE){ logln(L"[!] Ecriture rapport impossible dans "+A2W(full.c_str())); return; }
    const unsigned char bom[3]={0xEF,0xBB,0xBF}; DWORD wr; WriteFile(hf,bom,3,&wr,0); WriteFile(hf,utf.data(),(DWORD)utf.size(),&wr,0); CloseHandle(hf);
    logln(L"[RAPPORT] enregistre : "+A2W(full.c_str())); setStatus(L"RAPPORT ENREGISTRE"); }

static HWND mk(const wchar_t* cls,const wchar_t* txt,DWORD st,int x,int y,int w,int h,HWND p,int id,HFONT f){
    HWND c=CreateWindowExW(0,cls,txt,WS_CHILD|WS_VISIBLE|st,x,y,w,h,p,(HMENU)(INT_PTR)id,0,0);
    SendMessageW(c,WM_SETFONT,(WPARAM)(f?f:hMono),TRUE); return c; }

static const wchar_t* SKULL=
L"        ______\r\n"
L"     .-'      '-.\r\n"
L"    / .==.  .==. \\\r\n"
L"    |(    )(    )|\r\n"
L"    | '=='  '=='  |\r\n"
L"    |    .----.   |\r\n"
L"    (    |####|   )\r\n"
L"     '._ '----' _.'\r\n"
L"        '------'\r\n";

static COLORREF accentFor(int id){ if(id==ID_BLANK||id==ID_OFF) return REDC; return GREEN; }

static LRESULT CALLBACK WndProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp){
    switch(msg){
    case WM_CREATE:{
        mk(L"STATIC",SKULL,SS_LEFT,14,8,230,150,hwnd,0,hMono);
        mk(L"STATIC",L"root@bootkey:~#  PASSWORD RESET BOOTKEY",SS_LEFT,250,16,700,26,hwnd,0,hBig);
        mk(L"STATIC",L"[ ACCES SYSTEME // OUTIL DE MAINTENANCE // USAGE AUTORISE UNIQUEMENT ]",SS_LEFT,252,46,760,20,hwnd,0,hMono);
        mk(L"STATIC",L"[1] CIBLE WINDOWS",SS_LEFT,14,168,300,18,hwnd,0,hMono);
        hWins=mk(L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_VSCROLL,14,188,430,240,hwnd,ID_WINS,hMono);
        mk(L"BUTTON",L"[ SCAN ]",BS_OWNERDRAW,452,186,120,26,hwnd,ID_SCAN,hMono);
        mk(L"STATIC",L"[2] COMPTES  RID / USER / ADMIN / ETAT",SS_LEFT,14,222,420,18,hwnd,0,hMono);
        hUsers=mk(L"LISTBOX",L"",LBS_NOTIFY|WS_VSCROLL|WS_BORDER,14,242,560,230,hwnd,ID_USERS,hMono);
        mk(L"STATIC",L"[3] ACTION SUR LE COMPTE",SS_LEFT,14,480,300,18,hwnd,0,hMono);
        mk(L"BUTTON",L"[ MDP A BLANC ]",BS_OWNERDRAW,14,500,145,30,hwnd,ID_BLANK,hMono);
        mk(L"BUTTON",L"[ DEVERROUILLER ]",BS_OWNERDRAW,163,500,160,30,hwnd,ID_UNLOCK,hMono);
        mk(L"BUTTON",L"[ TOUT ]",BS_OWNERDRAW,327,500,78,30,hwnd,ID_ALL,hMono);
        mk(L"BUTTON",L"[ NE PAS EXPIRER ]",BS_OWNERDRAW,409,500,198,30,hwnd,ID_NOEXP,hMono);
        mk(L"STATIC",L"[4] MODULES",SS_LEFT,14,540,300,18,hwnd,0,hMono);
        mk(L"BUTTON",L"[ CLE PRODUIT ]",BS_OWNERDRAW,14,560,145,30,hwnd,ID_KEY,hMono);
        mk(L"BUTTON",L"[ INFOS SYS ]",BS_OWNERDRAW,164,560,145,30,hwnd,ID_SYSINFO,hMono);
        mk(L"BUTTON",L"[ ACTIVER ADMIN ]",BS_OWNERDRAW,314,560,145,30,hwnd,ID_ADMIN,hMono);
        mk(L"BUTTON",L"[ SPEC PC ]",BS_OWNERDRAW,464,560,145,30,hwnd,ID_SPEC,hMono);
        mk(L"BUTTON",L"[ RAPPORT ]",BS_OWNERDRAW,14,595,145,28,hwnd,ID_REPORT,hMono);
        mk(L"STATIC",L">> JOURNAL",SS_LEFT,620,168,200,18,hwnd,0,hMono);
        hLog=mk(L"EDIT",L"",ES_MULTILINE|ES_READONLY|WS_VSCROLL|WS_BORDER,620,188,390,402,hwnd,ID_LOG,hMono);
        hStatus=mk(L"STATIC",L"PRET.",SS_LEFT,14,600,560,18,hwnd,0,hMono);
        mk(L"BUTTON",L"[ CMD ]",BS_OWNERDRAW,620,598,110,28,hwnd,ID_RCMD,hMono);
        mk(L"BUTTON",L"[ REBOOT ]",BS_OWNERDRAW,740,598,120,28,hwnd,ID_REBOOT,hMono);
        mk(L"BUTTON",L"[ SHUTDOWN ]",BS_OWNERDRAW,870,598,140,28,hwnd,ID_OFF,hMono);
        return 0; }
    case WM_SIZE:{                                  // le journal remplit la fenetre (plus de debordement / vide)
        if(!hLog) break;
        int W=LOWORD(lp), H=HIWORD(lp);
        int jx=620, jy=188, mR=22, by=H-42;
        MoveWindow(hLog, jx, jy, (W-jx-mR), (by-14-jy), TRUE);
        MoveWindow(GetDlgItem(hwnd,ID_RCMD),   jx,     by, 110,28, TRUE);
        MoveWindow(GetDlgItem(hwnd,ID_REBOOT), jx+120, by, 120,28, TRUE);
        MoveWindow(GetDlgItem(hwnd,ID_OFF),    jx+250, by, 140,28, TRUE);
        if(hStatus) MoveWindow(hStatus, 14, by+4, 560, 18, TRUE);
        return 0; }
    case WM_COMMAND:{ int id=LOWORD(wp);
        if(id==ID_SCAN){ doScan(); doList(); }
        else if(id==ID_WINS&&HIWORD(wp)==CBN_SELCHANGE) doList();
        else if(id==ID_BLANK) doAction(true,false,L"mdp a blanc");
        else if(id==ID_UNLOCK) doAction(false,true,L"deverrouillage");
        else if(id==ID_ALL) doAction(true,true,L"blanc + deverr.");
        else if(id==ID_KEY) doKey();
        else if(id==ID_SYSINFO) doSysInfo();
        else if(id==ID_ADMIN) doAdmin();
        else if(id==ID_SPEC) doSpec();
        else if(id==ID_NOEXP) doNeverExpire();
        else if(id==ID_REPORT) doReport();
        else if(id==ID_RCMD) ShellExecuteW(0,0,L"cmd.exe",0,0,SW_SHOW);
        else if(id==ID_REBOOT){ if(MessageBoxW(0,L"Redemarrer ?",L"",MB_YESNO)==IDYES){ STARTUPINFOW si={sizeof si}; PROCESS_INFORMATION pi; wchar_t c[]=L"wpeutil reboot"; CreateProcessW(0,c,0,0,0,0,0,0,&si,&pi);} }
        else if(id==ID_OFF){ if(MessageBoxW(0,L"Eteindre ?",L"",MB_YESNO)==IDYES){ STARTUPINFOW si={sizeof si}; PROCESS_INFORMATION pi; wchar_t c[]=L"wpeutil shutdown"; CreateProcessW(0,c,0,0,0,0,0,0,&si,&pi);} }
        return 0; }
    case WM_DRAWITEM:{ DRAWITEMSTRUCT* di=(DRAWITEMSTRUCT*)lp; COLORREF acc=accentFor(di->CtlID);
        HDC dc=di->hDC; RECT rc=di->rcItem; bool down=di->itemState&ODS_SELECTED;
        HBRUSH fb=CreateSolidBrush(down?RGB(0,40,14):PANEL); FillRect(dc,&rc,fb); DeleteObject(fb);
        HPEN pen=CreatePen(PS_SOLID,1,acc); HGDIOBJ op=SelectObject(dc,pen); HGDIOBJ ob=SelectObject(dc,GetStockObject(NULL_BRUSH));
        Rectangle(dc,rc.left,rc.top,rc.right,rc.bottom); SelectObject(dc,op); SelectObject(dc,ob); DeleteObject(pen);
        SetBkMode(dc,TRANSPARENT); SetTextColor(dc,acc); HGDIOBJ of=SelectObject(dc,hMono);
        wchar_t t[80]; GetWindowTextW(di->hwndItem,t,80); DrawTextW(dc,t,-1,&rc,DT_CENTER|DT_VCENTER|DT_SINGLELINE); SelectObject(dc,of);
        return TRUE; }
    case WM_CTLCOLORSTATIC:{ HDC dc=(HDC)wp; SetTextColor(dc,GREEN); SetBkColor(dc,BG); return (LRESULT)hbrBg; }
    case WM_CTLCOLORLISTBOX: case WM_CTLCOLOREDIT:{ HDC dc=(HDC)wp; SetTextColor(dc,GREEN); SetBkColor(dc,PANEL); return (LRESULT)hbrPanel; }
    case WM_ERASEBKGND:{ RECT r; GetClientRect(hwnd,&r); FillRect((HDC)wp,&r,hbrBg); return 1; }
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}

int WINAPI WinMain(HINSTANCE hi,HINSTANCE,LPSTR,int){
    hbrBg=CreateSolidBrush(BG); hbrPanel=CreateSolidBrush(PANEL);
    hMono=CreateFontW(-15,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,FIXED_PITCH,L"Consolas");
    hBig =CreateFontW(-22,0,0,0,FW_BOLD,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,FIXED_PITCH,L"Consolas");
    WNDCLASSW wc={0}; wc.lpfnWndProc=WndProc; wc.hInstance=hi; wc.lpszClassName=L"PassResetWin";
    wc.hCursor=LoadCursor(0,IDC_ARROW); wc.hbrBackground=hbrBg; RegisterClassW(&wc);
    HWND w=CreateWindowExW(0,L"PassResetWin",L"PASSWORD RESET BOOTKEY",
        WS_OVERLAPPEDWINDOW&~WS_THICKFRAME&~WS_MAXIMIZEBOX,CW_USEDEFAULT,CW_USEDEFAULT,1040,680,0,0,hi,0);
    ShowWindow(w,SW_SHOWMAXIMIZED); UpdateWindow(w);
    logln(L"root@bootkey:~# init moteur SAM... OK"); logln(L"root@bootkey:~# scan des cibles...");
    doScan(); doList();
    MSG m; while(GetMessageW(&m,0,0,0)>0){ if(!IsDialogMessageW(w,&m)){ TranslateMessage(&m); DispatchMessageW(&m);} }
    return 0;
}
