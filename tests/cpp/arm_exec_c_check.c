/* Compile-only check that arm_exec.h is valid C11. */
#include "fabstyle/arm_exec.h"
int arm_exec_c_check(CPUContext* c)
{
    arm_exec_dataproc(c, 0xE0910002u, 8);
    return arm_cond_pass(c, 0);
}
