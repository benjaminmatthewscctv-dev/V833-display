/* nl80211ps.c - turn wifi power save off/on with a raw generic-netlink
 * request (equivalent of `iw dev wlan0 set power_save off`; the board has no
 * iw). The bcmdhd cfg80211 backend maps this to the chip's PM mode, which is
 * what otherwise throttles downlink throughput to ~0.1 MB/s on a busy AP. */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <linux/netlink.h>
#include <linux/genetlink.h>
#include <linux/nl80211.h>
#include <net/if.h>
#include "bimo.h"

#define NLA_ALIGN4(n) (((n) + 3) & ~3)
static int nla_put(char *buf, int off, int type, const void *data, int len)
{
    struct nlattr *a = (struct nlattr *)(buf + off);
    a->nla_type = (unsigned short)type; a->nla_len = (unsigned short)(NLA_HDRLEN + len);
    memcpy(buf + off + NLA_HDRLEN, data, (size_t)len);
    return off + NLA_ALIGN4(NLA_HDRLEN + len);
}
static int nl_send_recv(int fd, char *msg, int len, char *resp, int rlen)
{
    struct sockaddr_nl sa; memset(&sa, 0, sizeof sa); sa.nl_family = AF_NETLINK;
    if (sendto(fd, msg, (size_t)len, 0, (struct sockaddr *)&sa, sizeof sa) < 0) return -1;
    struct timeval tv = { 2, 0 }; setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    int r = (int)recv(fd, resp, (size_t)rlen, 0);
    return r;
}
static int genl_family_id(int fd, const char *name)
{
    char msg[256]; memset(msg, 0, sizeof msg);
    struct nlmsghdr *nh = (struct nlmsghdr *)msg;
    struct genlmsghdr *gh = (struct genlmsghdr *)(msg + NLMSG_HDRLEN);
    nh->nlmsg_type = GENL_ID_CTRL; nh->nlmsg_flags = NLM_F_REQUEST; nh->nlmsg_seq = 1; nh->nlmsg_pid = 0;
    gh->cmd = CTRL_CMD_GETFAMILY; gh->version = 1;
    int off = NLMSG_HDRLEN + GENL_HDRLEN;
    off = nla_put(msg, off, CTRL_ATTR_FAMILY_NAME, name, (int)strlen(name) + 1);
    nh->nlmsg_len = (unsigned)off;
    char resp[2048]; int r = nl_send_recv(fd, msg, off, resp, sizeof resp);
    if (r < (int)(NLMSG_HDRLEN + GENL_HDRLEN)) return -1;
    struct nlmsghdr *rh = (struct nlmsghdr *)resp;
    if (rh->nlmsg_type == NLMSG_ERROR) return -1;
    int p = NLMSG_HDRLEN + GENL_HDRLEN;
    while (p + (int)NLA_HDRLEN <= r) {
        struct nlattr *a = (struct nlattr *)(resp + p);
        if (a->nla_len < NLA_HDRLEN) break;
        if ((a->nla_type & NLA_TYPE_MASK) == CTRL_ATTR_FAMILY_ID) return *(unsigned short *)(resp + p + NLA_HDRLEN);
        p += NLA_ALIGN4(a->nla_len);
    }
    return -1;
}
/* returns 0 on success, negative errno-ish on failure */
int wifi_set_power_save(const char *ifname, int on)
{
    int ifindex = (int)if_nametoindex(ifname);
    if (!ifindex) return -ENODEV;
    int fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_GENERIC);
    if (fd < 0) return -errno;
    int fam = genl_family_id(fd, "nl80211");
    if (fam < 0) { close(fd); return -ENOENT; }
    char msg[256]; memset(msg, 0, sizeof msg);
    struct nlmsghdr *nh = (struct nlmsghdr *)msg;
    struct genlmsghdr *gh = (struct genlmsghdr *)(msg + NLMSG_HDRLEN);
    nh->nlmsg_type = (unsigned short)fam; nh->nlmsg_flags = NLM_F_REQUEST | NLM_F_ACK; nh->nlmsg_seq = 2;
    gh->cmd = NL80211_CMD_SET_POWER_SAVE; gh->version = 0;
    int off = NLMSG_HDRLEN + GENL_HDRLEN;
    unsigned int idx = (unsigned int)ifindex, ps = on ? NL80211_PS_ENABLED : NL80211_PS_DISABLED;
    off = nla_put(msg, off, NL80211_ATTR_IFINDEX, &idx, 4);
    off = nla_put(msg, off, NL80211_ATTR_PS_STATE, &ps, 4);
    nh->nlmsg_len = (unsigned)off;
    char resp[512]; int r = nl_send_recv(fd, msg, off, resp, sizeof resp);
    close(fd);
    if (r < (int)NLMSG_HDRLEN) return -EIO;
    struct nlmsghdr *rh = (struct nlmsghdr *)resp;
    if (rh->nlmsg_type == NLMSG_ERROR) { struct nlmsgerr *e = (struct nlmsgerr *)NLMSG_DATA(rh); return e->error; }
    return 0;
}
