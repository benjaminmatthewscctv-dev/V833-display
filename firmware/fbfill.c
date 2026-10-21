#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/fb.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
int main(int argc,char**argv){
    int fd=open("/dev/fb0",O_RDWR);
    if(fd<0){printf("open fail\n");return 1;}
    struct fb_var_screeninfo v; struct fb_fix_screeninfo f;
    ioctl(fd,FBIOGET_VSCREENINFO,&v); ioctl(fd,FBIOGET_FSCREENINFO,&f);
    printf("xres=%u yres=%u bpp=%u line=%u smem=0x%lx smem_len=%u\n",
           v.xres,v.yres,v.bits_per_pixel,f.line_length,(unsigned long)f.smem_start,f.smem_len);
    unsigned long len=f.smem_len? f.smem_len : (unsigned long)f.line_length*v.yres;
    unsigned char*m=mmap(0,len,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
    if(m==MAP_FAILED){printf("mmap fail\n");return 2;}
    /* fill with a color passed as arg: 0=magenta 1=cyan 2=green ; BGRA order */
    unsigned char B=0xff,G=0x41,R=0xcf; /* magenta-ish C_MAGENTA 0xff41cf */
    if(argc>1 && argv[1][0]=='1'){B=0xff;G=0xf0;R=0x2f;} /* cyan */
    if(argc>1 && argv[1][0]=='2'){B=0x33;G=0xff;R=0xaa;} /* lime */
    for(unsigned long i=0;i+4<=len;i+=4){ m[i]=B;m[i+1]=G;m[i+2]=R;m[i+3]=0xff; }
    msync(m,len,MS_SYNC);
    printf("filled %lu bytes\n",len);
    return 0;  /* exit, leaving content in the fb buffer */
}
