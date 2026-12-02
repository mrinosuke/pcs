#include "HubData.h"
#include "Config.h"
#include <windows.h>
#include <shlobj.h>
#include <objbase.h>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace {

std::string Lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

bool EndsWithI(const std::string& s, const char* suffix) {
    std::string a = Lower(s), b = Lower(suffix);
    return a.size() >= b.size() && a.compare(a.size() - b.size(), b.size(), b) == 0;
}

std::string FileTitle(const std::string& path) {
    size_t slash = path.find_last_of("\\/");
    std::string f = slash == std::string::npos ? path : path.substr(slash + 1);
    size_t dot = f.find_last_of('.');
    if (dot != std::string::npos) f = f.substr(0, dot);
    return f;
}

bool ReadWholeFile(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

bool WriteWholeFile(const std::string& path, const std::string& data) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f << data;
    return (bool)f;
}

// ------------------------- Desktop shortcut scan ---------------------------

std::string ResolveLnk(const std::string& lnkPath) {
    std::wstring wpath(lnkPath.begin(), lnkPath.end());
    IShellLinkA* link = nullptr;
    if (FAILED(::CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_IShellLinkA, (void**)&link)) || !link)
        return {};
    IPersistFile* pf = nullptr;
    std::string target;
    if (SUCCEEDED(link->QueryInterface(IID_IPersistFile, (void**)&pf)) && pf) {
        if (SUCCEEDED(pf->Load(wpath.c_str(), STGM_READ))) {
            char buf[MAX_PATH] = {};
            WIN32_FIND_DATAA fd{};
            if (SUCCEEDED(link->GetPath(buf, MAX_PATH, &fd, 0)) && buf[0]) target = buf;
        }
        pf->Release();
    }
    link->Release();
    return target;
}

void ScanDesktop(std::vector<DetectedGame>& out) {
    for (int csidl : { CSIDL_DESKTOPDIRECTORY, CSIDL_COMMON_DESKTOPDIRECTORY }) {
        char dir[MAX_PATH] = {};
        if (FAILED(::SHGetFolderPathA(nullptr, csidl, nullptr, SHGFP_TYPE_CURRENT, dir)) || !dir[0])
            continue;
        std::string base(dir);
        WIN32_FIND_DATAA fd{};
        HANDLE h = ::FindFirstFileA((base + "\\*").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::string full = base + "\\" + fd.cFileName;
            if (EndsWithI(fd.cFileName, ".lnk")) {
                std::string target = ResolveLnk(full);
                if (!target.empty() && EndsWithI(target, ".exe"))
                    out.push_back({ FileTitle(fd.cFileName), target, "Desktop" });
            } else if (EndsWithI(fd.cFileName, ".exe")) {
                out.push_back({ FileTitle(fd.cFileName), full, "Desktop" });
            }
        } while (::FindNextFileA(h, &fd));
        ::FindClose(h);
    }
}

// ------------------------------ Steam scan ---------------------------------

std::string RegRead(HKEY root, const char* key, const char* value) {
    HKEY h = nullptr;
    if (::RegOpenKeyExA(root, key, 0, KEY_QUERY_VALUE, &h) != ERROR_SUCCESS) return {};
    char buf[MAX_PATH] = {};
    DWORD type = 0, size = sizeof(buf);
    LONG rc = ::RegQueryValueExA(h, value, nullptr, &type, (LPBYTE)buf, &size);
    ::RegCloseKey(h);
    return (rc == ERROR_SUCCESS && type == REG_SZ) ? std::string(buf) : std::string{};
}

// Extracts the value after a "key" in Valve's KeyValues text (vdf / acf).
std::string KvValue(const std::string& text, const std::string& key) {
    std::string needle = "\"" + key + "\"";
    size_t pos = text.find(needle);
    if (pos == std::string::npos) return {};
    size_t q1 = text.find('"', pos + needle.size());
    if (q1 == std::string::npos) return {};
    size_t q2 = text.find('"', q1 + 1);
    if (q2 == std::string::npos) return {};
    return text.substr(q1 + 1, q2 - q1 - 1);
}

void ScanSteamLibrary(const std::string& steamAppsDir, std::vector<DetectedGame>& out) {
    WIN32_FIND_DATAA fd{};
    HANDLE h = ::FindFirstFileA((steamAppsDir + "\\appmanifest_*.acf").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        std::string text;
        if (!ReadWholeFile(steamAppsDir + "\\" + fd.cFileName, text)) continue;
        std::string appid = KvValue(text, "appid");
        std::string name = KvValue(text, "name");
        if (!appid.empty() && !name.empty())
            out.push_back({ name, "steam://rungameid/" + appid, "Steam" });
    } while (::FindNextFileA(h, &fd));
    ::FindClose(h);
}

void ScanSteam(std::vector<DetectedGame>& out) {
    std::string steam = RegRead(HKEY_LOCAL_MACHINE, "SOFTWARE\\WOW6432Node\\Valve\\Steam", "InstallPath");
    if (steam.empty()) steam = RegRead(HKEY_LOCAL_MACHINE, "SOFTWARE\\Valve\\Steam", "InstallPath");
    if (steam.empty()) steam = RegRead(HKEY_CURRENT_USER, "Software\\Valve\\Steam", "SteamPath");
    if (steam.empty()) return;
    std::vector<std::string> libs = { steam };
    std::string vdf;
    if (ReadWholeFile(steam + "\\steamapps\\libraryfolders.vdf", vdf)) {
        // every "path" "..." entry is a library root
        size_t pos = 0;
        while (true) {
            std::string p = KvValue(vdf.substr(pos), "path");
            if (p.empty()) break;
            size_t adv = vdf.find("\"path\"", pos);
            pos = (adv == std::string::npos) ? vdf.size() : adv + 6;
            std::string un;
            for (size_t i = 0; i < p.size(); ++i) {
                if (p[i] == '\\' && i + 1 < p.size()) ++i;
                un += p[i];
            }
            if (!un.empty() && std::find(libs.begin(), libs.end(), un) == libs.end()) libs.push_back(un);
        }
    }
    for (const std::string& lib : libs) ScanSteamLibrary(lib + "\\steamapps", out);
}

// --------------------------- tiny JSON for cards ---------------------------
// Just enough for a flat array of objects with string values - which is all
// unofficial.json / pcs.json contain. Tolerant of whitespace and key order.

std::string JsonUnescape(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            char n = s[++i];
            switch (n) {
                case 'n': out += '\n'; break;
                case 't': out += '\t'; break;
                case 'r': out += '\r'; break;
                default:  out += n;    break;   // \" \\ \/ and anything else
            }
        } else out += s[i];
    }
    return out;
}

std::string JsonEscape(const std::string& s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            default:   out += c;      break;
        }
    }
    return out;
}

// Finds "key" : "value" inside one object body.
std::string ObjField(const std::string& body, const std::string& key) {
    std::string needle = "\"" + key + "\"";
    size_t pos = body.find(needle);
    if (pos == std::string::npos) return {};
    size_t colon = body.find(':', pos + needle.size());
    if (colon == std::string::npos) return {};
    size_t q1 = body.find('"', colon);
    if (q1 == std::string::npos) return {};
    std::string raw;
    for (size_t i = q1 + 1; i < body.size(); ++i) {
        if (body[i] == '\\' && i + 1 < body.size()) { raw += body[i]; raw += body[i + 1]; ++i; continue; }
        if (body[i] == '"') return JsonUnescape(raw);
        raw += body[i];
    }
    return {};
}

int MatchBrace(const std::string& s, size_t open) {
    int depth = 0;
    bool inStr = false, esc = false;
    for (size_t i = open; i < s.size(); ++i) {
        char c = s[i];
        if (inStr) {
            if (esc) esc = false;
            else if (c == '\\') esc = true;
            else if (c == '"') inStr = false;
            continue;
        }
        if (c == '"') { inStr = true; continue; }
        if (c == '{') ++depth;
        else if (c == '}') { if (--depth == 0) return (int)i; }
    }
    return -1;
}

std::vector<LinkCard> ParseCards(const std::string& json) {
    std::vector<LinkCard> out;
    size_t i = 0;
    while (true) {
        size_t open = json.find('{', i);
        if (open == std::string::npos) break;
        int close = MatchBrace(json, open);
        if (close < 0) break;
        std::string body = json.substr(open + 1, (size_t)close - open - 1);
        LinkCard c;
        c.name = ObjField(body, "name");
        c.url = ObjField(body, "url");
        c.note = ObjField(body, "note");
        c.color = ObjField(body, "color");
        c.icon = ObjField(body, "icon");
        size_t lp = body.find("\"links\"");
        if (lp != std::string::npos) {
            size_t a = body.find('[', lp), b = body.rfind(']');
            if (a != std::string::npos && b != std::string::npos && b > a) {
                std::string arr = body.substr(a + 1, b - a - 1);
                size_t j = 0;
                while (true) {
                    size_t lo = arr.find('{', j);
                    if (lo == std::string::npos) break;
                    int lc = MatchBrace(arr, lo);
                    if (lc < 0) break;
                    std::string lb = arr.substr(lo + 1, (size_t)lc - lo - 1);
                    std::string label = ObjField(lb, "label");
                    std::string lurl = ObjField(lb, "url");
                    if (!label.empty() && !lurl.empty()) c.links.push_back({ label, lurl });
                    j = (size_t)lc + 1;
                }
            }
        }
        if (!c.name.empty() && (!c.url.empty() || !c.links.empty())) out.push_back(c);
        i = (size_t)close + 1;   // jump past nested link objects too
    }
    return out;
}

std::string SerializeCards(const std::vector<LinkCard>& cards) {
    std::string out = "[\n";
    for (size_t i = 0; i < cards.size(); ++i) {
        const LinkCard& c = cards[i];
        out += "  { \"name\": \"" + JsonEscape(c.name) + "\", \"url\": \"" + JsonEscape(c.url) + "\"";
        if (!c.note.empty()) out += ", \"note\": \"" + JsonEscape(c.note) + "\"";
        if (!c.color.empty()) out += ", \"color\": \"" + JsonEscape(c.color) + "\"";
        if (!c.icon.empty()) out += ", \"icon\": \"" + JsonEscape(c.icon) + "\"";
        if (!c.links.empty()) {
            out += ", \"links\": [";
            for (size_t k = 0; k < c.links.size(); ++k) {
                out += " { \"label\": \"" + JsonEscape(c.links[k].first) + "\", \"url\": \"" + JsonEscape(c.links[k].second) + "\" }";
                if (k + 1 < c.links.size()) out += ",";
            }
            out += " ]";
        }
        out += " }";
        if (i + 1 < cards.size()) out += ",";
        out += "\n";
    }
    out += "]\n";
    return out;
}

const char* kUnofficialDefaults = R"JSON([
  { "name": "itch.io", "url": "https://itch.io", "note": "Indie games store", "color": "#FA5C5C", "icon": "https://www.google.com/s2/favicons?domain=itch.io&sz=128" },
  { "name": "Game Jolt", "url": "https://gamejolt.com", "note": "Indie games community", "color": "#2F7D32", "icon": "https://www.google.com/s2/favicons?domain=gamejolt.com&sz=128" },
  { "name": "ModDB", "url": "https://www.moddb.com", "note": "Mods & indie games", "color": "#B03A2E", "icon": "https://www.google.com/s2/favicons?domain=moddb.com&sz=128" },
  { "name": "Nexus Mods", "url": "https://www.nexusmods.com", "note": "Game mods", "color": "#D98E2B", "icon": "https://www.google.com/s2/favicons?domain=nexusmods.com&sz=128" },
  { "name": "Humble Bundle", "url": "https://www.humblebundle.com", "note": "Game bundles & deals", "color": "#3E4A5A", "icon": "https://www.google.com/s2/favicons?domain=humblebundle.com&sz=128" }
]
)JSON";

const char* kPcsDefaults = R"JSON([
  { "name": "Grand Theft Auto V", "url": "https://store.steampowered.com/app/271590", "note": "Steam", "icon": "https://cdn.cloudflare.steamstatic.com/steam/apps/271590/header.jpg", "links": [ { "label": "Steam", "url": "https://store.steampowered.com/app/271590" }, { "label": "Epic", "url": "https://store.epicgames.com/browse?q=Grand+Theft+Auto+V" } ] },
  { "name": "Red Dead Redemption 2", "url": "https://store.steampowered.com/app/1174180", "note": "Steam", "icon": "https://cdn.cloudflare.steamstatic.com/steam/apps/1174180/header.jpg", "links": [ { "label": "Steam", "url": "https://store.steampowered.com/app/1174180" }, { "label": "Epic", "url": "https://store.epicgames.com/browse?q=Red+Dead+Redemption+2" } ] },
  { "name": "Elden Ring", "url": "https://store.steampowered.com/app/1245620", "note": "Steam", "icon": "https://cdn.cloudflare.steamstatic.com/steam/apps/1245620/header.jpg" },
  { "name": "Cyberpunk 2077", "url": "https://store.steampowered.com/app/1091500", "note": "Steam", "icon": "https://cdn.cloudflare.steamstatic.com/steam/apps/1091500/header.jpg", "links": [ { "label": "Steam", "url": "https://store.steampowered.com/app/1091500" }, { "label": "Epic", "url": "https://store.epicgames.com/browse?q=Cyberpunk+2077" } ] },
  { "name": "Baldur's Gate 3", "url": "https://store.steampowered.com/app/1086940", "note": "Steam", "icon": "https://cdn.cloudflare.steamstatic.com/steam/apps/1086940/header.jpg" },
  { "name": "The Witcher 3: Wild Hunt", "url": "https://store.steampowered.com/app/292030", "note": "Steam", "icon": "https://cdn.cloudflare.steamstatic.com/steam/apps/292030/header.jpg", "links": [ { "label": "Steam", "url": "https://store.steampowered.com/app/292030" }, { "label": "Epic", "url": "https://store.epicgames.com/browse?q=The+Witcher+3" } ] },
  { "name": "Hogwarts Legacy", "url": "https://store.steampowered.com/app/990080", "note": "Steam", "icon": "https://cdn.cloudflare.steamstatic.com/steam/apps/990080/header.jpg", "links": [ { "label": "Steam", "url": "https://store.steampowered.com/app/990080" }, { "label": "Epic", "url": "https://store.epicgames.com/browse?q=Hogwarts+Legacy" } ] },
  { "name": "God of War", "url": "https://store.steampowered.com/app/1593500", "note": "Steam", "icon": "https://cdn.cloudflare.steamstatic.com/steam/apps/1593500/header.jpg", "links": [ { "label": "Steam", "url": "https://store.steampowered.com/app/1593500" }, { "label": "Epic", "url": "https://store.epicgames.com/browse?q=God+of+War" } ] },
  { "name": "Marvel's Spider-Man Remastered", "url": "https://store.steampowered.com/app/1817070", "note": "Steam", "icon": "https://cdn.cloudflare.steamstatic.com/steam/apps/1817070/header.jpg", "links": [ { "label": "Steam", "url": "https://store.steampowered.com/app/1817070" }, { "label": "Epic", "url": "https://store.epicgames.com/browse?q=Spider-Man+Remastered" } ] },
  { "name": "Apex Legends", "url": "https://store.steampowered.com/app/1172470", "note": "Steam - Free", "icon": "https://cdn.cloudflare.steamstatic.com/steam/apps/1172470/header.jpg", "links": [ { "label": "Steam", "url": "https://store.steampowered.com/app/1172470" }, { "label": "Epic", "url": "https://store.epicgames.com/browse?q=Apex+Legends" } ] },
  { "name": "PUBG: Battlegrounds", "url": "https://store.steampowered.com/app/578080", "note": "Steam - Free", "icon": "https://cdn.cloudflare.steamstatic.com/steam/apps/578080/header.jpg", "links": [ { "label": "Steam", "url": "https://store.steampowered.com/app/578080" }, { "label": "Epic", "url": "https://store.epicgames.com/browse?q=PUBG+Battlegrounds" } ] },
  { "name": "EA SPORTS FC 25", "url": "https://store.steampowered.com/app/2669320", "note": "Steam", "icon": "https://cdn.cloudflare.steamstatic.com/steam/apps/2669320/header.jpg", "links": [ { "label": "Steam", "url": "https://store.steampowered.com/app/2669320" }, { "label": "Epic", "url": "https://store.epicgames.com/browse?q=EA+SPORTS+FC+25" } ] },
  { "name": "Call of Duty", "url": "https://store.steampowered.com/search/?term=Call+of+Duty", "note": "Steam", "icon": "https://www.google.com/s2/favicons?domain=battle.net&sz=128", "links": [ { "label": "Steam", "url": "https://store.steampowered.com/search/?term=Call+of+Duty" }, { "label": "Battle.net", "url": "https://us.shop.battle.net/en-us/family/call-of-duty" } ] },
  { "name": "Minecraft", "url": "https://www.minecraft.net", "note": "Official site", "icon": "https://www.google.com/s2/favicons?domain=minecraft.net&sz=128" },
  { "name": "Valorant", "url": "https://playvalorant.com", "note": "Official site - Free", "icon": "https://www.google.com/s2/favicons?domain=playvalorant.com&sz=128" },
  { "name": "Fortnite", "url": "https://store.epicgames.com/p/fortnite", "note": "Epic - Free", "icon": "https://www.google.com/s2/favicons?domain=epicgames.com&sz=128" }
]
)JSON";

std::string ExeDirPath() {
    char path[MAX_PATH] = {};
    if (!::GetModuleFileNameA(nullptr, path, MAX_PATH)) return {};
    std::string p(path);
    size_t slash = p.find_last_of("\\/");
    return slash == std::string::npos ? std::string{} : p.substr(0, slash);
}

} // namespace

std::vector<DetectedGame> ScanLocalGames() {
    std::vector<DetectedGame> out;
    HRESULT hr = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool uninit = SUCCEEDED(hr);
    ScanDesktop(out);
    ScanSteam(out);
    if (uninit) ::CoUninitialize();

    std::sort(out.begin(), out.end(), [](const DetectedGame& a, const DetectedGame& b) {
        return Lower(a.name) < Lower(b.name);
    });
    out.erase(std::unique(out.begin(), out.end(), [](const DetectedGame& a, const DetectedGame& b) {
        return a.path == b.path;
    }), out.end());
    return out;
}

std::string CardsFilePath(const std::string& fileName) {
    // The JSON next to the exe wins: that is the copy in the release
    // folder, the one edited by hand. %APPDATA% is only the fallback for
    // when no copy sits beside the exe.
    std::string exeDir = ExeDirPath();
    if (!exeDir.empty()) {
        std::string beside = exeDir + "\\" + fileName;
        if (::GetFileAttributesA(beside.c_str()) != INVALID_FILE_ATTRIBUTES)
            return beside;
    }
    return ConfigDir() + "\\" + fileName;
}

std::vector<LinkCard> LoadCards(const std::string& fileName) {
    std::string path = CardsFilePath(fileName);
    std::string text;
    if (!ReadWholeFile(path, text)) {
        // First run: prefer the copy shipped next to the exe, else defaults.
        std::string shipped;
        std::string exeDir = ExeDirPath();
        if (!exeDir.empty() && ReadWholeFile(exeDir + "\\" + fileName, shipped)) {
            WriteWholeFile(path, shipped);
            text = shipped;
        } else {
            text = (fileName == "pcs.json") ? kPcsDefaults : kUnofficialDefaults;
            WriteWholeFile(path, text);
        }
    }
    if (fileName == "pcs.json" && text.find("\"links\"") == std::string::npos) {
        // One-time refresh: PCS cards gained per-game source links in v4.6;
        // an older auto-created pcs.json (no links anywhere) is replaced by
        // the new defaults. Files the user edited with links are untouched.
        text = kPcsDefaults;
        WriteWholeFile(path, text);
    }
    return ParseCards(text);
}

void SaveCards(const std::string& fileName, const std::vector<LinkCard>& cards) {
    WriteWholeFile(CardsFilePath(fileName), SerializeCards(cards));
}
