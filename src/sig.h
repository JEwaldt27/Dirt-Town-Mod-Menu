#pragma once
#include <cstdint>
#include <cstring>
#include <vector>

// Byte-signature scanning over dirttown.exe. Patterns are hex bytes separated by
// spaces, with ?? as a wildcard, e.g. "48 8B 83 ?? ?? ?? ?? E8".

// Every match inside the executable sections of the main module.
std::vector<uint8_t*> SigFindAll(const char* pattern);
// Every match inside [begin, end).
// Only inside the game's code: a range outside it finds nothing, one past its end is cut.
std::vector<uint8_t*> SigFindIn(const char* pattern, uint8_t* begin, uint8_t* end);
// True if [p, p+len) is inside one of the game's code sections.
bool SigInCode(const uint8_t* p, size_t len);

// Offset of p from the start of dirttown.exe, for logging.
unsigned long long SigRva(const void* p);

inline uint32_t SigU32(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return v; }
// Target of a rel32 call/jump whose 4-byte displacement starts at p.
inline uint8_t* SigRel32(uint8_t* p) { int32_t d; memcpy(&d, p, 4); return p + 4 + d; }
