/* One whole row per enrollment. Slot 0 is the only admin. No field erasure.
   The marker/CRC detects accidental damage, not malicious physical writes. */
#define ROW_BYTES CY_FLASH_SIZEOF_ROW
#define SLOT_EMPTY 0x34464e55ul
#define SLOT_VALID 0x34464b54ul
#define ROW_WORDS (ROW_BYTES/4u)
typedef char row_size_check[ROW_BYTES>=88?1:-1];
#define NEW_ROWS {{SLOT_EMPTY},{SLOT_EMPTY},{SLOT_EMPTY},{SLOT_EMPTY},\
                  {SLOT_EMPTY},{SLOT_EMPTY},{SLOT_EMPTY},{SLOT_EMPTY}}
#ifndef TL_HOST
static const uint32_t safe_rows[USER_LIMIT][ROW_WORDS]
    __attribute__((used,aligned(ROW_BYTES),section(".rodata.tlusers")))=NEW_ROWS;
#else
static uint32_t safe_rows[USER_LIMIT][ROW_WORDS]=NEW_ROWS;
int sim_write(unsigned idx,const void *data);
void sim_load(void *data,size_t n);
#endif

static uint32_t row_crc(const uint8_t *data,size_t size)
{
    uint32_t x=0xffffffffu;
    while(size--){
        x^=*data++;
        for(int k=0;k<8;k++)x=(x>>1)^((0u-(x&1u))&0xedb88320u);
    }
    return ~x;
}
static void read_slot(unsigned i,uint32_t *dst)
{
    const volatile uint32_t *p=safe_rows[i];
    for(unsigned k=0;k<ROW_WORDS;k++)dst[k]=p[k];
}
static int load_slots(void)
{
    uint32_t row[ROW_WORDS];
#ifdef TL_HOST
    sim_load(safe_rows,sizeof safe_rows);
#endif
    used_count=0;
    lock_channel=0;
    for(unsigned i=0;i<USER_LIMIT;i++){
        read_slot(i,row);
        if(row[0]==SLOT_EMPTY){
            for(unsigned k=1;k<ROW_WORDS;k++)if(row[k])return 0;
            continue;
        }
        if(i!=used_count||row[0]!=SLOT_VALID||row[1]==0||row[3]!=i||
           (i==0?row[2]!=7:(row[2]!=7&&row[2]!=4))||
           row[ROW_WORDS-1]!=row_crc((uint8_t*)row,ROW_BYTES-4))return 0;
        if(i==0){
            if(row[20]!=TL_RELAY&&row[20]!=TL_FET)return 0;
            lock_channel=(uint8_t)row[20];
        }
        users[i].id=row[1];users[i].rights=(uint8_t)row[2];
        memcpy(users[i].key,row+4,32);
        if(!i)memcpy(board_secret,row+12,32);
        ++used_count;
    }
    wipe(row,sizeof row);
    return 1;
}
static int save_slot(uint32_t id,uint8_t rights,const uint8_t *keys)
{
    unsigned i=used_count;
    uint32_t row[ROW_WORDS]={0};
    if(!id||i>=USER_LIMIT||(!i&&rights!=7)||(rights!=4&&rights!=7))return 0;
    const volatile uint32_t *p=safe_rows[i];
    if(p[0]!=SLOT_EMPTY)return 0;
    for(unsigned j=0;j<i;j++)if(users[j].id==id)return 0;
    if(lock_channel!=TL_RELAY&&lock_channel!=TL_FET)return 0;
    if(!i)row[20]=lock_channel;
    row[0]=SLOT_VALID;row[1]=id;row[2]=rights;row[3]=i;
    memcpy(row+4,keys,i?32:64);
    row[ROW_WORDS-1]=row_crc((uint8_t*)row,ROW_BYTES-4);
    int ok;
#ifndef TL_HOST
    uintptr_t base=(uintptr_t)p;
    uint32_t idx=(uint32_t)(base/ROW_BYTES);
    ok=base%ROW_BYTES==0&&idx>0&&idx<CY_FLASH_NUMBER_ROWS&&
        CySysFlashWriteRow(idx,(uint8_t*)row)==0;
#else
    ok=sim_write(i,row);
    if(ok)memcpy(safe_rows[i],row,ROW_BYTES);
#endif
    for(unsigned k=0;k<ROW_WORDS;k++)if(p[k]!=row[k])ok=0;
    wipe(row,sizeof row);
    if(!ok)return 0;
    users[i].id=id;users[i].rights=rights;
    memcpy(users[i].key,keys,32);
    if(!i)memcpy(board_secret,keys+32,32);
    ++used_count;
    return 1;
}

/* D7: independent configuration row. Never rewrite user credentials when
   setting a duration. A corrupt row disables OPEN until the owner repairs it. */
#define TIMER_MARKER 0x54363141u
#define TIMER_DEFAULT 4u
#define TIMER_MAX 20u
#define TIMER_GET 0x40u
#define TIMER_INITIAL {TIMER_MARKER,TIMER_DEFAULT,~TIMER_DEFAULT,~TIMER_MARKER}
static uint8_t pulse_ticks; /* tenths of a second, zero = configuration fault */
#ifndef TL_HOST
static const uint32_t timer_row[ROW_WORDS]
 __attribute__((used,aligned(ROW_BYTES),section(".rodata.tltimer")))=TIMER_INITIAL;
#else
static uint32_t timer_row[ROW_WORDS]=TIMER_INITIAL;
int sim_timer(uint32_t *row,int write);
#endif
static void load_timer(void)
{
    const volatile uint32_t *p=timer_row;
    pulse_ticks=0;
#ifdef TL_HOST
    if(!sim_timer(timer_row,0))return;
#endif
    if(p[0]!=TIMER_MARKER||p[3]!=~TIMER_MARKER||p[1]!=~p[2]||
       p[1]<1u||p[1]>TIMER_MAX)return;
    for(unsigned i=4;i<ROW_WORDS;i++)if(p[i])return;
    pulse_ticks=(uint8_t)p[1];
}
static int save_timer(uint32_t ticks)
{
    if(ticks<1u||ticks>TIMER_MAX)return 0;
    if(ticks==pulse_ticks)return 1;
    uint32_t row[ROW_WORDS]={TIMER_MARKER,ticks,~ticks,~TIMER_MARKER};
    outputs_off();
#ifndef TL_HOST
    uintptr_t addr=(uintptr_t)timer_row;
    uint32_t idx=(uint32_t)(addr/ROW_BYTES);
    int ok=addr%ROW_BYTES==0&&idx>0&&idx<CY_FLASH_NUMBER_ROWS&&
           CySysFlashWriteRow(idx,(uint8_t*)row)==0;
#else
    int ok=sim_timer(row,1);
#endif
    load_timer();
    return ok&&pulse_ticks==ticks;
}
