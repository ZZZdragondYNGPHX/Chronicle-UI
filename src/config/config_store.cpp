#include "config_store.h"
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <variant>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace modern_ui {
namespace {
using HotkeyFields = std::map<std::string, std::string>;
using Scalar = std::variant<std::monostate, std::string, double, bool, HotkeyFields>;
// Bounded recursive parser: unknown fields can contain arbitrary JSON values.
class Parser {
    const std::string& text;
    size_t pos = 0;
    [[noreturn]] void fail() const { throw std::runtime_error("Invalid JSON at byte " + std::to_string(pos)); }
    void ws() { while (pos < text.size() && (text[pos]==' ' || text[pos]=='\n' || text[pos]=='\r' || text[pos]=='\t')) ++pos; }
    bool take(char c) { ws(); if (pos < text.size() && text[pos]==c) { ++pos; return true; } return false; }
    void need(char c) { if (!take(c)) fail(); }
    uint32_t hex() {
        uint32_t value=0;
        for (int i=0;i<4;++i) {
            if (pos==text.size()) fail();
            char c=text[pos++];
            int n=c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1;
            if (n<0) fail();
            value=value*16+static_cast<unsigned>(n);
        }
        return value;
    }
    static void utf8(std::string& out,uint32_t c) {
        if(c<0x80) out+=static_cast<char>(c);
        else if(c<0x800) { out+=static_cast<char>(0xc0|(c>>6)); out+=static_cast<char>(0x80|(c&63)); }
        else if(c<0x10000) { out+=static_cast<char>(0xe0|(c>>12)); out+=static_cast<char>(0x80|((c>>6)&63)); out+=static_cast<char>(0x80|(c&63)); }
        else { out+=static_cast<char>(0xf0|(c>>18)); out+=static_cast<char>(0x80|((c>>12)&63)); out+=static_cast<char>(0x80|((c>>6)&63)); out+=static_cast<char>(0x80|(c&63)); }
    }
    std::string string() {
        need('"'); std::string out;
        while(pos<text.size()) {
            unsigned char c=text[pos++];
            if(c=='"') return out;
            if(c<32) fail();
            if(c!='\\') { out+=static_cast<char>(c); continue; }
            if(pos==text.size()) fail();
            switch(text[pos++]) {
                case '"': out+='"'; break; case '\\': out+='\\'; break; case '/': out+='/'; break;
                case 'b': out+='\b'; break; case 'f': out+='\f'; break; case 'n': out+='\n'; break;
                case 'r': out+='\r'; break; case 't': out+='\t'; break;
                case 'u': {
                    uint32_t cp=hex();
                    if(cp>=0xd800&&cp<=0xdbff) {
                        if(pos+2>text.size() || text[pos++]!='\\' || text[pos++]!='u') fail();
                        uint32_t low=hex(); if(low<0xdc00||low>0xdfff) fail();
                        cp=0x10000+((cp-0xd800)<<10)+(low-0xdc00);
                    } else if(cp>=0xdc00&&cp<=0xdfff) fail();
                    utf8(out,cp); break;
                }
                default: fail();
            }
        }
        fail();
    }
    Scalar value(unsigned depth) {
        if(depth>32) fail();
        ws(); if(pos==text.size()) fail();
        if(text[pos]=='"') return string();
        if(take('{')) {
            if(take('}')) return {};
            do { string(); need(':'); value(depth+1); } while(take(','));
            need('}'); return {};
        }
        if(take('[')) {
            if(take(']')) return {};
            do { value(depth+1); } while(take(','));
            need(']'); return {};
        }
        for(auto [literal,result]: {std::pair{"true",Scalar{true}}, {"false",Scalar{false}}, {"null",Scalar{}}}) {
            const size_t n=std::strlen(literal);
            if(text.compare(pos,n,literal)==0) { pos+=n; return result; }
        }
        size_t start=pos;
        if(text[pos]=='-') ++pos;
        if(pos==text.size()) fail();
        if(text[pos]=='0') ++pos;
        else { if(text[pos]<'1'||text[pos]>'9') fail(); while(pos<text.size()&&text[pos]>='0'&&text[pos]<='9') ++pos; }
        if(pos<text.size()&&text[pos]=='.') { ++pos; size_t b=pos; while(pos<text.size()&&text[pos]>='0'&&text[pos]<='9') ++pos; if(pos==b) fail(); }
        if(pos<text.size()&&(text[pos]=='e'||text[pos]=='E')) { ++pos; if(pos<text.size()&&(text[pos]=='+'||text[pos]=='-')) ++pos; size_t b=pos; while(pos<text.size()&&text[pos]>='0'&&text[pos]<='9') ++pos; if(pos==b) fail(); }
        double n=0; const auto parsed=std::from_chars(text.data()+start,text.data()+pos,n);
        if(parsed.ec!=std::errc{}||parsed.ptr!=text.data()+pos||!std::isfinite(n)) fail();
        return n;
    }
    HotkeyFields hotkeys() {
        if(!take('{')) throw std::runtime_error("Invalid type: hotkeys must be an object");
        HotkeyFields fields;
        if(!take('}')) {
            do {
                auto key=string(); need(':');
                HotkeyAction action;
                if(!parseHotkeyActionKey(key,action)) throw std::runtime_error("Unknown hotkey action: "+key);
                ws();
                if(pos==text.size()||text[pos]!='"') throw std::runtime_error("Hotkey must be a string: "+key);
                if(!fields.emplace(key,string()).second) throw std::runtime_error("Duplicate hotkey action: "+key);
            } while(take(','));
            need('}');
        }
        return fields;
    }
public:
    explicit Parser(const std::string& s):text(s) {}
    std::map<std::string,Scalar> parse() {
        std::map<std::string,Scalar> result;
        need('{');
        if(!take('}')) {
            do { auto key=string(); need(':'); if(!result.emplace(key,key=="hotkeys"?Scalar{hotkeys()}:value(1)).second) fail(); } while(take(','));
            need('}');
        }
        ws(); if(pos!=text.size()) fail(); return result;
    }
};
}
std::string jsonQuote(const std::string& value) {
    std::string out="\""; constexpr char digits[]="0123456789abcdef";
    for(unsigned char c:value) {
        if(c=='"'||c=='\\') { out+='\\'; out+=static_cast<char>(c); }
        else if(c<32) { out+="\\u00"; out+=digits[c>>4]; out+=digits[c&15]; }
        else out+=static_cast<char>(c);
    }
    return out+'"';
}
ConfigStore::ConfigStore(std::filesystem::path root):path_(std::move(root)/"dfhack-config"/"chronicle-ui.json") {}
bool ConfigStore::load(ModConfig& config,std::string& error) const {
    error.clear();
    try {
        if(!std::filesystem::exists(path_)) return true;
        std::ifstream in(path_,std::ios::binary);
        if(!in) throw std::runtime_error("Cannot open " + path_.string());
        std::string text(1024*1024+1,'\0');
        in.read(text.data(),static_cast<std::streamsize>(text.size()));
        text.resize(static_cast<size_t>(in.gcount()));
        if(in.bad()) throw std::runtime_error("Config read failed");
        if(text.size()>1024*1024) throw std::runtime_error("Config exceeds 1 MiB");
        auto fields=Parser(text).parse(); ModConfig next=config;
        auto get=[&](const char* key,auto& dst) {
            auto it=fields.find(key); if(it==fields.end()) return;
            using T=std::decay_t<decltype(dst)>;
            auto p=std::get_if<T>(&it->second); if(!p) throw std::runtime_error(std::string("Invalid type: ")+key); dst=*p;
        };
        std::string theme="parchment", glossary=next.glossary_mode==GlossaryMode::Original?"original":"lookup";
        std::string language=next.ui_language==UiLanguage::ZhCn?"zh_CN":next.ui_language==UiLanguage::EnUs?"en_US":"auto";
        get("ui_language",language);
        if(language!="auto"&&language!="zh_CN"&&language!="en_US") throw std::runtime_error("Invalid ui_language");
        next.ui_language=language=="zh_CN"?UiLanguage::ZhCn:language=="en_US"?UiLanguage::EnUs:UiLanguage::Auto;
        double scale=next.ui_scale;
        get("theme",theme); get("glossary_mode",glossary); get("ui_scale",scale); get("hud_visible",next.hud_visible);
        get("compact_icon_dock",next.compact_icon_dock); get("minimap_visible",next.minimap_visible);
        get("custom_font_path",next.custom_font_path); get("custom_glossary_path",next.custom_glossary_path);
        if(theme!="parchment"&&theme!="warm"&&theme!="slate") throw std::runtime_error("Invalid theme");
        if(glossary!="lookup"&&glossary!="original") throw std::runtime_error("Invalid glossary_mode");
        if(scale<0.8||scale>2.0) throw std::runtime_error("ui_scale must be 0.8..2.0");
        next.theme=ThemeId::AgedParchment;
        next.glossary_mode=glossary=="original"?GlossaryMode::Original:GlossaryMode::GlossaryLookup;
        next.ui_scale=static_cast<float>(scale);
        if(auto it=fields.find("hotkeys");it!=fields.end()) {
            for(const auto& [key,chord]:std::get<HotkeyFields>(it->second)) {
                HotkeyAction action;
                if(!parseHotkeyActionKey(key,action)) throw std::runtime_error("Unknown hotkey action: "+key);
                next.hotkeys.mutableGet(action)=chord;
            }
        }
        std::string hot_err;
        if(!normalizeAndValidateHotkeys(next.hotkeys,hot_err)) throw std::runtime_error(hot_err);
        config=std::move(next); return true;
    } catch(const std::exception& e) { error=e.what(); return false; }
}
bool ConfigStore::save(const ModConfig& config,std::string& error) const {
    error.clear();
#if defined(_WIN32)
    HANDLE file=INVALID_HANDLE_VALUE;
    std::filesystem::path tmp;
#else
    int fd=-1; std::string tmp;
#endif
    try {
        if(!std::isfinite(config.ui_scale)||config.ui_scale<0.8f||config.ui_scale>2.f) throw std::runtime_error("ui_scale must be 0.8..2.0");
        if(config.ui_language!=UiLanguage::Auto&&config.ui_language!=UiLanguage::ZhCn&&config.ui_language!=UiLanguage::EnUs) throw std::runtime_error("Invalid ui_language");
        HotkeyBindings normalized=config.hotkeys; std::string hot_err;
        if(!normalizeAndValidateHotkeys(normalized,hot_err)) throw std::runtime_error(hot_err);
        std::ostringstream out; out.imbue(std::locale::classic());
        out<<"{\n  \"theme\": "<<jsonQuote("parchment")
           <<",\n  \"glossary_mode\": "<<jsonQuote(config.glossary_mode==GlossaryMode::Original?"original":"lookup")
           <<",\n  \"ui_language\": "<<jsonQuote(config.ui_language==UiLanguage::ZhCn?"zh_CN":config.ui_language==UiLanguage::EnUs?"en_US":"auto")
           <<",\n  \"ui_scale\": "<<config.ui_scale<<",\n  \"hud_visible\": "<<(config.hud_visible?"true":"false")
           <<",\n  \"compact_icon_dock\": "<<(config.compact_icon_dock?"true":"false")
           <<",\n  \"minimap_visible\": "<<(config.minimap_visible?"true":"false")
           <<",\n  \"custom_font_path\": "<<jsonQuote(config.custom_font_path)<<",\n  \"custom_glossary_path\": "<<jsonQuote(config.custom_glossary_path)<<",\n  \"hotkeys\": {";
        bool first=true;
        for(auto action:kAllHotkeyActions) {
            out<<(first?"\n":",\n")<<"    "<<jsonQuote(hotkeyActionKey(action))<<": "<<jsonQuote(normalized.get(action));
            first=false;
        }
        out<<"\n  }\n}\n";
        auto bytes=out.str(); size_t offset=0;
        std::filesystem::create_directories(path_.parent_path());
#if defined(_WIN32)
        auto winError=[] { return std::runtime_error("Windows config I/O error: "+std::to_string(GetLastError())); };
        // CREATE_NEW avoids clobbering another writer's temporary file.
        for(unsigned attempt=0;attempt<128;++attempt) {
            tmp=path_; tmp+=L".tmp."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetTickCount64())+L"."+std::to_wstring(attempt);
            file=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
            if(file!=INVALID_HANDLE_VALUE) break;
            const auto code=GetLastError(); tmp.clear();
            if(code!=ERROR_FILE_EXISTS&&code!=ERROR_ALREADY_EXISTS) throw winError();
        }
        if(file==INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot create temporary config file");
        while(offset<bytes.size()) {
            DWORD written=0;
            if(!WriteFile(file,bytes.data()+offset,static_cast<DWORD>(bytes.size()-offset),&written,nullptr)||!written) throw winError();
            offset+=written;
        }
        if(!FlushFileBuffers(file)) throw winError();
        const auto closed=CloseHandle(file); file=INVALID_HANDLE_VALUE;
        if(!closed) throw winError();
        if(!MoveFileExW(tmp.c_str(),path_.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) throw winError();
        tmp.clear(); return true;
#else
        tmp=path_.string()+".tmp.XXXXXX";
        fd=mkstemp(tmp.data()); if(fd<0) throw std::runtime_error(std::strerror(errno));
        while(offset<bytes.size()) { auto n=write(fd,bytes.data()+offset,bytes.size()-offset); if(n<0&&errno==EINTR) continue; if(n<=0) throw std::runtime_error(std::strerror(errno)); offset+=static_cast<size_t>(n); }
        if(fsync(fd)!=0) throw std::runtime_error(std::strerror(errno));
        int close_result=close(fd); fd=-1; if(close_result!=0) throw std::runtime_error(std::strerror(errno));
        std::filesystem::rename(tmp,path_); tmp.clear();
        fd=open(path_.parent_path().c_str(),O_RDONLY|O_DIRECTORY);
        if(fd<0) throw std::runtime_error(std::strerror(errno));
        if(fsync(fd)!=0) throw std::runtime_error(std::strerror(errno));
        close(fd); return true;
#endif
    } catch(const std::exception& e) {
#if defined(_WIN32)
        if(file!=INVALID_HANDLE_VALUE) CloseHandle(file);
        if(!tmp.empty()) DeleteFileW(tmp.c_str());
#else
        if(fd>=0) close(fd);
        if(!tmp.empty()) unlink(tmp.c_str());
#endif
        error=e.what(); return false;
    }
}
}
