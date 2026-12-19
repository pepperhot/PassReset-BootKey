// passreset.cpp — moteur SAM natif (CLI) pour la cle bootable.
// Reconstruit depuis le reverse de RecoverySuiteDll :
//   - "blank"  : longueurs de hash LM/NT a 0 dans la valeur V (mot de passe vide)
//   - "unlock" : efface ACB_DISABLED + ACB_AUTOLOCK dans la valeur F
// Lecteur/editeur minimal de ruche de registre ("regf"). Aucune dependance .NET.
//
// Usage :
//   passreset scan                         -> JSON des installations Windows (ruche SAM trouvee)
//   passreset list   "<SAM>"               -> JSON des comptes
//   passreset blank  "<SAM>" <RIDhex8>     -> met le mot de passe a blanc
//   passreset unlock "<SAM>" <RIDhex8>     -> deverrouille / active le compte
//
// Sortie : toujours du JSON sur stdout.

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <setupapi.h>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <cpuid.h>

static std::vector<uint8_t> g;   // contenu de la ruche
static std::string g_path;       // chemin de la ruche

// ---------- fichier ----------
static bool readAll(const char* path, std::vector<uint8_t>& out) {
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz; GetFileSizeEx(h, &sz);
    out.resize((size_t)sz.QuadPart);
    DWORD rd = 0; BOOL ok = ReadFile(h, out.data(), (DWORD)out.size(), &rd, nullptr);
    CloseHandle(h);
    return ok && rd == out.size();
}
static bool writeAll(const char* path, const std::vector<uint8_t>& d) {
    HANDLE h = CreateFileA(path, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD wr = 0; BOOL ok = WriteFile(h, d.data(), (DWORD)d.size(), &wr, nullptr);
    CloseHandle(h);
    return ok && wr == d.size();
}

// ---------- acces octets ----------
static uint16_t u16(size_t p) { uint16_t v; memcpy(&v, &g[p], 2); return v; }
static uint32_t u32(size_t p) { uint32_t v; memcpy(&v, &g[p], 4); return v; }
static int32_t  i32(size_t p) { int32_t  v; memcpy(&v, &g[p], 4); return v; }
static void put16(size_t p, uint16_t v) { memcpy(&g[p], &v, 2); }
static void put32(size_t p, uint32_t v) { memcpy(&g[p], &v, 4); }

static const size_t BASE = 0x1000;
static size_t rec(int32_t off) { return BASE + (size_t)off + 4; } // saute la taille de cellule
static size_t rootKey() { return rec(i32(0x24)); }

// nom d'une cle nk (ASCII si flag 0x20, sinon UTF-16LE -> ASCII best effort)
static std::string nkName(size_t nk) {
    uint16_t len = u16(nk + 0x48);
    uint16_t flags = u16(nk + 0x02);
    std::string s;
    if (flags & 0x20) { s.assign((const char*)&g[nk + 0x4C], len); }
    else { for (uint16_t i = 0; i < len; i += 2) s.push_back((char)g[nk + 0x4C + i]); }
    return s;
}

static bool ieq(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++) if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) return false;
    return true;
}

// parcourt lf/lh/li/ri -> offsets d'enregistrement nk
static void walkList(size_t list, std::vector<size_t>& out) {
    char id[3] = { (char)g[list], (char)g[list + 1], 0 };
    uint16_t count = u16(list + 2);
    if (!strcmp(id, "lf") || !strcmp(id, "lh")) {
        for (uint16_t i = 0; i < count; i++) out.push_back(rec(i32(list + 4 + i * 8)));
    } else if (!strcmp(id, "li")) {
        for (uint16_t i = 0; i < count; i++) out.push_back(rec(i32(list + 4 + i * 4)));
    } else if (!strcmp(id, "ri")) {
        for (uint16_t i = 0; i < count; i++) walkList(rec(i32(list + 4 + i * 4)), out);
    }
}
static void subKeys(size_t nk, std::vector<size_t>& out) {
    int32_t n = i32(nk + 0x14);
    int32_t off = i32(nk + 0x1C);
    if (n <= 0 || off == -1) return;
    walkList(rec(off), out);
}
static size_t findSub(size_t nk, const std::string& name) {
    std::vector<size_t> ks; subKeys(nk, ks);
    for (size_t k : ks) if (ieq(nkName(k), name)) return k;
    return (size_t)-1;
}
static size_t findPath(std::initializer_list<const char*> parts) {
    size_t cur = rootKey();
    for (auto p : parts) { cur = findSub(cur, p); if (cur == (size_t)-1) return cur; }
    return cur;
}

// valeur par nom -> position absolue des donnees + longueur
static bool getValue(size_t nk, const std::string& name, size_t& dataPos, size_t& dataLen) {
    int32_t n = i32(nk + 0x24);
    int32_t vl = i32(nk + 0x28);
    if (n <= 0 || vl == -1) return false;
    size_t vlist = rec(vl);
    for (int32_t i = 0; i < n; i++) {
        size_t vk = rec(i32(vlist + i * 4));
        uint16_t nameLen = u16(vk + 0x02);
        uint16_t flags = u16(vk + 0x10);
        std::string vn;
        if (flags & 1) vn.assign((const char*)&g[vk + 0x14], nameLen);
        else { for (uint16_t j = 0; j < nameLen; j += 2) vn.push_back((char)g[vk + 0x14 + j]); }
        if (!ieq(vn, name)) continue;
        uint32_t raw = u32(vk + 0x04);
        uint32_t off = u32(vk + 0x08);
        uint32_t len = raw & 0x7FFFFFFF;
        if (raw & 0x80000000u) { dataPos = vk + 0x08; dataLen = len; return true; }
        dataPos = rec((int32_t)off); dataLen = len; return true;
    }
    return false;
}

// ---------- JSON helpers ----------
static std::string jesc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') { o.push_back('\\'); o.push_back(c); }
        else if ((unsigned char)c < 0x20) { char b[8]; sprintf(b, "\\u%04x", c & 0xff); o += b; }
        else o.push_back(c);
    }
    return o;
}
// UTF-16LE (dans la ruche) -> chaine JSON 100% ASCII (echappee, \uXXXX pour le non-ASCII)
static std::string nameJson(size_t pos, size_t bytes) {
    std::string o; int n = (int)(bytes / 2);
    for (int i = 0; i < n; i++) {
        unsigned short c = u16(pos + (size_t)i * 2);
        if (c == '"' || c == '\\') { o.push_back('\\'); o.push_back((char)c); }
        else if (c >= 0x20 && c < 0x7F) o.push_back((char)c);
        else { char b[8]; sprintf(b, "\\u%04x", c); o += b; }
    }
    return o;
}

// offsets V/F (cf. reverse)
static const size_t V_NAME_OFF = 0x0C, V_NAME_LEN = 0x10, V_LM_LEN = 0xA0, V_NT_LEN = 0xAC, V_HDR = 0xCC;
static const size_t F_ACB = 0x38;
static const uint16_t ACB_DISABLED = 0x0001, ACB_AUTOLOCK = 0x0400, ACB_PWNOEXP = 0x0200;
static const size_t F_PWDLASTSET = 0x18;

static bool isRidKey(const std::string& s) {
    if (s.size() != 8) return false;
    for (char c : s) if (!isxdigit((unsigned char)c)) return false;
    return true;
}

// ---------- commandes ----------
static int cmd_scan() {
    std::string out = "[";
    bool first = true;
    DWORD mask = GetLogicalDrives();
    for (char L = 'A'; L <= 'Z'; L++) {
        if (!(mask & (1 << (L - 'A')))) continue;
        if (L == 'X') continue; // X: = disque RAM de WinPE (sa propre ruche), jamais une cible
        char sam[64]; sprintf(sam, "%c:\\Windows\\System32\\config\\SAM", L);
        DWORD a = GetFileAttributesA(sam);
        if (a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_DIRECTORY)) continue;
        if (!first) out += ",";
        first = false;
        char drv[4]; sprintf(drv, "%c:", L);
        std::string jsam = jesc(sam);
        out += "{\"drive\":\""; out += drv; out += "\",\"sam\":\""; out += jsam; out += "\"}";
    }
    out += "]";
    printf("%s", out.c_str());
    return 0;
}

static int loadHive(const char* sam) {
    g_path = sam;
    if (!readAll(sam, g)) { printf("{\"ok\":false,\"msg\":\"Impossible de lire %s\"}", jesc(sam).c_str()); return 1; }
    return 0;
}

static int cmd_list(const char* sam) {
    if (loadHive(sam)) return 1;
    size_t users = findPath({ "SAM", "Domains", "Account", "Users" });
    if (users == (size_t)-1) { printf("{\"ok\":false,\"msg\":\"SAM\\\\Domains\\\\Account\\\\Users introuvable\"}"); return 1; }
    std::vector<size_t> ks; subKeys(users, ks);
    std::string out = "["; bool first = true;
    for (size_t k : ks) {
        std::string key = nkName(k);
        if (!isRidKey(key)) continue;
        unsigned rid = strtoul(key.c_str(), nullptr, 16);
        std::string nameJ = "(inconnu)", state = "actif";
        size_t vp, vl;
        if (getValue(k, "V", vp, vl)) {
            uint32_t off = u32(vp + V_NAME_OFF), len = u32(vp + V_NAME_LEN);
            if (len > 0 && len < 512) nameJ = nameJson(vp + V_HDR + off, len);
        }
        size_t fp, fl;
        if (getValue(k, "F", fp, fl)) {
            uint16_t acb = u16(fp + F_ACB);
            bool dis = acb & ACB_DISABLED, lock = acb & ACB_AUTOLOCK;
            if (dis && lock) state = "desactive+verrouille";
            else if (dis) state = "desactive";
            else if (lock) state = "verrouille";
        }
        if (!first) out += ",";
        first = false;
        char buf[64]; sprintf(buf, "%u", rid);
        out += "{\"rid\":"; out += buf;
        out += ",\"key\":\""; out += key;
        out += "\",\"name\":\""; out += nameJ;
        out += "\",\"admin\":"; out += (rid == 500 ? "true" : "false");
        out += ",\"state\":\""; out += state; out += "\"}";
    }
    out += "]";
    printf("%s", out.c_str());
    return 0;
}

static size_t userKey(const char* ridKey, const char*& err) {
    size_t users = findPath({ "SAM", "Domains", "Account", "Users" });
    if (users == (size_t)-1) { err = "Users introuvable"; return (size_t)-1; }
    size_t nk = findSub(users, ridKey);
    if (nk == (size_t)-1) { err = "compte introuvable"; return (size_t)-1; }
    return nk;
}

static int cmd_blank(const char* sam, const char* ridKey) {
    if (loadHive(sam)) return 1;
    const char* err = nullptr; size_t nk = userKey(ridKey, err);
    if (nk == (size_t)-1) { printf("{\"ok\":false,\"msg\":\"%s\"}", err); return 1; }
    size_t vp, vl;
    if (!getValue(nk, "V", vp, vl)) { printf("{\"ok\":false,\"msg\":\"valeur V introuvable\"}"); return 1; }
    put32(vp + V_LM_LEN, 0);
    put32(vp + V_NT_LEN, 0);
    if (!writeAll(sam, g)) { printf("{\"ok\":false,\"msg\":\"ecriture SAM echouee\"}"); return 1; }
    printf("{\"ok\":true,\"msg\":\"Mot de passe mis a blanc (LM/NT len = 0)\"}");
    return 0;
}

static int cmd_unlock(const char* sam, const char* ridKey) {
    if (loadHive(sam)) return 1;
    const char* err = nullptr; size_t nk = userKey(ridKey, err);
    if (nk == (size_t)-1) { printf("{\"ok\":false,\"msg\":\"%s\"}", err); return 1; }
    size_t fp, fl;
    if (!getValue(nk, "F", fp, fl)) { printf("{\"ok\":false,\"msg\":\"valeur F introuvable\"}"); return 1; }
    uint16_t acb = u16(fp + F_ACB), before = acb;
    acb &= ~(ACB_DISABLED | ACB_AUTOLOCK);
    put16(fp + F_ACB, acb);
    if (!writeAll(sam, g)) { printf("{\"ok\":false,\"msg\":\"ecriture SAM echouee\"}"); return 1; }
    printf("{\"ok\":true,\"msg\":\"ACB 0x%04X -> 0x%04X (deverrouille/active)\"}", before, acb);
    return 0;
}

static int cmd_noexp(const char* sam, const char* ridKey) {
    if (loadHive(sam)) return 1;
    const char* err = nullptr; size_t nk = userKey(ridKey, err);
    if (nk == (size_t)-1) { printf("{\"ok\":false,\"msg\":\"%s\"}", err); return 1; }
    size_t fp, fl;
    if (!getValue(nk, "F", fp, fl)) { printf("{\"ok\":false,\"msg\":\"valeur F introuvable\"}"); return 1; }
    uint16_t acb = u16(fp + F_ACB), before = acb;
    acb &= ~(ACB_DISABLED | ACB_AUTOLOCK); acb |= ACB_PWNOEXP; put16(fp + F_ACB, acb);
    uint64_t pls; memcpy(&pls, &g[fp + F_PWDLASTSET], 8); uint64_t before_pls = pls;
    if (pls == 0) { FILETIME ft; GetSystemTimeAsFileTime(&ft); uint64_t now = ((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime; memcpy(&g[fp + F_PWDLASTSET], &now, 8); pls = now; }
    if (!writeAll(sam, g)) { printf("{\"ok\":false,\"msg\":\"ecriture SAM echouee\"}"); return 1; }
    printf("{\"ok\":true,\"msg\":\"ACB 0x%04X -> 0x%04X, pwdLastSet 0x%llX -> 0x%llX\"}", before, acb, (unsigned long long)before_pls, (unsigned long long)pls);
    return 0;
}

// ---- cle produit (DigitalProductId) ----
static std::string decodeKeyAt(size_t pos, size_t len) {
    if (len < 67) return "(non trouvee)";
    const char* ch = "BCDFGHJKMPQRTVWXY2346789"; int pid[15];
    for (int i = 0; i < 15; i++) pid[i] = g[pos + 52 + i];
    int isWin8 = (pid[14] / 6) & 1; pid[14] = (pid[14] & 0xF7) | ((isWin8 & 2) << 2);
    std::string out; int last = 0;
    for (int i = 24; i >= 0; --i) { int c = 0; for (int j = 14; j >= 0; --j) { c = c * 256 + pid[j]; pid[j] = c / 24; c %= 24; } out = std::string(1, ch[c]) + out; last = c; }
    if (isWin8) { out.erase(0, 1); out = out.substr(0, last) + "N" + out.substr(last); }
    std::string k; for (size_t i = 0; i < out.size(); ++i) { if (i && i % 5 == 0) k += '-'; k += out[i]; }
    return k;
}
static std::string strJson(size_t p, size_t l) { // chaine REG_SZ -> JSON, sans le \0 final
    while (l >= 2 && g[p + l - 1] == 0 && g[p + l - 2] == 0) l -= 2;
    return nameJson(p, l);
}
static size_t cvKey() { // SOFTWARE\Microsoft\Windows NT\CurrentVersion
    size_t x = rootKey(); const char* p[] = { "Microsoft", "Windows NT", "CurrentVersion" };
    for (int i = 0; i < 3; i++) { if (x == (size_t)-1) return x; x = findSub(x, p[i]); } return x;
}
static int cmd_key(const char* soft) {
    if (loadHive(soft)) return 1;
    size_t cv = cvKey(); if (cv == (size_t)-1) { printf("{\"ok\":false,\"msg\":\"CurrentVersion introuvable\"}"); return 1; }
    size_t p, l; std::string pn, key = "(non trouvee)";
    if (getValue(cv, "ProductName", p, l)) pn = strJson(p, l);
    if (getValue(cv, "DigitalProductId", p, l)) key = decodeKeyAt(p, l);
    printf("{\"ok\":true,\"product\":\"%s\",\"key\":\"%s\"}", pn.c_str(), key.c_str());
    return 0;
}
static int cmd_sysinfo(const char* soft) {
    if (loadHive(soft)) return 1;
    size_t cv = cvKey(); if (cv == (size_t)-1) { printf("{\"ok\":false,\"msg\":\"CurrentVersion introuvable\"}"); return 1; }
    size_t p, l; std::string pn, bld, ed, ow;
    if (getValue(cv, "ProductName", p, l)) pn = strJson(p, l);
    if (getValue(cv, "CurrentBuild", p, l)) bld = strJson(p, l);
    if (getValue(cv, "EditionID", p, l)) ed = strJson(p, l);
    if (getValue(cv, "RegisteredOwner", p, l)) ow = strJson(p, l);
    printf("{\"ok\":true,\"product\":\"%s\",\"build\":\"%s\",\"edition\":\"%s\",\"owner\":\"%s\"}", pn.c_str(), bld.c_str(), ed.c_str(), ow.c_str());
    return 0;
}

// ---- SPEC PC (meme logique que la GUI, sortie texte) ----
static std::string goA(unsigned long long by){ unsigned long long mb=by>>20; unsigned gb=(unsigned)(mb>>10), t=(unsigned)(((mb%1024)*10)>>10); char b[32]; sprintf(b,"%u.%u Go",gb,t); return b; }
static std::string cpuBrandA(){ unsigned a,b,c,d; char buf[49]={0}; if(!__get_cpuid(0x80000000u,&a,&b,&c,&d)||a<0x80000004u) return "(inconnu)"; unsigned* p=(unsigned*)buf; __get_cpuid(0x80000002u,&p[0],&p[1],&p[2],&p[3]); __get_cpuid(0x80000003u,&p[4],&p[5],&p[6],&p[7]); __get_cpuid(0x80000004u,&p[8],&p[9],&p[10],&p[11]); char* s=buf; while(*s==' ')s++; std::string cl(s); size_t q; while((q=cl.find("(R)"))!=std::string::npos) cl.erase(q,3); while((q=cl.find("(TM)"))!=std::string::npos) cl.erase(q,4); while((q=cl.find("  "))!=std::string::npos) cl.erase(q,1); while(!cl.empty()&&cl.back()==' ') cl.pop_back(); return cl; }
struct SmbA{ std::string manuf,product,biosV,biosVer; };
static SmbA readSMBa(){ SmbA r; UINT sz=GetSystemFirmwareTable('RSMB',0,0,0); if(sz<8) return r; std::vector<BYTE> buf(sz); if(GetSystemFirmwareTable('RSMB',0,buf.data(),sz)!=sz) return r; BYTE* p=&buf[8]; BYTE* end=&buf[0]+sz; while(p+4<=end){ BYTE type=p[0],len=p[1]; if(len<4) break; BYTE* strs=p+len; auto gs=[&](int idx)->std::string{ if(!idx) return ""; BYTE* s=strs; int i=1; while(s<end&&*s){ if(i==idx) return (char*)s; s+=strlen((char*)s)+1; i++; } return ""; }; if(type==0){ r.biosV=gs(p[4]); r.biosVer=gs(p[5]); } else if(type==1){ r.manuf=gs(p[4]); r.product=gs(p[5]); } BYTE* s=strs; while(s<end-1&&(s[0]||s[1])) s++; s+=2; p=s; if(type==127) break; } return r; }
static std::string gpuNameA(){ const GUID disp={0x4d36e968,0xe325,0x11ce,{0xbf,0xc1,0x08,0x00,0x2b,0xe1,0x03,0x18}}; HDEVINFO h=SetupDiGetClassDevsA(&disp,0,0,DIGCF_PRESENT); if(h==INVALID_HANDLE_VALUE) return "?"; SP_DEVINFO_DATA d; d.cbSize=sizeof d; std::string res; for(DWORD i=0; SetupDiEnumDeviceInfo(h,i,&d); i++){ char b[256]=""; if(SetupDiGetDeviceRegistryPropertyA(h,&d,SPDRP_FRIENDLYNAME,0,(PBYTE)b,sizeof b,0)||SetupDiGetDeviceRegistryPropertyA(h,&d,SPDRP_DEVICEDESC,0,(PBYTE)b,sizeof b,0)) if(b[0]){ if(!res.empty()) res+=" / "; res+=b; } } SetupDiDestroyDeviceInfoList(h); return res.empty()?"?":res; }
static void netLinesA(std::vector<std::string>& out){ ULONG sz=0, fl=GAA_FLAG_SKIP_DNS_SERVER|GAA_FLAG_SKIP_MULTICAST|GAA_FLAG_SKIP_ANYCAST; GetAdaptersAddresses(AF_UNSPEC,fl,0,0,&sz); if(!sz) return; std::vector<BYTE> buf(sz); IP_ADAPTER_ADDRESSES* a=(IP_ADAPTER_ADDRESSES*)buf.data(); if(GetAdaptersAddresses(AF_UNSPEC,fl,0,a,&sz)!=NO_ERROR) return; for(; a; a=a->Next){ if(a->IfType==IF_TYPE_SOFTWARE_LOOPBACK||a->PhysicalAddressLength==0) continue; char mac[48]=""; for(ULONG i=0;i<a->PhysicalAddressLength;i++){ char hx[8]; sprintf(hx,i?"-%02X":"%02X",a->PhysicalAddress[i]); strcat(mac,hx); } std::string ip; for(IP_ADAPTER_UNICAST_ADDRESS* u=a->FirstUnicastAddress;u;u=u->Next) if(u->Address.lpSockaddr->sa_family==AF_INET){ BYTE* o=(BYTE*)&((sockaddr_in*)u->Address.lpSockaddr)->sin_addr; char ib[32]; sprintf(ib,"%u.%u.%u.%u",o[0],o[1],o[2],o[3]); ip=ib; break; } char nm[256]=""; if(a->FriendlyName) WideCharToMultiByte(CP_ACP,0,a->FriendlyName,-1,nm,256,0,0); std::string line=std::string("    ")+nm+"  MAC "+mac; if(!ip.empty()) line+="  IP "+ip; out.push_back(line); } }
static int cmd_spec(){
    char cn[256]=""; DWORD cl=256; GetComputerNameA(cn,&cl);
    SmbA sm=readSMBa();
    typedef BOOL(WINAPI* PGFT)(int*); PGFT gft=(PGFT)GetProcAddress(GetModuleHandleW(L"kernel32"),"GetFirmwareType"); int ft=0; const char* fw="?"; if(gft&&gft(&ft)) fw=ft==2?"UEFI":ft==1?"BIOS (Legacy)":"?";
    SYSTEM_INFO si; GetNativeSystemInfo(&si); const char* arch=si.wProcessorArchitecture==9?"x64":si.wProcessorArchitecture==12?"ARM64":si.wProcessorArchitecture==0?"x86":"?";
    MEMORYSTATUSEX ms; ms.dwLength=sizeof ms; GlobalMemoryStatusEx(&ms);
    printf("+----------------------------------------------------------+\n");
    printf("|  SPEC PC   //   machine ou la cle est bootee              |\n");
    printf("+----------------------------------------------------------+\n");
    printf("  Nom      : %s\n", cn);
    if(!(sm.manuf.empty()&&sm.product.empty())) printf("  Machine  : %s %s\n", sm.manuf.c_str(), sm.product.c_str());
    if(!sm.biosV.empty()) printf("  BIOS     : %s %s  (%s)\n", sm.biosV.c_str(), sm.biosVer.c_str(), fw); else printf("  Firmware : %s\n", fw);
    printf("  CPU      : %s  (%u threads, %s)\n", cpuBrandA().c_str(), si.dwNumberOfProcessors, arch);
    printf("  GPU      : %s\n", gpuNameA().c_str());
    printf("  RAM      : %s\n", goA(ms.ullTotalPhys).c_str());
    std::vector<std::string> nets; netLinesA(nets);
    printf("  Reseau   :\n"); if(nets.empty()) printf("    (aucune carte active)\n"); else for(auto& n:nets) printf("%s\n", n.c_str());
    printf("  Disques  :\n"); DWORD m=GetLogicalDrives();
    for(char L='A';L<='Z';L++){ if(!(m&(1u<<(L-'A')))) continue; char root[4]={L,':','\\',0}; UINT dt=GetDriveTypeA(root); if(dt!=DRIVE_FIXED&&dt!=DRIVE_REMOVABLE) continue; ULARGE_INTEGER tot={}, fre={}; GetDiskFreeSpaceExA(root,0,&tot,&fre); if(tot.QuadPart==0 && dt==DRIVE_REMOVABLE) continue; char lab[64]="",fs[16]=""; GetVolumeInformationA(root,lab,64,0,0,0,fs,16); std::string line=std::string("    ")+L+":  "+goA(tot.QuadPart)+"  "+(fs[0]?fs:"?")+"  (libre "+goA(fre.QuadPart)+")"; if(lab[0]) line+=std::string("  [")+lab+"]"; if(dt==DRIVE_REMOVABLE) line+="  (amovible)"; printf("%s\n", line.c_str()); }
    printf("+----------------------------------------------------------+\n");
    return 0;
}

int main(int argc, char** argv) {
    if (argc >= 3 && !strcmp(argv[1], "key")) return cmd_key(argv[2]);
    if (argc >= 3 && !strcmp(argv[1], "sysinfo")) return cmd_sysinfo(argv[2]);
    if (argc >= 2 && !strcmp(argv[1], "spec")) return cmd_spec();
    if (argc >= 2 && !strcmp(argv[1], "scan")) return cmd_scan();
    if (argc >= 3 && !strcmp(argv[1], "list")) return cmd_list(argv[2]);
    if (argc >= 4 && !strcmp(argv[1], "blank")) return cmd_blank(argv[2], argv[3]);
    if (argc >= 4 && !strcmp(argv[1], "unlock")) return cmd_unlock(argv[2], argv[3]);
    if (argc >= 4 && !strcmp(argv[1], "noexp")) return cmd_noexp(argv[2], argv[3]);
    printf("{\"ok\":false,\"msg\":\"usage: passreset scan|list <SAM>|blank <SAM> <RID>|unlock <SAM> <RID>\"}");
    return 2;
}
