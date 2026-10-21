/* v4l2g2d - validate the full camera G2D path: capture NV12 from a sunxi-vin
 * node, get each buffer's physical addr via VIDIOC_EXPBUF -> cedar(0x502), then
 * G2D-convert+scale the latest frame NV12->ARGB8888 and save it.
 *   v4l2g2d /dev/video1 [dstW dstH]
 * Proves EXPBUF+cedar+G2D(0x55, fmt 0x28) works on real capture buffers. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/videodev2.h>

#define NBUF 4
static int xioctl(int fd,int req,void*a){int r;do{r=ioctl(fd,req,a);}while(r==-1&&errno==EINTR);return r;}

/* ---- ION + cedar (get phys/iova from a dma_buf fd) ---- */
struct bb_ion_alloc{unsigned len,align,heap_mask,flags,handle;};
struct bb_ion_fd{int handle,fd;};
struct bb_iommu{int fd;unsigned iommu_addr;};
static int g_ion=-1,g_cedar=-1;
static void ion_flush(void*v,unsigned long len){struct{unsigned long s,e;}r;r.s=(unsigned long)v;r.e=r.s+len;ioctl(g_ion,5,&r);}
static unsigned fd_to_phys(int dmafd){
    ioctl(g_cedar,0x206,0);
    struct bb_iommu ip;memset(&ip,0,sizeof ip);ip.fd=dmafd;
    if(ioctl(g_cedar,0x502,&ip)){perror("cedar 0x502");return 0;}
    return ip.iommu_addr;
}
/* physical address of a page in an MMAP'd (dma-contig) buffer via pagemap */
static unsigned long vaddr_phys(void *v){
    int pm=open("/proc/self/pagemap",O_RDONLY);if(pm<0){perror("pagemap");return 0;}
    uint64_t off=((uintptr_t)v/4096)*8,e=0;
    if(pread(pm,&e,8,(off_t)off)!=8){close(pm);return 0;}close(pm);
    if(!(e&(1ULL<<63)))return 0;                 /* page present? */
    uint64_t pfn=e&((1ULL<<55)-1);
    return (unsigned long)(pfn*4096+((uintptr_t)v&4095));
}
static int ion_alloc(unsigned long len,uint8_t**cpu,unsigned*phys,int*outfd){
    struct bb_ion_alloc a;memset(&a,0,sizeof a);a.len=len;a.align=4096;a.heap_mask=5;a.flags=3;
    if(ioctl(g_ion,0xc0144900u,&a)){perror("ion alloc");return -1;}
    struct bb_ion_fd f;memset(&f,0,sizeof f);f.handle=a.handle;
    if(ioctl(g_ion,0xc0084902u,&f)){perror("ion map");return -1;}
    uint8_t*m=mmap(0,len,PROT_READ|PROT_WRITE,MAP_SHARED,f.fd,0);if(m==MAP_FAILED){perror("mmap");return -1;}
    *cpu=m;*phys=fd_to_phys(f.fd);if(outfd)*outfd=f.fd;return *phys?0:-1;
}

/* ---- G2D (proven: cmd 0x55, 96-byte image, NV12=0x28, ARGB=0) ---- */
typedef struct{int x,y;unsigned w,h;}rect_t;typedef struct{unsigned w,h;}sz_t;typedef struct{int x,y;}coor_t;
typedef struct{int bbuff;unsigned color;int format;unsigned laddr[3],haddr[3],width,height,align[3];
    rect_t clip;sz_t resize;coor_t coor;unsigned gamut,use_phy;}img_t;
typedef struct{int flag;img_t src,dst;}blt_t;
static int g_g2d=-1;
static int g2d_nv12_argb(unsigned yphys,unsigned uvphys,int sw,int sh,unsigned dphys,int dw,int dh){
    blt_t b;memset(&b,0,sizeof b);
    b.src.format=0x28;b.src.use_phy=1;b.src.laddr[0]=yphys;b.src.laddr[1]=uvphys;
    b.src.width=sw;b.src.height=sh;b.src.clip.w=sw;b.src.clip.h=sh;
    b.dst.format=0;b.dst.use_phy=1;b.dst.laddr[0]=dphys;
    b.dst.width=dw;b.dst.height=dh;b.dst.clip.w=dw;b.dst.clip.h=dh;
    return ioctl(g_g2d,0x55,(unsigned long)&b);
}

int main(int argc,char**argv){
    const char*dev=argc>1?argv[1]:"/dev/video1";
    int DW=argc>3?atoi(argv[2]):0,DH=argc>3?atoi(argv[3]):0;
    g_ion=open("/dev/ion",O_RDWR);g_cedar=open("/dev/cedar_dev",O_RDWR);g_g2d=open("/dev/g2d",O_RDWR);
    if(g_ion<0||g_cedar<0||g_g2d<0){fprintf(stderr,"open ion=%d cedar=%d g2d=%d\n",g_ion,g_cedar,g_g2d);return 1;}
    int fd=open(dev,O_RDWR);if(fd<0){perror(dev);return 1;}
    int inp=0;xioctl(fd,VIDIOC_S_INPUT,&inp);
    struct v4l2_format f;memset(&f,0,sizeof f);f.type=V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    int sizes[][2]={{1920,1080},{960,1080},{1280,720},{640,480},{0,0}};int SW=0,SH=0,ok=0;
    for(int i=0;sizes[i][0];i++){memset(&f,0,sizeof f);f.type=V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        f.fmt.pix_mp.width=sizes[i][0];f.fmt.pix_mp.height=sizes[i][1];
        f.fmt.pix_mp.pixelformat=V4L2_PIX_FMT_NV12;f.fmt.pix_mp.field=V4L2_FIELD_NONE;f.fmt.pix_mp.num_planes=1;
        if(xioctl(fd,VIDIOC_S_FMT,&f)==0){ok=1;SW=f.fmt.pix_mp.width;SH=f.fmt.pix_mp.height;break;}}
    if(!ok){perror("S_FMT");return 1;}
    unsigned szimg=f.fmt.pix_mp.plane_fmt[0].sizeimage;if(!szimg)szimg=SW*SH*3/2;
    int padH=(szimg*2/3)/SW;if(padH<SH)padH=SH;
    if(!DW){DW=SW/2;DH=SH/2;}
    fprintf(stderr,"cap %dx%d padH=%d szimg=%u -> dst %dx%d\n",SW,SH,padH,szimg,DW,DH);

    /* DMABUF capture: give the camera our own ION buffers (IOMMU-mapped, so
     * their cedar iova works with G2D). EXPBUF on MMAP buffers isn't supported. */
    struct v4l2_requestbuffers rb;memset(&rb,0,sizeof rb);rb.count=NBUF;rb.type=f.type;rb.memory=V4L2_MEMORY_DMABUF;
    if(xioctl(fd,VIDIOC_REQBUFS,&rb)<0){perror("REQBUFS DMABUF");return 1;}
    uint8_t*map[NBUF];unsigned phys[NBUF];int bfd[NBUF];
    for(unsigned b=0;b<rb.count;b++){
        if(ion_alloc(szimg,&map[b],&phys[b],&bfd[b])){fprintf(stderr,"ion buf %u fail\n",b);return 1;}
        ion_flush(map[b],szimg);  /* clear init-dirty CPU lines before camera DMA */
        struct v4l2_buffer bu;struct v4l2_plane pl;memset(&bu,0,sizeof bu);memset(&pl,0,sizeof pl);
        bu.type=f.type;bu.memory=V4L2_MEMORY_DMABUF;bu.index=b;bu.length=1;bu.m.planes=&pl;
        pl.m.fd=bfd[b];pl.length=szimg;
        fprintf(stderr,"buf %u: ion fd=%d phys=0x%x\n",b,bfd[b],phys[b]);
        if(xioctl(fd,VIDIOC_QBUF,&bu)<0){perror("QBUF DMABUF");return 1;}
    }
    int type=f.type;if(xioctl(fd,VIDIOC_STREAMON,&type)<0){perror("STREAMON");return 1;}
    uint8_t*dst;unsigned dphys;if(ion_alloc((unsigned long)DW*DH*4,&dst,&dphys,0))return 1;

    int idx=-1;
    for(int i=0;i<20;i++){
        struct v4l2_buffer bu;struct v4l2_plane pl;memset(&bu,0,sizeof bu);memset(&pl,0,sizeof pl);
        bu.type=type;bu.memory=V4L2_MEMORY_DMABUF;bu.length=1;bu.m.planes=&pl;
        if(xioctl(fd,VIDIOC_DQBUF,&bu)<0){perror("DQBUF");break;}
        idx=bu.index;
        if(i==19){
            unsigned yph=phys[idx],uvph=phys[idx]+(unsigned)(SW*padH);
            int r=g2d_nv12_argb(yph,uvph,SW,SH,dphys,DW,DH);
            ion_flush(dst,(unsigned long)DW*DH*4);  /* invalidate so CPU/save sees G2D output */
            uint32_t*d=(uint32_t*)dst;
            fprintf(stderr,"G2D nv12->argb ioctl=%d (%s) center=%08x TL=%08x BR=%08x\n",r,r?strerror(errno):"ok",d[(DH/2)*DW+DW/2],d[0],d[DH*DW-1]);
            FILE*fo=fopen("/tmp/g2dcam.argb","wb");if(fo){fwrite(dst,4,(size_t)DW*DH,fo);fclose(fo);fprintf(stderr,"saved /tmp/g2dcam.argb %dx%d\n",DW,DH);}
        }
        pl.m.fd=bfd[idx];pl.length=szimg;   /* DMABUF: re-supply fd on QBUF */
        xioctl(fd,VIDIOC_QBUF,&bu);
    }
    xioctl(fd,VIDIOC_STREAMOFF,&type);
    return 0;
}
