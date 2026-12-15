#pragma once
#include <stdint.h>

#define AUDIO_BLOCK 256
// Return 0 once ready. Each write paces one 48 kHz block. A failure stops the service.
int audio_out_open(void);
void audio_out_close(void);   // closes the ports this client used; the service keeps running
int audio_out_write(const int16_t tv[2 * AUDIO_BLOCK], const int16_t pad[AUDIO_BLOCK]);
