/* v4l2probe - enumerate caps / formats / sizes for a sunxi-vin capture node.
 * Usage: v4l2probe /dev/video0 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <linux/videodev2.h>

static const char* fourcc(uint32_t f){
    static char s[5]; s[0]=f&0xff; s[1]=(f>>8)&0xff; s[2]=(f>>16)&0xff; s[3]=(f>>24)&0xff; s[4]=0; return s;
}

static void enum_for(int fd, enum v4l2_buf_type type, const char *tag){
    printf("== ENUM_FMT (%s) ==\n", tag);
    struct v4l2_fmtdesc fmt; memset(&fmt,0,sizeof fmt); fmt.type=type;
    for(fmt.index=0; ioctl(fd,VIDIOC_ENUM_FMT,&fmt)==0; fmt.index++){
        printf("  [%d] %s  '%s'\n", fmt.index, fmt.description, fourcc(fmt.pixelformat));
        struct v4l2_frmsizeenum fs; memset(&fs,0,sizeof fs); fs.pixel_format=fmt.pixelformat;
        for(fs.index=0; ioctl(fd,VIDIOC_ENUM_FRAMESIZES,&fs)==0 && fs.index<12; fs.index++){
            if(fs.type==V4L2_FRMSIZE_TYPE_DISCRETE)
                printf("        %ux%u\n", fs.discrete.width, fs.discrete.height);
            else { printf("        stepwise %ux%u .. %ux%u\n",
                   fs.stepwise.min_width,fs.stepwise.min_height,
                   fs.stepwise.max_width,fs.stepwise.max_height); break; }
        }
    }
}

int main(int argc,char**argv){
    const char*dev = argc>1?argv[1]:"/dev/video0";
    int fd=open(dev,O_RDWR);
    if(fd<0){ perror("open"); return 1; }
    struct v4l2_capability cap; memset(&cap,0,sizeof cap);
    if(ioctl(fd,VIDIOC_QUERYCAP,&cap)==0){
        printf("driver=%s card=%s bus=%s caps=0x%08x dcaps=0x%08x\n",
               cap.driver,cap.card,cap.bus_info,cap.capabilities,cap.device_caps);
        unsigned c = cap.capabilities;
        printf("  CAPTURE=%d CAPTURE_MPLANE=%d STREAMING=%d\n",
               !!(c&V4L2_CAP_VIDEO_CAPTURE),!!(c&V4L2_CAP_VIDEO_CAPTURE_MPLANE),!!(c&V4L2_CAP_STREAMING));
    } else perror("QUERYCAP");
    enum_for(fd,V4L2_BUF_TYPE_VIDEO_CAPTURE,"single-plane");
    enum_for(fd,V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,"multi-plane");
    close(fd);
    return 0;
}
