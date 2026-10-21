/* tjpgdcnf.h - TJpgDec configuration for BIMO mirror decode (ARM A7) */
#ifndef _TJPGDCNF_H_
#define _TJPGDCNF_H_
#define JD_SZBUF        4096    /* input stream buffer */
#define JD_FORMAT       0       /* RGB888 */
#define JD_USE_SCALE    1       /* 1/1,1/2,1/4,1/8 output scaling */
#define JD_TBLCLIP      1
#define JD_FASTDECODE   2       /* 32-bit + table huffman */
#endif
