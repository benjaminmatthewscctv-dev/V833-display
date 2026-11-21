/* net.c - see net.h
 *
 * Verified on the board (Tina 4.9.118, AP6334 = bcmdhd.ko):
 *   AP : insmod bcmdhd.ko; firmware_path=fw_bcm4334b1_ag_apsta.bin; nvram_path;
 *        ifconfig wlan0 <ip> up; hostapd -B conf; udhcpd conf        -> AP-ENABLED
 *   STA: firmware fw_bcm4334b1_ag.bin; wpa_supplicant -B -Dnl80211; udhcpc
 *   USB: configfs gadget g1 already carries ffs.adb; adding ncm.usb0 and
 *        rebinding the UDC gives usb0 (CDC-NCM) next to adb. Linux hosts
 *        (Pi 5 / cyberdeck) speak NCM natively.
 */
#include "net.h"
#include "bimo.h"
#include "sysmon.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/ioctl.h>
#include <net/if.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define WLAN_KO   "/lib/modules/4.9.118/bcmdhd.ko"
#define FW_AP     "/etc/firmware/ap6334/fw_bcm4334b1_ag_apsta.bin"
#define FW_STA    "/etc/firmware/ap6334/fw_bcm4334b1_ag.bin"
#define FW_NVRAM  "/etc/firmware/ap6334/nvram.txt"
#define AP_IP     "192.168.43.1"
#define USB_IP    "192.168.7.1"
#define GADGET    "/sys/kernel/config/usb_gadget/g1"
#define UDC_NAME  "5100000.udc-controller"

static net_status_t st;
static pthread_mutex_t st_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t cmd_mx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  cmd_cv = PTHREAD_COND_INITIALIZER;
static int cmd_apply = 1;
static char cur_mode[8] = "";       /* mode currently brought up */
static int  cur_usb = -1;

static void st_set_phase(const char *p)
{
    pthread_mutex_lock(&st_mx);
    strncpy(st.phase, p, sizeof st.phase - 1); st.gen++;
    pthread_mutex_unlock(&st_mx);
    blog("net: %s", p);
}

/* ---------- helpers ---------- */
static int if_ip(const char *ifname, char *out, int n)
{
    out[0] = 0;
    int s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0); if (s < 0) return -1;
    struct ifreq r; memset(&r, 0, sizeof r); strncpy(r.ifr_name, ifname, IFNAMSIZ - 1);
    int rc = ioctl(s, SIOCGIFADDR, &r);
    close(s);
    if (rc < 0) return -1;
    struct sockaddr_in *a = (struct sockaddr_in *)&r.ifr_addr;
    strncpy(out, inet_ntoa(a->sin_addr), (size_t)n - 1); out[n-1] = 0;
    return 0;
}
static int if_exists(const char *ifname)
{
    char p[64]; snprintf(p, sizeof p, "/sys/class/net/%s", ifname);
    return file_exists(p);
}

/* talk to a wpa_supplicant/hostapd control socket (UNIX datagram) */
static int ctrl_cmd(const char *path, const char *cmd, char *out, int n)
{
    out[0] = 0;
    int s = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0); if (s < 0) return -1;
    struct sockaddr_un me; memset(&me, 0, sizeof me); me.sun_family = AF_UNIX;
    snprintf(me.sun_path, sizeof me.sun_path, "/tmp/bimo_ctrl_%d", (int)getpid());
    unlink(me.sun_path);
    if (bind(s, (struct sockaddr *)&me, sizeof me) < 0) { close(s); return -1; }
    struct sockaddr_un to; memset(&to, 0, sizeof to); to.sun_family = AF_UNIX;
    strncpy(to.sun_path, path, sizeof to.sun_path - 1);
    int rc = -1;
    if (sendto(s, cmd, strlen(cmd), 0, (struct sockaddr *)&to, sizeof to) >= 0) {
        struct timeval tv = { 2, 0 }; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        int r = (int)recv(s, out, (size_t)n - 1, 0);
        if (r >= 0) { out[r] = 0; rc = r; }
    }
    close(s); unlink(me.sun_path);
    return rc;
}
static int ctrl_field_int(const char *resp, const char *key, int def)
{
    const char *p = strstr(resp, key); if (!p) return def;
    p += strlen(key); if (*p == '=') p++;
    return atoi(p);
}
static void ctrl_field_str(const char *resp, const char *key, char *out, int n)
{
    out[0] = 0;
    const char *p = resp;
    size_t kl = strlen(key);
    while ((p = strstr(p, key))) {
        if ((p == resp || p[-1] == '\n') && p[kl] == '=') {
            p += kl + 1; int o = 0;
            while (*p && *p != '\n' && o < n - 1) out[o++] = *p++;
            out[o] = 0; return;
        }
        p += kl;
    }
}

/* ---------- wifi bring-up / teardown ---------- */
static void wifi_down(void)
{
    if (!if_exists("wlan0") && !file_exists("/sys/module/bcmdhd")) return;
    st_set_phase("wifi: stopping");
    run_cmd("killall hostapd wpa_supplicant 2>/dev/null; killall udhcpc 2>/dev/null; "
            "kill $(cat /tmp/udhcpd_wlan0.pid 2>/dev/null) 2>/dev/null; "
            "ifconfig wlan0 down 2>/dev/null; rmmod bcmdhd 2>/dev/null; true");
    usleep(300000);
}
static int wifi_load(const char *fw)
{
    if (!file_exists(WLAN_KO)) { st_set_phase("wifi: no driver"); return -1; }
    if (!file_exists("/sys/module/bcmdhd")) run_cmd("insmod %s", WLAN_KO);
    usleep(100000);
    sys_write_str("/sys/module/bcmdhd/parameters/firmware_path", fw);
    sys_write_str("/sys/module/bcmdhd/parameters/nvram_path", FW_NVRAM);
    run_cmd("mkdir -p /var/run/hostapd /var/run/wpa_supplicant; touch /var/run/udhcpd.leases");
    return 0;
}
static int wifi_ap_up(void)
{
    st_set_phase("wifi: loading driver (AP)");
    if (wifi_load(FW_AP) < 0) return -1;
    run_cmd("ifconfig wlan0 %s netmask 255.255.255.0 up", AP_IP);
    usleep(500000);
    FILE *f = fopen("/tmp/bimo_hostapd.conf", "w");
    if (!f) return -1;
    int secure = strlen(g_cfg.ap_pass) >= 8;
    fprintf(f, "interface=wlan0\nctrl_interface=/var/run/hostapd\ndriver=nl80211\n"
               "ssid=%s\nchannel=6\nhw_mode=g\nieee80211n=1\nwmm_enabled=1\nauth_algs=1\n"
               "ignore_broadcast_ssid=0\nmax_num_sta=8\n", g_cfg.ap_ssid);
    if (secure)
        fprintf(f, "wpa=2\nwpa_passphrase=%s\nwpa_key_mgmt=WPA-PSK\nwpa_pairwise=CCMP\nrsn_pairwise=CCMP\n",
                g_cfg.ap_pass);
    fclose(f);
    f = fopen("/tmp/udhcpd_wlan0.conf", "w");
    if (f) {
        fprintf(f, "interface wlan0\nstart 192.168.43.100\nend 192.168.43.199\n"
                   "lease_file /tmp/udhcpd_wlan0.leases\npidfile /tmp/udhcpd_wlan0.pid\n"
                   "option subnet 255.255.255.0\noption router %s\noption dns %s\noption lease 864000\n",
                AP_IP, AP_IP);
        fclose(f);
    }
    run_cmd("touch /tmp/udhcpd_wlan0.leases");
    st_set_phase("wifi: starting hostapd");
    if (run_cmd("hostapd -B /tmp/bimo_hostapd.conf") != 0) { st_set_phase("wifi: hostapd failed"); return -1; }
    run_cmd("udhcpd /tmp/udhcpd_wlan0.conf");
    blog("net: wifi power save off (AP) -> %d", wifi_set_power_save("wlan0", 0));
    st_set_phase("wifi: AP ready");
    return 0;
}
static int wifi_sta_up(void)
{
    st_set_phase("wifi: loading driver (STA)");
    if (wifi_load(FW_STA) < 0) return -1;
    run_cmd("ifconfig wlan0 up");
    usleep(500000);
    FILE *f = fopen("/tmp/bimo_wpa.conf", "w");
    if (!f) return -1;
    fprintf(f, "ctrl_interface=/var/run/wpa_supplicant\nupdate_config=0\n");
    if (g_cfg.sta_ssid[0]) {
        fprintf(f, "network={\n\tssid=\"%s\"\n", g_cfg.sta_ssid);
        if (g_cfg.sta_pass[0]) fprintf(f, "\tpsk=\"%s\"\n", g_cfg.sta_pass);
        else fprintf(f, "\tkey_mgmt=NONE\n");
        if (g_cfg.sta_bssid[0]) fprintf(f, "\tbssid=%s\n", g_cfg.sta_bssid);   /* pin to one AP of a multi-AP SSID */
        if (g_cfg.sta_avoid[0]) fprintf(f, "\tbssid_blacklist=%s\n", g_cfg.sta_avoid);   /* never join these (rogue AP with our SSID) */
        fprintf(f, "}\n");
    }
    fclose(f);
    /* udhcpc action script (busybox has no default one on this rootfs) */
    sys_write_str("/tmp/bimo_udhcpc.sh",
        "#!/bin/sh\ncase \"$1\" in\n"
        " bound|renew) ifconfig $interface $ip netmask ${subnet:-255.255.255.0};"
        " [ -n \"$router\" ] && { route del default dev $interface 2>/dev/null; route add default gw ${router%% *} dev $interface; };"
        " [ -n \"$dns\" ] && echo \"nameserver ${dns%% *}\" > /tmp/resolv.conf;;\n"
        " deconfig) ifconfig $interface 0.0.0.0;;\n"
        "esac\n");
    run_cmd("chmod +x /tmp/bimo_udhcpc.sh");
    st_set_phase("wifi: starting wpa_supplicant");
    if (run_cmd("wpa_supplicant -B -Dnl80211 -iwlan0 -c/tmp/bimo_wpa.conf") != 0) {
        st_set_phase("wifi: wpa_supplicant failed"); return -1;
    }
    run_cmd("udhcpc -i wlan0 -b -s /tmp/bimo_udhcpc.sh -p /tmp/udhcpc_wlan0.pid >/dev/null 2>&1");
    st_set_phase(g_cfg.sta_ssid[0] ? "wifi: connecting" : "wifi: STA idle (no network set)");
    return 0;
}

/* ---------- USB CDC-NCM tether ---------- */
static int usb_ncm_up(void)
{
    /* S99zdiag creates the adb+ncm composite at boot (~8-15 s). Wait for it
     * rather than creating a gadget ourselves, which would race adbd. */
    for (int i = 0; i < 40 && !(file_exists(GADGET "/configs/c.1/ffs.adb") && sys_read_str(GADGET "/UDC", (char[64]){0}, 64) > 0); i++) {
        if (i == 0) st_set_phase("usb: waiting for gadget");
        sleep(1);
    }
    if (!file_exists(GADGET)) { blog("net: no configfs gadget"); return -1; }
    if (!file_exists(GADGET "/configs/c.1/ncm.usb0")) {
        st_set_phase("usb: adding NCM to gadget");
        sleep(5);                                   /* let adbd settle before the re-bind */
        /* unbind -> link -> rebind with no sleep in between: adb drops for ~2s */
        run_cmd("mkdir -p " GADGET "/functions/ncm.usb0; "
                "echo 02:42:b1:30:00:01 > " GADGET "/functions/ncm.usb0/dev_addr 2>/dev/null; "
                "echo 02:42:b1:30:00:02 > " GADGET "/functions/ncm.usb0/host_addr 2>/dev/null; "
                "echo '' > " GADGET "/UDC; "
                "ln -s " GADGET "/functions/ncm.usb0 " GADGET "/configs/c.1/ncm.usb0; "
                "echo " UDC_NAME " > " GADGET "/UDC");
        usleep(1500000);
    }
    if (!if_exists("usb0")) { st_set_phase("usb: no usb0"); return -1; }
    run_cmd("ifconfig usb0 %s netmask 255.255.255.0 up", USB_IP);
    FILE *f = fopen("/tmp/udhcpd_usb0.conf", "w");
    if (f) {
        fprintf(f, "interface usb0\nstart 192.168.7.10\nend 192.168.7.20\n"
                   "lease_file /tmp/udhcpd_usb0.leases\npidfile /tmp/udhcpd_usb0.pid\n"
                   "option subnet 255.255.255.0\noption lease 864000\n");
        fclose(f);
    }
    run_cmd("touch /tmp/udhcpd_usb0.leases; kill $(cat /tmp/udhcpd_usb0.pid 2>/dev/null) 2>/dev/null; "
            "udhcpd /tmp/udhcpd_usb0.conf");
    st_set_phase("usb: NCM ready");
    return 0;
}
static void usb_ncm_down(void)
{
    run_cmd("kill $(cat /tmp/udhcpd_usb0.pid 2>/dev/null) 2>/dev/null; ifconfig usb0 down 2>/dev/null; true");
}

/* ---------- discovery beacon ---------- */
static void beacon_send(const char *ifname, const char *ip)
{
    int s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0); if (s < 0) return;
    int one = 1; setsockopt(s, SOL_SOCKET, SO_BROADCAST, &one, sizeof one);
    setsockopt(s, SOL_SOCKET, SO_BINDTODEVICE, ifname, (socklen_t)strlen(ifname));
    char msg[256];
    snprintf(msg, sizeof msg,
             "{\"bimo\":\"display\",\"name\":\"%s\",\"ver\":\"%s\",\"ip\":\"%s\",\"mirror\":%d,\"hub\":%d}",
             g_cfg.hostname, BIMO_VERSION, ip, PORT_MIRROR, PORT_HUB);
    struct sockaddr_in to; memset(&to, 0, sizeof to);
    to.sin_family = AF_INET; to.sin_port = htons(PORT_BEACON); to.sin_addr.s_addr = htonl(INADDR_BROADCAST);
    sendto(s, msg, strlen(msg), 0, (struct sockaddr *)&to, sizeof to);
    close(s);
}

/* ---------- status poll ---------- */
static void poll_status(void)
{
    net_status_t n; memset(&n, 0, sizeof n);
    strncpy(n.wifi_mode, cur_mode, sizeof n.wifi_mode - 1);
    n.wifi_up = if_exists("wlan0") && if_ip("wlan0", n.wifi_ip, sizeof n.wifi_ip) == 0;
    if (if_exists("wlan0")) sys_read_str("/sys/class/net/wlan0/address", n.wifi_mac, sizeof n.wifi_mac);
    char resp[1024];
    if (!strcmp(cur_mode, "ap")) {
        strncpy(n.wifi_ssid, g_cfg.ap_ssid, 32);
        if (ctrl_cmd("/var/run/hostapd/wlan0", "STATUS", resp, sizeof resp) > 0)
            n.wifi_clients = ctrl_field_int(resp, "num_sta[0]", 0);
    } else if (!strcmp(cur_mode, "sta")) {
        if (ctrl_cmd("/var/run/wpa_supplicant/wlan0", "STATUS", resp, sizeof resp) > 0) {
            char state[32]; ctrl_field_str(resp, "wpa_state", state, sizeof state);
            n.sta_connected = !strcmp(state, "COMPLETED");
            ctrl_field_str(resp, "ssid", n.wifi_ssid, sizeof n.wifi_ssid);
            ctrl_field_str(resp, "bssid", n.wifi_bssid, sizeof n.wifi_bssid);
            n.wifi_freq = ctrl_field_int(resp, "freq", 0);
            if (!n.sta_connected) { strncpy(n.wifi_ssid, g_cfg.sta_ssid, 32); n.wifi_ip[0] = 0; }
        }
        if (ctrl_cmd("/var/run/wpa_supplicant/wlan0", "SIGNAL_POLL", resp, sizeof resp) > 0)
            n.wifi_rssi = ctrl_field_int(resp, "RSSI", 0);
    }
    n.usb_up = if_exists("usb0") && if_ip("usb0", n.usb_ip, sizeof n.usb_ip) == 0;
    n.usb_link = n.usb_up && sys_read_int("/sys/class/net/usb0/carrier", 0) == 1;
    pthread_mutex_lock(&st_mx);
    uint32_t g = st.gen; char ph[40]; memcpy(ph, st.phase, sizeof ph);
    int changed = memcmp(&st, &n, offsetof(net_status_t, phase)) != 0;
    memcpy(&st, &n, offsetof(net_status_t, phase));
    memcpy(st.phase, ph, sizeof ph);
    st.gen = g + (changed ? 1 : 0);
    pthread_mutex_unlock(&st_mx);
    if (n.wifi_up) beacon_send("wlan0", n.wifi_ip);
    if (n.usb_up)  beacon_send("usb0", n.usb_ip);
}

/* STA fallback: if the configured network cannot be joined for 60 s, run our own
 * AP (not saved) so phones / the deck can still reach the display; retry the
 * configured network every 10 minutes. */
static uint32_t sta_fail_since = 0, fallback_at = 0;
static int fallback_active = 0;
static void sta_fallback_check(void)
{
    net_status_t n; net_status(&n);
    uint32_t now = tick_ms();
    static int ps_done = 0;
    if (!n.sta_connected) ps_done = 0;
    if (!strcmp(g_cfg.wifi_mode, "sta") && !strcmp(cur_mode, "sta")) {
        if (n.sta_connected) {
            sta_fail_since = 0; fallback_active = 0;
            if (!ps_done) {        /* chip power save throttles downlink to ~0.1 MB/s on busy APs */
                int rc = wifi_set_power_save("wlan0", 0);
                blog("net: wifi power save off -> %d", rc);
                ps_done = 1;
            }
            return;
        }
        if (!sta_fail_since) sta_fail_since = now;
        else if (now - sta_fail_since > 60000) {
            blog("net: '%s' not joined for 60 s -> fallback to own AP (%s)", g_cfg.sta_ssid, g_cfg.ap_ssid);
            wifi_down(); strncpy(cur_mode, "ap", sizeof cur_mode - 1); wifi_ap_up();
            fallback_active = 1; fallback_at = now; sta_fail_since = 0;
            st_set_phase("wifi: AP (fallback, STA retry in 10 min)");
        }
    } else if (fallback_active && !strcmp(g_cfg.wifi_mode, "sta") && now - fallback_at > 600000) {
        blog("net: retrying '%s'", g_cfg.sta_ssid);
        wifi_down(); strncpy(cur_mode, "sta", sizeof cur_mode - 1); wifi_sta_up();
        fallback_active = 0; sta_fail_since = now;
    }
}

/* The app was restarted (an update, RESTART) and wpa_supplicant from the previous run is still associated to the
 * configured network with an address: that link is what we would build, and tearing it down means rmmod + insmod of
 * bcmdhd, ten seconds off the network and the one step on this board known to hang (see sys_safe_reboot). */
static int sta_link_alive(void)
{
    char resp[1024], state[32], ssid[40], ip[20];
    if (!g_cfg.sta_ssid[0] || !if_exists("wlan0")) return 0;
    if (ctrl_cmd("/var/run/wpa_supplicant/wlan0", "STATUS", resp, sizeof resp) <= 0) return 0;
    ctrl_field_str(resp, "wpa_state", state, sizeof state); ctrl_field_str(resp, "ssid", ssid, sizeof ssid);
    return !strcmp(state, "COMPLETED") && !strcmp(ssid, g_cfg.sta_ssid) && if_ip("wlan0", ip, sizeof ip) == 0 && ip[0];
}
static void apply_config(void)
{
    fallback_active = 0; sta_fail_since = 0;
    /* wifi */
    if (!cur_mode[0] && cmd_apply != 2 && !strcmp(g_cfg.wifi_mode, "sta") && sta_link_alive()) {
        strncpy(cur_mode, "sta", sizeof cur_mode - 1);
        st_set_phase("wifi: kept the link that was up");
    } else if (strcmp(cur_mode, g_cfg.wifi_mode) != 0 || cmd_apply == 2) {
        wifi_down();
        strncpy(cur_mode, g_cfg.wifi_mode, sizeof cur_mode - 1);
        if (!strcmp(cur_mode, "ap")) wifi_ap_up();
        else if (!strcmp(cur_mode, "sta")) wifi_sta_up();
        else st_set_phase("wifi: off");
    }
    /* usb */
    if (cur_usb != g_cfg.usb_tether) {
        cur_usb = g_cfg.usb_tether;
        if (cur_usb) usb_ncm_up(); else usb_ncm_down();
    }
}

static void *net_thread(void *a)
{
    (void)a;
    uint32_t last_poll = 0;
    for (;;) {
        int do_apply = 0;
        pthread_mutex_lock(&cmd_mx);
        if (!cmd_apply) {
            struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts); ts.tv_sec += 2;
            pthread_cond_timedwait(&cmd_cv, &cmd_mx, &ts);
        }
        do_apply = cmd_apply;
        pthread_mutex_unlock(&cmd_mx);
        if (do_apply) { apply_config(); pthread_mutex_lock(&cmd_mx); if (cmd_apply == do_apply) cmd_apply = 0; pthread_mutex_unlock(&cmd_mx); }
        if (tick_ms() - last_poll >= 1900) { last_poll = tick_ms(); poll_status(); sta_fallback_check(); }
    }
    return NULL;
}

void net_init(void)
{
    memset(&st, 0, sizeof st);
    strcpy(st.phase, "starting");
    pthread_t th; pthread_attr_t at; pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 256 * 1024);
    pthread_create(&th, &at, net_thread, NULL);
    pthread_detach(th);
}
void net_apply(void)
{
    pthread_mutex_lock(&cmd_mx); cmd_apply = 2; pthread_cond_signal(&cmd_cv); pthread_mutex_unlock(&cmd_mx);
}
void net_status(net_status_t *out)
{
    pthread_mutex_lock(&st_mx); *out = st; pthread_mutex_unlock(&st_mx);
}
int net_primary_ip(char *buf, int n)
{
    net_status_t s; net_status(&s);
    if (s.wifi_up && s.wifi_ip[0]) { strncpy(buf, s.wifi_ip, (size_t)n); buf[n-1] = 0; return 0; }
    if (s.usb_up && s.usb_ip[0])   { strncpy(buf, s.usb_ip, (size_t)n);  buf[n-1] = 0; return 0; }
    strncpy(buf, "-", (size_t)n); return -1;
}
int net_wpa_cmd(const char *cmd, char *out, int n)
{
    return ctrl_cmd("/var/run/wpa_supplicant/wlan0", cmd, out, n);
}
int net_scan(char out[][40], int max)
{
    char resp[4096];
    if (ctrl_cmd("/var/run/wpa_supplicant/wlan0", "SCAN", resp, sizeof resp) <= 0) return -1;
    sleep(4);
    if (ctrl_cmd("/var/run/wpa_supplicant/wlan0", "SCAN_RESULTS", resp, sizeof resp) <= 0) return -1;
    /* bssid / frequency / signal level / flags / ssid */
    int cnt = 0; char *line = strtok(resp, "\n");
    line = strtok(NULL, "\n");                     /* skip header */
    while (line && cnt < max) {
        char *tab = NULL; int col = 0; char *p = line;
        for (; *p; p++) if (*p == '\t') { col++; if (col == 4) { tab = p + 1; break; } }
        if (tab && *tab) { strncpy(out[cnt], tab, 39); out[cnt][39] = 0; cnt++; }
        line = strtok(NULL, "\n");
    }
    return cnt;
}
