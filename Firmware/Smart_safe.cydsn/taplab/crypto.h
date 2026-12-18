#include "CyFlash.h"
typedef struct {uint32_t id; uint8_t rights; uint8_t key[32];} user_t;
#include "keys.h"
#define AES_256
#include "aes_gcm.inc"
#undef NB
#undef BL
#undef NR
#undef NK
#undef KL
static union { aes_gcm_ctx aes; unsigned int schedule[64]; uint8_t ladder[6][32]; } tl_work;
#define cipher tl_work.aes
static void wipe(void *p,size_t n){
    volatile uint8_t *q=(volatile uint8_t*)p;
    while(n--)*q++=0;
}
static uint32_t epoch,serial;
static uint64_t last[sizeof users/sizeof users[0]];
/* Own one whole aligned row in program flash. Never assume the last row is free.
   Program a new identity when reflashing. A broken row disables protected modes. */
#ifndef TL_HOST
static const uint32_t boot_row[CY_FLASH_SIZEOF_ROW/4]
 __attribute__((aligned(CY_FLASH_SIZEOF_ROW),used,section(".rodata.tlboot"))) =
 {0x544c3301u,0,0xffffffffu,0xD01EA550u};
static int reserve_boot(void){
    const volatile uint32_t *r=boot_row;
    uintptr_t base=(uintptr_t)r;
    uint32_t data[CY_FLASH_SIZEOF_ROW/4]={0};
    uint32_t row=(uint32_t)(base/CY_FLASH_SIZEOF_ROW);
    if((base%CY_FLASH_SIZEOF_ROW)||row==0||row>=CY_FLASH_NUMBER_ROWS)return 0;
    if(r[0]!=0x544c3301u||r[3]!=0xD01EA550u||r[1]!=~r[2]||r[1]==UINT32_MAX)return 0;
    data[0]=r[0];data[1]=r[1]+1;data[2]=~data[1];data[3]=r[3];
    if(CySysFlashWriteRow(row,(uint8_t*)data)!=0)return 0;
    for(unsigned i=0;i<CY_FLASH_SIZEOF_ROW/4;i++)if(r[i]!=data[i])return 0;
    epoch=data[1];return 1;
}
#else
uint32_t sim_boot(void);
static int reserve_boot(void){epoch=sim_boot();return epoch!=0;}
#endif
static int fresh(uint8_t *challenge)
{
    if(!epoch||serial==UINT32_MAX)return 0;
    ++serial;
    memset(challenge,0,16);
    memcpy(challenge,&epoch,4);memcpy(challenge+4,&serial,4);
    aes_init(&cipher,board_secret);
    aes_encrypt_block((aes_state*)challenge,cipher.round_keys);
    wipe(&cipher,sizeof cipher);
    return 1;
}
static int aes_test(void)
{
    /* AES-256-GCM: zero key, 96-bit zero IV, one zero block. */
    static const uint8_t expected[32]={0xce,0xa7,0x40,0x3d,0x4d,0x60,0x6b,0x6e,
        0x07,0x4e,0xc5,0xd3,0xba,0xf3,0x9d,0x18,0xd0,0xd1,0xc8,0xa7,0x99,0x99,
        0x6b,0xf0,0x26,0x5b,0x98,0xb5,0xd4,0x8a,0xb9,0x19};
    uint8_t zero[32]={0}, buf[32]={0};
    aes_gcm_init(&cipher,zero,zero,12);
    aes_gcm_encrypt(&cipher,buf,16,zero,0,buf+16,16);
    if(memcmp(buf,expected,32))return 0;
    buf[31]^=1;
    return !aes_gcm_decrypt(&cipher,buf,16,zero,0,buf+16,16);
}
