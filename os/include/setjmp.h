#ifndef _SETJMP_H
#define _SETJMP_H
/* the machine's jmp_buf (docs/ARCH.md step C2), chosen as
 * os/kernel/kernel.h chooses machine.h */
#if defined(__trivm__)
#include "arch/trivm/setjmp.h"
#elif defined(__trinix_archcheck__)
#include "arch/null/setjmp.h"
#elif defined(__riscv)
#include "arch/riscv64/setjmp.h"
#else
#error "trinix: unknown machine"
#endif
int setjmp(jmp_buf env);
void longjmp(jmp_buf env, int val);
#define sigsetjmp(env, save) setjmp(env)
#define siglongjmp(env, val) longjmp(env, val)
#define _setjmp(env) setjmp(env)              /* no signal mask is saved anyway */
#define _longjmp(env, val) longjmp(env, val)
#endif
