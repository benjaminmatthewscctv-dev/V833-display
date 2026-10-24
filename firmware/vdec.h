/* vdec.h - hardware JPEG decoding through the video engine, via the bimo-vdec helper process
 * (/mnt/sd/bimo/vdec/bimo-vdec, built in build/vdec). The helper decodes a frame into an ION buffer; this side
 * imports the buffer's IOMMU address and lets G2D convert NV12 -> ARGB8888 straight into the mirror's output buffer,
 * so the single CPU core does neither the JPEG nor the colour conversion. Falls back to the software path when the
 * helper is missing or fails. */
#ifndef BIMO_VDEC_H
#define BIMO_VDEC_H
#include <stdint.h>
#include <stddef.h>
void vdec_start(void);                          /* spawn + connect the helper in the background (no-op when absent) */
int  vdec_ready(void);                          /* 1 while the helper answers */
/* decode jpg into dst (ARGB8888, dw x dh, IOMMU address dst_iommu): the picture is scaled to fit (fill=0) or fill
 * (fill=1) the destination; *x0,*y0,*iw,*ih describe the drawn rectangle. 0 ok, -1 = use the software path */
int  vdec_decode_to(const uint8_t *jpg, size_t n, uint32_t *dst, unsigned long long dst_iommu, int dw, int dh, int fill,
                    int *x0, int *y0, int *iw, int *ih, int *src_w, int *src_h);
/* one H.264 access unit (flags bit0 = config SPS/PPS, bit1 = key frame) through the helper; 0 = a picture was drawn into dst */
int  vdec_decode_h264_to(int flags, const uint8_t *au, size_t n, uint32_t *dst, unsigned long long dst_iommu, int dw, int dh, int fill,
                         int *x0, int *y0, int *iw, int *ih, int *src_w, int *src_h);
void vdec_set_h264_size(int w, int h);          /* the H.264 source's real size (its hello): crops the decoder's padding */
void vdec_status(char *out, int n);
void vdec_retry(void);
void vdec_dump_request(void);
int  vdec_g2d_selftest(const char *path, int sw, int sh, int dw, int dh, int pat, int realloc_src);                   /* diagnostics: next frame's source NV12 -> /tmp/src.nv12, blit result -> /tmp/dst.argb */                          /* clear the failure backoff (after a settings change) */             /* one line for diagnostics */
/* main.c: an ION buffer with its IOMMU address (what the display engine and G2D use) */
int  disp_ion_alloc(unsigned long len, uint32_t **cpu, unsigned long long *iommu, int *fd_out);
typedef struct { uint32_t *cpu; unsigned long len; unsigned long long iommu; int fd, handle; } disp_ion_buf_t;
int  disp_ion_buf_alloc(disp_ion_buf_t *b, unsigned long len);
void disp_ion_buf_free(disp_ion_buf_t *b);
int  disp_ion_import(int fd, unsigned long long *iommu);   /* IOMMU address for a buffer fd from another process */
void disp_ion_flush(void *cpu, unsigned long len);
int  disp_g2d_fd(void);
void disp_g2d_lock(void);                       /* every G2D ioctl runs under this (main.c rotates on it too) */
void disp_g2d_unlock(void);
void disp_ion_unimport(unsigned long long iommu, int fd);
#endif
