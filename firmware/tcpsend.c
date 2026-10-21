/* tcpsend host port file count - blast a file N times over TCP, print throughput */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
static double now(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return t.tv_sec + t.tv_nsec/1e9; }
int main(int argc,char**argv){
    if(argc<5){fprintf(stderr,"usage: tcpsend host port file count\n");return 2;}
    FILE*f=fopen(argv[3],"rb"); if(!f){perror("file");return 1;}
    fseek(f,0,SEEK_END); long n=ftell(f); fseek(f,0,SEEK_SET); char*buf=malloc(n); fread(buf,1,n,f); fclose(f);
    int s=socket(AF_INET,SOCK_STREAM,0); int one=1; setsockopt(s,IPPROTO_TCP,TCP_NODELAY,&one,sizeof one);
    struct sockaddr_in a={0}; a.sin_family=AF_INET; a.sin_port=htons(atoi(argv[2])); inet_aton(argv[1],&a.sin_addr);
    if(connect(s,(struct sockaddr*)&a,sizeof a)<0){perror("connect");return 1;}
    int cnt=atoi(argv[4]); double t0=now(); long sent=0;
    for(int i=0;i<cnt;i++){ long off=0; while(off<n){ ssize_t w=send(s,buf+off,n-off,0); if(w<=0){perror("send");goto out;} off+=w; } sent+=n; }
out:;
    double dt=now()-t0; printf("%d frames, %.1f MB in %.2f s -> %.2f MB/s, %.1f fps\n",cnt,sent/1e6,dt,sent/1e6/dt,cnt/dt);
    close(s); return 0;
}
