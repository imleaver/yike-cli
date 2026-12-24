#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <stdexcept>
#include <string>
#include <string_view>

// Exit codes are part of the CLI contract; see README.md.
enum Exit { OK = 0, FAIL = 1, USAGE = 2, NOLOGIN = 3, PARTIAL = 4 };

struct Error : std::runtime_error {
    int code;
    long api;
    Error(int c, const std::string& m, long apiErrno = 0) : std::runtime_error(m), code(c), api(apiErrno) {}
};

// MD5 (RFC 1321). Baidu's upload protocol is defined in terms of it.
class Md5 {
    uint32_t s_[4]{0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};
    uint64_t len_ = 0;
    unsigned char buf_[64]{};

    void block(const unsigned char* p) {
        static const std::array<uint32_t, 64> K = {
            0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
            0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
            0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
            0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
            0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
            0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
            0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
            0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391};
        static const int R[4][4] = {{7, 12, 17, 22}, {5, 9, 14, 20}, {4, 11, 16, 23}, {6, 10, 15, 21}};
        uint32_t m[16];
        for (int i = 0; i < 16; i++)
            m[i] = p[i * 4] | p[i * 4 + 1] << 8 | p[i * 4 + 2] << 16 | uint32_t(p[i * 4 + 3]) << 24;
        uint32_t a = s_[0], b = s_[1], c = s_[2], d = s_[3];
        for (int i = 0; i < 64; i++) {
            uint32_t f;
            int g;
            if (i < 16) { f = (b & c) | (~b & d); g = i; }
            else if (i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) % 16; }
            else if (i < 48) { f = b ^ c ^ d; g = (3 * i + 5) % 16; }
            else { f = c ^ (b | ~d); g = (7 * i) % 16; }
            f += a + K[i] + m[g];
            a = d; d = c; c = b;
            int r = R[i / 16][i % 4];
            b += (f << r) | (f >> (32 - r));
        }
        s_[0] += a; s_[1] += b; s_[2] += c; s_[3] += d;
    }

public:
    void update(const void* data, size_t n) {
        auto p = static_cast<const unsigned char*>(data);
        size_t fill = len_ % 64;
        len_ += n;
        if (fill) {
            size_t take = std::min(n, 64 - fill);
            memcpy(buf_ + fill, p, take);
            p += take; n -= take;
            if (fill + take < 64) return;
            block(buf_);
        }
        for (; n >= 64; p += 64, n -= 64) block(p);
        if (n) memcpy(buf_, p, n);
    }
    std::string hex() {
        uint64_t bits = len_ * 8;
        unsigned char pad[72] = {0x80};
        size_t n = (len_ % 64 < 56 ? 56 : 120) - len_ % 64;
        for (int i = 0; i < 8; i++) pad[n + i] = bits >> (8 * i);
        update(pad, n + 8);
        std::string o;
        char t[3];
        for (uint32_t w : s_)
            for (int i = 0; i < 4; i++) { snprintf(t, 3, "%02x", (w >> (8 * i)) & 255); o += t; }
        return o;
    }
    static std::string of(std::string_view s) { Md5 m; m.update(s.data(), s.size()); return m.hex(); }
};

inline std::string base64(std::string_view s) {
    static const char* A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string o;
    for (size_t i = 0; i < s.size(); i += 3) {
        uint32_t v = (unsigned char)s[i] << 16;
        if (i + 1 < s.size()) v |= (unsigned char)s[i + 1] << 8;
        if (i + 2 < s.size()) v |= (unsigned char)s[i + 2];
        o += A[v >> 18];
        o += A[v >> 12 & 63];
        o += i + 1 < s.size() ? A[v >> 6 & 63] : '=';
        o += i + 2 < s.size() ? A[v & 63] : '=';
    }
    return o;
}

inline std::string localTime(long long t) {
    time_t x = t;
    tm b{};
#ifdef _WIN32
    if (localtime_s(&b, &x)) return "";
#else
    if (!localtime_r(&x, &b)) return "";
#endif
    char s[32];
    strftime(s, sizeof s, "%Y-%m-%d %H:%M:%S", &b);
    return s;
}

// YYYY-MM-DD in local time -> epoch; endOfDay returns the last second of that day.
inline long long parseDate(const std::string& s, bool endOfDay) {
    int y, m, d, used = 0;
    if (sscanf(s.c_str(), "%4d-%2d-%2d%n", &y, &m, &d, &used) != 3 || used != (int)s.size())
        throw Error(USAGE, "bad date '" + s + "', expected YYYY-MM-DD");
    tm b{};
    b.tm_year = y - 1900; b.tm_mon = m - 1; b.tm_mday = d + (endOfDay ? 1 : 0); b.tm_isdst = -1;
    tm check = b;
    check.tm_mday = d;
    mktime(&check);
    if (check.tm_mon != m - 1 || check.tm_mday != d) throw Error(USAGE, "no such date: " + s);
    return (long long)mktime(&b) - (endOfDay ? 1 : 0);
}

inline std::string humanSize(double n) {
    const char* u[] = {"B", "KB", "MB", "GB", "TB", "PB"};
    int i = 0;
    while (n >= 1024 && i < 5) { n /= 1024; i++; }
    char s[32];
    snprintf(s, sizeof s, i ? "%.1f %s" : "%.0f %s", n, u[i]);
    return s;
}
