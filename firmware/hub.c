#define _GNU_SOURCE
/* hub.c - see hub.h */
#include "hub.h"
#include "bimo.h"
#include "json.h"
#include "net.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <pthread.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>

typedef struct {
    hub_client_t c;
    int fd, used;
    pthread_t th;
    char line[12288]; int llen;
    pthread_mutex_t tx;
} node_t;

static node_t nodes[HUB_MAX_CLIENTS];
static pthread_mutex_t mx = PTHREAD_MUTEX_INITIALIZER;
static int next_id = 1;
static volatile uint32_t gen = 0;
static radar_t radar;
static hub_event_t events[HUB_EVT_N]; static int ev_head = 0, ev_cnt = 0;
static hub_event_t toasts[8]; static int toast_r = 0, toast_w = 0;
static char pending_view[16];
static int pending_tap[3] = { -1, -1, 0 };
static gps_fix_t gps[HUB_MAX_GPS]; static volatile uint32_t gps_gen = 0;
static nav_t nav; static volatile uint32_t nav_gen = 0;
int hub_pop_tap(int *x, int *y, int *ms)
{
    int r = 0;
    pthread_mutex_lock(&mx);
    if (pending_tap[0] >= 0) { *x = pending_tap[0]; *y = pending_tap[1]; *ms = pending_tap[2]; pending_tap[0] = -1; r = 1; }
    pthread_mutex_unlock(&mx);
    return r;
}

int hub_pop_view(char *out, int n)
{
    int r = 0;
    pthread_mutex_lock(&mx);
    if (pending_view[0]) { strncpy(out, pending_view, (size_t)n - 1); out[n-1] = 0; pending_view[0] = 0; r = 1; }
    pthread_mutex_unlock(&mx);
    return r;
}

static void bump(node_t *n) { n->c.gen++; gen++; }

static void node_send(node_t *n, const char *line)
{
    if (n->fd < 0) return;
    pthread_mutex_lock(&n->tx);
    send(n->fd, line, strlen(line), MSG_NOSIGNAL);
    send(n->fd, "\n", 1, MSG_NOSIGNAL);
    pthread_mutex_unlock(&n->tx);
}

static hub_telem_t *telem_slot(node_t *n, const char *key)
{
    for (int i = 0; i < n->c.ntelem; i++) if (!strcmp(n->c.telem[i].key, key)) return &n->c.telem[i];
    if (n->c.ntelem >= HUB_MAX_TELEM) return NULL;
    hub_telem_t *t = &n->c.telem[n->c.ntelem++];
    memset(t, 0, sizeof *t); strncpy(t->key, key, 23);
    strncpy(t->label, key, 31);
    return t;
}
static void parse_telem_item(node_t *n, jdoc_t *d, int obj)
{
    char key[24]; json_str(d, json_get(d, obj, "k"), key, sizeof key);
    if (!key[0]) return;
    hub_telem_t *t = telem_slot(n, key); if (!t) return;
    char b[40];
    json_str(d, json_get(d, obj, "label"), b, sizeof b); if (b[0]) strncpy(t->label, b, 31);
    json_str(d, json_get(d, obj, "u"), b, sizeof b); strncpy(t->unit, b, 11);
    int vt = json_get(d, obj, "v");
    if (vt >= 0 && d->tok[vt].type == JT_STR) {
        t->is_text = 1; json_str(d, vt, t->text, sizeof t->text);
        char *e; double v = strtod(t->text, &e); if (e != t->text && *e == 0) { t->v = v; }
    } else { t->is_text = 0; t->v = json_num(d, vt, 0); }
    int mn = json_get(d, obj, "min"), mxk = json_get(d, obj, "max");
    if (mn >= 0 || mxk >= 0) { t->has_range = 1; t->min = json_num(d, mn, 0); t->max = json_num(d, mxk, 100); }
    t->upd_ms = tick_ms();
}
static void parse_ctrl_item(node_t *n, jdoc_t *d, int obj)
{
    char id[24]; json_str(d, json_get(d, obj, "id"), id, sizeof id);
    if (!id[0]) return;
    hub_ctrl_t *c = NULL;
    for (int i = 0; i < n->c.nctrl; i++) if (!strcmp(n->c.ctrl[i].id, id)) c = &n->c.ctrl[i];
    if (!c) { if (n->c.nctrl >= HUB_MAX_CTRL) return; c = &n->c.ctrl[n->c.nctrl++]; memset(c, 0, sizeof *c); strncpy(c->id, id, 23); strcpy(c->kind, "button"); c->max = 100; }
    char b[32];
    json_str(d, json_get(d, obj, "label"), b, sizeof b); if (b[0]) strncpy(c->label, b, 31); else if (!c->label[0]) strncpy(c->label, id, 31);
    json_str(d, json_get(d, obj, "kind"), b, sizeof b); if (b[0]) strncpy(c->kind, b, 7);
    json_str(d, json_get(d, obj, "group"), b, sizeof b); if (b[0]) strncpy(c->group, b, 23);
    json_str(d, json_get(d, obj, "color"), b, sizeof b); strncpy(c->color, b, 7);
    int vt = json_get(d, obj, "v"); if (vt >= 0) c->v = json_int(d, vt, 0);
    int mn = json_get(d, obj, "min"); if (mn >= 0) c->min = json_int(d, mn, 0);
    int mk = json_get(d, obj, "max"); if (mk >= 0) c->max = json_int(d, mk, 100);
}
static void push_event_ex(const char *from, const char *title, const char *msg, const char *lvl, int show_toast)
{
    hub_event_t e; memset(&e, 0, sizeof e);
    strncpy(e.from, from, 31); strncpy(e.title, title, 39); strncpy(e.msg, msg, 95); strncpy(e.lvl, lvl, 7);
    e.ms = tick_ms();
    events[ev_head] = e; ev_head = (ev_head + 1) % HUB_EVT_N; if (ev_cnt < HUB_EVT_N) ev_cnt++;
    if (show_toast && ((toast_w + 1) % 8) != toast_r) { toasts[toast_w] = e; toast_w = (toast_w + 1) % 8; }
    gen++;
}
static void push_event(const char *from, const char *title, const char *msg, const char *lvl)
{
    push_event_ex(from, title, msg, lvl, strcmp(title, "RADAR") != 0);
}
static void node_log(node_t *n, const char *lvl, const char *msg)
{
    uint32_t t = tick_ms();
    snprintf(n->c.log[n->c.loghead], 96, "%02u:%02u %s %s", (t / 60000) % 100, (t / 1000) % 60,
             !strcmp(lvl, "err") ? "!!" : !strcmp(lvl, "warn") ? " !" : "  ", msg);
    n->c.loghead = (n->c.loghead + 1) % HUB_LOG_N; if (n->c.nlog < HUB_LOG_N) n->c.nlog++;
}

static road_t road; static uint32_t road_gen_v = 0;
void hub_road(road_t *out) { pthread_mutex_lock(&mx); *out = road; pthread_mutex_unlock(&mx); }
uint32_t hub_road_gen(void) { return road_gen_v; }
static hub_tasks_t tasks; static uint32_t tasks_gen_v = 0;
void hub_tasks(hub_tasks_t *out) { pthread_mutex_lock(&mx); *out = tasks; pthread_mutex_unlock(&mx); }
uint32_t hub_tasks_gen(void) { return tasks_gen_v; }
static hub_chat_t chat[HUB_CHAT_N]; static int chat_n = 0, chat_head = 0; static uint32_t chat_gen_v = 0;
static void chat_push(const char *who, const char *text)     /* caller holds mx */
{
    hub_chat_t *c = &chat[chat_head];
    strncpy(c->who, who, 7); c->who[7] = 0; strncpy(c->text, text, 239); c->text[239] = 0; c->ms = tick_ms();
    chat_head = (chat_head + 1) % HUB_CHAT_N; if (chat_n < HUB_CHAT_N) chat_n++;
    chat_gen_v++;
}
static hub_heard_t heard; static uint32_t heard_gen_v = 0;
uint32_t hub_heard(hub_heard_t *out) { pthread_mutex_lock(&mx); if (out) *out = heard; uint32_t g = heard_gen_v; pthread_mutex_unlock(&mx); return g; }
int hub_chat_all(hub_chat_t *out, int max)
{
    pthread_mutex_lock(&mx);
    int n = chat_n < max ? chat_n : max;
    for (int i = 0; i < n; i++) out[i] = chat[(chat_head - n + i + HUB_CHAT_N * 2) % HUB_CHAT_N];
    pthread_mutex_unlock(&mx);
    return n;
}
uint32_t hub_chat_gen(void) { return chat_gen_v; }
void hub_chat_local(const char *who, const char *text) { pthread_mutex_lock(&mx); chat_push(who, text); pthread_mutex_unlock(&mx); }

static void handle_line(node_t *n, char *line, int len)
{
    jtok_t tok[640]; jdoc_t d;                 /* a controls batch of 30 buttons is ~350 tokens */
    if (json_parse(&d, line, len, tok, 640) < 0) { blog("hub: bad json from %s (%d bytes)", n->c.name, len); return; }
    int tt = json_get(&d, 0, "t");
    char t[16]; json_str(&d, tt, t, sizeof t);
    n->c.last_ms = tick_ms();
    pthread_mutex_lock(&mx);
    if (!strcmp(t, "hello")) {
        char b[32];
        json_str(&d, json_get(&d, 0, "name"), b, sizeof b); if (b[0]) strncpy(n->c.name, b, 31);
        json_str(&d, json_get(&d, 0, "role"), b, sizeof b); if (b[0]) strncpy(n->c.role, b, 15);
        if (!strcmp(n->c.role, "deck")) { extern void audio_set_route_hint(int); audio_set_route_hint(1); }   /* AUTO audio: the car */
        json_str(&d, json_get(&d, 0, "ver"), b, sizeof b); strncpy(n->c.ver, b, 15);
        blog("hub: hello %s role=%s ver=%s", n->c.name, n->c.role, n->c.ver);
        push_event(n->c.name, "Node online", n->c.role, "info");
        char hello[128];
        snprintf(hello, sizeof hello, "{\"t\":\"hello\",\"name\":\"%s\",\"ver\":\"%s\"}", g_cfg.hostname, BIMO_VERSION);
        node_send(n, hello);
    } else if (!strcmp(t, "telemetry")) {
        int items = json_get(&d, 0, "items");
        if (items >= 0) { for (int i = 0, c; (c = json_child(&d, items, i)) >= 0; i++) parse_telem_item(n, &d, c); }
        else parse_telem_item(n, &d, 0);
    } else if (!strcmp(t, "controls")) {
        int items = json_get(&d, 0, "items");
        if (items >= 0) { for (int i = 0, c; (c = json_child(&d, items, i)) >= 0; i++) parse_ctrl_item(n, &d, c); }
    } else if (!strcmp(t, "state")) {
        char id[24]; json_str(&d, json_get(&d, 0, "id"), id, sizeof id);
        for (int i = 0; i < n->c.nctrl; i++) if (!strcmp(n->c.ctrl[i].id, id)) n->c.ctrl[i].v = json_int(&d, json_get(&d, 0, "v"), 0);
    } else if (!strcmp(t, "log")) {
        char lvl[8], msg[96];
        json_str(&d, json_get(&d, 0, "lvl"), lvl, sizeof lvl);
        json_str(&d, json_get(&d, 0, "msg"), msg, sizeof msg);
        node_log(n, lvl, msg);
    } else if (!strcmp(t, "event")) {
        char lvl[8], title[40], msg[96];
        json_str(&d, json_get(&d, 0, "lvl"), lvl, sizeof lvl);
        json_str(&d, json_get(&d, 0, "title"), title, sizeof title);
        json_str(&d, json_get(&d, 0, "msg"), msg, sizeof msg);
        push_event(n->c.name, title, msg, lvl[0] ? lvl : "info");
        node_log(n, !strcmp(lvl, "alert") ? "err" : "info", title);
    } else if (!strcmp(t, "radar")) {
        int al = json_bool(&d, json_get(&d, 0, "alert"), 1);
        int was = radar.alert;
        radar.alert = al;
        char b[64];
        int tb = json_get(&d, 0, "band");
        if (tb >= 0) { json_str(&d, tb, b, sizeof b); if (b[0]) strncpy(radar.band, b, 7); }
        int tf = json_get(&d, 0, "freq");
        if (tf >= 0) radar.freq = json_num(&d, tf, radar.freq);
        int ts = json_get(&d, 0, "str");
        if (ts >= 0) radar.str = json_int(&d, ts, radar.str);
        else if (!al) radar.str = 0;
        int td = json_get(&d, 0, "dir");
        if (td >= 0) { json_str(&d, td, b, sizeof b); if (b[0]) strncpy(radar.dir, b, 7); }
        int tx = json_get(&d, 0, "text");
        if (tx >= 0) { json_str(&d, tx, b, sizeof b); strncpy(radar.text, b, 47); }
        else if (!al) radar.text[0] = 0;
        if (al && !was) radar.count++;
        int mt = json_get(&d, 0, "muted"); if (mt >= 0) radar.muted = json_bool(&d, mt, 0);
        int sp = json_get(&d, 0, "speed"); if (sp >= 0) radar.speed = json_int(&d, sp, 0);
        int lm = json_get(&d, 0, "limit"); if (lm >= 0) radar.limit = json_int(&d, lm, 0);
        char m[16]; json_str(&d, json_get(&d, 0, "mode"), m, sizeof m); if (m[0]) strncpy(radar.mode, m, 15);
        radar.ms = tick_ms(); radar.gen++;
        if (al && !was) {
            char msg[64];
            if (!strcasecmp(radar.band, "Laser")) snprintf(msg, sizeof msg, "LASER ALERT  %s  %s", radar.dir, radar.text);
            else snprintf(msg, sizeof msg, "%s band  %.3f GHz  %s", radar.band, radar.freq, radar.dir);
            push_event_ex(n->c.name, "RADAR", msg, "alert", 0);
        }
    } else if (!strcmp(t, "nav")) {            /* driving directions: see hub.h */
        nav.active = json_bool(&d, json_get(&d, 0, "active"), 0);
        json_str(&d, json_get(&d, 0, "status"), nav.status, sizeof nav.status);
        json_str(&d, json_get(&d, 0, "dest"), nav.dest, sizeof nav.dest);
        json_str(&d, json_get(&d, 0, "step"), nav.step, sizeof nav.step);
        json_str(&d, json_get(&d, 0, "dist"), nav.dist, sizeof nav.dist);
        json_str(&d, json_get(&d, 0, "remaining"), nav.remaining, sizeof nav.remaining);
        json_str(&d, json_get(&d, 0, "eta"), nav.eta, sizeof nav.eta);
        json_str(&d, json_get(&d, 0, "where"), nav.where, sizeof nav.where);
        int tv = json_get(&d, 0, "vvol"); if (tv >= 0) nav.vvol = json_int(&d, tv, 85); else if (nav.vvol == 0 && !nav.vmute) nav.vvol = 85;
        int tm = json_get(&d, 0, "vmute"); if (tm >= 0) nav.vmute = json_bool(&d, tm, 0);
        char vm[20]; json_str(&d, json_get(&d, 0, "vmode"), vm, sizeof vm); if (vm[0]) strncpy(nav.vmode, vm, sizeof nav.vmode - 1);
        nav.ms = tick_ms(); nav_gen++;
    } else if (!strcmp(t, "gps")) {            /* a position source: see hub.h */
        char src[12]; json_str(&d, json_get(&d, 0, "src"), src, sizeof src); if (!src[0]) strncpy(src, n->c.role, 11);
        gps_fix_t *g = NULL;
        for (int i = 0; i < HUB_MAX_GPS; i++) if (gps[i].valid && !strcmp(gps[i].node, n->c.name) && !strcmp(gps[i].src, src)) { g = &gps[i]; break; }
        if (!g) for (int i = 0; i < HUB_MAX_GPS; i++) if (!gps[i].valid) { g = &gps[i]; break; }
        if (!g) { g = &gps[0]; for (int i = 1; i < HUB_MAX_GPS; i++) if (gps[i].ms < g->ms) g = &gps[i]; }
        memset(g, 0, sizeof *g);
        strncpy(g->node, n->c.name, 31); strncpy(g->src, src, 11);
        json_str(&d, json_get(&d, 0, "recv"), g->recv, sizeof g->recv);
        g->fix = json_int(&d, json_get(&d, 0, "fix"), 0);
        g->sats = json_int(&d, json_get(&d, 0, "sats"), 0); g->vis = json_int(&d, json_get(&d, 0, "vis"), 0);
        g->lat = json_num(&d, json_get(&d, 0, "lat"), 0); g->lon = json_num(&d, json_get(&d, 0, "lon"), 0);
        int ta = json_get(&d, 0, "alt"); g->has_alt = ta >= 0; g->alt_m = json_num(&d, ta, 0);
        g->mph = json_num(&d, json_get(&d, 0, "mph"), 0);
        int th = json_get(&d, 0, "hdg"); g->has_hdg = th >= 0; g->hdg = json_num(&d, th, 0);
        g->course = json_num(&d, json_get(&d, 0, "course"), -1);
        g->hdop = json_num(&d, json_get(&d, 0, "hdop"), 0); g->acc_m = json_num(&d, json_get(&d, 0, "acc"), 0);
        json_str(&d, json_get(&d, 0, "utc"), g->utc, sizeof g->utc);
        g->valid = 1; g->ms = tick_ms(); gps_gen++;
    } else if (!strcmp(t, "wifi")) {           /* {"t":"wifi","mode":"sta|ap|off","ssid":"..","pass":".."} from a trusted node */
        char mode[8], ssid[33], pass[65];
        json_str(&d, json_get(&d, 0, "mode"), mode, sizeof mode);
        json_str(&d, json_get(&d, 0, "ssid"), ssid, sizeof ssid);
        json_str(&d, json_get(&d, 0, "pass"), pass, sizeof pass);
        if (!strcmp(mode, "sta") || !strcmp(mode, "ap") || !strcmp(mode, "off")) {
            strncpy(g_cfg.wifi_mode, mode, 7);
            if (!strcmp(mode, "sta") && ssid[0]) { strncpy(g_cfg.sta_ssid, ssid, 32); strncpy(g_cfg.sta_pass, pass, 64); }
            if (!strcmp(mode, "sta")) { char bs[20]; json_str(&d, json_get(&d, 0, "bssid"), bs, sizeof bs); strncpy(g_cfg.sta_bssid, bs, 19); }
            if (!strcmp(mode, "sta")) { char av[80]; json_str(&d, json_get(&d, 0, "avoid"), av, sizeof av); strncpy(g_cfg.sta_avoid, av, 79); }
            if (!strcmp(mode, "ap") && ssid[0]) { strncpy(g_cfg.ap_ssid, ssid, 32); strncpy(g_cfg.ap_pass, pass, 64); }
            extern void cfg_save(void); extern void net_apply(void);
            cfg_save(); net_apply();
            blog("hub: wifi -> %s %s (by %s)", mode, ssid, n->c.name);
            push_event(n->c.name, "WIFI", ssid[0] ? ssid : mode, "info");
        }
    } else if (!strcmp(t, "wpa")) {            /* {"t":"wpa","cmd":"STATUS"} -> reply {"t":"wpa","rc":n,"resp":"..."} */
        char cmd[128], resp[1500]; json_str(&d, json_get(&d, 0, "cmd"), cmd, sizeof cmd);
        int r = net_wpa_cmd(cmd, resp, sizeof resp);
        if (r < 0) resp[0] = 0;
        char out[1700]; int o = snprintf(out, sizeof out, "{\"t\":\"wpa\",\"rc\":%d,\"resp\":", r);
        o += json_escape(out + o, sizeof out - (size_t)o, resp); snprintf(out + o, sizeof out - (size_t)o, "}");
        node_send(n, out);
    } else if (!strcmp(t, "tap")) {            /* {"t":"tap","x":1550,"y":690}: synthetic touch */
        pending_tap[0] = json_int(&d, json_get(&d, 0, "x"), -1); pending_tap[1] = json_int(&d, json_get(&d, 0, "y"), -1); pending_tap[2] = json_int(&d, json_get(&d, 0, "ms"), 90);
    } else if (!strcmp(t, "ping")) {
        node_send(n, "{\"t\":\"pong\"}");
    } else if (!strcmp(t, "tsim")) {           /* {"t":"tsim","s":"0,1,0,500,400;10,1,0,500,400;20,0,0,0,0"}: scripted touch reports (main.c touch_sim) */
        char sc[1400]; json_str(&d, json_get(&d, 0, "s"), sc, sizeof sc);
        extern void touch_sim(const char *); touch_sim(sc);
    } else if (!strcmp(t, "view")) {           /* remote view switch: {"t":"view","name":"radar"} */
        json_str(&d, json_get(&d, 0, "name"), pending_view, sizeof pending_view);
    } else if (!strcmp(t, "audio")) {          /* {"t":"audio","out":0|1|2}: 0 auto (jack), 1 speaker, 2 line-out (the car) */
        int o = json_int(&d, json_get(&d, 0, "out"), -1);
        if (o >= 0 && o <= 2) { g_cfg.audio_out = o; cfg_save(); blog("hub: audio out -> %d (%s)", o, n->c.name); }
    } else if (!strcmp(t, "road")) {           /* the road ahead: limit + items (see hub.h) */
        memset(&road, 0, sizeof road);
        json_str(&d, json_get(&d, 0, "name"), road.name, sizeof road.name);
        road.limit = json_int(&d, json_get(&d, 0, "limit"), 0); road.mph = json_int(&d, json_get(&d, 0, "mph"), -1);
        road.over = json_bool(&d, json_get(&d, 0, "over"), 0);
        int arr = json_get(&d, 0, "items");
        if (arr >= 0 && d.tok[arr].type == JT_ARR) {
            int cnt = d.tok[arr].size, k = arr + 1;
            for (int i = 0; i < cnt && road.n < HUB_ROAD_N; i++) {
                road_item_t *it = &road.it[road.n];
                json_str(&d, json_get(&d, k, "k"), it->kind, sizeof it->kind);
                it->m = json_int(&d, json_get(&d, k, "m"), 0);
                json_str(&d, json_get(&d, k, "t"), it->text, sizeof it->text);
                if (it->kind[0]) road.n++;
                k = json_skip(&d, k);
            }
        }
        road.ms = tick_ms(); road_gen_v++;
    } else if (!strcmp(t, "tasks")) {          /* the dispatcher's requests, newest first (see hub.h) */
        memset(&tasks, 0, sizeof tasks);
        json_str(&d, json_get(&d, 0, "brain"), tasks.brain, sizeof tasks.brain);
        tasks.online = json_bool(&d, json_get(&d, 0, "online"), 0);
        tasks.total = json_int(&d, json_get(&d, 0, "n"), 0);
        int arr = json_get(&d, 0, "items");
        if (arr >= 0 && d.tok[arr].type == JT_ARR) {
            int cnt = d.tok[arr].size, k = arr + 1;
            for (int i = 0; i < cnt && tasks.n < HUB_TASKS_N; i++) {
                hub_task_t *it = &tasks.it[tasks.n];
                json_str(&d, json_get(&d, k, "id"), it->id, sizeof it->id);
                json_str(&d, json_get(&d, k, "s"), it->s, sizeof it->s);
                json_str(&d, json_get(&d, k, "x"), it->x, sizeof it->x);
                json_str(&d, json_get(&d, k, "m"), it->m, sizeof it->m);
                if (it->id[0]) tasks.n++;                  /* an item without an id is not kept (readers stop at n) */
                k = json_skip(&d, k);
            }
        }
        tasks.ms = tick_ms(); if (!++tasks_gen_v) tasks_gen_v = 1;
    } else if (!strcmp(t, "chat")) {           /* {"t":"chat","who":"owner|bimo","text":"..."}: the BIMO conversation */
        char who[8], text[240]; json_str(&d, json_get(&d, 0, "who"), who, sizeof who); json_str(&d, json_get(&d, 0, "text"), text, sizeof text);
        if (text[0]) chat_push(who[0] ? who : "bimo", text);
    } else if (!strcmp(t, "heard")) {          /* {"t":"heard","for":"nav","ok":true,"text":"..","msg":".."}: a spoken destination, transcribed by the deck */
        heard.ok = json_bool(&d, json_get(&d, 0, "ok"), 0);
        json_str(&d, json_get(&d, 0, "for"), heard.what, sizeof heard.what);
        json_str(&d, json_get(&d, 0, "text"), heard.text, sizeof heard.text);
        json_str(&d, json_get(&d, 0, "msg"), heard.msg, sizeof heard.msg);
        heard_gen_v++;
    } else if (!strcmp(t, "tone")) {           /* {"t":"tone","name":"notify"} */
        char nm[16]; json_str(&d, json_get(&d, 0, "name"), nm, sizeof nm);
        extern void audio_pattern(const char *);
        audio_pattern(nm[0] ? nm : "notify");
    }
    bump(n);
    pthread_mutex_unlock(&mx);
}

static void *node_thread(void *arg)
{
    node_t *n = arg;
    int one = 1; setsockopt(n->fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    struct timeval tv = { 30, 0 }; setsockopt(n->fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    char buf[1024];
    for (;;) {
        int r = (int)recv(n->fd, buf, sizeof buf, 0);
        if (r <= 0) { if (r < 0 && errno == EINTR) continue; break; }
        for (int i = 0; i < r; i++) {
            char c = buf[i];
            if (c == '\n') {
                n->line[n->llen] = 0;
                if (n->llen > 0) handle_line(n, n->line, n->llen);
                n->llen = 0;
            } else if (n->llen < (int)sizeof n->line - 1) n->line[n->llen++] = c;
            else n->llen = 0;   /* line too long: drop */
        }
    }
    blog("hub: %s disconnected", n->c.name);
    pthread_mutex_lock(&mx);
    push_event(n->c.name, "Node offline", n->c.role, "warn");
    if (!strcmp(n->c.role, "radar")) { radar.alert = 0; radar.gen++; }
    close(n->fd); n->fd = -1; n->used = 0; gen++;
    if (!strcmp(n->c.role, "deck")) {
        int any_deck = 0;
        for (int i = 0; i < HUB_MAX_CLIENTS; i++)
            if (nodes[i].used && !strcmp(nodes[i].c.role, "deck")) { any_deck = 1; break; }
        extern void audio_set_route_hint(int);
        if (any_deck) audio_set_route_hint(1);
    }
    pthread_mutex_unlock(&mx);
    return NULL;
}

static void *listen_thread(void *a)
{
    (void)a;
    int ls = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);   /* CLOEXEC: hostapd/udhcpd are spawned via system() and must not inherit our sockets */
    int one = 1; setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in sa; memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET; sa.sin_port = htons(PORT_HUB); sa.sin_addr.s_addr = INADDR_ANY;
    int tries = 0;
    while (bind(ls, (struct sockaddr *)&sa, sizeof sa) < 0) {
        if (++tries > 30) { blog("hub: bind failed (%d)", errno); return NULL; }
        usleep(500000);
    }
    if (listen(ls, 4) < 0) { blog("hub: listen failed"); return NULL; }
    blog("hub: listening on %d", PORT_HUB);
    for (;;) {
        struct sockaddr_in ca; socklen_t cl = sizeof ca;
        int fd = accept4(ls, (struct sockaddr *)&ca, &cl, SOCK_CLOEXEC);
        if (fd < 0) { usleep(100000); continue; }
        pthread_mutex_lock(&mx);
        node_t *n = NULL;
        for (int i = 0; i < HUB_MAX_CLIENTS; i++) if (!nodes[i].used) { n = &nodes[i]; break; }
        if (!n) { pthread_mutex_unlock(&mx); close(fd); continue; }
        memset(&n->c, 0, sizeof n->c);
        n->used = 1; n->fd = fd; n->llen = 0;
        n->c.id = next_id++;
        snprintf(n->c.name, sizeof n->c.name, "node %d", n->c.id);
        strcpy(n->c.role, "other");
        strncpy(n->c.ip, inet_ntoa(ca.sin_addr), 19);
        n->c.since_ms = n->c.last_ms = tick_ms();
        pthread_mutex_init(&n->tx, NULL);
        pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 192 * 1024);
        pthread_create(&n->th, &at, node_thread, n);
        pthread_detach(n->th);
        gen++;
        pthread_mutex_unlock(&mx);
        blog("hub: connection from %s -> id %d", n->c.ip, n->c.id);
    }
    return NULL;
}

/* ---------- public ---------- */
void hub_init(void)
{
    memset(&radar, 0, sizeof radar); strcpy(radar.band, "-"); strcpy(radar.dir, "-");
    for (int i = 0; i < HUB_MAX_CLIENTS; i++) nodes[i].fd = -1;
    pthread_t th; pthread_create(&th, NULL, listen_thread, NULL); pthread_detach(th);
}
int hub_clients(hub_client_t *out, int max)
{
    int n = 0;
    pthread_mutex_lock(&mx);
    for (int i = 0; i < HUB_MAX_CLIENTS && n < max; i++) if (nodes[i].used) out[n++] = nodes[i].c;
    pthread_mutex_unlock(&mx);
    return n;
}
int hub_client_get(int id, hub_client_t *out)
{
    int rc = -1;
    pthread_mutex_lock(&mx);
    for (int i = 0; i < HUB_MAX_CLIENTS; i++) if (nodes[i].used && nodes[i].c.id == id) { *out = nodes[i].c; rc = 0; break; }
    pthread_mutex_unlock(&mx);
    return rc;
}
int hub_client_by_role(const char *role, hub_client_t *out)
{
    int rc = -1;
    pthread_mutex_lock(&mx);
    for (int i = 0; i < HUB_MAX_CLIENTS; i++) if (nodes[i].used && !strcmp(nodes[i].c.role, role)) { if (out) *out = nodes[i].c; rc = 0; break; }
    pthread_mutex_unlock(&mx);
    return rc;
}
void hub_send_json(int id, const char *line)
{
    for (int i = 0; i < HUB_MAX_CLIENTS; i++)
        if (nodes[i].used && (id < 0 || nodes[i].c.id == id)) node_send(&nodes[i], line);
}
void hub_send_ctrl(int id, const char *ctrl_id, int v)
{
    char j[96]; snprintf(j, sizeof j, "{\"t\":\"ctrl\",\"id\":\"%s\",\"v\":%d}", ctrl_id, v);
    pthread_mutex_lock(&mx);
    for (int i = 0; i < HUB_MAX_CLIENTS; i++) if (nodes[i].used && nodes[i].c.id == id)
        for (int k = 0; k < nodes[i].c.nctrl; k++) if (!strcmp(nodes[i].c.ctrl[k].id, ctrl_id)) {
            if (!strcmp(nodes[i].c.ctrl[k].kind, "button")) break;
            nodes[i].c.ctrl[k].v = v; nodes[i].c.gen++;
            if (!strcmp(ctrl_id, "volume")) { extern void audio_set_volume(int); g_cfg.volume = v; audio_set_volume(v); cfg_save(); }
        }
    pthread_mutex_unlock(&mx);
    hub_send_json(id, j);
    blog("hub: ctrl %s=%d -> node %d", ctrl_id, v, id);
}
void hub_radar(radar_t *out) { pthread_mutex_lock(&mx); *out = radar; pthread_mutex_unlock(&mx); }
uint32_t hub_gps_gen(void) { return gps_gen; }
void hub_nav(nav_t *out) { pthread_mutex_lock(&mx); *out = nav; pthread_mutex_unlock(&mx); }
uint32_t hub_nav_gen(void) { return nav_gen; }
void hub_send_cmd(int id, const char *ctrl_id, const char *text)
{
    char j[640]; int o = snprintf(j, sizeof j, "{\"t\":\"cmd\",\"id\":\"%s\",\"text\":", ctrl_id);   /* a dispatch request is up to 255 bytes */
    o += json_escape(j + o, sizeof j - (size_t)o, text); snprintf(j + o, sizeof j - (size_t)o, "}");
    hub_send_json(id, j);
}
int hub_gps_all(gps_fix_t *out, int max)
{
    int n = 0;
    pthread_mutex_lock(&mx);
    for (int i = 0; i < HUB_MAX_GPS && n < max; i++) if (gps[i].valid) out[n++] = gps[i];
    pthread_mutex_unlock(&mx);
    for (int i = 1; i < n; i++) { gps_fix_t k = out[i]; int j = i - 1; while (j >= 0 && out[j].ms < k.ms) { out[j + 1] = out[j]; j--; } out[j + 1] = k; }
    return n;
}
/* the source to drive the GPS view / speed readouts: a preferred src if asked for, else the freshest live fix
 * (highest fix quality wins, then the newest), else whatever was heard last */
int hub_gps_best(gps_fix_t *out, const char *prefer)
{
    gps_fix_t all[HUB_MAX_GPS]; int n = hub_gps_all(all, HUB_MAX_GPS);
    uint32_t now = tick_ms(); const gps_fix_t *pick = NULL;
    if (prefer && prefer[0]) {                     /* among that source's entries: live fix > stale fix > no fix, then newest */
        int best = -1;
        for (int i = 0; i < n; i++) {
            if (strcmp(all[i].src, prefer)) continue;
            int sc = (all[i].fix > 0 && now - all[i].ms <= 10000) ? 2 : all[i].fix > 0 ? 1 : 0;
            if (sc > best) { best = sc; pick = &all[i]; }
        }
    }
    if (!pick) {
        for (int i = 0; i < n; i++) {
            if (all[i].fix <= 0 || now - all[i].ms > 10000) continue;
            if (!pick || all[i].fix > pick->fix) pick = &all[i];
        }
    }
    if (!pick && n) pick = &all[0];
    if (!pick) return -1;
    *out = *pick;
    return (pick->fix > 0 && now - pick->ms <= 10000) ? 1 : 0;
}
void hub_radar_mute(int mute)
{
    pthread_mutex_lock(&mx); radar.muted = mute; radar.gen++; pthread_mutex_unlock(&mx);
    char j[48]; snprintf(j, sizeof j, "{\"t\":\"ctrl\",\"id\":\"mute\",\"v\":%d}", mute);
    for (int i = 0; i < HUB_MAX_CLIENTS; i++) if (nodes[i].used && !strcmp(nodes[i].c.role, "radar")) node_send(&nodes[i], j);
}
int hub_events(hub_event_t *out, int max)
{
    int n = 0;
    pthread_mutex_lock(&mx);
    for (int i = 0; i < ev_cnt && n < max; i++) out[n++] = events[(ev_head - 1 - i + 2 * HUB_EVT_N) % HUB_EVT_N];
    pthread_mutex_unlock(&mx);
    return n;
}
int hub_pop_toast(hub_event_t *out)
{
    int r = 0;
    pthread_mutex_lock(&mx);
    if (toast_r != toast_w) { *out = toasts[toast_r]; toast_r = (toast_r + 1) % 8; r = 1; }
    pthread_mutex_unlock(&mx);
    return r;
}
uint32_t hub_gen(void) { return gen; }

/* local test: simulate a Ka + Laser alert for ~6 s via the same state machine */
static void *test_radar_thread(void *a)
{
    (void)a;
    const char *steps[] = {
        "{\"t\":\"radar\",\"band\":\"Ka\",\"freq\":34.712,\"str\":3,\"dir\":\"front\",\"alert\":true,\"text\":\"TEST KA ALERT\"}",
        "{\"t\":\"radar\",\"band\":\"Ka\",\"freq\":34.712,\"str\":7,\"dir\":\"front\",\"alert\":true,\"text\":\"TEST KA ALERT\"}",
        "{\"t\":\"radar\",\"band\":\"Ka\",\"freq\":34.712,\"str\":9,\"dir\":\"front\",\"alert\":true,\"text\":\"TEST KA ALERT\"}",
        "{\"t\":\"radar\",\"band\":\"Laser\",\"freq\":0.000,\"str\":9,\"dir\":\"front\",\"alert\":true,\"text\":\"LASER PULSE FRONT\"}",
        "{\"t\":\"radar\",\"band\":\"Ka\",\"freq\":34.700,\"str\":0,\"dir\":\"front\",\"alert\":false,\"text\":\"SCANNING\"}" };
    node_t tmp; memset(&tmp, 0, sizeof tmp); tmp.fd = -1; strcpy(tmp.c.name, "self-test"); strcpy(tmp.c.role, "radar");
    for (int i = 0; i < 5; i++) {
        char line[200]; strcpy(line, steps[i]);
        handle_line(&tmp, line, (int)strlen(line));
        sleep(i == 4 ? 0 : 1500 / 1000 + 0);
        usleep(500000);
    }
    return NULL;
}
void hub_inject_test_radar(void)
{
    pthread_t th; pthread_create(&th, NULL, test_radar_thread, NULL); pthread_detach(th);
}
