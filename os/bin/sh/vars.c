/* Shell variables and the exported environment. */
#include "sh.h"

#define EXPORTED 1
#define READONLY 2

extern char **environ;
struct sh_var *sh_vars;

struct var_save {
    char *name, *value;
    int attrs, existed;
    struct var_save *next;
};

static int identifier(char *s)
{
    if (!*s) return 0;
    for (int i = 0; s[i]; i++) {
        int c = s[i];
        if (c != '_' && !(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') &&
            !(i && c >= '0' && c <= '9')) return 0;
    }
    return 1;
}

static struct sh_var **lookup(char *name)
{
    struct sh_var **p = &sh_vars;
    while (*p && strcmp((*p)->name, name)) p = &(*p)->next;
    return p;
}

static struct sh_var *add(struct sh_var **p, char *name)
{
    struct sh_var *v = xmalloc(sizeof *v);
    v->name = xstrdup_(name);
    v->next = 0;
    *p = v;
    return v;
}

void vars_init(void)
{
    for (char **e = environ; e && *e; e++) {
        char *eq = strchr(*e, '=');
        if (!eq) continue;
        int n = eq - *e;
        char *name = xmalloc(n + 1);
        memcpy(name, *e, n);
        struct sh_var **p = lookup(name);
        /* IFS from the environment is not taken, as in dash: a caller
         * cannot change how a script splits its words */
        if (identifier(name) && !*p && strcmp(name, "IFS")) {
            struct sh_var *v = add(p, name);
            v->value = xstrdup_(eq + 1);
            v->attrs = EXPORTED;
        }
        free(name);
    }
}

char *get_var(char *name)
{
    struct sh_var *v = *lookup(name);
    return v ? v->value : 0;
}

static int update(char *name, char *value, int attrs)
{
    struct sh_var **p = lookup(name);
    char *copy = value ? xstrdup_(value) : 0;
    int r = attrs & EXPORTED && copy ? setenv(name, copy, 1) : unsetenv(name);
    if (r < 0) { free(copy); sh_error("%s: %s", name, strerror(errno)); return 1; }
    struct sh_var *v = *p ? *p : add(p, name);
    free(v->value);
    v->value = copy;
    v->attrs = attrs;
    return 0;
}

static int modify(char *name, char *value, int flags)
{
    if (!identifier(name)) { sh_error("%s: invalid variable name", name, 0); return 1; }
    struct sh_var *v = *lookup(name);
    if (value && v && v->attrs & READONLY) { sh_error("%s: readonly variable", name, 0); return 1; }
    return update(name, value ? value : v ? v->value : 0, flags | (v ? v->attrs : 0));
}

int set_var(char *name, char *value) { return modify(name, value, 0); }

static void remove_var(struct sh_var **p)
{
    struct sh_var *v = *p;
    if (!v) return;
    unsetenv(v->name);
    *p = v->next;
    free(v->name);
    free(v->value);
    free(v);
}

int unset_var(char *name)
{
    struct sh_var **p = lookup(name);
    if (*p && (*p)->attrs & READONLY) { sh_error("%s: readonly variable", name, 0); return 1; }
    remove_var(p);
    return 0;
}

static void print_var(struct sh_var *v, char *prefix)
{
    printf("%s%s", prefix, v->name);
    if (v->value) {
        printf("='");
        for (char *p = v->value; *p; p++)
            if (*p == '\'') printf("'\\''");
            else putchar(*p);
        putchar('\'');
    }
    putchar('\n');
}

void vars_print(void)
{
    for (struct sh_var *v = sh_vars; v; v = v->next) if (v->value) print_var(v, "");
}

int vars_attribute(int argc, char **argv)
{
    int exported = !strcmp(argv[0], "export");
    int flag = exported ? EXPORTED : READONLY;
    int i = 1, st = 0;
    if (i < argc && !strcmp(argv[i], "-p")) i++;
    if (i == argc) {
        for (struct sh_var *v = sh_vars; v; v = v->next)
            if (v->attrs & flag) print_var(v, exported ? "export " : "readonly ");
    }
    for (; i < argc; i++) {
        char *eq = strchr(argv[i], '=');
        if (eq) *eq = 0;
        if (modify(argv[i], eq ? eq + 1 : 0, flag)) st = 1;
        if (eq) *eq = '=';
    }
    return st;
}

static void save_var(struct var_save **scope, char *name)
{
    for (struct var_save *p = *scope; p; p = p->next)
        if (!strcmp(p->name, name)) return;
    struct sh_var *v = *lookup(name);
    struct var_save *p = xmalloc(sizeof *p);
    p->name = xstrdup_(name);
    p->existed = v != 0;
    p->attrs = v ? v->attrs : 0;
    p->value = v && v->value ? xstrdup_(v->value) : 0;
    p->next = *scope;
    *scope = p;
}

int apply_assignments(char **words, int n, int exported, struct var_save **scope)
{
    for (int i = 0; i < n; i++) {
        char *name = words[i];
        char *eq = strchr(name, '=');
        *eq = 0;
        char *value = expand_one(eq + 1);
        if (scope) save_var(scope, name);
        int r = value ? modify(name, value, exported ? EXPORTED : 0) : 1;
        *eq = '=';
        free(value);
        if (r) return r;
    }
    return 0;
}

void restore_vars(struct var_save *p)
{
    while (p) {
        struct var_save *next = p->next;
        if (p->existed) update(p->name, p->value, p->attrs);
        else remove_var(lookup(p->name));
        free(p->name);
        free(p->value);
        free(p);
        p = next;
    }
}
