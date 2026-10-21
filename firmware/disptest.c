#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
static int fd;
static void fillcolor(unsigned char*cfg,unsigned int ch,unsigned int ly,unsigned int col,unsigned int z){
    memset(cfg,0,224);
    *(unsigned int*)(cfg+0)=1; cfg[4]=(unsigned char)z; cfg[5]=1; cfg[6]=0xff;
    *(unsigned int*)(cfg+16)=720; *(unsigned int*)(cfg+20)=1600;
    *(unsigned int*)(cfg+32)=col;
    *(unsigned int*)(cfg+192)=1; *(unsigned int*)(cfg+196)=ch; *(unsigned int*)(cfg+200)=ly;
}
int main(int argc,char**argv){
    unsigned int ch=argc>1?strtoul(argv[1],0,0):1, ly=argc>2?strtoul(argv[2],0,0):0;
    unsigned int col=argc>3?strtoul(argv[3],0,16):0xFFFF0000, z=argc>4?strtoul(argv[4],0,0):20;
    int loop=argc>5&&!strcmp(argv[5],"loop");
    fd=open("/dev/disp",O_RDWR); if(fd<0){perror("open");return 1;}
    unsigned char cfg[224];
    fillcolor(cfg,ch,ly,col,z);
    unsigned int a[3]={0,(unsigned int)(unsigned long)cfg,1};
    int s=ioctl(fd,0x47,a); printf("SET ret=%d\n",s);
    if(loop){ for(;;){ fillcolor(cfg,ch,ly,col,z); ioctl(fd,0x47,a); usleep(20000);} }
    /* verify: GET it back */
    memset(cfg,0,224); *(unsigned int*)(cfg+196)=ch; *(unsigned int*)(cfg+200)=ly;
    int g=ioctl(fd,0x48,a);
    printf("GET ret=%d  mode@0=%u color@32=0x%08x enable@192=%u chan@196=%u z@4=%u win=%u,%u\n",
        g,*(unsigned int*)(cfg+0),*(unsigned int*)(cfg+32),*(unsigned int*)(cfg+192),
        *(unsigned int*)(cfg+196),cfg[4],*(unsigned int*)(cfg+16),*(unsigned int*)(cfg+20));
    return 0;
}
