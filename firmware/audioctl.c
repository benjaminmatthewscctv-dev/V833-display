/* audioctl - minimal raw-ALSA control (mixer) tool, no libasound.
 *   audioctl <card> list                 - dump all controls + values
 *   audioctl <card> set "<name>" v [v..]  - set an int/enum/bool control
 *   audioctl <card> get "<name>"
 * Talks directly to /dev/snd/controlC<card>. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <sound/asound.h>

static int ctlfd;

static const char *type_name(int t)
{
    switch (t) {
    case SNDRV_CTL_ELEM_TYPE_BOOLEAN: return "BOOL";
    case SNDRV_CTL_ELEM_TYPE_INTEGER: return "INT";
    case SNDRV_CTL_ELEM_TYPE_ENUMERATED: return "ENUM";
    case SNDRV_CTL_ELEM_TYPE_BYTES: return "BYTES";
    case SNDRV_CTL_ELEM_TYPE_INTEGER64: return "INT64";
    default: return "?";
    }
}

static void dump_one(struct snd_ctl_elem_id *id)
{
    struct snd_ctl_elem_info info; memset(&info, 0, sizeof info);
    info.id = *id;
    if (ioctl(ctlfd, SNDRV_CTL_IOCTL_ELEM_INFO, &info) < 0) return;
    struct snd_ctl_elem_value val; memset(&val, 0, sizeof val);
    val.id = *id;
    ioctl(ctlfd, SNDRV_CTL_IOCTL_ELEM_READ, &val);

    printf("#%-3u %-34s %-5s cnt=%u ", id->numid, id->name, type_name(info.type), info.count);
    if (info.type == SNDRV_CTL_ELEM_TYPE_INTEGER)
        printf("[%ld..%ld] = ", (long)info.value.integer.min, (long)info.value.integer.max);
    else if (info.type == SNDRV_CTL_ELEM_TYPE_ENUMERATED)
        printf("(%u items) = ", info.value.enumerated.items);
    for (unsigned i = 0; i < info.count && i < 8; i++) {
        if (info.type == SNDRV_CTL_ELEM_TYPE_INTEGER || info.type == SNDRV_CTL_ELEM_TYPE_BOOLEAN)
            printf("%ld ", val.value.integer.value[i]);
        else if (info.type == SNDRV_CTL_ELEM_TYPE_ENUMERATED)
            printf("%u ", val.value.enumerated.item[i]);
        else printf("? ");
    }
    if (info.type == SNDRV_CTL_ELEM_TYPE_ENUMERATED) {
        printf(" {");
        for (unsigned e = 0; e < info.value.enumerated.items && e < 12; e++) {
            struct snd_ctl_elem_info ei; memset(&ei, 0, sizeof ei);
            ei.id = *id; ei.value.enumerated.item = e;
            if (ioctl(ctlfd, SNDRV_CTL_IOCTL_ELEM_INFO, &ei) == 0)
                printf("%u:%s ", e, ei.value.enumerated.name);
        }
        printf("}");
    }
    printf("\n");
}

static int find_id(const char *name, struct snd_ctl_elem_id *out)
{
    struct snd_ctl_elem_list list; memset(&list, 0, sizeof list);
    if (ioctl(ctlfd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) < 0) { perror("LIST"); return -1; }
    unsigned n = list.count;
    struct snd_ctl_elem_id *ids = calloc(n, sizeof *ids);
    list.space = n; list.pids = ids; list.offset = 0;
    if (ioctl(ctlfd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) < 0) { perror("LIST2"); free(ids); return -1; }
    int found = -1;
    for (unsigned i = 0; i < list.used; i++) {
        if (!strcmp((char *)ids[i].name, name)) { *out = ids[i]; found = 0; break; }
    }
    free(ids);
    return found;
}

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "usage: audioctl <card> list|get|set ...\n"); return 2; }
    int card = atoi(argv[1]);
    char path[48]; snprintf(path, sizeof path, "/dev/snd/controlC%d", card);
    ctlfd = open(path, O_RDWR);
    if (ctlfd < 0) { perror(path); return 1; }

    if (!strcmp(argv[2], "list")) {
        struct snd_ctl_elem_list list; memset(&list, 0, sizeof list);
        ioctl(ctlfd, SNDRV_CTL_IOCTL_ELEM_LIST, &list);
        unsigned n = list.count;
        struct snd_ctl_elem_id *ids = calloc(n, sizeof *ids);
        list.space = n; list.pids = ids; list.offset = 0;
        if (ioctl(ctlfd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) < 0) { perror("LIST2"); return 1; }
        printf("card %d: %u controls\n", card, list.used);
        for (unsigned i = 0; i < list.used; i++) dump_one(&ids[i]);
        free(ids);
    }
    else if (!strcmp(argv[2], "set") && argc >= 5) {
        const char *name = argv[3];
        struct snd_ctl_elem_id id;
        if (find_id(name, &id) < 0) { fprintf(stderr, "control '%s' not found\n", name); return 1; }
        struct snd_ctl_elem_info info; memset(&info, 0, sizeof info); info.id = id;
        ioctl(ctlfd, SNDRV_CTL_IOCTL_ELEM_INFO, &info);
        struct snd_ctl_elem_value val; memset(&val, 0, sizeof val); val.id = id;
        int nv = argc - 4;
        for (unsigned i = 0; i < info.count; i++) {
            long v = atol(argv[4 + (i < (unsigned)nv ? i : nv - 1)]);
            if (info.type == SNDRV_CTL_ELEM_TYPE_ENUMERATED) val.value.enumerated.item[i] = (unsigned)v;
            else val.value.integer.value[i] = v;
        }
        if (ioctl(ctlfd, SNDRV_CTL_IOCTL_ELEM_WRITE, &val) < 0) { perror("WRITE"); return 1; }
        printf("set '%s' ok\n", name); dump_one(&id);
    }
    else if (!strcmp(argv[2], "get") && argc >= 4) {
        struct snd_ctl_elem_id id;
        if (find_id(argv[3], &id) < 0) { fprintf(stderr, "not found\n"); return 1; }
        dump_one(&id);
    }
    else { fprintf(stderr, "bad args\n"); return 2; }
    return 0;
}
