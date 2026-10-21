#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#define W 720
#define H 1600
struct ion_alloc { unsigned int len,align,heap_mask,flags,handle; };
struct ion_fd { int handle,fd; };
struct iommu_p { int fd; unsigned int iommu_addr; };
int main(int argc,char**argv){
    unsigned int fmt=argc>1?strtoul(argv[1],0,0):0;
    unsigned long len=(unsigned long)W*H*4;
    int ion=open("/dev/ion",O_RDWR), cedar=open("/dev/cedar_dev",O_RDWR);
    struct ion_alloc a; memset(&a,0,sizeof a); a.len=len; a.align=4096; a.heap_mask=5; a.flags=3;
    if(ioctl(ion,0xc0144900,&a)){printf("ALLOC fail\n");return 1;}
    struct ion_fd f; memset(&f,0,sizeof f); f.handle=a.handle;
    if(ioctl(ion,0xc0084902,&f)){printf("MAP fail\n");return 2;}
    unsigned char*m=mmap(0,len,PROT_READ|PROT_WRITE,MAP_SHARED,f.fd,0);
    if(m==MAP_FAILED){printf("mmap fail\n");return 3;}
    /* cedar: engine req + get iommu addr */
    ioctl(cedar,0x206,0);
    struct iommu_p ip; memset(&ip,0,sizeof ip); ip.fd=f.fd;
    int gi=ioctl(cedar,0x502,&ip);
    printf("GET_IOMMU ret=%d iommu_addr=0x%x (dmabuf fd=%d)\n",gi,ip.iommu_addr,f.fd);
    unsigned long long addr=ip.iommu_addr;
    if(!addr){printf("no iommu addr\n");return 4;}
    /* gradient: R left->right, G top->bottom */
    unsigned int*p=(unsigned int*)m;
    for(int y=0;y<H;y++)for(int x=0;x<W;x++){
        unsigned int r=(unsigned)x*255/W,g=(unsigned)y*255/H;
        p[y*W+x]=0xFF000000u|(r<<16)|(g<<8)|90;
    }
    msync(m,len,MS_SYNC);
    int fd=open("/dev/disp",O_RDWR);
    unsigned char cfg[224]; unsigned int ar[3]={0,(unsigned int)(unsigned long)cfg,1};
    for(;;){
        memset(cfg,0,sizeof cfg);
        *(unsigned int*)(cfg+0)=0; cfg[4]=16; cfg[5]=1; cfg[6]=0xff;
        *(unsigned int*)(cfg+16)=W; *(unsigned int*)(cfg+20)=H;
        *(unsigned long long*)(cfg+32)=addr;
        *(unsigned int*)(cfg+80)=W; *(unsigned int*)(cfg+84)=H;
        *(unsigned int*)(cfg+116)=fmt;
        *(unsigned long long*)(cfg+160)=((unsigned long long)W)<<32;
        *(unsigned long long*)(cfg+168)=((unsigned long long)H)<<32;
        *(unsigned int*)(cfg+192)=1; *(unsigned int*)(cfg+196)=2; *(unsigned int*)(cfg+200)=0;
        ioctl(fd,0x47,ar);
        usleep(20000);
    }
}
