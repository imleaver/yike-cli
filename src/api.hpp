#pragma once
#include <chrono>
#include <functional>
#include <iostream>
#include <nlohmann/json.hpp>
#include <random>
#include <regex>
#include <thread>

#include "http.hpp"
#ifdef _WIN32
#include <shellapi.h>
#endif

using json = nlohmann::ordered_json;

inline void sleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

// Baidu returns the same id as a number in one endpoint and a string in another.
inline std::string str(const json& j, const char* k) {
    auto it = j.find(k);
    if (it == j.end() || it->is_null()) return "";
    return it->is_string() ? it->get<std::string>() : it->dump();
}
inline long long num(const json& j, const char* k) {
    auto s = str(j, k);
    try { return s.empty() ? 0 : std::stoll(s); } catch (...) { return 0; }
}

class Yike {
    static constexpr const char* BASE = "https://photo.baidu.com";
    std::string bdstoken_, uk_;

    static json parse(const Response& r, const std::string& what) {
        try { return json::parse(r.body); }
        catch (...) { throw Error(FAIL, what + ": unexpected non-JSON reply (HTTP " + std::to_string(r.status) + ")"); }
    }

public:
    Http http;
    explicit Yike(const fs::path& jar) : http(jar) {}

    // The web page embeds the CSRF token (bdstoken) and the numeric user key (uk).
    void session() {
        if (!bdstoken_.empty()) return;
        if (!http.hasCookie("BDUSS")) throw Error(NOLOGIN, "not logged in; run: yike login");
        auto r = http.get(std::string(BASE) + "/photo/web/home");
        std::smatch m;
        static const std::regex tok(R"(bdstoken["']?\s*[:=]\s*["']([0-9a-zA-Z]+)["'])"), uk(R"([^a-zA-Z_]uk["']?\s*[:=]\s*["']?(\d+))");
        if (!std::regex_search(r.body, m, tok)) throw Error(NOLOGIN, "session expired or incomplete; run: yike login");
        bdstoken_ = m[1];
        if (std::regex_search(r.body, m, uk)) uk_ = m[1];
    }
    const std::string& uk() { session(); return uk_; }

    json call(const std::string& path, Params q = {}, const Params* form = nullptr) {
        session();
        q.insert(q.begin(), {{"clienttype", "70"}, {"bdstoken", bdstoken_}});
        for (int attempt = 0;; attempt++) {
            json j = parse(http.request(BASE + path, q, form, form ? 180 : 60), path);
            long e = (long)num(j, "errno");
            if (e == 0) return j;
            if (e == 50005 && attempt < 3) { sleepMs(2000 << attempt); continue; }  // rate limited
            if (e == -6) throw Error(NOLOGIN, "session expired; run: yike login", e);
            static const std::map<long, std::string> known = {
                {2, "invalid parameter"}, {50504, "no file with that fsid"}, {50005, "rate limited, try again later"}, {50007, "over the 500 MB limit"},
                {50807, "no download permission"}, {50808, "album limit reached"}, {50824, "album is empty"}};
            auto it = known.find(e);
            throw Error(FAIL, path + ": " + (it != known.end() ? it->second : "server refused the request") + " (errno " + std::to_string(e) + ")", e);
        }
    }
    json post(const std::string& path, const Params& form) { return call(path, {}, &form); }

    // Walks cursor pages until fn returns false or the server has no more.
    void pages(const std::function<json(const std::string&)>& fetch, const std::function<bool(const json&)>& fn) {
        std::string cursor;
        for (;;) {
            json p = fetch(cursor);
            if (p.contains("list") && p["list"].is_array())
                for (auto& x : p["list"]) if (!fn(x)) return;
            std::string next = str(p, "cursor");
            if (!num(p, "has_more") || next.empty() || next == cursor) return;
            cursor = next;
            sleepMs(120);
        }
    }

    static std::string newGid() {
        std::random_device rd;
        std::string g = "xxxxxxx-xxxx-4xxx-xxxx-xxxxxxxxxxxx";
        for (char& c : g) if (c == 'x') c = "0123456789ABCDEF"[rd() % 16];
        return g;
    }

    // ---- login ----------------------------------------------------------
    void finishLogin() {
        bdstoken_.clear();
        session();
        http.save();
    }

    // Takes the session out of Baidu's reply to a confirmed QR scan. The main cookies arrive as
    // Set-Cookie; the photo site also wants a per-product token, and shares 百度网盘's ("netdisk").
    void acceptLogin(const Response& login) {
        // The reply is JavaScript rather than strict JSON, so pick fields out by name.
        auto field = [&](const char* k) {
            std::smatch m;
            return std::regex_search(login.body, m, std::regex(std::string("[\"']") + k + R"(["']\s*:\s*["']([^"']*)["'])")) ? m[1].str() : std::string();
        };
        const std::string no = field("no");
        if (!no.empty() && no != "0")
            throw Error(FAIL, "Baidu refused the QR login: " + field("msg") + " (code " + no + ")", std::atol(no.c_str()));
        if (!http.hasCookie("BDUSS") && !field("bduss").empty()) http.addCookie("BDUSS", field("bduss"));
        std::smatch m;
        if (!http.hasCookie("BDUSS") || !std::regex_search(login.body, m, std::regex("netdisk#([0-9A-Za-z]+)")))
            throw Error(FAIL, "Baidu accepted the scan but returned an incomplete session (HTTP " + std::to_string(login.status) + ")");
        http.addCookie("STOKEN", m[1], ".photo.baidu.com");
    }

    void loginQr(const fs::path& png, bool openViewer) {
        const std::string pass = "https://passport.baidu.com";
        const Params common = {{"tpl", "yaxsp"}, {"apiver", "v3"}};
        auto with = [&](Params p) { p.insert(p.end(), common.begin(), common.end()); return p; };
        auto now = [] { return std::to_string(time(nullptr)) + "000"; };
        const std::string gid = newGid();
        http.clearCookies();
        http.get(pass + "/v2/?login");  // sets BAIDUID, which the login flow expects
        json q = parse(http.get(pass + "/v2/api/getqrcode", with({{"lp", "pc"}, {"qrloginfrom", "pc"}, {"gid", gid}})), "getqrcode");
        std::string sign = str(q, "sign");
        if (sign.empty()) throw Error(FAIL, "Baidu did not issue a QR code");
        fs::create_directories(png.parent_path());
        struct Cleanup { fs::path p; ~Cleanup() { std::error_code e; fs::remove(p, e); } } cleanup{png};
        http.download(pass + "/v2/api/qrcode?sign=" + sign + "&lp=pc&qrloginfrom=pc", png);
        std::cerr << "Scan this QR code with the 一刻相册 or 百度 app, then confirm on the phone:\n  " << png.string() << "\n";
        if (openViewer) {
#ifdef _WIN32
            ShellExecuteW(nullptr, L"open", png.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
#ifdef __APPLE__
            const char* opener = "open";
#else
            const char* opener = "xdg-open";
#endif
            if (fork() == 0) { execlp(opener, opener, png.c_str(), (char*)nullptr); _exit(127); }
#endif
        }
        bool scanned = false;
        for (time_t end = time(nullptr) + 180; time(nullptr) < end;) {
            Response r;
            try { r = http.get(pass + "/channel/unicast", with({{"channel_id", sign}, {"gid", gid}, {"tt", now()}, {"callback", ""}, {"_sdkFrom", "1"}}), 45); }
            catch (const Error&) { sleepMs(1000); continue; }
            auto a = r.body.find('{'), b = r.body.rfind('}');
            if (a == std::string::npos || b == std::string::npos) { sleepMs(1000); continue; }
            json j = json::parse(r.body.substr(a, b - a + 1), nullptr, false);
            std::string cv = j.is_object() ? str(j, "channel_v") : "";
            if (cv.empty()) { sleepMs(1000); continue; }
            json v = json::parse(cv, nullptr, false);
            if (!v.is_object()) { sleepMs(1000); continue; }
            long st = (long)num(v, "status");
            std::string token = str(v, "v");
            if (st == 1 && !scanned) { scanned = true; std::cerr << "Scanned. Confirm the login on your phone...\n"; }
            if (st == 2) throw Error(FAIL, "login was cancelled on the phone");
            if (st == 0 && !token.empty()) {
                auto login = http.get(pass + "/v3/login/main/qrbdusslogin", with({{"v", now()}, {"bduss", token},
                    {"u", std::string(BASE) + "/photo/web/home"}, {"loginVersion", "v4"}, {"qrcode", "1"}, {"tt", now()}}));
                acceptLogin(login);
                finishLogin();
                return;
            }
            sleepMs(500);
        }
        throw Error(FAIL, "QR code expired; run yike login again");
    }

    void loginCookie(const std::string& header) {
        http.clearCookies();
        std::string s = header.rfind("Cookie:", 0) == 0 ? header.substr(7) : header;
        std::stringstream ss(s);
        for (std::string kv; std::getline(ss, kv, ';');) {
            kv = std::regex_replace(kv, std::regex(R"(^\s+|\s+$)"), "");
            auto eq = kv.find('=');
            if (eq != std::string::npos && kv.find('\t') == std::string::npos) http.addCookie(kv.substr(0, eq), kv.substr(eq + 1));
        }
        if (!http.hasCookie("BDUSS")) throw Error(USAGE, "that cookie string has no BDUSS value");
        finishLogin();
    }

    // ---- albums ---------------------------------------------------------
    json albums() {
        json out = json::array();
        pages([&](auto& c) { return call("/youai/album/v1/list", {{"cursor", c}, {"limit", "100"}, {"need_amount", "1"}, {"need_member", "0"}, {"field", "mtime"}}); },
              [&](auto& x) { out.push_back(x); return true; });
        return out;
    }
    json album(const std::string& idOrTitle) {
        json hits = json::array();
        for (auto& a : albums()) {
            if (str(a, "album_id") == idOrTitle) return a;
            if (str(a, "title") == idOrTitle) hits.push_back(a);
        }
        if (hits.size() == 1) return hits[0];
        if (hits.empty()) throw Error(FAIL, "no album with id or exact title '" + idOrTitle + "'");
        throw Error(USAGE, std::to_string(hits.size()) + " albums are titled '" + idOrTitle + "'; use the album id");
    }
    void albumFiles(const std::string& id, const std::function<bool(const json&)>& fn) {
        pages([&](auto& c) { return post("/youai/album/v1/listfile", {{"cursor", c}, {"album_id", id}, {"need_amount", "1"}, {"limit", "100"}, {"passwd", ""}}); }, fn);
    }
    static std::string newTid() {
        std::random_device rd;
        return "3" + std::to_string(time(nullptr)) + std::to_string(1000000 + rd() % 9000000);
    }
    void albumAdd(const json& album, const std::vector<std::string>& fsids) {
        for (size_t i = 0; i < fsids.size(); i += 30) {
            json l = json::array();
            for (size_t k = i; k < std::min(i + 30, fsids.size()); k++) l.push_back({{"fsid", std::stoll(fsids[k])}});
            post("/youai/album/v1/addfile", {{"album_id", str(album, "album_id")}, {"tid", str(album, "tid")},
                 {"upload_time", std::to_string(time(nullptr))}, {"list", l.dump()}});
        }
    }

    // ---- upload ---------------------------------------------------------
    static std::string cleanName(const std::string& n) {
        // Same rule as the web app: runs of anything but [A-Za-z0-9.] and CJK become "_".
        std::string o;
        bool gap = false;
        for (size_t i = 0; i < n.size();) {
            unsigned char c = n[i];
            size_t len = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
            uint32_t cp = c;
            if (len == 3 && i + 2 < n.size()) cp = (c & 15) << 12 | (n[i + 1] & 63) << 6 | (n[i + 2] & 63);
            bool keep = len == 1 ? isalnum(c) || c == '.' : len == 3 && cp >= 0x4e00 && cp <= 0x9fa5;
            if (keep) { o += n.substr(i, len); gap = false; }
            else if (!gap) { o += '_'; gap = true; }
            i += len;
        }
        return "/" + o;
    }
    // Baidu asks for 256 KB from an offset derived from the user key, file hash and time.
    static uint64_t proofOffset(const std::string& uk, const std::string& md5, long long t, uint64_t size) {
        long long span = (long long)size - 262144 + 1;
        if (!span) return 0;
        return std::stoull(Md5::of(uk + md5 + std::to_string(t)).substr(0, 8), nullptr, 16) % (uint64_t)std::llabs(span);
    }

    json upload(const fs::path& file, const std::function<void(double)>& progress) {
        uint64_t size = fs::file_size(file);
        if (!size) throw Error(FAIL, "file is empty");
        const uint64_t GB4 = 4294967296ull, chunk = size < GB4 ? 4194304 : size < 2 * GB4 ? 8388608 : 16777216;
        std::ifstream in(file, std::ios::binary);
        if (!in) throw Error(FAIL, "cannot read file");
        auto readAt = [&](uint64_t off, uint64_t n) {
            if (off >= size) return std::string();
            std::string b(std::min(n, size - off), 0);
            in.clear();
            in.seekg((std::streamoff)off);
            if (!in.read(b.data(), (std::streamsize)b.size())) throw Error(FAIL, "file changed or unreadable during upload");
            return b;
        };
        Md5 whole;
        json blocks = json::array();
        for (uint64_t o = 0; o < size; o += chunk) {
            auto b = readAt(o, chunk);
            whole.update(b.data(), b.size());
            blocks.push_back(Md5::of(b));
        }
        const std::string md5 = whole.hex(), path = cleanName(file.filename().string());
        struct stat st{};
        stat(file.string().c_str(), &st);
        const long long now = time(nullptr);
        const uint64_t off = proofOffset(uk(), md5, now, size);
        const Params base = {{"isdir", "0"}, {"rtype", "1"}, {"ctype", "11"}, {"path", path}, {"size", std::to_string(size)}, {"content-md5", md5}};
        Params pre = base;
        for (auto& kv : Params{{"autoinit", "1"}, {"slice-md5", Md5::of(readAt(0, 262144))}, {"block_list", blocks.dump()},
                               {"local_ctime", std::to_string((long long)st.st_mtime)}, {"local_mtime", std::to_string((long long)st.st_mtime)},
                               {"data_time", std::to_string(now)}, {"data_offset", std::to_string(off)}, {"data_length", "262144"},
                               {"data_content", base64(readAt(off, 262144))}})
            pre.push_back(kv);
        json p = post("/youai/file/v1/precreate", pre);
        if (num(p, "return_type") != 1) {  // the server already has this content
            json d = p.value("data", json::object());
            return {{"fsid", str(d, "fs_id")}, {"md5", md5}, {"size", size}, {"status", "already_there"}};
        }
        const std::string upid = str(p, "uploadid");
        std::vector<std::string> hosts;
        try {
            json l = json::parse(http.get("https://pcs.baidu.com/rest/2.0/pcs/file", {{"method", "locateupload"}}).body);
            if (l.contains("server")) for (auto& h : l["server"]) if (h.is_string()) hosts.push_back(h);
        } catch (...) {}
        static const std::regex okHost(R"([a-zA-Z0-9.-]+\.(baidu|baidupcs)\.com)");
        std::erase_if(hosts, [&](auto& h) { return !std::regex_match(h, okHost); });
        hosts.push_back("c4.pcs.baidu.com");
        json remote = json::array();
        size_t host = 0;
        for (uint64_t i = 0, n = blocks.size(); i < n; i++) {
            auto part = readAt(i * chunk, chunk);
            for (int attempt = 0;; attempt++) {
                std::string why;
                try {
                    auto r = http.uploadPart("https://" + hosts[host % hosts.size()] + "/rest/2.0/pcs/superfile2",
                        {{"method", "upload"}, {"app_id", "16051585"}, {"channel", "chunlei"}, {"clienttype", "70"}, {"web", "1"},
                         {"path", path}, {"uploadid", upid}, {"partseq", std::to_string(i)}}, part);
                    json j = json::parse(r.body, nullptr, false);
                    std::string got = j.is_object() ? str(j, "md5") : "";
                    if (got == blocks[i].get<std::string>()) { remote.push_back(got); break; }
                    why = got.empty() ? "HTTP " + std::to_string(r.status) : "checksum mismatch";
                } catch (const Error& e) { why = e.what(); }
                if (attempt == 4) throw Error(FAIL, "part " + std::to_string(i + 1) + " failed: " + why);
                host++;
                sleepMs(1000 << attempt);
            }
            progress(double(i + 1) / n);
        }
        Params fin = base;
        fin.push_back({"uploadid", upid});
        fin.push_back({"block_list", remote.dump()});
        json d = post("/youai/file/v1/create", fin).value("data", json::object());
        return {{"fsid", str(d, "fs_id")}, {"md5", md5}, {"size", size}, {"status", "uploaded"}};
    }
};
