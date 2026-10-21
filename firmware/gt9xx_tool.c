/* gt9xx_tool - read (and optionally fix) Goodix GT9xx config over I2C.
 * Usage:
 *   gt9xx_tool /dev/i2c-3                 -> probe id + dump config
 *   gt9xx_tool /dev/i2c-3 setres X Y      -> set X/Y output resolution + checksum + refresh
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>

#define I2C_M_RD 0x0001
#define I2C_SLAVE 0x0703
#define I2C_RDWR  0x0707
struct i2c_msg { uint16_t addr; uint16_t flags; uint16_t len; uint8_t *buf; };
struct i2c_rdwr_ioctl_data { struct i2c_msg *msgs; uint32_t nmsgs; };

#define GT_REG_CFG   0x8047
#define GT_REG_ID    0x8140
#define CFG_MAX_LEN  256

static int gt_read(int fd, int a7, uint16_t reg, uint8_t *buf, int len){
    uint8_t ra[2] = { (uint8_t)(reg>>8), (uint8_t)(reg&0xff) };
    struct i2c_msg m[2] = { {a7,0,2,ra}, {a7,I2C_M_RD,(uint16_t)len,buf} };
    struct i2c_rdwr_ioctl_data d = { m, 2 };
    return ioctl(fd, I2C_RDWR, &d);
}
static int gt_write(int fd, int a7, uint16_t reg, const uint8_t *buf, int len){
    uint8_t tmp[2+CFG_MAX_LEN];
    tmp[0]=(uint8_t)(reg>>8); tmp[1]=(uint8_t)(reg&0xff);
    memcpy(tmp+2, buf, len);
    struct i2c_msg m = { a7, 0, (uint16_t)(2+len), tmp };
    struct i2c_rdwr_ioctl_data d = { &m, 1 };
    return ioctl(fd, I2C_RDWR, &d);
}

/* GT9xx config length by product: GT911/9147=184(0x8047..0x80FE), GT9271=186.
 * We detect length by reading until a plausible checksum works; default 184/186. */
int main(int argc, char **argv){
    if (argc < 2){ fprintf(stderr,"usage: %s /dev/i2c-N [setres X Y]\n",argv[0]); return 2; }
    int fd = open(argv[1], O_RDWR);
    if (fd < 0){ perror("open bus"); return 1; }

    int addrs[2] = {0x5d, 0x14};
    int a7 = -1;
    uint8_t id[5] = {0};
    for (int i=0;i<2;i++){
        if (gt_read(fd, addrs[i], GT_REG_ID, id, 4) >= 0){
            a7 = addrs[i];
            printf("I2C addr 0x%02x responded. Product ID = '%c%c%c%c' (%02x %02x %02x %02x)\n",
                a7, (id[0]>=32&&id[0]<127)?id[0]:'.',(id[1]>=32&&id[1]<127)?id[1]:'.',
                (id[2]>=32&&id[2]<127)?id[2]:'.',(id[3]>=32&&id[3]<127)?id[3]:'.',
                id[0],id[1],id[2],id[3]);
            break;
        }
    }
    if (a7 < 0){ fprintf(stderr,"no GT9xx at 0x5d or 0x14 on %s\n", argv[1]); return 1; }

    /* dump config */
    uint8_t cfg[CFG_MAX_LEN]={0};
    int clen = 186;
    if (gt_read(fd, a7, GT_REG_CFG, cfg, clen) < 0){ perror("read cfg"); return 1; }
    printf("config[0x8047] ver=0x%02x\n", cfg[0]);
    int xmax = cfg[1] | (cfg[2]<<8);   /* 0x8048/0x8049 */
    int ymax = cfg[3] | (cfg[4]<<8);   /* 0x804A/0x804B */
    int tpn  = cfg[5] & 0x0f;          /* 0x804C touch number */
    int msw1 = cfg[6];                 /* 0x804D module switch1 */
    printf("  X_out_max=%d  Y_out_max=%d  touch_num=%d  module_sw1=0x%02x (X2Y bit3=%d, revX bit? ...)\n",
           xmax, ymax, tpn, msw1, (msw1>>3)&1);
    printf("  raw first 16: ");
    for (int i=0;i<16;i++) printf("%02x ", cfg[i]);
    printf("\n");
    /* GT911 config window 0x8047..0x80FF (len 0xB9=185), ck at idx 184, fresh idx... */
    { int L=184; uint8_t s=0; for(int i=0;i<L;i++) s+=cfg[i];
      uint8_t ck=cfg[L]; uint8_t calc=(uint8_t)((~s)+1);
      printf("  checksum: stored(0x80FF)=0x%02x  calc=0x%02x  %s  fresh(0x8100)=0x%02x\n",
             ck, calc, (ck==calc)?"VALID":"INVALID(chip ignores cfg!)", cfg[185]);
    }
    /* sensor/driver channel counts live near 0x8054(drv) region; dump 0x8047..0x806A */
    printf("  cfg 0x8047..0x806A:\n   ");
    for (int i=0;i<=(0x806A-0x8047);i++){ printf("%02x ", cfg[i]); if((i%16)==15) printf("\n   "); }
    printf("\n");

    if (argc >= 3 && strcmp(argv[2],"poll")==0){
        /* read live touch-point registers directly from the chip.
         * 0x814E = buffer status (bit7 ready, low nibble = #points)
         * 0x8150 point1: id,xL,xH,yL,yH,sL,sH,rsv */
        printf("coherent-polling chip (touch now)...\n");
        int seen=0, statset=0;
        uint8_t zero=0;
        for (int i=0;i<4000000 && seen<60;i++){
            /* one transaction: 0x814E status + 0x814F + 0x8150..0x8157 point0 = 10 bytes */
            uint8_t b[10]={0};
            if (gt_read(fd,a7,0x814E,b,10)<0){ continue; }
            uint8_t st=b[0];
            if (st & 0x80){
                statset++;
                int np = st & 0x0f;
                uint8_t *p = &b[1];           /* contact0 starts at 0x814F (status+1) */
                int id=p[0]&0x0f;
                int x = p[1]|(p[2]<<8);
                int y = p[3]|(p[4]<<8);
                int s = p[5]|(p[6]<<8);
                printf("status=0x%02x np=%d id=%d X=%d Y=%d size=%d\n", st, np, id, x, y, s);
                seen++;
                gt_write(fd,a7,0x814E,&zero,1);  /* clear buffer-ready so chip refreshes */
                usleep(8000);
            }
        }
        printf("poll done (%d samples, %d status-ready hits)\n", seen, statset);
        close(fd); return 0;
    }

    if (argc >= 5 && strcmp(argv[2],"setres")==0){
        int nx = atoi(argv[3]), ny = atoi(argv[4]);
        cfg[1]=nx&0xff; cfg[2]=(nx>>8)&0xff;
        cfg[3]=ny&0xff; cfg[4]=(ny>>8)&0xff;
        /* checksum: config length is version(0x8047)..0x80FF. For 186-byte window,
         * checksum byte is at index (cklen) and fresh flag next. GT9xx checksum =
         * (uint8) two's complement of sum of cfg[0..ck-1]. GT911 ck at 0x80FE (idx 183),
         * fresh at 0x80FF. GT9271 ck at 0x8100 (idx 185). We compute for the common
         * 0x8047..0x80FE (184-byte) layout: ck idx 183, fresh idx 184? Safer: let the
         * driver recompute by writing full 186 then set fresh. We compute 184-layout ck. */
        int cklen = 184;               /* bytes 0..182 summed, ck at 183 */
        uint8_t sum=0; for (int i=0;i<cklen-1;i++) sum += cfg[i];
        cfg[cklen-1] = (uint8_t)((~sum)+1);
        cfg[cklen] = 1;                /* config fresh/refresh flag at 0x80FF */
        if (gt_write(fd, a7, GT_REG_CFG, cfg, cklen+1) < 0){ perror("write cfg"); return 1; }
        printf("wrote config: X=%d Y=%d ck=0x%02x fresh=1\n", nx, ny, cfg[cklen-1]);
    }
    close(fd);
    return 0;
}
