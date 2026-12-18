/* PSoC 4 SCB, two contiguous bytes, SS1. No simultaneous 7-segment IRQ. */
static uint8_t bus_error;
static uint8_t xfer_reg(uint8_t address,uint8_t data)
{
    uint8_t irqstate=CyEnterCriticalSection(), value=0;
    unsigned spin=2000;
    while ((SPIM_SpiIsBusBusy() || SPIM_SpiUartGetTxBufferSize()) && --spin) {}
    if(!spin){bus_error=1;goto end;}
    SPIM_SpiSetActiveSlaveSelect(SPIM_SPI_SLAVE_SELECT1);
    SPIM_SpiUartClearRxBuffer();
    SPIM_SpiUartWriteTxData(address);
    SPIM_SpiUartWriteTxData(data);
    spin=2000;
    while ((SPIM_SpiUartGetRxBufferSize()<2u || SPIM_SpiIsBusBusy()) && --spin) {}
    if(spin){
        (void)SPIM_SpiUartReadRxData(); /* discard byte shifted in during address */
        value=(uint8_t)SPIM_SpiUartReadRxData();
    }else bus_error=1;
    SPIM_SpiSetActiveSlaveSelect(SPIM_SPI_SLAVE_SELECT0);
end:
    CyExitCriticalSection(irqstate);
    return value;
}
static void d3_write(u_char a,u_char v){ (void)xfer_reg((a<<1)&0x7e,v); }
static u_char d3_read(u_char a){ return xfer_reg(0x80|((a<<1)&0x7e),0); }
static void d3_reset(uint8_t v){ RFID_RST_Write(v); }
static void d3_delay(uint32_t ms){ CyDelay(ms); }
static void d3_init(void){
    rfid_ctx_t ctx={d3_write,d3_read,d3_reset,d3_delay};
    bus_error=0;
    MFRC522_init(ctx);
}
/* Test SPI/FIFO with the antenna off. Never test by writing a card. */
static const char *fifo_test(uint8_t *ver)
{
    wr(CommandReg,PCD_IDLE);
    ClearBitMask(TxControlReg,3);
    *ver=rd(VersionReg);
    if(bus_error)return "SPI BUS";
    if(!*ver||*ver==255)return "SPI VERSION";
    for(unsigned j=0;j<8;j++){
        if(rd(VersionReg)!=*ver)return "SPI UNSTABLE";
        wr(FIFOLevelReg,0x80);
        if((rd(FIFOLevelReg)&127)!=0)return "FIFO CLEAR";
        for(unsigned i=0;i<16;i++)wr(FIFODataReg,(uint8_t)(0x5a ^ (17*i+j)));
        if((rd(FIFOLevelReg)&127)!=16)return "FIFO WRITE";
        for(unsigned i=0;i<16;i++)
            if(rd(FIFODataReg)!=(uint8_t)(0x5a ^ (17*i+j)))return "FIFO DATA";
        if((rd(FIFOLevelReg)&127)!=0)return "FIFO DRAIN";
        if(bus_error)return "SPI BUS";
    }
    return NULL;
}
