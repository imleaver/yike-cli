#pragma once
#include <curl/curl.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "util.hpp"

#ifndef O_BINARY
#define O_BINARY 0
#endif

namespace fs = std::filesystem;
using Params = std::vector<std::pair<std::string, std::string>>;

struct Response {
    long status = 0;
    std::string body, disposition, url;
};

// One libcurl handle, with its cookies persisted to a 0600 file.
class Http {
    CURL* c_;
    fs::path jar_;
    std::string loaded_;

    static size_t toString(char* p, size_t, size_t n, void* u) { static_cast<std::string*>(u)->append(p, n); return n; }
    static size_t toFile(char* p, size_t, size_t n, void* u) { return fwrite(p, 1, n, static_cast<FILE*>(u)); }
    static size_t onHeader(char* p, size_t, size_t n, void* u) {
        std::string h(p, n);
        if (n > 20 && strncasecmp(p, "content-disposition:", 20) == 0) static_cast<Response*>(u)->disposition = h.substr(20);
        return n;
    }

    // The Linux release is one static binary, and distributions keep their CA certificates in different places.
    static const char* caFile() {
#ifdef YIKE_FIND_CA
        static const char* found = [] () -> const char* {
            if (const char* e = getenv("SSL_CERT_FILE")) return e;
            for (const char* p : {"/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt",
                                  "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem", "/etc/ssl/ca-bundle.pem", "/etc/ssl/cert.pem"})
                if (access(p, R_OK) == 0) return p;
            return nullptr;
        }();
        return found;
#else
        return nullptr;
#endif
    }

    void reset() {
        curl_easy_reset(c_);  // keeps cookies and connections
        set(CURLOPT_COOKIEFILE, "");  // reset drops this, and without it libcurl ignores Set-Cookie
        set(CURLOPT_USERAGENT, "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/143.0.0.0 Safari/537.36");
        set(CURLOPT_ACCEPT_ENCODING, "");
        set(CURLOPT_CONNECTTIMEOUT, 20L);
        set(CURLOPT_FOLLOWLOCATION, 1L);
        set(CURLOPT_MAXREDIRS, 10L);
        set(CURLOPT_PROTOCOLS_STR, "https,http");
        set(CURLOPT_REDIR_PROTOCOLS_STR, "https,http");
        set(CURLOPT_LOW_SPEED_LIMIT, 1L);
        set(CURLOPT_LOW_SPEED_TIME, 90L);
        set(CURLOPT_NOSIGNAL, 1L);
        if (caFile()) set(CURLOPT_CAINFO, caFile());
    }
    template <class T> void set(CURLoption o, T v) { curl_easy_setopt(c_, o, v); }

    Response run(Response& r) {
        set(CURLOPT_HEADERFUNCTION, onHeader);
        set(CURLOPT_HEADERDATA, &r);
        CURLcode rc = curl_easy_perform(c_);
        if (rc != CURLE_OK) throw Error(FAIL, std::string("network error: ") + curl_easy_strerror(rc));
        curl_easy_getinfo(c_, CURLINFO_RESPONSE_CODE, &r.status);
        char* u = nullptr;
        curl_easy_getinfo(c_, CURLINFO_EFFECTIVE_URL, &u);
        if (u) r.url = u;
        return r;
    }

public:
    explicit Http(fs::path jar) : jar_(std::move(jar)) {
        curl_global_init(CURL_GLOBAL_DEFAULT);
        c_ = curl_easy_init();
        if (!c_) throw Error(FAIL, "cannot initialise libcurl");
        set(CURLOPT_COOKIEFILE, "");
        std::ifstream f(jar_);
        for (std::string l; std::getline(f, l);)
            if (!l.empty()) set(CURLOPT_COOKIELIST, l.c_str());
        loaded_ = dump();
    }
    ~Http() { curl_easy_cleanup(c_); }
    Http(const Http&) = delete;

    std::vector<std::string> cookies() {
        curl_slist* l = nullptr;
        curl_easy_getinfo(c_, CURLINFO_COOKIELIST, &l);
        std::vector<std::string> v;
        for (auto p = l; p; p = p->next) v.push_back(p->data);
        curl_slist_free_all(l);
        return v;
    }
    std::string dump() { std::string s; for (auto& l : cookies()) s += l + "\n"; return s; }
    bool hasCookie(const std::string& name) {
        for (auto& l : cookies())
            if (l.find("\t" + name + "\t") != std::string::npos && l.back() != '\t') return true;
        return false;
    }
    void addCookie(const std::string& name, const std::string& value, const std::string& domain = ".baidu.com") {
        std::string l = "#HttpOnly_" + domain + "\tTRUE\t/\tTRUE\t0\t" + name + "\t" + value;
        set(CURLOPT_COOKIELIST, l.c_str());
    }
    void clearCookies() { set(CURLOPT_COOKIELIST, "ALL"); }

    void save() {
        std::string now = dump();
        if (now == loaded_) return;
        fs::create_directories(jar_.parent_path());
        fs::permissions(jar_.parent_path(), fs::perms::owner_all);
        std::string tmp = jar_.string() + "." + std::to_string(getpid());
        int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_BINARY, 0600);
        if (fd < 0 || write(fd, now.data(), now.size()) != (ssize_t)now.size()) throw Error(FAIL, "cannot write " + tmp);
        close(fd);
        fs::rename(tmp, jar_);
        loaded_ = now;
    }

    std::string encode(const Params& ps) {
        std::string s;
        for (auto& [k, v] : ps) {
            char* e = curl_easy_escape(c_, v.c_str(), (int)v.size());
            s += (s.empty() ? "" : "&") + k + "=" + (e ? e : "");
            curl_free(e);
        }
        return s;
    }
    std::string decode(const std::string& s) {
        int n = 0;
        char* d = curl_easy_unescape(c_, s.c_str(), (int)s.size(), &n);
        std::string o(d ? d : "", d ? n : 0);
        curl_free(d);
        return o;
    }

    Response get(const std::string& url, const Params& q = {}, long timeout = 60) { return request(url, q, nullptr, timeout); }
    Response post(const std::string& url, const Params& q, const Params& form) { return request(url, q, &form, 180); }

    Response request(const std::string& url, const Params& q, const Params* form, long timeout) {
        reset();
        Response r;
        std::string full = q.empty() ? url : url + (url.find('?') == std::string::npos ? "?" : "&") + encode(q);
        set(CURLOPT_URL, full.c_str());
        set(CURLOPT_TIMEOUT, timeout);
        set(CURLOPT_REFERER, "https://photo.baidu.com/photo/web/home");
        curl_slist* h = curl_slist_append(nullptr, "X-Requested-With: XMLHttpRequest");
        set(CURLOPT_HTTPHEADER, h);
        std::string body;
        if (form) {
            body = encode(*form);
            set(CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)body.size());
            set(CURLOPT_POSTFIELDS, body.c_str());
        }
        set(CURLOPT_WRITEFUNCTION, toString);
        set(CURLOPT_WRITEDATA, &r.body);
        try { run(r); } catch (...) { curl_slist_free_all(h); throw; }
        curl_slist_free_all(h);
        return r;
    }

    Response uploadPart(const std::string& url, const Params& q, const std::string& data) {
        reset();
        Response r;
        std::string full = url + "?" + encode(q);
        set(CURLOPT_URL, full.c_str());
        curl_mime* m = curl_mime_init(c_);
        auto* p = curl_mime_addpart(m);
        curl_mime_name(p, "file");
        curl_mime_filename(p, "blob");
        curl_mime_type(p, "application/octet-stream");
        curl_mime_data(p, data.data(), data.size());
        set(CURLOPT_MIMEPOST, m);
        set(CURLOPT_WRITEFUNCTION, toString);
        set(CURLOPT_WRITEDATA, &r.body);
        try { run(r); } catch (...) { curl_mime_free(m); throw; }
        curl_mime_free(m);
        return r;
    }

    Response download(const std::string& url, const fs::path& to) {
        reset();
        Response r;
        FILE* f = fopen(to.string().c_str(), "wb");
        if (!f) throw Error(FAIL, "cannot write " + to.string());
        set(CURLOPT_URL, url.c_str());
        set(CURLOPT_ACCEPT_ENCODING, nullptr);
        set(CURLOPT_REFERER, "https://photo.baidu.com/");
        set(CURLOPT_WRITEFUNCTION, toFile);
        set(CURLOPT_WRITEDATA, f);
        try { run(r); } catch (...) { fclose(f); fs::remove(to); throw; }
        bool ok = fclose(f) == 0;
        if (!ok || r.status / 100 != 2) {
            fs::remove(to);
            throw Error(FAIL, ok ? "download failed: HTTP " + std::to_string(r.status) : "disk write failed");
        }
        return r;
    }
};
