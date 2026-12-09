/* host CLI: cfg_crc_cli FILE -> prints CRC32 + CRCVALID + keys. cfg_crc_cli --emit FILE -> write canonical ini. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include "pm_cfg_crc.h"

static uint8_t *readfile(const char *p, long *n){ FILE*f=fopen(p,"rb"); if(!f)return 0; fseek(f,0,SEEK_END); long s=ftell(f); fseek(f,0,SEEK_SET); uint8_t*b=malloc(s+1); fread(b,1,s,f); b[s]=0; fclose(f); *n=s; return b; }

int main(int argc, char **argv){
    if(argc>=3 && strcmp(argv[1],"--emit")==0){
        const char *body =
            "background=080828\nframe=3141C5\nfilelist=222662\ncursor=4C5EF0\ntext=FFFFFF\n"
            "style=0\nwallpaper=0\nactopen=14\nactback=13\nlang=8\nscreensaver=60\n"
            "theme=0\nopt_overclock=1\nopt_edc=1\nopt_bootsector=1\nsave_target=1\nautostart=0\nppskin=0\n";
        uint32_t crc = pmCrc32((const uint8_t*)body, (uint32_t)strlen(body));
        FILE *f=fopen(argv[2],"wb");
        fprintf(f,"%srev=7\ncrc32=0x%08X\n", body, crc);
        fclose(f); return 0;
    }
    if(argc<2){ fprintf(stderr,"usage\n"); return 2; }
    long n=0; uint8_t *b=readfile(argv[1],&n); if(!b){ fprintf(stderr,"no file\n"); return 2; }
    printf("CRC32=0x%08X\n", pmCrc32(b,(uint32_t)n));
    printf("CRCVALID=%d\n", pmValidateCfgCrc(b,(uint32_t)n)?1:0);
        { const char*q=strstr((const char*)b,"rev="); printf("rev=%lu\n", q?strtoul(q+4,0,10):0ul); }
    { const char*q=strstr((const char*)b,"theme="); printf("theme=%lu\n", q?strtoul(q+6,0,10):999ul); }
    { const char*q=strstr((const char*)b,"save_target="); printf("save_target=%lu\n", q?strtoul(q+12,0,10):999ul); }
    printf("crc32_key=0x%08lX\n", (unsigned long)0);
    free(b); return 0;
}
