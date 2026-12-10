#ifndef FABSTYLE_MEM_H
#define FABSTYLE_MEM_H
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Base of the 4 GiB guest address space reservation (set by fab::mem_init). */
extern uint8_t* g_mem_base;

#define MEM_PTR(a) (g_mem_base + (uint32_t)(a))

/* memcpy-based: unaligned accesses are allowed. Guest is little-endian, as is the host. */
static inline uint8_t  mem_read8_(uint32_t a)  { return *(g_mem_base + a); }
static inline uint16_t mem_read16_(uint32_t a) { uint16_t v; memcpy(&v, g_mem_base + a, 2); return v; }
static inline uint32_t mem_read32_(uint32_t a) { uint32_t v; memcpy(&v, g_mem_base + a, 4); return v; }
static inline uint64_t mem_read64_(uint32_t a) { uint64_t v; memcpy(&v, g_mem_base + a, 8); return v; }
static inline void mem_write8_(uint32_t a, uint8_t v)   { *(g_mem_base + a) = v; }
static inline void mem_write16_(uint32_t a, uint16_t v) { memcpy(g_mem_base + a, &v, 2); }
static inline void mem_write32_(uint32_t a, uint32_t v) { memcpy(g_mem_base + a, &v, 4); }
static inline void mem_write64_(uint32_t a, uint64_t v) { memcpy(g_mem_base + a, &v, 8); }

#define MEM_READ8(a)       mem_read8_((uint32_t)(a))
#define MEM_READ16(a)      mem_read16_((uint32_t)(a))
#define MEM_READ32(a)      mem_read32_((uint32_t)(a))
#define MEM_READ64(a)      mem_read64_((uint32_t)(a))
#define MEM_WRITE8(a, v)   mem_write8_((uint32_t)(a), (uint8_t)(v))
#define MEM_WRITE16(a, v)  mem_write16_((uint32_t)(a), (uint16_t)(v))
#define MEM_WRITE32(a, v)  mem_write32_((uint32_t)(a), (uint32_t)(v))
#define MEM_WRITE64(a, v)  mem_write64_((uint32_t)(a), (uint64_t)(v))

#ifdef __cplusplus
}
#endif
#endif
