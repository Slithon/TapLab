#include "lib_mkb.h"
#include "store.h"
static void screen(char*,char*);
static uint8_t setup_right,invite,saved;
static uint8_t pad[4][3];
static int key_press(void)
{
    lib_mkb_result_t event=lib_mkb_read(pad);
    if(event.status!=LIB_MKB_STATE_CHANGED||event.key_state!=LIB_MKB_KEY_PRESSED)return -1;
    CyDelay(30u);
    return (int)event.key_code;
}
#include "handshake.h"
static void clear_pair(void)
{
    wipe(scalar,sizeof scalar);wipe(device_hello,sizeof device_hello);
    if(!used_count)lock_channel=0;
    setup_right=0;saved=0;
}
static int start_pair(uint8_t rights)
{
    clear_pair();
    if(!used_count){
        screen("Solenoid output","1 RELAY 2 MOSFET");
        for(unsigned t=0;t<3000;t++){
            CyDelay(10);
            int k=key_press();
            if(k==LIB_MKB_KEY_STAR)return 0;
            if(k==1||k==2){lock_channel=(uint8_t)k;break;}
        }
        if(!lock_channel)return 0;
    }
    screen("D7 X25519","Preparing...");
    if(!begin_ecdh(rights)){screen("D7 SEED ERROR","Check install");CyDelay(2000);return 0;}
    setup_right=rights;return 1;
}
static int pair_ping(uint8_t ins)
{
    uint8_t cmd[4]={0x80,ins,0,0};
    return ask_phone(cmd,4,NULL,0);
}
static uint32_t get_be32(const uint8_t *p)
{
    return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];
}
static int local_confirm(uint32_t sas)
{
    char line[17];
    snprintf(line,sizeof line,"D7 %06lu %s",(unsigned long)(sas%1000000u),
             lock_channel==TL_RELAY?"REL":"FET");
    screen(line,"# save  * abort");
    /* Discard early presses. Require release of # if held. */
    for(unsigned i=0;i<20;i++){(void)key_press();CyDelay(10);}
    for(unsigned tick=0;tick<1800;tick++){
        if(tick%20u==0&&!pair_ping(0xf1))return refuse("PHONE LOST");
        CyDelay(10);
        int k=key_press();
        if(k==LIB_MKB_KEY_STAR)return refuse("NOT SAVED");
        if(k==LIB_MKB_KEY_HASH)return 1;
    }
    return refuse("PAIR TIMEOUT");
}
/* packet = TL7P || phone opening (52) || device hello (50).
   message = credential (32) || board-only challenge key (32) || scratch.
   Only one commitment/opening per locally authorized attempt. */
static int pair_exchange(size_t len)
{
    if(!setup_right||used_count>=USER_LIMIT)return refuse("PAIR LOCKED");
    if(len!=32)return refuse("PAIR LENGTH");
    bench_stage=6;
    uint8_t *commit=packet+110,*tmp=packet+142,*secret=packet+174;
    uint8_t *salt=packet+206,*prk=packet+238,*peer=packet+8;
    if(!chunks(0xca,commit,32)||!chunks(0xc2,device_hello,50)||
       !chunks(0xcb,packet+4,52))return 0;
    memcpy(packet,"TL7C",4);
    digest32(tmp,packet,56);
    if(!equal_bytes(commit,tmp,32))return refuse("BAD COMMIT");
    uint32_t id=get_be32(packet+4);
    if(!id||(peer[31]&128))return refuse("PAIR HEADER");
    for(unsigned i=0;i<used_count;i++)if(users[i].id==id)return refuse("ID EXISTS");
    memcpy(tmp,peer,32);f25519_normalize(tmp);
    if(!equal_bytes(tmp,peer,32))return refuse("BAD POINT");
    screen("D7 X25519","Keep phone here");
    c25519_smult(secret,peer,scalar);wipe(scalar,32);
    if(equal_bytes(secret,f25519_zero,32))return refuse("BAD POINT");
    packet[3]='P';memcpy(packet+56,device_hello,50);
    digest32(salt,packet,106);
    mac32(prk,salt,secret,32);wipe(secret,32);
    expand32(tmp,prk,'P');
    if(!chunks(0xcc,commit,16)||!equal_bytes(tmp,commit,16))return refuse("PHONE PROOF");
    expand32(tmp,prk,'B');
    if(!chunks(0xd1,tmp,16))return 0;
    expand32(tmp,prk,'S');
    if(!local_confirm(get_be32(tmp)))return 0;
    /* F2 only returns OK after Android persisted the wrapped pending key. */
    if(!pair_ping(0xf2))return refuse("PHONE SAVE ERR");
    expand32(message,prk,'K');
    mac32(message+32,tl_seed,(const uint8_t*)"TL7-CHALLENGE",13);
    if(!save_slot(id,setup_right,message)){
        wipe(message,sizeof message);wipe(packet,sizeof packet);clear_pair();
        screen("D7 FLASH ERROR","Check storage");for(;;)CyDelay(500);
    }
    saved=1;
    /* Authenticated receipt is sent only after flash verification. */
    uint8_t receipt[4]={'T','L','7',(uint8_t)(8u|(lock_channel==TL_FET?4u:0u)|(REED_SW_Read()&1u))};
    mac32(tmp,message,receipt,4);tmp[-1]=receipt[3];
    wipe(message,sizeof message);bench_stage=7;
    return chunks(0xda,tmp-1,17);
}
