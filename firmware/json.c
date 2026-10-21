/* json.c - see json.h */
#include "json.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

static int tok_new(jdoc_t *d, int maxtok, jtype_t t, int s, int e, int parent)
{
    if (d->ntok >= maxtok) return -1;
    jtok_t *k = &d->tok[d->ntok];
    k->type = t; k->start = s; k->end = e; k->size = 0; k->parent = parent;
    return d->ntok++;
}

int json_parse(jdoc_t *d, const char *src, int len, jtok_t *tok, int maxtok)
{
    d->src = src; d->tok = tok; d->ntok = 0;
    int parent = -1;
    int i = 0;
    while (i < len) {
        char c = src[i];
        switch (c) {
        case '{': case '[': {
            int t = tok_new(d, maxtok, c == '{' ? JT_OBJ : JT_ARR, i, -1, parent);
            if (t < 0) return -1;
            if (parent >= 0) tok[parent].size++;
            parent = t; i++;
            break;
        }
        case '}': case ']': {
            /* close nearest open container */
            int t = parent;
            while (t >= 0 && tok[t].end != -1) t = tok[t].parent;
            if (t < 0) return -2;
            tok[t].end = i + 1;
            parent = tok[t].parent;
            i++;
            break;
        }
        case '"': {
            int s = ++i;
            while (i < len && src[i] != '"') { if (src[i] == '\\' && i + 1 < len) i++; i++; }
            if (i >= len) return -3;
            int t = tok_new(d, maxtok, JT_STR, s, i, parent);
            if (t < 0) return -1;
            if (parent >= 0) tok[parent].size++;
            i++;
            break;
        }
        case ' ': case '\t': case '\r': case '\n': case ',': case ':':
            i++; break;
        default: {
            int s = i;
            while (i < len && !strchr(" \t\r\n,]}:", src[i])) i++;
            int t = tok_new(d, maxtok, JT_PRIM, s, i, parent);
            if (t < 0) return -1;
            if (parent >= 0) tok[parent].size++;
            break;
        }
        }
    }
    /* any unclosed container -> error */
    for (int k = 0; k < d->ntok; k++) if (tok[k].end == -1) return -4;
    return d->ntok;
}

int json_skip(const jdoc_t *d, int t)
{
    if (t < 0 || t >= d->ntok) return d->ntok;
    int e = d->tok[t].end;
    int k = t + 1;
    while (k < d->ntok && d->tok[k].start < e) k++;
    return k;
}

int json_child(const jdoc_t *d, int container, int i)
{
    if (container < 0 || container >= d->ntok) return -1;
    const jtok_t *c = &d->tok[container];
    int k = container + 1, n = 0;
    if (c->type == JT_OBJ) {
        while (k < d->ntok && d->tok[k].start < c->end) {
            int v = k + 1;                 /* key then value */
            if (n == i) return v < d->ntok ? v : -1;
            n++; k = json_skip(d, v);
        }
    } else if (c->type == JT_ARR) {
        while (k < d->ntok && d->tok[k].start < c->end) {
            if (n == i) return k;
            n++; k = json_skip(d, k);
        }
    }
    return -1;
}

int json_get(const jdoc_t *d, int obj, const char *key)
{
    if (obj < 0 || obj >= d->ntok || d->tok[obj].type != JT_OBJ) return -1;
    const jtok_t *c = &d->tok[obj];
    size_t kl = strlen(key);
    int k = obj + 1;
    while (k < d->ntok && d->tok[k].start < c->end) {
        const jtok_t *kt = &d->tok[k];
        int v = k + 1;
        if (kt->type == JT_STR && (size_t)(kt->end - kt->start) == kl &&
            !memcmp(d->src + kt->start, key, kl)) return v < d->ntok ? v : -1;
        k = json_skip(d, v);
    }
    return -1;
}

const char *json_str(const jdoc_t *d, int t, char *buf, size_t n)
{
    if (n == 0) return buf;
    buf[0] = 0;
    if (t < 0 || t >= d->ntok) return buf;
    const jtok_t *k = &d->tok[t];
    size_t o = 0;
    for (int i = k->start; i < k->end && o + 1 < n; i++) {
        char c = d->src[i];
        if (c == '\\' && k->type == JT_STR && i + 1 < k->end) {
            char e = d->src[++i];
            switch (e) {
            case 'n': buf[o++] = '\n'; break;
            case 't': buf[o++] = '\t'; break;
            case 'r': buf[o++] = '\r'; break;
            case 'u': {               /* \uXXXX -> keep ASCII, else '?' */
                if (i + 4 < k->end) {
                    char h[5] = { d->src[i+1], d->src[i+2], d->src[i+3], d->src[i+4], 0 };
                    long cp = strtol(h, NULL, 16);
                    buf[o++] = (cp >= 0x20 && cp < 0x7f) ? (char)cp : '?';
                    i += 4;
                }
                break;
            }
            default: buf[o++] = e; break;
            }
        } else buf[o++] = c;
    }
    buf[o] = 0;
    return buf;
}

double json_num(const jdoc_t *d, int t, double def)
{
    if (t < 0 || t >= d->ntok) return def;
    char b[48]; json_str(d, t, b, sizeof b);
    if (!b[0]) return def;
    char *e; double v = strtod(b, &e);
    return e == b ? def : v;
}
int json_int(const jdoc_t *d, int t, int def) { return (int)json_num(d, t, def); }
int json_bool(const jdoc_t *d, int t, int def)
{
    if (t < 0 || t >= d->ntok) return def;
    char b[8]; json_str(d, t, b, sizeof b);
    if (!strcmp(b, "true") || !strcmp(b, "1")) return 1;
    if (!strcmp(b, "false") || !strcmp(b, "0")) return 0;
    return def;
}
int json_streq(const jdoc_t *d, int t, const char *s)
{
    if (t < 0 || t >= d->ntok) return 0;
    const jtok_t *k = &d->tok[t];
    size_t l = strlen(s);
    return (size_t)(k->end - k->start) == l && !memcmp(d->src + k->start, s, l);
}

int json_escape(char *dst, size_t n, const char *s)
{
    size_t o = 0;
    if (n < 3) { if (n) dst[0] = 0; return 0; }
    dst[o++] = '"';
    for (; *s && o + 7 < n; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { dst[o++] = '\\'; dst[o++] = (char)c; }
        else if (c == '\n') { dst[o++] = '\\'; dst[o++] = 'n'; }
        else if (c == '\r') { dst[o++] = '\\'; dst[o++] = 'r'; }
        else if (c == '\t') { dst[o++] = '\\'; dst[o++] = 't'; }
        else if (c < 0x20) { o += (size_t)snprintf(dst + o, n - o, "\\u%04x", c); }
        else dst[o++] = (char)c;
    }
    dst[o++] = '"'; dst[o] = 0;
    return (int)o;
}
