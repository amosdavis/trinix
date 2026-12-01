#ifndef _SEARCH_H
#define _SEARCH_H
typedef enum { preorder, postorder, endorder, leaf } VISIT;
void *tsearch(const void *key, void **root, int (*cmp)(const void *, const void *));
void *tfind(const void *key, void *const *root, int (*cmp)(const void *, const void *));
void *tdelete(const void *key, void **root, int (*cmp)(const void *, const void *));
void twalk(void *root, void (*action)(void *, VISIT, int));
#endif
