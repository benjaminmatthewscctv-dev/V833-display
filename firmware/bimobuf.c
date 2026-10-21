/* BUFFER-mode disp2 layer test: write a gradient into fb0's buffer and show it
   via DISP_LAYER_SET_CONFIG2 pointing addr at 0x500000 (the fb/bootlogo buffer). */
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/fb.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#define W 720
#define H 1600
int main(int argc,char**argv){
    unsigned int fmt = argc>1?strtoul(argv[1],0,0):0;      /* pixel format id */
    unsigned long long addr = argc>2?strtoull(argv[2],0,16):0x500000ULL;
    int fbfd=open("/dev/fb0",O_RDWR); if(fbfd<0){perror("fb0");return 1;}
    unsigned long len=(unsigned long)W*H*4;
    unsigned char*m=mmap(0,len,PROT_READ|PROT_WRITE,MAP_SHARED,fbfd,0);
    if(m==MAP_FAILED){perror("mmap");return 2;}
    unsigned int*p=(unsigned int*)m;
    for(int y=0;y<H;y++)for(int x=0;x<W;x++){
        unsigned int r=(unsigned int)x*255/W, g=(unsigned int)y*255/H, b=90;
        p[y*W+x]=0xFF000000u|(r<<16)|(g<<8)|b;   /* ARGB8888 */
    }
    msync(m,len,MS_SYNC);
    int fd=open("/dev/disp",O_RDWR); if(fd<0){perror("disp");return 3;}
    unsigned char cfg[224];
    unsigned int a[3]={0,(unsigned int)(unsigned long)cfg,1};
    for(;;){
        memset(cfg,0,sizeof cfg);
        *(unsigned int*)(cfg+0)=0;             /* BUFFER mode */
        cfg[4]=16; cfg[5]=1; cfg[6]=0xff;      /* z, global alpha, 255 */
        *(unsigned int*)(cfg+16)=W; *(unsigned int*)(cfg+20)=H;      /* screen_win w,h */
        *(unsigned long long*)(cfg+32)=addr;   /* fb addr[0] (iommu) */
        *(unsigned int*)(cfg+80)=W; *(unsigned int*)(cfg+84)=H;      /* size[0] w,h */
        *(unsigned int*)(cfg+116)=fmt;         /* format */
        *(unsigned long long*)(cfg+160)=((unsigned long long)W)<<32; /* crop.width 32.32 */
        *(unsigned long long*)(cfg+168)=((unsigned long long)H)<<32; /* crop.height */
        *(unsigned int*)(cfg+192)=1;           /* enable */
        *(unsigned int*)(cfg+196)=2;           /* channel */
        *(unsigned int*)(cfg+200)=0;           /* layer_id */
        ioctl(fd,0x47,a);
        usleep(20000);
    }
    return 0;
}
