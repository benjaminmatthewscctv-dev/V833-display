#include <fcntl.h>
#include <sys/ioctl.h>
#include <linux/fb.h>
#include <unistd.h>
#include <stdio.h>
int main(void){
    int fd=open("/dev/fb0",O_RDWR);
    if(fd<0){return 1;}
    struct fb_var_screeninfo v;
    if(ioctl(fd,FBIOGET_VSCREENINFO,&v)<0){return 2;}
    v.yoffset=0; v.xoffset=0; v.activate=FB_ACTIVATE_NOW;
    int a=ioctl(fd,FBIOPUT_VSCREENINFO,&v);
    int b=ioctl(fd,FBIOPAN_DISPLAY,&v);
    printf("put=%d pan=%d xres=%u yres=%u bpp=%u\n",a,b,v.xres,v.yres,v.bits_per_pixel);
    return 0;
}
