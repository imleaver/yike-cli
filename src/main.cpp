// yike - command line client for 一刻相册 (photo.baidu.com)
#include <set>

#include "api.hpp"
#ifdef _WIN32
#include <io.h>
#endif

static const char* VERSION = "0.1.0";

static const char* HELP = R"(yike - command line client for 一刻相册 (photo.baidu.com)

Usage: yike <command> [arguments] [options]

Session
  login [--no-open]            log in by scanning a QR code
  login --cookie-stdin         log in with a Cookie header read from stdin
  logout                       delete the saved session
  whoami                       account and storage usage

Browse
  list                         newest first, by date taken
  recent                       newest first, by date uploaded
  search --person P            photos of a person (id or exact name)
  search --tag T               photos of a thing or place (id or exact name)
  people | things | places     what the search command accepts
  trash                        files in the recycle bin

  Options: --limit N (default 50, 0 = all)   --type image|video
           --from YYYY-MM-DD  --to YYYY-MM-DD (date taken, inclusive)
           --thumbs DIR  also save a preview (up to 1600 px) of each result

Files
  download FSID... [-o DIR]    save originals
  upload FILE... [--album A]   upload photos or videos
  delete FSID... --yes         move to the recycle bin
  restore FSID...              bring back from the recycle bin

Albums (A is an album id or exact title)
  albums                       list albums
  album files A                list files; takes the browse options
  album create TITLE
  album rename A TITLE
  album add A FSID...
  album remove A FSID... --yes   take out of the album, keep the photos
  album delete A --yes           delete the album, keep the photos

Output: a table on a terminal, JSON when piped. Force with --json or --text.
        --raw returns the server's own records.
        --version prints the version.
Exit codes: 0 ok, 1 failed, 2 bad usage, 3 login needed, 4 some items failed.
Session file: $YIKE_HOME or ~/.config/yike
)";

struct Args {
    std::vector<std::string> pos;
    std::map<std::string, std::string> opt;
    bool has(const std::string& k) const { return opt.count(k); }
    std::string get(const std::string& k, const std::string& d = "") const { auto i = opt.find(k); return i == opt.end() ? d : i->second; }
};

static Args parseArgs(int argc, char** argv) {
    static const std::set<std::string> flags = {"json", "text", "raw", "yes", "no-open", "cookie-stdin", "help", "version"},
                                       valued = {"limit", "type", "from", "to", "thumbs", "person", "tag", "album", "out"};
    Args a;
    bool rest = false;
    for (int i = 1; i < argc; i++) {
        std::string s = argv[i];
        if (rest || s.size() < 2 || s[0] != '-') { a.pos.push_back(s); continue; }
        if (s == "--") { rest = true; continue; }
        if (s == "-o") s = "--out";
        if (s == "-h") s = "--help";
        auto eq = s.find('=');
        std::string k = s.rfind("--", 0) == 0 ? s.substr(2, eq == std::string::npos ? eq : eq - 2) : "";
        if (flags.count(k) && eq == std::string::npos) a.opt[k] = "1";
        else if (valued.count(k)) {
            if (eq != std::string::npos) a.opt[k] = s.substr(eq + 1);
            else if (i + 1 < argc) a.opt[k] = argv[++i];
            else throw Error(USAGE, "--" + k + " needs a value");
        } else throw Error(USAGE, "unknown option " + s + " (see yike --help)");
    }
    return a;
}

static std::vector<std::string> fsids(const Args& a, size_t from) {
    std::vector<std::string> v;
    for (size_t i = from; i < a.pos.size(); i++) {
        auto& s = a.pos[i];
        if (s.empty() || s.size() > 18 || s.find_first_not_of("0123456789") != std::string::npos)
            throw Error(USAGE, "'" + s + "' is not an fsid; get fsids from yike list");
        if (std::find(v.begin(), v.end(), s) == v.end()) v.push_back(s);
    }
    if (v.empty()) throw Error(USAGE, "give at least one fsid");
    return v;
}
static std::string idList(const std::vector<std::string>& v, size_t i, size_t n) {
    std::string s = "[";
    for (size_t k = i; k < std::min(i + n, v.size()); k++) s += (k > i ? "," : "") + v[k];
    return s + "]";
}
static void needYes(const Args& a, const std::string& what) {
    if (!a.has("yes")) throw Error(USAGE, "this would " + what + "; nothing was changed. Repeat with --yes to do it");
}

static std::string safeName(std::string n) {
    n = fs::path(n).filename().string();
    for (char& c : n) if ((unsigned char)c < 32 || c == '/' || c == '\\' || c == 127) c = '_';
#ifdef _WIN32
    for (char& c : n) if (strchr(":*?\"<>|", c)) c = '_';
#endif
    while (!n.empty() && n[0] == '.') n.erase(0, 1);
    return n.substr(0, 200);
}

static json slim(const json& f) {
    json o;
    const json ex = f.value("extra_info", json::object());
    long long cat = num(f, "category");
    std::string taken = ex.is_object() ? str(ex, "date_time") : "";
    if (taken.size() == 19 && taken[4] == ':') taken[4] = taken[7] = '-';
    else taken = num(f, "shoot_time") ? localTime(num(f, "shoot_time")) : "";
    o["fsid"] = str(f, "fsid");
    o["name"] = fs::path(str(f, "path")).filename().string();
    o["type"] = cat == 1 ? "video" : cat == 3 ? "image" : "other";
    o["taken"] = taken;
    o["uploaded"] = num(f, "ctime") ? localTime(num(f, "ctime")) : "";
    o["size"] = num(f, "size");
    if (ex.is_object()) {
        if (num(ex, "width")) { o["width"] = num(ex, "width"); o["height"] = num(ex, "height"); }
        if (cat == 1 && !str(ex, "duration").empty()) o["duration_s"] = num(ex, "duration");
    }
    if (f.contains("location") && f["location"].is_object() && !f["location"].empty()) o["location"] = f["location"];
    return o;
}

static bool textMode = false;

static void emit(const json& j, const std::vector<std::string>& cols = {}) {
    if (!textMode) { std::cout << j.dump(2, ' ', false, json::error_handler_t::replace) << "\n"; return; }
    auto cell = [](const json& r, const std::string& c) {
        if (c == "size" && r.contains(c)) return humanSize((double)num(r, "size"));
        return str(r, c.c_str());
    };
    if (j.is_array()) {
        std::cout.flush();
        std::string head;
        for (auto& c : cols) head += (head.empty() ? "" : "\t") + c;
        std::cout << head << "\n";
        for (auto& r : j) {
            std::string line;
            for (size_t i = 0; i < cols.size(); i++) line += (i ? "\t" : "") + cell(r, cols[i]);
            std::cout << line << "\n";
        }
        std::cerr << j.size() << " item(s)\n";
    } else for (auto& [k, v] : j.items()) std::cout << k << ": " << (v.is_string() ? v.get<std::string>() : v.dump()) << "\n";
}

using Source = std::function<void(const std::function<bool(const json&)>&)>;

// Applies the shared browse options to any stream of file records.
static int browse(Yike& y, const Args& a, const Source& src, bool byTaken) {
    long long limit = 50, from = 0, to = 0;
    try {
        size_t used;
        std::string l = a.get("limit", "50");
        limit = std::stoll(l, &used);
        if (used != l.size() || limit < 0) throw 0;
    } catch (...) { throw Error(USAGE, "--limit must be a number, 0 or more"); }
    if (a.has("from")) from = parseDate(a.get("from"), false);
    if (a.has("to")) to = parseDate(a.get("to"), true);
    std::string type = a.get("type");
    if (!type.empty() && type != "image" && type != "video") throw Error(USAGE, "--type must be image or video");
    json out = json::array();
    std::vector<std::pair<size_t, std::string>> thumbs;
    src([&](const json& f) {
        long long t = num(f, "shoot_time"), cat = num(f, "category");
        if (from && t < from) return !byTaken;  // sorted by date taken: nothing older can match
        if ((to && t > to) || (type == "image" && cat != 3) || (type == "video" && cat != 1)) return true;
        if (f.contains("thumburl") && f["thumburl"].is_array() && !f["thumburl"].empty() && f["thumburl"].back().is_string())
            thumbs.push_back({out.size(), f["thumburl"].back()});
        out.push_back(a.has("raw") ? f : slim(f));
        return !limit || (long long)out.size() < limit;
    });
    int rc = OK;
    if (a.has("thumbs")) {
        fs::path dir = a.get("thumbs");
        fs::create_directories(dir);
        for (auto& [i, url] : thumbs) {
            fs::path p = dir / (str(out[i], "fsid") + ".jpg");
            try {
                if (!fs::exists(p)) y.http.download(url, p);
                out[i]["thumb"] = fs::absolute(p).string();
            } catch (const Error& e) { out[i]["thumb_error"] = e.what(); rc = PARTIAL; }
        }
    }
    std::vector<std::string> cols = {"fsid", "type", "taken", "size", "name"};
    if (a.has("thumbs")) cols.push_back("thumb");
    emit(out, cols);
    return rc;
}

static Source listing(Yike& y, const std::string& path, Params extra) {
    return [&y, path, extra](auto& fn) {
        y.pages([&](auto& c) { Params p = extra; p.push_back({"cursor", c}); return y.call(path, p); }, fn);
    };
}

static json tags(Yike& y, const char* type) {
    json out = json::array();
    listing(y, "/youai/iclass/tag/v1/list", {{"type", type}})([&](const json& t) {
        if (!str(t, "tag_name").empty()) out.push_back({{"id", str(t, "tag_id")}, {"name", str(t, "tag_name")}, {"count", num(t, "pic_count")}});
        return true;
    });
    return out;
}
static json people(Yike& y) {
    json out = json::array();
    listing(y, "/youai/iclass/person/v2/list", {})([&](const json& p) {
        out.push_back({{"id", str(p, "person_id")}, {"name", str(p, "name")}, {"count", num(p, "pic_count")}});
        return true;
    });
    return out;
}
static std::string resolve(const json& options, const std::string& want, const std::string& kind) {
    std::set<std::string> byName;
    for (auto& o : options) {
        if (str(o, "id") == want) return want;
        if (str(o, "name") == want) byName.insert(str(o, "id"));
    }
    if (byName.size() == 1) return *byName.begin();
    throw Error(byName.empty() ? FAIL : USAGE, byName.empty() ? "no " + kind + " with id or exact name '" + want + "'" : "'" + want + "' is ambiguous; use the id");
}

static std::string remoteName(Yike& y, const Response& r, const std::string& url) {
    std::smatch m;
    if (std::regex_search(r.disposition, m, std::regex("filename\\*=(?:UTF-8'')?\"?([^\";\\r\\n]+)", std::regex::icase))) return safeName(y.http.decode(m[1]));
    if (std::regex_search(r.disposition, m, std::regex("filename=\"?([^\";\\r\\n]+)", std::regex::icase))) return safeName(y.http.decode(m[1]));
    if (std::regex_search(url, m, std::regex("[?&]fin=([^&]+)"))) return safeName(y.http.decode(m[1]));
    return "";
}
static std::string fileMd5(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    Md5 m;
    std::string b(1 << 20, 0);
    while (f.read(b.data(), (std::streamsize)b.size()) || f.gcount()) m.update(b.data(), (size_t)f.gcount());
    return m.hex();
}

static json downloadOne(Yike& y, const std::string& id, const fs::path& dir) {
    std::string url = str(y.call("/youai/file/v2/download", {{"fsid", id}}), "dlink");
    if (url.empty()) throw Error(FAIL, "no download link returned");
    fs::path part = dir / ("." + id + ".part");
    auto r = y.http.download(url, part);
    std::string name = remoteName(y, r, url);
    if (name.empty()) name = id;
    fs::path to = dir / name;
    std::string status = "downloaded";
    if (fs::exists(to)) {
        // Different photos often share a camera name, so never overwrite.
        auto same = [&](const fs::path& p) { return fs::exists(p) && fs::is_regular_file(p) && fs::file_size(p) == fs::file_size(part) && fileMd5(p) == fileMd5(part); };
        fs::path alt = dir / (fs::path(name).stem().string() + "_" + id + fs::path(name).extension().string());
        if (same(to)) status = "already_there";
        else { to = alt; if (same(alt)) status = "already_there"; else if (fs::exists(alt)) { fs::remove(part); throw Error(FAIL, "refusing to overwrite " + alt.string()); } }
    }
    if (status == "downloaded") fs::rename(part, to); else fs::remove(part);
    return {{"fsid", id}, {"status", status}, {"size", (long long)fs::file_size(to)}, {"path", fs::absolute(to).lexically_normal().string()}};
}

static int run(const Args& a, const fs::path& home) {
    auto arg = [&](size_t i, const char* what) { if (i >= a.pos.size()) throw Error(USAGE, std::string("missing ") + what + " (see yike --help)"); return a.pos[i]; };
    const std::string cmd = a.pos[0];
    const fs::path jar = home / "session.cookies";

    if (cmd == "logout") {
        bool had = fs::remove(jar);
        emit({{"logged_out", had}});
        return OK;
    }
    Yike y(jar);
    if (cmd == "login") {
        if (a.has("cookie-stdin")) { std::string l; std::getline(std::cin, l); y.loginCookie(l); }
        else y.loginQr(home / "login-qr.png", !a.has("no-open"));
        emit({{"logged_in", true}, {"name", str(y.call("/youai/user/v1/getuinfo"), "nickname")}});
        return OK;
    }
    if (cmd == "whoami") {
        json u = y.call("/youai/user/v1/getuinfo"), q = y.call("/youai/user/v1/quotainfo");
        emit({{"name", str(u, "nickname")}, {"user_key", y.uk()}, {"used", humanSize((double)num(q, "used"))},
              {"used_bytes", num(q, "used")}, {"quota_bytes", num(q, "quota")}, {"unlimited", num(q, "is_unlimit") != 0}});
        return OK;
    }
    if (cmd == "list") return browse(y, a, listing(y, "/youai/file/v1/list", {{"need_thumbnail", "1"}, {"need_filter_hidden", "0"}}), true);
    if (cmd == "recent") return browse(y, a, listing(y, "/youai/file/v1/listrecent", {{"need_thumbnail", "1"}, {"sort_field", "ctime"}}), false);
    if (cmd == "trash") return browse(y, a, listing(y, "/youai/file/v1/listrecycle", {{"need_thumbnail", "1"}}), false);
    if (cmd == "search") {
        if (a.has("person") == a.has("tag")) throw Error(USAGE, "search needs either --person or --tag");
        std::string id;
        if (a.has("person")) id = resolve(people(y), a.get("person"), "person");
        else {
            json all = tags(y, "1");
            for (auto& t : tags(y, "2")) all.push_back(t);
            id = resolve(all, a.get("tag"), "thing or place");
        }
        return browse(y, a, listing(y, "/youai/iclass/index/v1/search", {{"tag_id", id}, {"need_thumbnail", "1"}}), false);
    }
    if (cmd == "people" || cmd == "things" || cmd == "places") {
        emit(cmd == "people" ? people(y) : tags(y, cmd == "things" ? "1" : "2"), {"id", "count", "name"});
        return OK;
    }
    if (cmd == "albums") {
        json out = json::array();
        for (auto& x : y.albums()) {
            if (a.has("raw")) { out.push_back(x); continue; }
            out.push_back({{"album_id", str(x, "album_id")}, {"title", str(x, "title")}, {"files", num(x, "file_cnt")},
                           {"members", num(x, "member_cnt")}, {"created", localTime(num(x, "create_time"))}, {"updated", localTime(num(x, "mtime"))}});
        }
        emit(out, {"album_id", "files", "updated", "title"});
        return OK;
    }
    if (cmd == "download") {
        auto ids = fsids(a, 1);
        fs::path dir = a.get("out", ".");
        fs::create_directories(dir);
        json out = json::array();
        int bad = 0;
        for (auto& id : ids) {
            try { out.push_back(downloadOne(y, id, dir)); }
            catch (const Error& e) { if (e.code == NOLOGIN) throw; bad++; out.push_back({{"fsid", id}, {"status", "failed"}, {"error", e.what()}}); }
        }
        emit(out, {"fsid", "status", "size", "path", "error"});
        return !bad ? OK : bad == (int)ids.size() ? FAIL : PARTIAL;
    }
    if (cmd == "upload") {
        arg(1, "file");
        for (size_t i = 1; i < a.pos.size(); i++) if (!fs::is_regular_file(a.pos[i])) throw Error(USAGE, "not a file: " + a.pos[i]);
        json alb;
        if (a.has("album")) alb = y.album(a.get("album"));
        json out = json::array();
        std::vector<std::string> added;
        int bad = 0;
        for (size_t i = 1; i < a.pos.size(); i++) {
            json r = {{"file", a.pos[i]}};
            try {
                bool tty = isatty(2);
                r.update(y.upload(a.pos[i], [&](double p) { if (tty) std::cerr << "\r" << a.pos[i] << " " << int(p * 100) << "%" << (p >= 1 ? "\n" : "") << std::flush; }));
                if (str(r, "fsid").empty()) throw Error(FAIL, "server returned no fsid");
                added.push_back(str(r, "fsid"));
            } catch (const Error& e) { if (e.code == NOLOGIN) throw; bad++; r["status"] = "failed"; r["error"] = e.what(); }
            out.push_back(r);
        }
        if (!alb.is_null() && !added.empty()) {
            std::string err;
            try { y.albumAdd(alb, added); } catch (const Error& e) { err = e.what(); }
            for (auto& r : out) if (r["status"] != "failed") { if (err.empty()) r["album_id"] = str(alb, "album_id"); else r["album_error"] = err; }
            if (!err.empty()) { emit(out, {"fsid", "status", "size", "file", "album_error"}); return PARTIAL; }
        }
        emit(out, {"fsid", "status", "size", "file", "error"});
        return !bad ? OK : added.empty() ? FAIL : PARTIAL;
    }
    if (cmd == "delete" || cmd == "restore") {
        auto ids = fsids(a, 1);
        if (cmd == "delete") needYes(a, "move " + std::to_string(ids.size()) + " file(s) to the recycle bin");
        for (size_t i = 0; i < ids.size(); i += 100) y.call("/youai/file/v1/" + cmd, {{"fsid_list", idList(ids, i, 100)}});
        emit({{cmd == "delete" ? "deleted" : "restored", ids.size()}, {"fsids", ids}});
        return OK;
    }
    if (cmd == "album") {
        const std::string sub = arg(1, "album command");
        if (sub == "create") {
            std::string title = arg(2, "title");
            json i = y.call("/youai/album/v1/create", {{"title", title}, {"source", "0"}, {"tid", Yike::newTid()}}).value("info", json::object());
            emit({{"album_id", str(i, "album_id")}, {"title", title}});
            return OK;
        }
        static const std::set<std::string> subs = {"files", "rename", "add", "remove", "delete"};
        if (!subs.count(sub)) throw Error(USAGE, "unknown album command '" + sub + "'");
        const std::string want = arg(2, "album");
        std::string title;
        std::vector<std::string> ids;
        if (sub == "rename") title = arg(3, "new title");
        if (sub == "add" || sub == "remove") ids = fsids(a, 3);
        json al = y.album(want);
        const std::string id = str(al, "album_id"), tid = str(al, "tid");
        if (sub == "files") return browse(y, a, [&](auto& fn) { y.albumFiles(id, fn); }, false);
        if (sub == "rename") { y.post("/youai/album/v1/settitle", {{"album_id", id}, {"tid", tid}, {"title", title}}); emit({{"album_id", id}, {"title", title}}); return OK; }
        if (sub == "add") { y.albumAdd(al, ids); emit({{"album_id", id}, {"added", ids.size()}}); return OK; }
        if (sub == "remove") {
            needYes(a, "take " + std::to_string(ids.size()) + " file(s) out of album '" + str(al, "title") + "'");
            // The server wants each file's owner key, which only the album listing has.
            std::set<std::string> left(ids.begin(), ids.end());
            json l = json::array();
            y.albumFiles(id, [&](const json& f) {
                if (left.erase(str(f, "fsid"))) l.push_back({{"fsid", num(f, "fsid")}, {"uk", num(f, "uk")}});
                return !left.empty();
            });
            if (!left.empty()) throw Error(FAIL, "not in this album: " + *left.begin() + "; nothing was changed");
            y.post("/youai/album/v1/delfile", {{"album_id", id}, {"tid", tid}, {"list", l.dump()}, {"del_origin", "0"}});
            emit({{"album_id", id}, {"removed", ids.size()}});
            return OK;
        }
        needYes(a, "delete album '" + str(al, "title") + "' (" + str(al, "file_cnt") + " files; the photos are kept)");
        y.post("/youai/album/v1/delete", {{"album_id", id}, {"tid", tid}, {"delete_origin_image", "0"}});
        emit({{"deleted_album", id}, {"title", str(al, "title")}});
        return OK;
    }
    throw Error(USAGE, "unknown command '" + cmd + "' (see yike --help)");
}

int main(int argc, char** argv) {
    textMode = isatty(1);
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    _setmode(1, _O_BINARY);  // the same bytes on every platform
#endif
    try {
        Args a = parseArgs(argc, argv);
        if (a.has("json") || a.has("raw")) textMode = false;
        else if (a.has("text")) textMode = true;
        if (a.has("version")) { std::cout << "yike " << VERSION << "\n"; return OK; }
        if (a.has("help") || a.pos.empty() || a.pos[0] == "help") { std::cout << HELP; return a.pos.empty() && !a.has("help") ? USAGE : OK; }
        if (a.pos[0] == "selftest" && a.pos.size() == 2 && a.pos[1] == "network") {  // HTTPS works, no login needed
            Http h{fs::path()};
            long status = h.get("https://photo.baidu.com/").status;
            std::cout << "HTTP " << status << "\n";
            return status ? OK : FAIL;
        }
        if (a.pos[0] == "selftest") {  // used by tests/offline.sh
            std::string f(1000000, 'a');
            std::cout << Md5::of("") << "\n" << Md5::of("abc") << "\n" << Md5::of(f) << "\n" << base64("hello") << "\n"
                      << Yike::cleanName("我的 photo (1)é.jpg") << "\n" << Yike::proofOffset("123", "abc", 1700000000, 1000000) << "\n"
                      << parseDate("2026-12-23", true) - parseDate("2026-12-23", false) << "\n" << safeName("../../.ssh/x") << "\n";
            return OK;
        }
        const char *h = getenv("YIKE_HOME"), *u = getenv("HOME");
#ifdef _WIN32
        if (!u) u = getenv("USERPROFILE");
#endif
        if (!h && !u) throw Error(FAIL, "HOME is not set");
        return run(a, h ? fs::path(h) : fs::path(u) / ".config" / "yike");
    } catch (const Error& e) {
        if (textMode) std::cerr << "yike: " << e.what() << "\n";
        else { json j = {{"error", e.what()}, {"exit", e.code}}; if (e.api) j["errno"] = e.api; std::cerr << j.dump() << "\n"; }
        return e.code;
    } catch (const std::exception& e) { std::cerr << "yike: " << e.what() << "\n"; return FAIL; }
}
