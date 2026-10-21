/* json.h - tiny tolerant JSON tokenizer (jsmn-style) + accessors + writer.
 * Enough for the hub/mirror control protocols; no allocation, no recursion
 * limits beyond the token array you give it. */
#ifndef BIMO_JSON_H
#define BIMO_JSON_H
#include <stddef.h>

typedef enum { JT_UNDEF = 0, JT_OBJ, JT_ARR, JT_STR, JT_PRIM } jtype_t;

typedef struct {
    jtype_t type;
    int start, end;   /* byte offsets into the source */
    int size;         /* children count (obj: pairs, arr: items) */
    int parent;
} jtok_t;

typedef struct {
    const char *src;
    jtok_t *tok;
    int ntok;
} jdoc_t;

/* Parse `src` (len bytes) into tok[maxtok]. Returns token count or <0 on error. */
int  json_parse(jdoc_t *d, const char *src, int len, jtok_t *tok, int maxtok);

/* Object lookup: index of the value token for key `key` inside object token
 * `obj` (use 0 for the root), or -1. */
int  json_get(const jdoc_t *d, int obj, const char *key);
/* Array/object child by position: returns token index of the i-th value. */
int  json_child(const jdoc_t *d, int container, int i);
/* Index just past token t and all its descendants (for manual walks). */
int  json_skip(const jdoc_t *d, int t);

/* Accessors (safe on -1: return defaults). */
const char *json_str(const jdoc_t *d, int t, char *buf, size_t n);   /* unescaped copy */
double      json_num(const jdoc_t *d, int t, double def);
int         json_int(const jdoc_t *d, int t, int def);
int         json_bool(const jdoc_t *d, int t, int def);
int         json_streq(const jdoc_t *d, int t, const char *s);

/* Writer helper: append a JSON-escaped string (with quotes) to buf. */
int  json_escape(char *dst, size_t n, const char *s);

#endif
