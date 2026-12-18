/* TapLab D7 - Smart_safe.cydsn. Open Hackathon.cywrk, Debug.
 * The taplab directory must stay next to main.c. Raw data never drives the lock.
 * One NFC-A target, ISO-DEP short unchained I-blocks with WTX. */
#include "project.h"
#include "rfid_mrfc522.h"
#include "lib_lcd1602.h"
#include "lib_rfid.h"
#include "log_dbg.h"
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#define wr Write_MFRC522
#define rd Read_MFRC522
#include "taplab/radio.h"
#include "taplab/crypto.h"
static uint8_t block,active;
static uint8_t bench_stage;
static uint16_t bench_sw;
static uint8_t have_sw, cascade, tag_only, sak;
typedef struct {
    uint8_t irq, err, count, bits, gain;
    const char *why;
} rf_diag_t;
static rf_diag_t diag;
static int fail_frame(const char *reason)
{
    diag.why = reason;
    return 0;
}
static uint16_t crc_a(const uint8_t *b,size_t n){
    uint16_t c=0x6363;
    while(n--){
        uint8_t v=(uint8_t)(*b++ ^ c);
        v^=(uint8_t)(v<<4);
        c=(uint16_t)((c>>8)^((uint16_t)v<<8)^((uint16_t)v<<3)^(v>>4));
    }
    return c;
}
/* Receive into a separate 64-byte FIFO buffer, then check before copying.
   Reset Transceive for each frame. Short RF timeout for polling, generous
   bounded timeout for HCE. This is a bench subset, not a full ISO-DEP stack. */
static int frame(uint8_t *tx,size_t len,uint8_t last_bits,int crc,uint8_t *rx){
    memset(&diag, 0, sizeof diag);
    if(!len||len>16)return fail_frame("TX LEN");
    if(crc){
        uint16_t c=crc_a(tx,len);
        tx[len++]=(uint8_t)c;tx[len++]=(uint8_t)(c>>8);
    }
    wr(CommandReg,PCD_IDLE);wr(ControlReg,0x80); /* stop old timer */
    wr(CommIrqReg,0x7f);wr(FIFOLevelReg,0x80);
    wr(TModeReg,0x80);wr(TPrescalerReg,0xa9);
    const uint16_t reload=bench_stage<=3?800:40000;
    wr(TReloadRegH,(uint8_t)(reload>>8));wr(TReloadRegL,(uint8_t)reload);
    for(size_t i=0;i<len;i++)wr(FIFODataReg,tx[i]);
    if((rd(FIFOLevelReg)&127)!=len||bus_error){
        bus_error=1;return fail_frame("TX FIFO");
    }
    wr(BitFramingReg,last_bits);wr(CommandReg,PCD_TRANSCEIVE);
    wr(BitFramingReg,0x80|last_bits);
    uint8_t irq=0;
    for(unsigned i=0;i<12000;i++){
        irq=rd(CommIrqReg);
        if(irq&0x31)break;
        CyDelayUs(100);
    }
    diag.irq=irq;
    diag.err=rd(ErrorReg);
    diag.count=rd(FIFOLevelReg)&0x7f;
    /* Some modules report Rx end with no complete byte. Re-read the
       level briefly, but never fabricate a UID or read from an empty FIFO. */
    if((irq&0x20)&&diag.count==0&&!diag.err){
        for(unsigned j=0;j<8&&!diag.count;j++){
            CyDelayUs(80);
            diag.irq=rd(CommIrqReg);
            diag.err=rd(ErrorReg);
            diag.count=rd(FIFOLevelReg)&127;
        }
    }
    diag.bits=rd(ControlReg)&7;
    diag.gain=(rd(RFCfgReg)>>4)&7;
    if(bus_error)return fail_frame("SPI");
    wr(BitFramingReg,0);
    if(diag.err&0x40)return fail_frame("TEMP");
    if(diag.err&0x80)return fail_frame("WRITE");
    if(diag.err&0x10)return fail_frame("OVERFLOW");
    if(diag.err&8)return fail_frame("COLL");
    if(diag.err&2)return fail_frame("PARITY");
    if(diag.err&1)return fail_frame("PROTOCOL");
    if(diag.err&4)return fail_frame("CRC");
    if(!(irq&0x20))return fail_frame((irq&1)?"TIMEOUT":"NO RX");
    if(diag.bits)return fail_frame("BITS");
    uint8_t n=diag.count;
    if(n==0||n>64)return fail_frame("FIFO");
    for(unsigned i=0;i<n;i++)rx[i]=rd(FIFODataReg);
    if((rd(FIFOLevelReg)&127)||bus_error){
        bus_error=1;return fail_frame("DRAIN");
    }
    if(crc){
        if(n<3)return fail_frame("SHORT");
        n-=2;
        if(crc_a(rx,n)!=(uint16_t)(rx[n]|((uint16_t)rx[n+1]<<8)))return fail_frame("CRC");
    }
    return n;
}
static int bench_activate(uint8_t request,uint8_t gain){
    uint8_t tx[18]={0},rx[64];
    tx[0]=request;
    cascade=0;tag_only=0;have_sw=0;
    active=0;block=0;bench_stage=1;bench_sw=0;
    wr(CommandReg,PCD_IDLE);ClearBitMask(Status2Reg,8);
    wr(TxModeReg,0);wr(RxModeReg,0);
    wr(RFCfgReg,(rd(RFCfgReg)&0x8f)|(gain<<4));
    ClearBitMask(CollReg,0x80);
    SetBitMask(TxControlReg,3);rest_delay(12);
    if(frame(tx,1,7,0,rx)!=2)return 0;
    for(int cl=0;cl<3;cl++){
        /* Match the original board's ATQA -> anticollision guard. */
        CyDelayUs(250u);
        cascade=(uint8_t)(cl+1);
        bench_stage=2;tx[0]=(uint8_t)(0x93+2*cl);tx[1]=0x20;
        int uid_size=frame(tx,2,0,0,rx);
        if(!uid_size)return 0;
        if(uid_size!=5)return fail_frame("UID LEN");
        if((rx[0]^rx[1]^rx[2]^rx[3])!=rx[4])return fail_frame("BCC");
        bench_stage=3;tx[1]=0x70;memcpy(tx+2,rx,5);
        if(frame(tx,7,0,1,rx)!=1)return 0;
        if(!(rx[0]&4))break;
        if(cl==2)return 0;
    }
    if(!(rx[0]&0x20)){sak=rx[0];tag_only=1;return 0;}
    bench_stage=4;tx[0]=0xe0;tx[1]=0x50;
    int n=frame(tx,2,0,1,rx);
    if(n<1||n>20||rx[0]!=n)return 0;
    CyDelay(10);
    bench_stage=5;active=1;return 1;
}
static int bench_iso_exchange(const uint8_t *apdu,size_t n,uint8_t *out,size_t cap,size_t *got){
    uint8_t tx[18],rx[64];
    *got=0;bench_sw=0;have_sw=0;
    if(!active||n<4||n>13)return 0;
    tx[0]=(uint8_t)(2|block);memcpy(tx+1,apdu,n);
    int size=frame(tx,n+1,0,1,rx);
    for(unsigned i=0;i<6&&size==2&&rx[0]==0xf2;i++){
        uint8_t w=rx[1]&63;
        if(!w||w>59)return 0;
        tx[0]=0xf2;tx[1]=w;
        size=frame(tx,2,0,1,rx);
    }
    if(size<3||rx[0]!=(2|block)||(size_t)(size-1)>cap)return 0;
    block^=1;*got=(size_t)size-1;memcpy(out,rx+1,*got);
    have_sw=1;bench_sw=(uint16_t)((rx[size-2]<<8)|rx[size-1]);return 1;
}
static void bench_release(void){
    active=0;wr(CommandReg,PCD_IDLE);ClearBitMask(TxControlReg,3);
    rest_delay(20);
}

#undef wr
#undef rd

/* TapLab phone APDUs. Send and receive each block exactly once. */
static int ask_phone(const uint8_t *cmd, size_t len, uint8_t *dst, size_t wanted)
{
    uint8_t reply[18];
    size_t got = 0;
    if (wanted > 16 || !bench_iso_exchange(cmd, len, reply, sizeof reply, &got))
        return 0;
    if (got != wanted + 2 || bench_sw != 0x9000u)
        return 0;
    if (wanted != 0)
        memcpy(dst, reply, wanted);
    return 1;
}

#include "taplab/session.h"

static void screen(char *first, char *second)
{
    lib_lcd1602_clear();
    lib_lcd1602_write_str(0u, 0u, first);
    lib_lcd1602_write_str(0u, 1u, second);
}

/* Only retry pre-APDU discovery, with three receiver gain settings. */
static int discover(void)
{
    static const uint8_t gains[]={4,1,6};
    rf_diag_t saved={0};
    uint8_t prior=0,lev=0;
    for(unsigned i=0;i<3;i++){
        if(bench_activate(i?PICC_REQALL:PICC_REQIDL,gains[i]))return 1;
        if(bus_error||bench_stage>2)return 0;
        if(bench_stage==2){prior=2;lev=cascade;saved=diag;}
        if(i!=2)bench_release();
    }
    if(prior){bench_stage=prior;cascade=lev;diag=saved;}
    return 0;
}

static void show_failure(void)
{
    char a[17], b[17];
    if(late_ms&&problem){
        snprintf(b,sizeof b,"%u ms / deny",(unsigned)late_ms);
        screen((char*)problem,b);return;
    }
    if(problem){screen("TapLab   ", (char*)problem);return;}
    if(tag_only){
        snprintf(a,sizeof a,"TAG SAK=%02X",(unsigned)sak);
        screen(a,"Not ISO-DEP");
        return;
    }
    if(have_sw){
        snprintf(a,sizeof a,"S%u SW=%04X",(unsigned)bench_stage,(unsigned)bench_sw);
        screen(a,bench_sw==0x9000u?"Check reply len":"TapLab APDU");
        return;
    }
    const char *reason=diag.why?diag.why:"FORMAT";
    if(bench_stage==2||bench_stage==3)
        snprintf(a,sizeof a,"S%u C%u %.8s",(unsigned)bench_stage,(unsigned)cascade,reason);
    else
        snprintf(a,sizeof a,"S%u %.8s",(unsigned)bench_stage,reason);
    snprintf(b,sizeof b,"I%02X E%02X N%02u G%u",(unsigned)diag.irq,
             (unsigned)diag.err,(unsigned)diag.count,(unsigned)(diag.gain&7));
    screen(a,b);
}

static void display_message(void)
{
    static const char hex[] = "0123456789ABCDEF";
    char first[17], second[17] = {0};
    size_t i;
    if(run_mode==3){
        snprintf(first,sizeof first,"Echo %u bytes",(unsigned)(message_len&511u));
        screen("AES-GCM OK",first);return;
    }
    if(run_mode==8){
        if(denied==1){screen("AES-GCM OK","Access denied");return;}
        if(denied==2){screen("Wait / no pulse","Output OFF");return;}
        if(denied){
            if(command>=TIMER_GET||!pulse_ticks)screen("Timer error","Set time again");
            else screen("Driver error","Output OFF");
            return;
        }
        if(command>=TIMER_GET){
            snprintf(second,sizeof second,"%u.%u s  OFF",(unsigned)(pulse_ticks/10u),(unsigned)(pulse_ticks%10u));
            screen(command==TIMER_GET?"Open duration":"Timer saved",second);
            return;
        }
        if(report&2u){
            memcpy(second,"REED 0>0>0",11);
            second[5]+=(report>>5)&1u;
            second[7]+=(report>>4)&1u;
            second[9]+=report&1u;
            screen((report&4u)?"MOSFET pulse OFF":"RELAY pulse OFF",second);
        }else screen((report&4u)?"MOSFET OFF":"RELAY OFF",
                     (report&1u)?"REED 1 / open":"REED 0 / closed");
        return;
    }
    if (message_len == 5 && memcmp(message, "HELLO", 5) == 0) {
        screen("HELLO received", "OK sent");
        return;
    }
    for (i = 0; i < message_len; ++i)
        if (message[i] < 32 || message[i] > 126) break;
    if (i == message_len) {
        snprintf(first, sizeof first, "Echo %u bytes", (unsigned)message_len);
        memcpy(second, message, message_len < 16 ? message_len : 16);
    } else {
        snprintf(first, sizeof first, "HEX %u bytes", (unsigned)message_len);
        for (i = 0; i < message_len && i < 8; ++i) {
            second[2*i] = hex[message[i] >> 4];
            second[2*i+1] = hex[message[i] & 15];
        }
    }
    screen(first, second);
}

/* Idle * shows input levels without energizing either driver. */
static void show_contacts(void)
{
    int prev=-1;
    for(unsigned tick=0;tick<150u;tick++){
        int r=REED_SW_Read()&1u,b=BTN_SW_Read()&1u;
        int v=r+2*b;
        if(v!=prev){
            screen(r?"REED 1 / open":"REED 0 / closed",
                   b?"BTN 1   # exit":"BTN 0   # exit");
            prev=v;
        }
        if(key_press()==LIB_MKB_KEY_HASH)break;
        rest_delay(100u);
    }
}

/* D7: same SPI transactions and generated clock settings as D3.
   Test before the keypad and before any writes to the boot counter.
   A radio retry must never reserve another epoch or repeat a command. */
static void radio_checkpoint(const char *stage, int reset)
{
    char first[17], second[17];
    uint8_t version=0;
    unsigned attempt=0;
    for(;;){
        if(reset||attempt)d3_init();
        const char *error=fifo_test(&version);
        if(!error){
            snprintf(first,sizeof first,"%s %s",stage,attempt?"RETRY OK":"OK");
            snprintf(second,sizeof second,"FIFO OK  V=%02X",(unsigned)version);
            lib_buzzer_beep_keypress();
            screen(first,second);
            CyDelay(1350u);
            return;
        }
        snprintf(first,sizeof first,"%s FAIL %02X",stage,(unsigned)version);
        lib_buzzer_beep_error();
        screen(first,(char*)error);
        CyDelay(2400u);
        attempt=1;
    }
}

int main(void)
{
    outputs_off();
    CyGlobalIntEnable;
    dbg_log_init();
    SPIM_Start();
    I2C_Start();
    lib_lcd1602_init();
    lib_buzzer_init();

    if(!aes_test()){
        screen("   AES ERROR","Stop");for(;;)CyDelay(500);
        lib_buzzer_beep_error();
    }
    radio_checkpoint("A BASE",1);
    lib_mkb_init();
    radio_checkpoint("B KEYS",0);
    if(!load_slots()||!reserve_boot()){
        screen("   FLASH ERROR","Check storage");for(;;)CyDelay(500);
        lib_buzzer_beep_error();
    }
    load_timer();
    radio_checkpoint("C FLASH",0);
    sensors_init();
    for(;;){
        if(bus_error)radio_checkpoint("R BUS",1);
        screen("   SPI FIFO OK","   ready");CyDelay(1800);
        while(!bus_error){
            clear_pair();
            if(invite){
                uint8_t rights=invite;invite=0;
                if(!start_pair(rights))continue;
            }
            int cooling=rest_ms&&used_count&&!setup_right;
            screen(setup_right?"   PAIR READY":cooling?"   pulse rest":used_count?"   AES + RAW":"D7 FIRST PAIR",
                   setup_right?"Tap new phone":used_count?"Tap / * sensors":"Hold # for setup");
            int success=0,restart=0;
            unsigned attempts=0;
            do {
                if(cooling&&!rest_ms){
                    screen("   AES + RAW","Tap / * sensors");
                    cooling=0;
                }
                int k=key_press();
                if(!setup_right&&k==LIB_MKB_KEY_STAR){
                    show_contacts();restart=1;break;
                }
                if(!used_count&&!setup_right&&k==LIB_MKB_KEY_HASH){
                    if(!start_pair(7)){restart=1;break;}
                    screen("   PAIR READY","Tap new phone");
                }else if(setup_right&&(k==LIB_MKB_KEY_STAR||attempts++>=300)){
                    restart=1;break;
                }
                command=denied=report=run_mode=0;late_ms=0;problem=NULL;invite=0;
                if(used_count&&!setup_right)sensors_sample();
                success=discover()&&transfer();
                bench_release();
                wipe(&cipher,sizeof cipher);wipe(packet,sizeof packet);
                if(!success&&bench_stage==1){rest_delay(35);}
            }while(!bus_error&&!success&&bench_stage==1);
            if(restart){clear_pair();continue;}
            if(!success||bus_error){invite=0;lib_buzzer_beep_error();}
            if(saved){screen("SAVED",success?"Phone verified":"Check status");lib_buzzer_beep_success();}
            else if(bus_error)screen("SPI BUS","Retrying");
            else if(success&&invite){screen("Owner verified",invite==7?"Full access":"Status only");lib_buzzer_beep_success();}
            else if(success){display_message();lib_buzzer_beep_success();}
            else if((command==1||command==2)&&!denied&&report){screen("ACK lost / OFF",command==1?"Pulse sent":"Output OFF");lib_buzzer_beep_error();}
            else {lib_buzzer_beep_error();show_failure();}
            clear_pair();
            wipe(message,sizeof message);
            rest_delay(2600u);
        }
    }
}
