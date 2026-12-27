#pragma once
// zip 묶음 읽기와 쓰기(Issue #175). 바이트만 다룬다: 어느 파일을 넣고 어디에 풀지는 files.hpp 가 정한다.
// Windows 의 tar.exe 를 쓰지 않는 까닭: 연결 지점을 따라가 허용 폴더 밖의 파일까지 넣고, 풀 때 크기의 상한이 없다.
// shortcut: 4GB 를 넘는 묶음(zip64), 암호가 걸린 묶음, deflate 가 아닌 방식은 다루지 않는다. 그런 묶음을 자주 만나면 늘린다.
#include <array>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace zip {

using Bytes = std::vector<unsigned char>;
using Sink = std::function<bool(const unsigned char*, size_t)>;                 // 거짓이면 멈춘다
using ReadAt = std::function<bool(uint64_t at, unsigned char*, size_t)>;        // 정확히 그만큼 읽는다

inline uint32_t crc32(uint32_t crc, const unsigned char* p, size_t n) {  // 처음은 0
    static const std::array<uint32_t, 256> t = [] { std::array<uint32_t, 256> v{}; for (uint32_t i = 0; i < 256; ++i) { uint32_t c = i; for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; v[i] = c; } return v; }();
    crc = ~crc;
    while (n--) crc = t[(crc ^ *p++) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

// deflate 의 길이 부호(257~285)와 거리 부호(0~29): 시작 값과 덧붙는 비트 수
constexpr int kLenBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr int kLenBits[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr int kDistBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr int kDistBits[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
constexpr size_t kWindow = 32768;

// ---- 줄이기: 토막마다 앞의 같은 글을 찾아 고정 허프만 부호로 적는다. 줄지 않는 토막(그림, 영상)은 그대로 담는다 ----
class Deflater {
public:
    void add(const unsigned char* p, size_t n) {  // 토막은 서로 가리키지 않는다. 한 번에 1MB 쯤이 알맞다
        const Bytes before = out_; const uint32_t bits = hold_; const int count = held_;
        block(p, n);
        if (out_.size() - before.size() < n) return;
        out_ = before; hold_ = bits; held_ = count;
        for (size_t at = 0; at < n;) {
            const size_t k = n - at < 65535 ? n - at : 65535;
            put(0, 3); if (held_) put(0, 8 - held_);
            for (const size_t v : {k, ~k}) { out_.push_back(static_cast<unsigned char>(v & 0xFF)); out_.push_back(static_cast<unsigned char>(v >> 8 & 0xFF)); }
            out_.insert(out_.end(), p + at, p + at + k); at += k;
        }
    }
    void finish() { put(1, 1); put(1, 2); code(256); if (held_) put(0, 8 - held_); }  // 빈 마지막 토막
    Bytes take() { Bytes v; v.swap(out_); return v; }  // 다 찬 바이트만. 남은 비트는 다음에 이어진다

private:
    void put(uint32_t v, int n) {
        hold_ |= v << held_; held_ += n;
        while (held_ >= 8) { out_.push_back(static_cast<unsigned char>(hold_ & 0xFF)); hold_ >>= 8; held_ -= 8; }
    }
    void flipped(uint32_t v, int n) { uint32_t r = 0; for (int i = 0; i < n; ++i) r = r << 1 | (v >> i & 1); put(r, n); }
    void code(int s) { if (s < 144) flipped(static_cast<uint32_t>(0x30 + s), 8); else if (s < 256) flipped(static_cast<uint32_t>(0x190 + s - 144), 9); else if (s < 280) flipped(static_cast<uint32_t>(s - 256), 7); else flipped(static_cast<uint32_t>(0xC0 + s - 280), 8); }
    void block(const unsigned char* p, size_t n) {
        put(0, 1); put(1, 2);
        std::vector<int> head(32768, -1), prev(n, -1);
        const auto key = [&](size_t i) { return ((p[i] << 10) ^ (p[i + 1] << 5) ^ p[i + 2]) & 32767; };
        for (size_t i = 0; i < n;) {
            size_t best = 0, back = 0;
            if (i + 3 <= n) {
                int c = head[static_cast<size_t>(key(i))];
                for (int tries = 32; c >= 0 && tries-- && i - static_cast<size_t>(c) <= kWindow; c = prev[static_cast<size_t>(c)]) {
                    size_t k = 0; const unsigned char* q = p + c;
                    while (k < 258 && i + k < n && q[k] == p[i + k]) ++k;
                    if (k > best) { best = k; back = i - static_cast<size_t>(c); if (k == 258) break; }
                }
            }
            const size_t step = best >= 3 ? best : 1;
            if (best >= 3) {
                int l = 28; while (kLenBase[l] > static_cast<int>(best)) --l;
                int d = 29; while (kDistBase[d] > static_cast<int>(back)) --d;
                code(257 + l); put(static_cast<uint32_t>(static_cast<int>(best) - kLenBase[l]), kLenBits[l]);
                flipped(static_cast<uint32_t>(d), 5); put(static_cast<uint32_t>(static_cast<int>(back) - kDistBase[d]), kDistBits[d]);
            } else code(p[i]);
            for (const size_t end = i + step; i < end; ++i) if (i + 3 <= n) { const size_t h = static_cast<size_t>(key(i)); prev[i] = head[h]; head[h] = static_cast<int>(i); }
        }
        code(256);
    }
    Bytes out_; uint32_t hold_ = 0; int held_ = 0;
};

// ---- 풀기. 망가졌거나, 읽기가 끊기거나, sink 가 거짓을 내면 거짓이다. 얼마나 커져도 되는지는 sink 가 정한다 ----
class Inflater {
public:
    Inflater(std::function<int()> byte, const Sink& sink) : byte_(std::move(byte)), sink_(sink), window_(kWindow) {}  // byte: 다음 바이트, 없으면 -1
    bool run() {
        for (bool last = false; !last;) {
            last = bits(1) == 1; const int kind = bits(2);
            if (bad_ || kind == 3) return false;
            if (kind == 0) { if (!stored()) return false; continue; }
            Tree lens, dists;
            if (kind == 1) { std::vector<unsigned char> l(288, 8); std::fill(l.begin() + 144, l.begin() + 256, static_cast<unsigned char>(9)); std::fill(l.begin() + 256, l.begin() + 280, static_cast<unsigned char>(7)); lens.make(l.data(), 288); const std::vector<unsigned char> d(30, 5); dists.make(d.data(), 30); }
            else if (!trees(lens, dists)) return false;
            if (!codes(lens, dists)) return false;
        }
        return flush();
    }

private:
    struct Tree {
        std::array<int, 16> count{}; std::vector<int> symbol;
        bool make(const unsigned char* len, int n) {  // 너무 많은 부호면 거짓. 모자란 부호는 읽다가 걸린다
            count.fill(0); symbol.assign(static_cast<size_t>(n), 0);
            for (int i = 0; i < n; ++i) ++count[len[i]];
            count[0] = 0; int left = 1; std::array<int, 16> at{};
            for (size_t i = 1; i < 16; ++i) { left = left * 2 - count[i]; if (left < 0) return false; at[i] = at[i - 1] + count[i - 1]; }
            for (int i = 0; i < n; ++i) if (len[i]) symbol[static_cast<size_t>(at[len[i]]++)] = i;
            return true;
        }
    };
    int bits(int n) {
        while (held_ < n) { const int b = byte_(); if (b < 0) { bad_ = true; return 0; } hold_ |= static_cast<uint32_t>(b) << held_; held_ += 8; }
        const int v = static_cast<int>(hold_ & ((1u << n) - 1)); hold_ >>= n; held_ -= n; return v;
    }
    int next(const Tree& t) {
        int code = 0, first = 0, index = 0;
        for (size_t i = 1; i < 16; ++i) {
            code |= bits(1); if (bad_) return -1;
            const int c = t.count[i];
            if (code - c < first) return t.symbol[static_cast<size_t>(index + code - first)];
            index += c; first = (first + c) << 1; code <<= 1;
        }
        return -1;
    }
    bool put(unsigned char c) { window_[at_++] = c; ++total_; return at_ < kWindow || flush(); }
    bool flush() { const size_t n = at_; at_ = 0; return !n || sink_(window_.data(), n); }  // 창이 차면 내보내고 처음부터 덮어쓴다. 앞의 글은 창에 남는다
    bool stored() {
        hold_ = 0; held_ = 0;  // 바이트의 처음부터
        const int n = bits(16), m = bits(16);
        if (bad_ || (n ^ m) != 0xFFFF) return false;
        for (int i = 0; i < n; ++i) { const int c = bits(8); if (bad_ || !put(static_cast<unsigned char>(c))) return false; }
        return true;
    }
    bool trees(Tree& lens, Tree& dists) {
        const int nl = bits(5) + 257, nd = bits(5) + 1, nc = bits(4) + 4; std::array<unsigned char, 320> len{};
        if (bad_ || nl > 286 || nd > 30) return false;
        for (int i = 0; i < nc; ++i) len[std::array<size_t, 19>{16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15}[static_cast<size_t>(i)]] = static_cast<unsigned char>(bits(3));
        Tree t; if (bad_ || !t.make(len.data(), 19)) return false;
        len.fill(0);
        for (int i = 0; i < nl + nd;) {
            const int s = next(t); if (s < 0) return false;
            if (s < 16) { len[static_cast<size_t>(i++)] = static_cast<unsigned char>(s); continue; }
            if (s == 16 && !i) return false;
            const unsigned char v = s == 16 ? len[static_cast<size_t>(i - 1)] : static_cast<unsigned char>(0);
            int k = s == 16 ? 3 + bits(2) : s == 17 ? 3 + bits(3) : 11 + bits(7);
            if (bad_ || i + k > nl + nd) return false;
            while (k--) len[static_cast<size_t>(i++)] = v;
        }
        return len[256] && lens.make(len.data(), nl) && dists.make(len.data() + nl, nd);
    }
    bool codes(const Tree& lens, const Tree& dists) {
        for (;;) {
            const int s = next(lens);
            if (s < 0 || s > 285) return false;
            if (s == 256) return true;
            if (s < 256) { if (!put(static_cast<unsigned char>(s))) return false; continue; }
            int k = kLenBase[s - 257] + bits(kLenBits[s - 257]); const int d = next(dists);
            if (bad_ || d < 0 || d > 29) return false;
            const size_t back = static_cast<size_t>(kDistBase[d] + bits(kDistBits[d]));
            if (bad_ || back > total_) return false;  // 아직 나오지 않은 글을 가리킨다
            while (k--) if (!put(window_[(at_ + kWindow - back) % kWindow])) return false;
        }
    }
    std::function<int()> byte_; const Sink& sink_; std::vector<unsigned char> window_;
    size_t at_ = 0; uint64_t total_ = 0; uint32_t hold_ = 0; int held_ = 0; bool bad_ = false;
};

// ---- 묶음 ----
struct Entry {
    std::string name; bool utf8 = true;             // 묶음에 적힌 이름 그대로. utf8: 이름이 UTF-8 이라는 표시
    uint16_t method = 8, time = 0, date = 0x21;     // DOS 시각. 처음 값은 1980-01-01
    uint32_t crc = 0, packed = 0, size = 0, at = 0; // at: 머리의 자리
    bool folder = false, locked = false, link = false;
};
inline void le(Bytes& b, uint32_t v, int n) { for (int i = 0; i < n; ++i) b.push_back(static_cast<unsigned char>(v >> 8 * i & 0xFF)); }
inline uint32_t le(const unsigned char* p, int n) { uint32_t v = 0; for (int i = 0; i < n; ++i) v |= static_cast<uint32_t>(p[i]) << 8 * i; return v; }

// 묶음 쓰기: 항목마다 open → write… → close, 끝에 end. 크기는 뒤에 적는다(머리를 고쳐 쓰지 않는다)
class Writer {
public:
    explicit Writer(Sink s) : sink_(std::move(s)) {}
    bool open(const std::string& name, bool folder, uint16_t time, uint16_t date) {
        Entry e; e.name = name; e.folder = folder; e.time = time; e.date = date; e.at = static_cast<uint32_t>(at_); e.method = folder ? 0 : 8;
        entries_.push_back(e); pack_ = Deflater();
        Bytes b; le(b, 0x04034b50, 4); common(b, e, folder ? 0x800 : 0x808); le(b, 0, 2); b.insert(b.end(), name.begin(), name.end());
        return send(b);
    }
    bool write(const unsigned char* p, size_t n) { Entry& e = entries_.back(); e.crc = crc32(e.crc, p, n); e.size += static_cast<uint32_t>(n); pack_.add(p, n); return packed(); }
    bool close() {
        Entry& e = entries_.back(); if (e.folder) return true;
        pack_.finish(); if (!packed()) return false;
        Bytes b; le(b, 0x08074b50, 4); le(b, e.crc, 4); le(b, e.packed, 4); le(b, e.size, 4);
        return send(b);
    }
    bool end() {
        const uint64_t from = at_; if (entries_.size() > 65534) return false;
        for (const Entry& e : entries_) {
            Bytes b; le(b, 0x02014b50, 4); le(b, 20, 2); common(b, e, e.folder ? 0x800 : 0x808); le(b, 0, 2); le(b, 0, 2); le(b, 0, 2); le(b, 0, 2); le(b, e.folder ? 0x10 : 0x20, 4); le(b, e.at, 4); b.insert(b.end(), e.name.begin(), e.name.end());
            if (!send(b)) return false;
        }
        const uint32_t n = static_cast<uint32_t>(entries_.size()); Bytes b;
        le(b, 0x06054b50, 4); le(b, 0, 4); le(b, n, 2); le(b, n, 2); le(b, static_cast<uint32_t>(at_ - from), 4); le(b, static_cast<uint32_t>(from), 4); le(b, 0, 2);
        return send(b);
    }

private:
    static void common(Bytes& b, const Entry& e, uint32_t flags) { le(b, 20, 2); le(b, flags, 2); le(b, e.method, 2); le(b, e.time, 2); le(b, e.date, 2); le(b, e.crc, 4); le(b, e.packed, 4); le(b, e.size, 4); le(b, static_cast<uint32_t>(e.name.size()), 2); }
    bool packed() { const Bytes b = pack_.take(); entries_.back().packed += static_cast<uint32_t>(b.size()); return b.empty() || send(b); }
    bool send(const Bytes& b) { at_ += b.size(); return at_ < 0xFFFFFFFFull && sink_(b.data(), b.size()); }
    Sink sink_; Deflater pack_; std::vector<Entry> entries_; uint64_t at_ = 0;
};

// 가운데 목록을 읽는다. zip 이 아니거나 망가졌거나 zip64 면 거짓
inline bool list(uint64_t size, const ReadAt& read, std::vector<Entry>& out, size_t max) {
    out.clear(); if (size < 22) return false;
    Bytes tail(static_cast<size_t>(size < 65557 ? size : 65557)); const uint64_t base = size - tail.size();
    if (!read(base, tail.data(), tail.size())) return false;
    size_t e = tail.size() - 22;
    while (le(&tail[e], 4) != 0x06054b50 || e + 22 + le(&tail[e + 20], 2) != tail.size()) if (e-- == 0) return false;
    const uint32_t count = le(&tail[e + 10], 2), bytes = le(&tail[e + 12], 4), from = le(&tail[e + 16], 4);
    if (count == 0xFFFF || count != le(&tail[e + 8], 2) || static_cast<uint64_t>(from) + bytes > base + e || count > bytes / 46) return false;
    Bytes b(bytes); if (bytes && !read(from, b.data(), b.size())) return false;
    size_t p = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (p + 46 > b.size() || le(&b[p], 4) != 0x02014b50) return false;
        const size_t n = le(&b[p + 28], 2), skip = n + le(&b[p + 30], 2) + le(&b[p + 32], 2);
        if (p + 46 + skip > b.size()) return false;
        Entry x; const uint32_t flags = le(&b[p + 8], 2), attrs = le(&b[p + 38], 4);
        x.name.assign(reinterpret_cast<const char*>(&b[p]) + 46, n); x.utf8 = (flags & 0x800) != 0; x.locked = (flags & 0x41) != 0;
        x.method = static_cast<uint16_t>(le(&b[p + 10], 2)); x.time = static_cast<uint16_t>(le(&b[p + 12], 2)); x.date = static_cast<uint16_t>(le(&b[p + 14], 2));
        x.crc = le(&b[p + 16], 4); x.packed = le(&b[p + 20], 4); x.size = le(&b[p + 24], 4); x.at = le(&b[p + 42], 4);
        x.folder = !x.name.empty() && (x.name.back() == '/' || x.name.back() == '\\'); x.link = (attrs >> 16 & 0xF000) == 0xA000;
        if (x.size == 0xFFFFFFFFu || x.packed == 0xFFFFFFFFu || x.at == 0xFFFFFFFFu) return false;
        out.push_back(x); p += 46 + skip;
        if (out.size() > max) return true;  // 부른 쪽이 너무 많다고 말한다
    }
    return true;
}

// 항목 하나를 푼다. 적힌 크기를 넘거나, 모자라거나, crc 가 다르면 거짓
inline bool extract(uint64_t size, const ReadAt& read, const Entry& e, const Sink& sink) {
    unsigned char h[30];
    if (static_cast<uint64_t>(e.at) + 30 > size || !read(e.at, h, 30) || le(h, 4) != 0x04034b50) return false;
    uint64_t at = static_cast<uint64_t>(e.at) + 30 + le(h + 26, 2) + le(h + 28, 2); const uint64_t stop = at + e.packed;
    if (stop > size) return false;
    uint32_t crc = 0; uint64_t done = 0; bool wrote = true;
    const Sink checked = [&](const unsigned char* p, size_t n) { done += n; if (done > e.size) return false; crc = crc32(crc, p, n); return wrote = sink(p, n); };
    Bytes buf(65536); size_t have = 0, used = 0;
    const auto fill = [&] { have = static_cast<size_t>(stop - at < buf.size() ? stop - at : buf.size()); used = 0; if (!have || !read(at, buf.data(), have)) return false; at += have; return true; };
    if (e.method == 0) { while (at < stop) if (!fill() || !checked(buf.data(), have)) return false; }
    else if (e.method != 8 || !Inflater([&] { return used < have || fill() ? static_cast<int>(buf[used++]) : -1; }, checked).run()) return false;
    return wrote && done == e.size && crc == e.crc;
}

}  // namespace zip
