/* D7. The pairing path and AES never run concurrently. */
#include "vendor/c25519.inc"
#include "vendor/f25519.inc"
#include "vendor/sha256.inc"
#undef CH
#undef MAJ
#undef SIG0
#undef SIG1
#undef EP0
#undef EP1
#undef ROTLEFT
#undef ROTRIGHT
#ifdef TL_TEST_BUILD
#include <test_seed.h>
#else
#include "seed.h"
#endif

/* HMAC-SHA256, fixed 32-byte key, no heap. */
static void mac32(uint8_t *result,const uint8_t *key,const uint8_t *data,size_t n)
{
    SHA256_CTX ctx;
    uint8_t block[64];
    memset(block,0x36,64);
    for(unsigned i=0;i<32;i++)block[i]^=key[i];
    sha256_init(&ctx);
    sha256_update(&ctx,block,64);sha256_update(&ctx,data,n);
    sha256_final(&ctx,result);
    for(unsigned i=0;i<64;i++)block[i]^=0x36^0x5c;
    sha256_init(&ctx);sha256_update(&ctx,block,64);sha256_update(&ctx,result,32);
    sha256_final(&ctx,result);
    wipe(block,sizeof block);wipe(&ctx,sizeof ctx);wipe(&tl_work,sizeof tl_work);
}
static void digest32(uint8_t *result,const uint8_t *data,size_t n)
{
    SHA256_CTX ctx;sha256_init(&ctx);sha256_update(&ctx,data,n);
    sha256_final(&ctx,result);wipe(&ctx,sizeof ctx);wipe(&tl_work,sizeof tl_work);
}
static int equal_bytes(const uint8_t *a,const uint8_t *b,unsigned n)
{
    uint8_t diff=0;
    for(unsigned i=0;i<n;i++)diff|=a[i]^b[i];
    return diff==0;
}
static void expand32(uint8_t *dst,const uint8_t *prk,uint8_t purpose)
{
    uint8_t info[5]={'T','L','7',purpose,1};
    mac32(dst,prk,info,sizeof info);
}
static uint8_t device_hello[50], scalar[32];
static uint32_t pair_count;
/* New local 256-bit seed per firmware installation. No fixed recovery seed. */
static int begin_ecdh(uint8_t rights)
{
    if(!epoch||pair_count==UINT32_MAX||equal_bytes(tl_seed,f25519_zero,32))return 0;
    ++pair_count;
    uint8_t input[12]={'T','L','7','X'};
    memcpy(input+4,&epoch,4);memcpy(input+8,&pair_count,4);
    mac32(scalar,tl_seed,input,12);c25519_prepare(scalar);
    input[3]='N';mac32(device_hello,tl_seed,input,12);
    memcpy(device_hello+32,device_hello,16);
    device_hello[48]=used_count?rights:15u;device_hello[49]=lock_channel;
    c25519_smult(device_hello,c25519_base_x,scalar);
    return 1;
}
