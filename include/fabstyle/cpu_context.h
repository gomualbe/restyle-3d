#ifndef FABSTYLE_CPU_CONTEXT_H
#define FABSTYLE_CPU_CONTEXT_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct CPUContext {
    uint32_t r[16];
    uint32_t n, z, c, v, q;   /* each 0 or 1 */
    uint32_t ge;              /* 4 bits */
    uint32_t thumb;           /* 0/1 */
    uint32_t fpscr;
    union { float s[32]; double d[16]; uint32_t u32[32]; uint64_t u64[16]; } vfp;
    uint32_t excl_addr, excl_valid;
    uint32_t tls;             /* CP15 c13,c0,3 */
} CPUContext;

#ifdef __cplusplus
}
#endif
#endif
