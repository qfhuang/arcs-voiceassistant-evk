#ifndef EQ_CDC_PROTOCOL_H
#define EQ_CDC_PROTOCOL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(CONFIG_ACMF_TUNNER_AUDIO_PLAY) || defined(EQ_CDC_PROTOCOL_UNIT_TEST)
void eq_cdc_protocol_init(void);
bool eq_cdc_protocol_rx_active(void);
bool eq_cdc_protocol_try_start(uint8_t byte);
void eq_cdc_protocol_rx_byte(uint8_t byte);
#else
static inline void eq_cdc_protocol_init(void) {}
static inline bool eq_cdc_protocol_rx_active(void) { return false; }
static inline bool eq_cdc_protocol_try_start(uint8_t byte)
{
    (void)byte;
    return false;
}
static inline void eq_cdc_protocol_rx_byte(uint8_t byte)
{
    (void)byte;
}
#endif

#ifdef __cplusplus
}
#endif

#endif /* EQ_CDC_PROTOCOL_H */
