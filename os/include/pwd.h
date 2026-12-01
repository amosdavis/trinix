#ifndef _PWD_H
#define _PWD_H
struct passwd {
    char *pw_name, *pw_passwd;
    long pw_uid, pw_gid;
    char *pw_gecos, *pw_dir, *pw_shell;
};
struct passwd *getpwnam(char *name);
struct passwd *getpwuid(long uid);
struct passwd *getpwent(void);
void setpwent(void);
void endpwent(void);
/* password hashes (os/lib/crypt.c): SHA-512-crypt "$6$...", and the
 * old "tri1$salt$hash" for existing entries; crypt_newsalt() makes a
 * setting for a new one */
char *crypt(char *key, char *salt);
char *crypt_newsalt(void);
#endif
