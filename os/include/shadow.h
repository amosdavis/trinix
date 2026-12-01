#ifndef _SHADOW_H
#define _SHADOW_H
/* /etc/shadow (os/lib/pwd.c): the Linux line
 * name:hash:lastchg:min:max:warn:inactive:expire:flag, readable by
 * root only. An empty numeric field comes back as -1. */
struct spwd {
    char *sp_namp, *sp_pwdp;
    long sp_lstchg, sp_min, sp_max, sp_warn, sp_inact, sp_expire;
    unsigned long sp_flag;
};
struct spwd *getspent(void);
struct spwd *getspnam(char *name);
void setspent(void);
void endspent(void);
#endif
