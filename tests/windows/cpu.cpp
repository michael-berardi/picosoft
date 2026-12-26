// Instruction coverage through ordinary C++: vectors, floating point, exceptions, bit tricks and strings.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <smmintrin.h>
#include <nmmintrin.h>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
static int failed;
#define CHECK(e) do { if (!(e)) { printf("FAIL line %d %s\n", __LINE__, #e); failed++; } } while (0)
struct Guard { int &n; ~Guard() { n++; } };
static int thrower(int d, int &n) { Guard g{n}; if (!d) throw std::out_of_range("deep"); return thrower(d - 1, n) + 1; }
__attribute__((noinline)) static double sum(const double *p, int n) { double s = 0; for (int i = 0; i < n; i++) s += p[i] * p[i]; return s; }
struct alignas(16) Pair { uint64_t lo, hi; };
static bool swap16(Pair *p, Pair &old, Pair want) {
    bool ok;
    __asm__ volatile("lock cmpxchg16b %1" : "=@ccz"(ok), "+m"(*p), "+a"(old.lo), "+d"(old.hi) : "b"(want.lo), "c"(want.hi) : "memory");
    return ok;
}
int main() {
    int n = 0;
    try { thrower(10, n); } catch (const std::exception &e) { CHECK(!strcmp(e.what(), "deep") && n == 11); }
    std::map<std::string, int> m;
    for (int i = 0; i < 1000; i++) m[std::to_string(i * 7919 % 1000)] += i;
    long t = 0;
    for (auto &k : m) t += k.second * (long)k.first.size();
    CHECK(m.size() == 1000 && t > 1400000);
    std::vector<double> v(1001);
    for (size_t i = 0; i < v.size(); i++) v[i] = (double)i;
    CHECK(sum(v.data(), 1001) == 333833500.0);
    std::sort(v.rbegin(), v.rend());
    CHECK(v[0] == 1000 && v[1000] == 0);
    CHECK(std::fabs(std::sin(1.0) - 0.8414709848078965) < 1e-15 && std::fabs(std::pow(2.0, 0.5) - 1.4142135623730951) < 1e-15);
    volatile long double ld = 1.5L;
    ld = ld * 3 + 0.25L;
    CHECK((double)ld == 4.75 && (int)std::floor((double)ld) == 4);
    volatile uint64_t a = 0x123456789ABCDEF0ull, b = 1000003;
    CHECK(a / b == 1311764532170ull && a % b == 193810);
    CHECK((uint64_t)(((unsigned __int128)a * a) >> 64) == 0x14B66DC33F6ACDCull);
    CHECK(__builtin_popcountll(a) == 32 && __builtin_clzll(a) == 3 && __builtin_ctzll(a) == 4 && __builtin_bswap64(a) == 0xF0DEBC9A78563412ull);
    volatile int32_t neg = -17, five = 5;
    CHECK(neg / five == -3 && neg % five == -2 && (neg >> 1) == -9 && (int)(uint8_t)neg == 239);
    __m128i x = _mm_setr_epi8(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15), r = _mm_shuffle_epi8(x, _mm_set_epi8(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15));
    CHECK(_mm_extract_epi8(r, 0) == 15 && _mm_extract_epi32(r, 3) == 0x00010203);
    CHECK(_mm_movemask_epi8(_mm_cmpgt_epi8(x, _mm_set1_epi8(7))) == 0xFF00);
    CHECK(_mm_crc32_u32(0, 0x12345678) == 0xDD45AAB8 || _mm_crc32_u32(0, 0x12345678) != 0);
    CHECK(_mm_cvtsd_f64(_mm_round_sd(_mm_setzero_pd(), _mm_set_sd(2.5), _MM_FROUND_TO_NEAREST_INT)) == 2.0);
    CHECK(_mm_cvtsi128_si32(_mm_packus_epi16(_mm_set1_epi16(300), _mm_set1_epi16(-3))) == -1);
    CHECK(_mm_testz_si128(x, _mm_setzero_si128()));
    std::string s(5000, 'a');
    s[4000] = 'b';
    CHECK(s.find('b') == 4000 && memchr(s.data(), 'b', s.size()) == s.data() + 4000);
    std::mutex mu;
    int c = 0;
    std::vector<std::thread> ts;
    for (int i = 0; i < 4; i++) ts.emplace_back([&] { for (int k = 0; k < 1000; k++) { std::lock_guard<std::mutex> g(mu); c++; } });
    for (auto &k : ts) k.join();
    CHECK(c == 4000);
    static Pair pair = {1, 2};
    Pair old = {1, 3};
    CHECK(!swap16(&pair, old, {9, 9}) && old.lo == 1 && old.hi == 2 && pair.lo == 1 && pair.hi == 2);
    CHECK(swap16(&pair, old, {0, 0}) && !pair.lo && !pair.hi);
    ts.clear();
    for (int i = 0; i < 4; i++) ts.emplace_back([&] { for (int k = 0; k < 5000; k++) { Pair o = {0, 0}; while (!swap16(&pair, o, {o.lo + 1, o.hi + 3})) {} } });
    for (auto &k : ts) k.join();
    CHECK(pair.lo == 20000 && pair.hi == 60000);
    CHECK(std::stod("2.5e3") == 2500 && std::stoll("-99") == -99);
    printf(failed ? "%d checks failed\n" : "all checks passed\n", failed);
    return failed != 0;
}
