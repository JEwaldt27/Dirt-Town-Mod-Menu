#include "sig.h"
#include <windows.h>
#include <cstdlib>

namespace {

std::vector<int> Parse(const char* s)
{
    std::vector<int> bytes; // -1 = wildcard
    while (*s) {
        if (*s == ' ') { ++s; continue; }
        if (s[0] == '?') { bytes.push_back(-1); s += (s[1] == '?') ? 2 : 1; continue; }
        char hex[3] = { s[0], s[1], 0 };
        bytes.push_back((int)strtol(hex, nullptr, 16));
        s += 2;
    }
    return bytes;
}

void Scan(const std::vector<int>& sig, uint8_t* p, size_t size, std::vector<uint8_t*>& out)
{
    size_t n = sig.size();
    if (size < n) return;
    for (size_t off = 0; off + n <= size; ++off) {
        size_t k = 0;
        for (; k < n; ++k)
            if (sig[k] >= 0 && p[off + k] != (uint8_t)sig[k]) break;
        if (k == n) out.push_back(p + off);
    }
}

} // namespace

std::vector<uint8_t*> SigFindAll(const char* pattern)
{
    std::vector<int> sig = Parse(pattern);
    std::vector<uint8_t*> out;
    auto* base = (uint8_t*)GetModuleHandleW(nullptr);
    auto* nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    auto* sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec)
        if (sec->Characteristics & IMAGE_SCN_MEM_EXECUTE)
            Scan(sig, base + sec->VirtualAddress, sec->Misc.VirtualSize, out);
    return out;
}

// The game's code section holding p: [*lo, *hi). False if p is not in the game's code.
static bool CodeSection(const uint8_t* p, uint8_t** lo, uint8_t** hi)
{
    auto* base = (uint8_t*)GetModuleHandleW(nullptr);
    auto* nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    auto* sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
        if (!(sec->Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        uint8_t* a = base + sec->VirtualAddress;
        uint8_t* b = a + sec->Misc.VirtualSize;
        if (p >= a && p < b) { *lo = a; *hi = b; return true; }
    }
    return false;
}

bool SigInCode(const uint8_t* p, size_t len)
{
    uint8_t *lo, *hi;
    return CodeSection(p, &lo, &hi) && (size_t)(hi - p) >= len;
}

// Only ever scans the game's code: a range that starts outside it finds nothing, and one that runs
// past the end of its section is cut there (a wrong address must not crash the game).
std::vector<uint8_t*> SigFindIn(const char* pattern, uint8_t* begin, uint8_t* end)
{
    std::vector<uint8_t*> out;
    uint8_t *lo, *hi;
    if (!CodeSection(begin, &lo, &hi)) return out;
    if (end > hi) end = hi;
    if (end > begin) Scan(Parse(pattern), begin, (size_t)(end - begin), out);
    return out;
}

unsigned long long SigRva(const void* p)
{
    return (unsigned long long)((const uint8_t*)p - (const uint8_t*)GetModuleHandleW(nullptr));
}
