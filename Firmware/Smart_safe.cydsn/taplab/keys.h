/* D7. The owner explicitly chooses the wired channel at enrollment.
   Active-high driver only. These are bench settings, not coil ratings. */
#define TL_RELAY 1u
#define TL_FET 2u
#define TL_REST_MS 10000u
static uint8_t lock_channel;
static uint16_t rest_ms;
static void outputs_off(void){
    RELAY_Write(0u);
    FET_Write(0u);
}
/* Only count deliberate delays. Unaccounted overhead extends the rest. */
static void rest_delay(uint16_t ms){
    CyDelay(ms);
    rest_ms=rest_ms>ms?(uint16_t)(rest_ms-ms):0u;
}
#define USER_LIMIT 8u
static user_t users[USER_LIMIT];
static unsigned used_count;
static uint8_t board_secret[32];
