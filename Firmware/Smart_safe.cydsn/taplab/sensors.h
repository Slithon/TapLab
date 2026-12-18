/* Poll the dev board addresses only, outside RF and solenoid operation.
 * All transactions use bounded waits. Shared I2C buffers remain live until
 * completion, or until Stop() has cancelled the transfer. */
static uint8_t modules;
static uint8_t sample[36]; /* mask, contacts, ADC[6], BMP[6], IMU[14], MAG[8] */
static int16_t temperatures[3];
static int sensor_io(uint8_t addr,uint8_t *data,unsigned size,int read_op)
{
    I2C_I2CMasterClearStatus();
    uint32_t rc=read_op?
        I2C_I2CMasterReadBuf(addr,data,size,I2C_I2C_MODE_COMPLETE_XFER):
        I2C_I2CMasterWriteBuf(addr,data,size,I2C_I2C_MODE_COMPLETE_XFER);
    if(!rc){
        for(unsigned t=0;t<600;t++){
            uint32_t s=I2C_I2CMasterStatus();
            if(!(s&I2C_I2C_MSTAT_XFER_INP)){
                if(s&I2C_I2C_MSTAT_ERR_XFER)return 0;
                if(s&(read_op?I2C_I2C_MSTAT_RD_CMPLT:I2C_I2C_MSTAT_WR_CMPLT))return 1;
            }
            CyDelayUs(10u);
        }
    }
    I2C_Stop();I2C_Start();
    return 0;
}
static int reg_read(uint8_t addr,uint8_t reg,uint8_t *dst,unsigned n)
{
    return sensor_io(addr,&reg,1,0)&&sensor_io(addr,dst,n,1);
}
static int reg_set(uint8_t addr,uint8_t reg,uint8_t value)
{
    uint8_t data[2]={reg,value};
    return sensor_io(addr,data,2,0);
}
static void sensors_init(void)
{
    uint8_t id;
    ADC_Start();ADC_StartConvert();
    if(reg_read(0x76,0xd0,&id,1)&&(id==0x58||id==0x60)&&reg_set(0x76,0xf4,0x27))modules|=1;
    if(reg_read(0x6a,0x0f,&id,1)&&id==0x6a&&
       reg_set(0x6a,0x12,0x44)&&reg_set(0x6a,0x10,0x40)&&reg_set(0x6a,0x11,0x40))modules|=2;
    if(reg_read(0x1c,0x0f,&id,1)&&id==0x3d&&reg_set(0x1c,0x20,0xf0)&&
       reg_set(0x1c,0x24,0x40)&&reg_set(0x1c,0x22,0))modules|=4;
}
static uint16_t le16(const uint8_t *b){return (uint16_t)(b[0]|((uint16_t)b[1]<<8));}
static void save_temp(unsigned i,int32_t value)
{
    /* Reject implausible samples before narrowing to tenths of a degree. */
    if(value>=-400&&value<=850){temperatures[i]=(int16_t)value;sample[0]|=(uint8_t)(1u<<i);}
}
static void sensors_sample(void)
{
    uint8_t cal[6];
    memset(sample,0,sizeof sample);
    for(unsigned i=0;i<3;i++)temperatures[i]=INT16_MIN;
    sample[1]=(uint8_t)((REED_SW_Read()&1u)|((BTN_SW_Read()&1u)<<1));
    if(ADC_IsEndConversion(ADC_RETURN_STATUS)){
        for(unsigned i=0;i<3;i++){
            uint16_t v=(uint16_t)ADC_GetResult16(i);
            sample[2+2*i]=(uint8_t)v;sample[3+2*i]=(uint8_t)(v>>8);
        }
        sample[0]|=8;
    }
    uint8_t *p=sample+8;
    if((modules&1)&&reg_read(0x76,0x88,cal,6)&&reg_read(0x76,0xf7,p,6)&&
       le16(cal)&&le16(cal)!=65535&&le16(cal+2)&&
       !(p[0]==0x80&&!p[1]&&!p[2])&&!(p[3]==0x80&&!p[4]&&!p[5])){
        /* Bosch temperature compensation, widened intermediates. */
        int32_t a=((int32_t)p[3]<<12)|(p[4]<<4)|(p[5]>>4);
        int32_t d=(a>>4)-le16(cal);
        int32_t v1=(int32_t)(((int64_t)((a>>3)-2*le16(cal))*(int16_t)le16(cal+2))>>11);
        int32_t v2=(int32_t)(((((int64_t)d*d)>>12)*(int16_t)le16(cal+4))>>14);
        save_temp(0,(((v1+v2)*5+128)>>8)/10);
    }
    p=sample+14;
    if((modules&2)&&reg_read(0x6a,0x20,p,14))save_temp(1,250+(int16_t)le16(p)*10/256);
    p=sample+28;
    if((modules&4)&&reg_read(0x1c,0xa8,p,8))save_temp(2,250+(int16_t)le16(p+6)*10/8);
    if(!(sample[0]&1))memset(sample+8,0,6);
    if(!(sample[0]&2))memset(sample+14,0,14);
    if(!(sample[0]&4))memset(sample+28,0,8);
}
