#include "sensors.h"
/* Bench thresholds, calibrated separately from solenoid pulse time.
 * Includes both APDUs, WTX and local SPI work. No distance measurement. */
#define TL_MAX_MS 70u
#define TL_MEAN_MS 40u
#if TL_MAX_MS > 250 || TL_MEAN_MS > TL_MAX_MS || TL_MEAN_MS == 0
#error "Invalid round budget"
#endif
#ifndef TL_HOST
/* Cortex-M0, dedicated SysTick using core clock without interrupts.
 * Refuse to take over a running timer. COUNTFLAG rejects late wraparound. */
#if defined(CYDEV_BCLK__SYSCLK__HZ)
#define TL_TICKS_MS (CYDEV_BCLK__SYSCLK__HZ/1000u)
#else
#define TL_TICKS_MS 48000u /* Smart_safe.cydwr, divider 1 */
#endif
#define TL_ST ((volatile uint32_t *)0xe000e010u)
static int tick_begin(void)
{
    if(TL_ST[0]&3u)return 0;
    TL_ST[1]=0xffffffu;TL_ST[2]=0;TL_ST[0]=5;
    for(unsigned i=0;i<64;i++)if(TL_ST[2])return 1;
    TL_ST[0]=0;return 0;
}
static unsigned tick_end(void)
{
    uint32_t value=TL_ST[2],flags=TL_ST[0];
    TL_ST[0]=0;
    if((flags&0x10007u)!=5u||!value||value>=0xffffffu)return 0;
    return (0xffffffu-value+TL_TICKS_MS-1u)/TL_TICKS_MS;
}
#else
int tick_begin(void);
unsigned tick_end(void);
#endif
static uint16_t late_ms;
static int round_io(uint8_t n,const uint8_t *nonce,uint8_t *proof,unsigned *ms)
{
    uint8_t apdu[13]={0x80,0xd6,n,0,8};
    memcpy(apdu+5,nonce,8);
    if(!tick_begin())return refuse("R7 TICK BUSY");
    int ok=ask_phone(apdu,13,NULL,0);
    if(ok){
        apdu[1]=0xd7;memcpy(apdu+5,nonce+8,8);
        ok=ask_phone(apdu,13,proof,16);
    }
    *ms=tick_end();
    if(!ok)return 0;
    if(!*ms)return refuse("R7 CLOCK");
    if(*ms>TL_MAX_MS){late_ms=(uint16_t)*ms;return refuse("R7 SLOW");}
    return 1;
}
static int run_rounds(const uint8_t *key,const uint8_t *challenge)
{
    /* Mode 08 only. Use scratch space beyond response and request.
       Keep packet[58..73] for the final authenticated response. */
    uint8_t *kr=message+32,*seed=message+64,*data=message+96;
    uint8_t *nonce=message+176,*expected=message+208,*got=message+240;
    uint8_t *prev=packet+58;
    memcpy(data,"TL7K",4);memcpy(data+4,challenge,16);memcpy(data+20,packet,42);
    mac32(kr,key,data,62);
    data[3]='C';memcpy(data+20,packet+26,16);memcpy(data+36,sample,sizeof sample);
    mac32(seed,tl_seed,data,36+sizeof sample);
    unsigned index=0,peak=0,sum=0;
    while(index<32&&seed[index]==255)index++;
    if(index==32)return refuse("R7 SEED");
    uint8_t count=(uint8_t)(3+seed[index]%5);
    memset(prev,0,16);
    for(uint8_t j=1;j<=count;j++){
        unsigned ms=0;
        data[3]='N';memcpy(data+4,seed,32);data[36]=j;memcpy(data+37,prev,16);
        mac32(nonce,tl_seed,data,53);
        data[3]='R';data[4]=j;memcpy(data+5,prev,16);memcpy(data+21,nonce,16);
        mac32(expected,kr,data,37);
        if(!round_io(j,nonce,got,&ms))return 0;
        if(!equal_bytes(got,expected,16))return refuse("R7 PROOF");
        memcpy(prev,got,16);
        sum+=ms;if(ms>peak)peak=ms;
    }
    if(sum>TL_MEAN_MS*count){late_ms=(uint16_t)((sum+count-1)/count);return refuse("R7 AVG SLOW");}
    message[3]=count;message[4]=(uint8_t)peak;
    message[5]=(uint8_t)(sum>>8);message[6]=(uint8_t)sum;
    message[7]=command==3?sample[0]:0;
    for(unsigned i=0;i<3;i++){
        uint16_t t=(uint16_t)(command==3?temperatures[i]:INT16_MIN);
        message[8+2*i]=(uint8_t)(t>>8);message[9+2*i]=(uint8_t)t;
    }
    wipe(message+32,sizeof message-32);
    return 1;
}
