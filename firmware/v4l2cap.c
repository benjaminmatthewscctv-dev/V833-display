/* v4l2cap - capture N frames (mplane MMAP, NV12) from a sunxi-vin node and
 * save the last one raw. Reports negotiated geometry.
 * Usage: v4l2cap /dev/video0 [W H] [out.nv12] [nframes] */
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
static int xioctl(int fd,int req,void*arg){ int r; do{ r=ioctl(fd,req,arg);}while(r==-1&&errno==EINTR); return r; }

int main(int argc,char**argv){
    const char*dev = argc>1?argv[1]:"/dev/video0";
    int W = argc>3?atoi(argv[2]):1280;
    int H = argc>3?atoi(argv[3]):720;
    const char*out = argc>4?argv[4]:"/tmp/cam.nv12";
    int nframes = argc>5?atoi(argv[5]):30;

    int fd=open(dev,O_RDWR);
    if(fd<0){ perror("open"); return 1; }

    /* enumerate + select input (sensor) so sunxi-vin binds a mode */
    struct v4l2_input in;
    for(in.index=0; xioctl(fd,VIDIOC_ENUMINPUT,&in)==0 && in.index<4; in.index++)
        printf("input[%d] name='%s' type=%u status=0x%x\n", in.index, in.name, in.type, in.status);
    int inp=0;
    if(xioctl(fd,VIDIOC_S_INPUT,&inp)<0) printf("S_INPUT(0): %s\n", strerror(errno));
    else printf("S_INPUT(0) ok\n");

    struct v4l2_format f; memset(&f,0,sizeof f);
    f.type=V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    if(xioctl(fd,VIDIOC_G_FMT,&f)==0){
        printf("G_FMT current: %dx%d fmt=%c%c%c%c planes=%d field=%d\n",
            f.fmt.pix_mp.width,f.fmt.pix_mp.height,
            f.fmt.pix_mp.pixelformat&0xff,(f.fmt.pix_mp.pixelformat>>8)&0xff,
            (f.fmt.pix_mp.pixelformat>>16)&0xff,(f.fmt.pix_mp.pixelformat>>24)&0xff,
            f.fmt.pix_mp.num_planes,f.fmt.pix_mp.field);
    }
    /* request NV12 at W,H; if that EINVALs, retry with the sensor's current size */
    f.type=V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    f.fmt.pix_mp.width=W; f.fmt.pix_mp.height=H;
    f.fmt.pix_mp.pixelformat=V4L2_PIX_FMT_NV12;
    f.fmt.pix_mp.field=V4L2_FIELD_NONE;
    f.fmt.pix_mp.num_planes=1;
    if(xioctl(fd,VIDIOC_S_FMT,&f)<0){
        printf("S_FMT %dx%d NV12 failed (%s); retrying NV12 at current size\n",W,H,strerror(errno));
        memset(&f,0,sizeof f); f.type=V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        xioctl(fd,VIDIOC_G_FMT,&f);
        f.fmt.pix_mp.pixelformat=V4L2_PIX_FMT_NV12; f.fmt.pix_mp.field=V4L2_FIELD_NONE;
        if(xioctl(fd,VIDIOC_S_FMT,&f)<0){ perror("S_FMT NV12@current"); return 1; }
    }
    int gw=f.fmt.pix_mp.width, gh=f.fmt.pix_mp.height, np=f.fmt.pix_mp.num_planes;
    printf("negotiated %dx%d fmt=%c%c%c%c planes=%d field=%d\n", gw,gh,
        f.fmt.pix_mp.pixelformat&0xff,(f.fmt.pix_mp.pixelformat>>8)&0xff,
        (f.fmt.pix_mp.pixelformat>>16)&0xff,(f.fmt.pix_mp.pixelformat>>24)&0xff,np,f.fmt.pix_mp.field);
    for(int i=0;i<np;i++) printf("  plane[%d] sizeimage=%u bpl=%u\n", i,
        f.fmt.pix_mp.plane_fmt[i].sizeimage, f.fmt.pix_mp.plane_fmt[i].bytesperline);

    struct v4l2_requestbuffers rb; memset(&rb,0,sizeof rb);
    rb.count=NBUF; rb.type=f.type; rb.memory=V4L2_MEMORY_MMAP;
    if(xioctl(fd,VIDIOC_REQBUFS,&rb)<0){ perror("REQBUFS"); return 1; }
    printf("reqbufs got %d buffers\n", rb.count);

    void *map[NBUF][VIDEO_MAX_PLANES]; uint32_t maplen[NBUF][VIDEO_MAX_PLANES];
    for(unsigned b=0;b<rb.count;b++){
        struct v4l2_buffer buf; struct v4l2_plane planes[VIDEO_MAX_PLANES];
        memset(&buf,0,sizeof buf); memset(planes,0,sizeof planes);
        buf.type=f.type; buf.memory=V4L2_MEMORY_MMAP; buf.index=b;
        buf.length=np; buf.m.planes=planes;
        if(xioctl(fd,VIDIOC_QUERYBUF,&buf)<0){ perror("QUERYBUF"); return 1; }
        for(int p=0;p<np;p++){
            maplen[b][p]=planes[p].length;
            map[b][p]=mmap(0,planes[p].length,PROT_READ|PROT_WRITE,MAP_SHARED,fd,planes[p].m.mem_offset);
            if(map[b][p]==MAP_FAILED){ perror("mmap"); return 1; }
        }
        if(xioctl(fd,VIDIOC_QBUF,&buf)<0){ perror("QBUF"); return 1; }
    }

    int type=f.type;
    if(xioctl(fd,VIDIOC_STREAMON,&type)<0){ perror("STREAMON"); return 1; }

    int lastidx=-1; uint32_t lastbytes=0;
    for(int i=0;i<nframes;i++){
        struct v4l2_buffer buf; struct v4l2_plane planes[VIDEO_MAX_PLANES];
        memset(&buf,0,sizeof buf); memset(planes,0,sizeof planes);
        buf.type=f.type; buf.memory=V4L2_MEMORY_MMAP; buf.length=np; buf.m.planes=planes;
        if(xioctl(fd,VIDIOC_DQBUF,&buf)<0){ perror("DQBUF"); break; }
        lastidx=buf.index; lastbytes=planes[0].bytesused;
        if(i==nframes-1){
            FILE*fo=fopen(out,"wb");
            if(fo){ fwrite(map[buf.index][0],1,planes[0].bytesused,fo); fclose(fo);
                printf("saved frame %d: %u bytes -> %s\n", i, planes[0].bytesused, out); }
        }
        if(xioctl(fd,VIDIOC_QBUF,&buf)<0){ perror("QBUF"); break; }
    }
    (void)lastidx;(void)lastbytes;(void)maplen;
    xioctl(fd,VIDIOC_STREAMOFF,&type);
    close(fd);
    return 0;
}
