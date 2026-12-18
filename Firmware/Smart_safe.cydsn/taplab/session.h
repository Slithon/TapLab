/* One selected target; APDUs are never resent. */
static uint8_t packet[297+16],message[256+16];
static size_t message_len;
static uint8_t run_mode, command, denied, report;
static const char *problem;
static int refuse(const char *s){problem=s;return 0;}

static int chunks(uint8_t ins,uint8_t *buf,size_t len)
{
    size_t at=0;
    while(at<len){
        size_t n=len-at>8?8:len-at;
        uint8_t c[13]={0x80,ins,(uint8_t)(at>>8),(uint8_t)at,(uint8_t)n};
        if(ins==0xca||ins==0xcb||ins==0xcc){
            if(!ask_phone(c,5,buf+at,n))return 0;
        }else{
            memcpy(c+5,buf+at,n);
            if(!ask_phone(c,5+n,NULL,0))return 0;
        }
        at+=n;
    }
    return 1;
}
#include "pairing.h"
#include "rounds.h"
/* An authenticated command may pulse one channel. There is no position
   feedback from the coil. The reed is a separate input. */
static void apply_command(uint8_t cmd)
{
    if(cmd==1){
        if(!pulse_ticks||pulse_ticks>TIMER_MAX){denied=3;return;}
        const uint16_t duration=(uint16_t)(pulse_ticks*100u);
        if(rest_ms){denied=2;return;}
        outputs_off();
        report=(uint8_t)((REED_SW_Read()&1u)<<5);
        if(lock_channel==TL_RELAY)RELAY_Write(1u);
        else if(lock_channel==TL_FET)FET_Write(1u);
        else {denied=3;return;}
        /* No radio, LCD, logging, or flash calls while energized. */
        CyDelay(duration/2u);
        report|=(uint8_t)((REED_SW_Read()&1u)<<4);
        CyDelay(duration-duration/2u);
        outputs_off();
        /* Keep at least D6's original off/on ratio, even if the
           setting is reduced during cooldown. Maximum is 50,000 ms. */
        rest_ms=(uint16_t)(duration>400u?duration*25u:TL_REST_MS);
        CyDelay(40u);
    }else if(cmd==2)outputs_off();
}
static uint8_t lock_report(void)
{
    /* Bits 5,4,0: before, mid-pulse, current. 3: D5, 2: FET, 1: pulsed. */
    return (uint8_t)(report | 8u | (lock_channel==TL_FET?4u:0u) |
                     (command==1&&!denied?2u:0u) | (REED_SW_Read()&1u));
}
static int secure_exchange(size_t len)
{
    uint8_t challenge[16],aad[41],iv[12];
    uint32_t id=0;
    uint64_t counter=0;
    size_t i;
    if(!used_count)return refuse("PAIR FIRST");
    if(!fresh(challenge))return refuse("EPOCH");
    if(len<42||len>297||(run_mode!=3&&len!=42))return refuse("LENGTH");
    bench_stage=6;
    if(!chunks(0xc2,challenge,16)||!chunks(0xca,packet,len))return 0;
    if(packet[0]!=run_mode||(packet[13]&128)||(packet[5]&128))return refuse("HEADER");
    for(i=1;i<=4;i++)id=id*256u+packet[i];
    for(i=5;i<=12;i++)counter=counter*256u+packet[i];
    for(i=0;i<used_count;i++)if(users[i].id==id)break;
    if(i==used_count)return refuse("UNKNOWN ID");
    if(counter<=last[i])return refuse("COUNTER");
    memcpy(iv,packet+13,12);
    memcpy(aad,packet,25);memcpy(aad+25,challenge,16);
    message_len=len-41;
    memcpy(message,packet+25,message_len);
    aes_gcm_init(&cipher,users[i].key,iv,12);
    if(!aes_gcm_decrypt(&cipher,message,message_len,aad,41,packet+len-16,16))
        return refuse("BAD TAG");
    last[i]=counter;
    /* v3 is always a diagnostic echo, never decoded as a command. */
    if(run_mode!=3){
        command=message[0];
        int timer_cmd=command>=TIMER_GET&&command<=TIMER_GET+TIMER_MAX;
        if(!timer_cmd&&(command<1||command>5))return refuse("COMMAND");
        if(!run_rounds(users[i].key,challenge))return 0;
        if(timer_cmd){
            if(command!=TIMER_GET){
                if(i!=0)denied=1;
                else if(!save_timer(command-TIMER_GET))denied=3;
            }else if(!pulse_ticks)denied=3;
        }
        else if(command>=4){
            denied=(i!=0||used_count>=USER_LIMIT);
            if(!denied)invite=command==4?7:4;
        }else{
            denied=!(users[i].rights&(1u<<(command-1)));
            if(!denied)apply_command(command);
        }
        message[1]=denied;
        report=(denied==1||denied==3)?0:(timer_cmd?pulse_ticks:lock_report());
        message[2]=report;
        message_len=14;
    }
    iv[0]|=128;
    memcpy(packet+len,challenge,16);
    aes_gcm_init(&cipher,users[i].key,iv,12);
    aes_gcm_encrypt(&cipher,message,message_len,packet,len+(run_mode==8?32:16),message+message_len,16);
    bench_stage=7;
    return chunks(0xda,message,message_len+16);
}
static int transfer(void)
{
    static const uint8_t aid[]={0,0xa4,4,0,7,0xf0,1,2,3,4,5,6};
    static const uint8_t end[]={0x80,0xe0,0,0};
    uint8_t header[3],ok[]={'O','K'};
    bench_stage=5;
    if(!ask_phone(aid,sizeof aid,header,3))return 0;
    run_mode=header[0];
    size_t len=((size_t)header[1]<<8)|header[2];
    if(setup_right&&run_mode!=9)return refuse("PAIR ONLY");
    if(run_mode==9){
        if(!pair_exchange(len))return 0;
    }else if(run_mode==0){
        /* RAW cannot touch authorization state or either output. */
        if(!len||len>256)return refuse("RAW LENGTH");
        message_len=len;bench_stage=6;
        if(!chunks(0xca,message,len))return 0;
        int hello=(len==5&&!memcmp(message,"HELLO",5));
        bench_stage=7;
        if(!chunks(0xda,hello?ok:message,hello?2:len))return 0;
    }else if(run_mode==3||run_mode==8){
        if(!secure_exchange(len))return 0;
    }else return refuse("UPDATE PHONE");
    bench_stage=8;
    return ask_phone(end,4,NULL,0);
}
