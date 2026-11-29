/* hub.h - BIMO control bus: JSON-lines over TCP (PORT_HUB).
 *
 * Any node (BIMO's Pi 5, the cyberdeck, a radar-detector agent, an OBS
 * bridge for the channel) connects, says hello, then streams telemetry and
 * registers controls. The display renders them and sends control changes
 * back. One JSON object per line, both directions.
 *
 *  node -> display
 *   {"t":"hello","name":"BIMO","role":"bimo|deck|studio|radar|other","ver":"1.0"}
 *   {"t":"telemetry","k":"batt","label":"Battery","v":87,"u":"%","min":0,"max":100}
 *   {"t":"telemetry","k":"state","label":"State","v":"IDLE"}            (text)
 *   {"t":"telemetry","items":[{...},{...}]}                               (batch)
 *   {"t":"controls","items":[{"id":"rec","label":"RECORD","kind":"toggle","v":0,"group":"Stream","color":"alert"},
 *                            {"id":"scene_a","label":"Scene A","kind":"button","group":"Scenes"},
 *                            {"id":"vol","label":"Mic","kind":"slider","v":60,"min":0,"max":100}]}
 *   {"t":"state","id":"rec","v":1}                                        (control value changed on node)
 *   {"t":"log","lvl":"info|warn|err","msg":"..."}
 *   {"t":"event","title":"...","msg":"...","lvl":"info|warn|alert"}     (toast + feed)
 *   {"t":"radar","band":"K","freq":24.150,"str":6,"dir":"front","alert":true,"speed":64,"limit":55,"mode":"highway","text":"..."}
 *   {"t":"radar","alert":false}                                           (clear)
 *   {"t":"gps","src":"deck|phone","recv":"uno-q|giga|phone","fix":0..3,"lat":..,"lon":..,"alt":m,
 *    "mph":..,"hdg":deg,"course":deg,"sats":n,"vis":n,"hdop":..,"acc":m,"utc":"HH:MM:SS"}   (a position source)
 *   {"t":"nav","active":true,"status":"driving","dest":"...","step":"Turn right onto ...","dist":"0.4 mi",
 *    "remaining":"12 mi","eta":"18:40","where":"..."}                              (driving directions)
 *   {"t":"chat","who":"owner|bimo","text":"..."}                         (a line of the BIMO conversation, see view_hub.c)
 *   {"t":"tasks","brain":"home|local|claude","online":1,"n":7,"items":[{"id":"t-1a2b3c","s":"wait|run|ask|done|fail|stop",
 *    "x":"the request","m":"latest status or the result"}]}                (the dispatcher's requests, newest first: view_dispatch.c)
 *   {"t":"ping"}
 *  display -> node
 *   {"t":"hello","name":"BIMO-DISPLAY","ver":"..."}
 *   {"t":"ctrl","id":"rec","v":1}
 *   {"t":"cmd","id":"nav_go","text":"123 Main St"}                           (a control with text)
 *   {"t":"cmd","id":"bimo_chat","text":"..."}                               (the owner talking to BIMO from the display)
 *   {"t":"cmd","id":"dispatch_new","text":"text the other radio that I am late"}   (a new request for the dispatcher)
 *   {"t":"cmd","id":"dispatch_act","text":"approve|deny|cancel t-1a2b3c"}          (the answer to an "ask", or stop a request)
 *   {"t":"pong"}
 */
#ifndef BIMO_HUB_H
#define BIMO_HUB_H
#include <stdint.h>

#define HUB_MAX_CLIENTS 8
#define HUB_MAX_TELEM   24
#define HUB_MAX_CTRL    32
#define HUB_LOG_N       40
#define HUB_EVT_N       24
#define HUB_CHAT_N      12
typedef struct { char who[8]; char text[240]; uint32_t ms; } hub_chat_t;   /* one line of the BIMO conversation */

typedef struct {
    char key[24], label[32], unit[12];
    int  is_text;
    double v, min, max; int has_range;
    char text[40];
    uint32_t upd_ms;
} hub_telem_t;

typedef struct {
    char id[24], label[32], group[24], kind[8];   /* button | toggle | slider */
    int  v, min, max;
    char color[8];                                /* "", "ok", "warn", "alert", "info" */
} hub_ctrl_t;

typedef struct {
    int  id;
    char name[32], role[16], ver[16], ip[20];
    uint32_t since_ms, last_ms;
    hub_telem_t telem[HUB_MAX_TELEM]; int ntelem;
    hub_ctrl_t  ctrl[HUB_MAX_CTRL];   int nctrl;
    char log[HUB_LOG_N][96]; int nlog, loghead;
    uint32_t gen;                 /* bumps on any change */
} hub_client_t;

typedef struct {
    int  alert;                   /* 1 while an alert is active */
    char band[8];                 /* X K Ka Laser ... */
    double freq;
    int  str;                     /* 0..9 */
    char dir[8];                  /* front rear side */
    int  muted;
    int  speed, limit;            /* mph/kmh as reported */
    char mode[16];
    char text[48];
    uint32_t ms;                  /* last update */
    uint32_t count;               /* alerts since boot */
    uint32_t gen;
} radar_t;

typedef struct {
    char from[32], title[40], msg[96], lvl[8];
    uint32_t ms;
} hub_event_t;

/* driving directions from a navigating node (the cyberdeck's nav.py) */
typedef struct {
    int  active;
    char status[16], dest[48], step[72], dist[16], remaining[16], eta[16], where[64];
    int  vvol, vmute;
    char vmode[20];
    uint32_t ms;
} nav_t;

/* {"t":"road","name":"US 231","limit":50,"mph":45,"over":false,"items":[{"k":"alpr|event|detection|report|camera","m":1241,"t":"Avigilon"}]}
 * from the deck (deck_agent.py <- the cyberdeck app's /gev/alerts): the road's posted limit and what is ahead, nearest first */
#define HUB_ROAD_N 8
typedef struct { char kind[12]; int m; char text[56]; } road_item_t;
typedef struct { char name[48]; int limit, mph, over, n; road_item_t it[HUB_ROAD_N]; uint32_t ms; } road_t;
void hub_road(road_t *out);
uint32_t hub_road_gen(void);

/* the dispatcher's requests as the deck node reports them (deck_agent.py), newest first: view_dispatch.c shows five.
 * s = wait | run | ask (it wants an APPROVE / DENY) | done | fail | stop; x = the request, m = its latest status or result.
 * brain = who is doing the thinking ("home" PC model, "local" = the deck's own model, "claude", ""), online = the home
 * dispatcher is reachable, total = how many requests the deck holds (n in the message). */
#define HUB_TASKS_N 6
typedef struct { char id[12], s[8], x[64], m[120]; } hub_task_t;
typedef struct { char brain[12]; int online, total, n; hub_task_t it[HUB_TASKS_N]; uint32_t ms; } hub_tasks_t;
void hub_tasks(hub_tasks_t *out);
uint32_t hub_tasks_gen(void);                          /* moves with each tasks message; 0 = none has ever arrived */

/* one position source (a node can publish several: the deck publishes its receivers, the phone its fused fix) */
#define HUB_MAX_GPS 6
typedef struct {
    int  valid;
    char node[32], src[12], recv[12];   /* node name, "deck"|"phone"|..., receiver label */
    int  fix, sats, vis;                /* fix 0 none, 1 2D/basic, 2 DGPS, 3 3D; sats used / visible */
    double lat, lon, alt_m, mph, hdg, course, hdop, acc_m;
    int  has_hdg, has_alt;
    char utc[12];
    uint32_t ms;                        /* tick when last updated */
} gps_fix_t;

void hub_init(void);
int  hub_clients(hub_client_t *out, int max);          /* snapshot; returns count */
int  hub_client_get(int id, hub_client_t *out);        /* 0 ok, -1 gone */
int  hub_client_by_role(const char *role, hub_client_t *out);   /* 0 = there is one (out may be NULL: just asking) */
void hub_send_ctrl(int id, const char *ctrl_id, int v);
void hub_send_json(int id, const char *json_line);     /* raw line to one node (-1 = all) */
void hub_radar(radar_t *out);
void hub_radar_mute(int mute);                         /* tells radar nodes to mute */
int  hub_events(hub_event_t *out, int max);            /* newest first */
int  hub_pop_toast(hub_event_t *out);                  /* 1 if an unshown event was popped */
int  hub_pop_view(char *out, int n);                   /* 1 if a node requested a view switch */
int  hub_pop_tap(int *x, int *y, int *ms);                      /* 1 if a node injected a tap */
uint32_t hub_gen(void);                                /* bumps on any client change */
int  hub_gps_all(gps_fix_t *out, int max);            /* every known source, newest first */
int  hub_gps_best(gps_fix_t *out, const char *prefer); /* prefer "" = auto; 1 live fix, 0 stale/no fix, -1 nothing */
uint32_t hub_gps_gen(void);
void hub_nav(nav_t *out);
uint32_t hub_nav_gen(void);
void hub_send_cmd(int id, const char *ctrl_id, const char *text);   /* {"t":"cmd",...} to one node */
int  hub_chat_all(hub_chat_t *out, int max);                        /* the conversation, oldest first; returns count */
uint32_t hub_chat_gen(void);
typedef struct { int ok; char what[12]; char text[256]; char msg[140]; } hub_heard_t;   /* the deck's answer to a spoken take that was "for" something */
uint32_t hub_heard(hub_heard_t *out);                                  /* a counter that moves with each answer (0 = none yet) */
void hub_chat_local(const char *who, const char *text);              /* add a line from the display itself (echo of what was typed) */

#endif
