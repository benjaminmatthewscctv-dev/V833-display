/* g2dcsc - prove G2D NV12->ARGB8888 with scaling (sun8iw19, cmd 0x55).
 * Fills an NV12 source a solid colour, G2D-converts+scales into a smaller ARGB
 * dest, prints result so we can pin the NV12 g2d_fmt_enh value and CSC.
 *   g2dcsc <nv12_fmt> <srcW> <srcH> <dstW> <dstH> [Y U V]
 * default fmt tries NV12; colour defaults to red (Y81 U90 V240). */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <sys/mman.h>

struct bb_ion_alloc { unsigned int len, align, heap_mask, flags, handle; };
struct bb_ion_fd    { int handle, fd; };
struct bb_iommu     { int fd; unsigned int iommu_addr; };
#define ION_IOC_ALLOC 0xc0144900u
#define ION_IOC_MAP   0xc0084902u
static int g_ion=-1;
static void ion_flush(void*v,unsigned long len){ struct{unsigned long s,e;}r; r.s=(unsigned long)v; r.e=r.s+len; ioctl(g_ion,5,&r); }
static int ion_alloc(int ion,int cedar,unsigned long len,uint8_t**cpu,unsigned*iommu){
    struct bb_ion_alloc a; memset(&a,0,sizeof a); a.len=len;a.align=4096;a.heap_mask=5;a.flags=3;
    if(ioctl(ion,ION_IOC_ALLOC,&a)){perror("alloc");return -1;}
    struct bb_ion_fd f; memset(&f,0,sizeof f); f.handle=a.handle;
    if(ioctl(ion,ION_IOC_MAP,&f)){perror("map");return -1;}
    uint8_t*m=mmap(0,len,PROT_READ|PROT_WRITE,MAP_SHARED,f.fd,0); if(m==MAP_FAILED){perror("mmap");return -1;}
    ioctl(cedar,0x206,0); struct bb_iommu ip; memset(&ip,0,sizeof ip); ip.fd=f.fd;
    if(ioctl(cedar,0x502,&ip)||!ip.iommu_addr){perror("iommu");return -1;}
    *cpu=m;*iommu=ip.iommu_addr; return 0;
}

typedef struct { int x,y; unsigned w,h; } rect_t;
typedef struct { unsigned w,h; } size_t2;
typedef struct { int x,y; } coor_t;
typedef struct {
    int bbuff; unsigned color; int format;
    unsigned laddr[3]; unsigned haddr[3];
    unsigned width,height; unsigned align[3];
    rect_t clip_rect; size_t2 resize; coor_t coor;
    unsigned gamut; unsigned use_phy_addr;
} img_t; /* 96 */
typedef struct { int flag_h; img_t src,dst; } blt_t;
#define G2D_CMD_BITBLT_H 0x55
#define G2D_FMT_ARGB8888 0

int main(int argc,char**argv){
    int fmt = argc>1?(int)strtol(argv[1],0,0):0x4d;
    int SW=argc>2?atoi(argv[2]):640, SH=argc>3?atoi(argv[3]):480;
    int DW=argc>4?atoi(argv[4]):320, DH=argc>5?atoi(argv[5]):240;
    int Y=argc>6?atoi(argv[6]):81, U=argc>7?atoi(argv[7]):90, V=argc>8?atoi(argv[8]):240;

    int ion=open("/dev/ion",O_RDWR),cedar=open("/dev/cedar_dev",O_RDWR),g2d=open("/dev/g2d",O_RDWR);
    if(ion<0||cedar<0||g2d<0){fprintf(stderr,"open ion=%d cedar=%d g2d=%d\n",ion,cedar,g2d);return 1;}
    g_ion=ion;
    uint8_t*src,*dst; unsigned si,di;
    unsigned long slen=(unsigned long)SW*SH*3/2, dlen=(unsigned long)DW*DH*4;
    if(ion_alloc(ion,cedar,slen,&src,&si))return 1;
    if(ion_alloc(ion,cedar,dlen,&dst,&di))return 1;

    /* fill NV12: Y plane then interleaved UV (U,V,U,V...) */
    memset(src, Y, (size_t)SW*SH);
    uint8_t*uv=src+(size_t)SW*SH;
    for(int i=0;i<SW*SH/4;i++){ uv[i*2]=U; uv[i*2+1]=V; }
    memset(dst,0,dlen);
    ion_flush(src,slen);

    blt_t b; memset(&b,0,sizeof b);
    b.src.format=fmt; b.src.use_phy_addr=1;
    b.src.laddr[0]=si; b.src.laddr[1]=si+(unsigned)(SW*SH);   /* UV plane phys */
    b.src.width=SW; b.src.height=SH;
    b.src.clip_rect.w=SW; b.src.clip_rect.h=SH;
    b.dst.format=G2D_FMT_ARGB8888; b.dst.use_phy_addr=1; b.dst.laddr[0]=di;
    b.dst.width=DW; b.dst.height=DH;
    b.dst.clip_rect.w=DW; b.dst.clip_rect.h=DH;
    fprintf(stderr,"fmt=0x%x src %dx%d -> dst %dx%d  YUV=%d,%d,%d\n",fmt,SW,SH,DW,DH,Y,U,V);
    int r=ioctl(g2d,G2D_CMD_BITBLT_H,(unsigned long)&b);
    fprintf(stderr,"ioctl=%d (%s)\n",r,r?strerror(errno):"ok");
    uint32_t*d=(uint32_t*)dst;
    fprintf(stderr,"dst center=%08x TL=%08x BR=%08x (expect red ~ffff0000)\n",
            d[(DH/2)*DW+DW/2], d[0], d[DH*DW-1]);
    return r?2:0;
}
