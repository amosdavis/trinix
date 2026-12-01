/* tldar.h - libraries for tld: the indexed archive and symbol lookup.
 *
 * `tld -A lib.a a.o b.o ...` writes a TLIB library, a word stream like
 * the objects (docs/TOOLCHAIN.md): an index, then the objects as they
 * are.
 *
 *   LIB_MAGIC, members
 *   per member: size in words, module name, globals, their names
 *   the members, in order
 *
 * Linking reads the index and only the members that resolve a symbol;
 * the rest of the file is never read. Part of tld.c (included there).
 */

/* ---- writing a library ---- */

/* tld -A lib.a @LIST: the object names come from the file LIST,
 * separated by white space (an exec in trinix takes 32 arguments at
 * most, fewer than libc's objects) */
static char **list_file(char *path, int *n)
{
    FILE *f = fopen(path, "r");
    if (!f) die("cannot open", path);
    long cap = 64, len = 0;
    char *s = malloc(cap);
    int c;
    while ((c = getc(f)) != EOF) {
        if (len + 2 > cap) {
            char *t = malloc(cap * 2);
            memcpy(t, s, len);
            free(s);
            s = t;
            cap *= 2;
        }
        s[len++] = (char)c;
    }
    s[len] = 0;
    fclose(f);
    char **v = malloc((len / 2 + 2) * sizeof(char *));
    *n = 0;
    for (char *p = s; *p;) {
        while (*p == ' ' || *p == '\t' || *p == '\n') *p++ = 0;
        if (!*p) break;
        v[(*n)++] = p;
        while (*p && *p != ' ' && *p != '\t' && *p != '\n') p++;
    }
    return v;
}

static void make_archive(char *out, char **files, int n)
{
    if (n == 1 && files[0][0] == '@') files = list_file(files[0] + 1, &n);
    struct obj **v = malloc((n + 1) * sizeof(struct obj *));
    long *size = malloc((n + 1) * sizeof(long)), magic;
    for (int i = 0; i < n; i++) {
        inf = fopen(files[i], "rb");
        if (!inf) die("cannot open", files[i]);
        infile = files[i];
        if (!in_magic(inf, &magic) || magic != obj_magic()) die("not an object", files[i]);
        v[i] = read_obj(1);
        if (in_magic(inf, &magic)) die("one object per library member", files[i]);
        fseek(inf, 0, SEEK_END);
        size[i] = in_pos(inf);
        fclose(inf);
    }
    FILE *f = fopen(out, "wb");
    if (!f) die("cannot write", out);
    out_libmagic(f);
    out_num(f, n);
    for (int i = 0; i < n; i++) {
        long g = 0;
        for (int k = 0; k < v[i]->nsym; k++) if (v[i]->syms[k].global) g++;
        out_num(f, size[i]);
        out_str(f, v[i]->mod);
        out_num(f, g);
        for (int k = 0; k < v[i]->nsym; k++)
            if (v[i]->syms[k].global) out_str(f, v[i]->syms[k].name);
    }
    for (int i = 0; i < n; i++) {                 /* the members, copied as they are */
        FILE *g = fopen(files[i], "rb");
        char buf[2187];
        long k;
        if (!g) die("cannot open", files[i]);
        while ((k = (long)fread(buf, 1, sizeof buf, g)) > 0) fwrite(buf, 1, k, f);
        fclose(g);
    }
    if (fclose(f) != 0) die("cannot write", out);
}

/* ---- reading the index ---- */

/* after LIB_MAGIC: one stub per member, with its global symbols; the
 * member itself is read when it is needed */
static void read_index(char *path)
{
    long n = rword(), pos = 0;
    struct obj *first = 0;
    for (long i = 0; i < n; i++) {
        struct obj *o = malloc(sizeof(struct obj));
        memset(o, 0, sizeof(struct obj));
        o->file = path;
        o->lib = 1;
        o->stub = 1;
        o->secpos = -1;
        o->memberpos = pos;
        pos += rword();
        o->mod = rstr();
        o->nsym = (int)rword();
        o->syms = malloc((o->nsym + 1) * sizeof(struct lsym));
        for (int k = 0; k < o->nsym; k++) {
            o->syms[k].name = rstr();
            o->syms[k].global = 1;
        }
        add_obj(o);
        if (!first) first = o;
    }
    long base = in_pos(inf);                   /* members start here */
    for (struct obj *o = first; o; o = o->next) o->memberpos += base;
}

/* read a member the index pointed to, in place of its stub */
static void load_stub(struct obj *o)
{
    long magic;
    inf = fopen(o->file, "rb");
    if (!inf) die("cannot open", o->file);
    infile = o->file;
    in_seek(inf, o->memberpos);
    if (!in_magic(inf, &magic) || magic != obj_magic()) die("bad library member", o->file);
    struct obj *l = read_obj(0);
    fclose(inf);
    struct obj *next = o->next;
    int used = o->used;
    *o = *l;
    o->next = next;
    o->used = used;
    o->lib = 1;
    free(l);
}

/* ---- resolution ---- */

/* which library member defines a name: the first one, in link order */
struct prov { char *name; struct obj *o; struct prov *next; };
static struct prov *ptab[HASH];

static struct obj *provider(char *name)
{
    for (struct prov *p = ptab[hashstr(name)]; p; p = p->next)
        if (!strcmp(p->name, name)) return p->o;
    return 0;
}

static void add_providers(void)
{
    for (struct obj *o = objs; o; o = o->next) {
        if (!o->lib) continue;
        for (int i = 0; i < o->nsym; i++) {
            if (!o->syms[i].global || provider(o->syms[i].name)) continue;
            int h = hashstr(o->syms[i].name);
            struct prov *p = malloc(sizeof(struct prov));
            p->name = o->syms[i].name;
            p->o = o;
            p->next = ptab[h];
            ptab[h] = p;
        }
    }
}

/* link in the member that defines name, if one does and it is needed */
static int pull(char *name)
{
    if (glookup(name)) return 0;
    struct obj *p = provider(name);
    if (!p || p->used) return 0;
    if (p->stub) load_stub(p);
    p->used = 1;
    define_globals(p);
    return 1;
}

static void resolve(void)
{
    struct obj *o;
    for (int i = 0; i < 6; i++) gdefine(linker_syms[i], 0, -1, 0);
    for (o = objs; o; o = o->next) if (o->used) define_globals(o);
    add_providers();
    int changed = 1;
    while (changed) {                           /* until every used object is scanned */
        changed = 0;
        for (o = objs; o; o = o->next) {
            if (!o->used || o->scanned) continue;
            o->scanned = 1;
            changed = 1;
            for (int i = 0; i < o->next_; i++) pull(o->exts[i]);
            for (int i = 0; i < o->nrel; i++) if (o->rels[i].tname) pull(o->rels[i].tname);
        }
    }
}
