/* net.h - connectivity for BIMO: AP6334 wifi (AP or STA), USB CDC-NCM
 * tether over the USB-C gadget, and the UDP discovery beacon. All blocking
 * work runs on a worker thread; the UI only reads net_status(). */
#ifndef BIMO_NET_H
#define BIMO_NET_H
#include <stdint.h>

typedef struct {
    int   wifi_up;          /* driver loaded + wlan0 up */
    char  wifi_mode[8];     /* ap / sta / off */
    char  wifi_ip[20];
    char  wifi_ssid[33];
    char  wifi_mac[20];
    int   wifi_clients;     /* AP: associated stations (arp-based estimate) */
    int   wifi_rssi;        /* STA: dBm (0 if unknown) */
    char  wifi_bssid[20];   /* STA: access point actually joined */
    int   wifi_freq;        /* STA: MHz */
    int   sta_connected;
    int   usb_up;           /* usb0 (NCM) configured */
    char  usb_ip[20];
    int   usb_link;         /* host attached (carrier) */
    char  phase[40];        /* human readable state, e.g. "starting hostapd" */
    uint32_t gen;           /* increments on change */
} net_status_t;

void net_init(void);                       /* start worker; applies g_cfg */
void net_apply(void);                      /* re-apply after settings change */
void net_status(net_status_t *out);        /* thread-safe snapshot */
int  net_scan(char out[][40], int max);    /* STA: blocking scan, returns count (SSIDs) */
int  net_primary_ip(char *buf, int n);
int  net_wpa_cmd(const char *cmd, char *out, int n);   /* raw wpa_supplicant control command */     /* best address for clients to use */

#endif
