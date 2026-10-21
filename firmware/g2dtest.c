/* g2dtest - prove the sunxi G2D enhanced BITBLT_H 90-degree rotate using ION
 * dma_buf fds (kernel 4.9, no dma_heap). Fills a 1600x720 ARGB source with
 * colored quadrants, rotates into a 720x1600 dest, saves dest raw for readback.
 *
 * Reconstructed g2d_driver_enh.h layout - validated empirically by this tool. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <errno.h>

/* ---- ION (same recipe bimo uses) ---- */
struct bb_ion_alloc { unsigned int len, align, heap_mask, flags, handle; };
struct bb_ion_fd    { int handle, fd; };
struct bb_iommu     { int fd; unsigned int iommu_addr; };
#define ION_IOC_ALLOC 0xc0144900u
#define ION_IOC_MAP   0xc0084902u

static int ion_alloc(int ion, int cedar, unsigned long len, uint32_t **cpu, int *dmafd, unsigned int *iommu)
{
    struct bb_ion_alloc a; memset(&a,0,sizeof a);
    a.len=len; a.align=4096; a.heap_mask=5; a.flags=3;
    if (ioctl(ion, ION_IOC_ALLOC, &a)) { perror("ION_ALLOC"); return -1; }
    struct bb_ion_fd f; memset(&f,0,sizeof f); f.handle=a.handle;
    if (ioctl(ion, ION_IOC_MAP, &f)) { perror("ION_MAP"); return -1; }
    uint32_t *m = mmap(0,len,PROT_READ|PROT_WRITE,MAP_SHARED,f.fd,0);
    if (m==MAP_FAILED) { perror("mmap"); return -1; }
    ioctl(cedar, 0x206, 0);
    struct bb_iommu ip; memset(&ip,0,sizeof ip); ip.fd=f.fd;
    if (ioctl(cedar, 0x502, &ip) || !ip.iommu_addr) { perror("iommu"); /* non-fatal for g2d-by-fd */ }
    *cpu=m; *dmafd=f.fd; if(iommu)*iommu=ip.iommu_addr;
    return 0;
}

/* ---- G2D enhanced interface (reconstructed) ---- */
typedef struct { int x, y; unsigned int w, h; } g2d_rect;
typedef struct { unsigned int w, h; } g2d_size;
typedef struct { int x, y; } g2d_coor;
enum { G2D_FORMAT_ARGB8888=0, G2D_FORMAT_ABGR8888, G2D_FORMAT_RGBA8888,
       G2D_FORMAT_BGRA8888, G2D_FORMAT_XRGB8888, G2D_FORMAT_XBGR8888 };
enum { G2D_BLT_NONE_H=0x0, G2D_ROT_90=0x100, G2D_ROT_180=0x200,
       G2D_ROT_270=0x300, G2D_ROT_0=0x400, G2D_ROT_H=0x1000, G2D_ROT_V=0x2000 };
enum { G2D_PIXEL_ALPHA=0, G2D_GLOBAL_ALPHA, G2D_MIXER_ALPHA };

/* 96-byte layout recovered from stock libawnna (sun8iw19 BSP):
 * no bpremul/alpha/mode/fd fields; addresses are PHYSICAL in laddr[] + use_phy_addr. */
typedef struct {
    int           bbuff;        /* +0  */
    unsigned int  color;        /* +4  */
    int           format;       /* +8  */
    unsigned int  laddr[3];     /* +12 */
    unsigned int  haddr[3];     /* +24 */
    unsigned int  width;        /* +36 */
    unsigned int  height;       /* +40 */
    unsigned int  align[3];     /* +44 */
    g2d_rect      clip_rect;    /* +56 */
    g2d_size      resize;       /* +72 */
    g2d_coor      coor;         /* +80 */
    unsigned int  gamut;        /* +88 */
    unsigned int  use_phy_addr; /* +92 */
} g2d_image_enh;                /* = 96 */

typedef struct {
    int           flag_h;
    g2d_image_enh src_image_h;
    g2d_image_enh dst_image_h;
} g2d_blt_h;

#define G2D_CMD_BITBLT_H 0x55

int main(int argc, char **argv)
{
    int SW=1600, SH=720;              /* landscape source */
    int rotflag = argc>1 ? (int)strtol(argv[1],0,0) : G2D_ROT_90;
    int fmt     = argc>2 ? atoi(argv[2]) : G2D_FORMAT_ARGB8888;
    unsigned cmd= argc>3 ? (unsigned)strtol(argv[3],0,0) : G2D_CMD_BITBLT_H;
    int useaddr = argc>4 ? atoi(argv[4]) : 0; /* 0=fd 1=laddr(iova) 2=laddr+use_phy */
    int rot = (rotflag==G2D_ROT_90 || rotflag==G2D_ROT_270);
    int DW = rot ? SH : SW;           /* dest swapped only when rotating 90/270 */
    int DH = rot ? SW : SH;

    int ion=open("/dev/ion",O_RDWR), cedar=open("/dev/cedar_dev",O_RDWR), g2d=open("/dev/g2d",O_RDWR);
    if(ion<0||cedar<0||g2d<0){ fprintf(stderr,"open ion=%d cedar=%d g2d=%d\n",ion,cedar,g2d); return 1; }

    uint32_t *src,*dst; int sfd,dfd; unsigned si,di;
    if(ion_alloc(ion,cedar,(unsigned long)SW*SH*4,&src,&sfd,&si)) return 1;
    if(ion_alloc(ion,cedar,(unsigned long)DW*DH*4,&dst,&dfd,&di)) return 1;

    /* fill source quadrants: TL=red TR=green BL=blue BR=white (ARGB words) */
    for(int y=0;y<SH;y++) for(int x=0;x<SW;x++){
        uint32_t c; int l=x<SW/2, t=y<SH/2;
        if(t&&l) c=0xffff0000; else if(t&&!l) c=0xff00ff00;
        else if(!t&&l) c=0xff0000ff; else c=0xffffffff;
        src[y*SW+x]=c;
    }
    memset(dst,0,(size_t)DW*DH*4);

    (void)sfd; (void)dfd;
    g2d_blt_h b; memset(&b,0,sizeof b);
    b.flag_h = rotflag;
    b.src_image_h.format=fmt;
    b.src_image_h.laddr[0]=si; b.src_image_h.use_phy_addr=1;
    b.src_image_h.width=SW; b.src_image_h.height=SH;
    b.src_image_h.clip_rect.x=0; b.src_image_h.clip_rect.y=0;
    b.src_image_h.clip_rect.w=SW; b.src_image_h.clip_rect.h=SH;
    b.dst_image_h.format=fmt;
    b.dst_image_h.laddr[0]=di; b.dst_image_h.use_phy_addr=1;
    b.dst_image_h.width=DW; b.dst_image_h.height=DH;
    b.dst_image_h.clip_rect.x=0; b.dst_image_h.clip_rect.y=0;
    b.dst_image_h.clip_rect.w=DW; b.dst_image_h.clip_rect.h=DH;
    fprintf(stderr,"src_addr=0x%x dst_addr=0x%x (useaddr=%d)\n", si, di, useaddr);

    fprintf(stderr,"sizeof g2d_blt_h=%u image_enh=%u  cmd=0x%x flag=0x%x fmt=%d\n",
            (unsigned)sizeof(g2d_blt_h),(unsigned)sizeof(g2d_image_enh),cmd,rotflag,fmt);
    int r = ioctl(g2d, cmd, (unsigned long)&b);
    fprintf(stderr,"G2D ioctl -> %d (%s)\n", r, r?strerror(errno):"ok");

    /* checkerboard sample of dest corners to see colors without full pull */
    #define P(x,y) dst[(y)*DW+(x)]
    fprintf(stderr,"dst corners TL=%08x TR=%08x BL=%08x BR=%08x center=%08x\n",
            P(2,2),P(DW-3,2),P(2,DH-3),P(DW-3,DH-3),P(DW/2,DH/2));

    FILE*fo=fopen("/tmp/g2d_dst.argb","wb");
    if(fo){ fwrite(dst,4,(size_t)DW*DH,fo); fclose(fo); fprintf(stderr,"wrote /tmp/g2d_dst.argb %dx%d\n",DW,DH); }
    return r?2:0;
}
