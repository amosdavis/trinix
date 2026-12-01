/* sysctl [-a] [-n] [name[=value] | -w name=value ...] - kernel settings
 * in /proc/sys: kernel.hostname is /proc/sys/kernel/hostname,
 * net.core.somaxconn /proc/sys/net/core/somaxconn. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>

static int names_only_value;

static void path_of(char *name, char *path, long cap)
{
    long n = snprintf(path, cap, "/proc/sys/%s", name);
    for (long i = 10; i < n; i++) if (path[i] == '.') path[i] = '/';
}

static int show(char *name)
{
    char path[300], val[300];
    path_of(name, path, sizeof path);
    FILE *f = fopen(path, "r");
    if (!f) { fprintf(stderr, "sysctl: cannot stat %s: No such file or directory\n", path); return 1; }
    if (!fgets(val, sizeof val, f)) val[0] = 0;
    fclose(f);
    char *nl = strchr(val, '\n');
    if (nl) *nl = 0;
    if (names_only_value) printf("%s\n", val);
    else printf("%s = %s\n", name, val);
    return 0;
}

static int set(char *arg)
{
    char name[200], path[300];
    char *eq = strchr(arg, '=');
    long n = eq - arg;
    if (n >= (long)sizeof name) return 1;
    memcpy(name, arg, n);
    name[n] = 0;
    path_of(name, path, sizeof path);
    FILE *f = fopen(path, "w");
    if (!f) { fprintf(stderr, "sysctl: setting key \"%s\": ", name); perror(""); return 1; }
    fprintf(f, "%s\n", eq + 1);
    if (fclose(f) != 0) { fprintf(stderr, "sysctl: setting key \"%s\": Operation not permitted\n", name); return 1; }
    return show(name);
}

/* every setting under /proc/sys/<prefix> (dots for slashes), depth first */
static int all(char *prefix)
{
    char path[300], name[300];
    struct stat st;
    int rc = 0;
    path_of(prefix, path, sizeof path);
    DIR *d = opendir(path);
    struct dirent *e;
    if (!d) return 1;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        snprintf(name, sizeof name, prefix[0] ? "%s.%s" : "%s%s", prefix, e->d_name);
        path_of(name, path, sizeof path);
        if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) rc |= all(name);
        else rc |= show(name);
    }
    closedir(d);
    return rc;
}

int main(int argc, char **argv)
{
    int rc = 0, any = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-a") || !strcmp(argv[i], "-A")) { rc |= all(""); any = 1; }
        else if (!strcmp(argv[i], "-n")) names_only_value = 1;
        else if (!strcmp(argv[i], "-w")) continue;
        else if (argv[i][0] == '-') { fprintf(stderr, "usage: sysctl [-n] [-a] [name[=value] ...]\n"); return 2; }
        else { rc |= strchr(argv[i], '=') ? set(argv[i]) : show(argv[i]); any = 1; }
    }
    if (!any) rc = all("");
    return rc;
}
