#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>
struct ion_alloc { unsigned int len,align,heap_mask,flags,handle; };
struct ion_fd { int handle,fd; };
int main(){
    int ion=open("/dev/ion",O_RDWR); printf("ion fd=%d\n",ion);
    int cedar=open("/dev/cedar_dev",O_RDWR); printf("cedar fd=%d\n",cedar);
    if(ion<0) return 1;
    struct ion_alloc a; memset(&a,0,sizeof a);
    a.len=720*1600*4; a.align=4096; a.heap_mask=5; a.flags=3;
    int r=ioctl(ion,0xc0144900,&a);
    printf("ALLOC heap=5 flags=3 ret=%d handle=%u\n",r,a.handle);
    if(r){ a.flags=0; r=ioctl(ion,0xc0144900,&a); printf("ALLOC flags=0 ret=%d handle=%u\n",r,a.handle); }
    if(r){ for(unsigned m=1;m<=8;m<<=1){memset(&a,0,sizeof a);a.len=720*1600*4;a.align=4096;a.heap_mask=m;r=ioctl(ion,0xc0144900,&a);printf("  heap_mask=%u ret=%d handle=%u\n",m,r,a.handle);if(!r)break;} }
    if(r) return 2;
    struct ion_fd f; memset(&f,0,sizeof f); f.handle=a.handle;
    r=ioctl(ion,0xc0084902,&f);
    printf("MAP ret=%d dmabuf_fd=%d\n",r,f.fd);
    if(!r && f.fd>0){
        void*p=mmap(0,720*1600*4,PROT_READ|PROT_WRITE,MAP_SHARED,f.fd,0);
        printf("mmap=%p\n",p);
    }
    return 0;
}
