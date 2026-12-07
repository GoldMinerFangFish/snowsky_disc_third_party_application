#ifndef WOODEN_FISH_MUSIC_H
#define WOODEN_FISH_MUSIC_H

#include "disc_hw.h"

typedef enum {
    MUSIC_STOPPED,
    MUSIC_OPENING,
    MUSIC_PLAYING,
    MUSIC_FINISHED,
    MUSIC_DECODER_UNAVAILABLE,
    MUSIC_DECODE_ERROR,
    MUSIC_OUTPUT_ERROR,
} music_status;

int music_play(disc_hw_audio *audio, const char *path);
void music_stop(void);
void music_set_attenuation(unsigned int value);
music_status music_get_status(void);

#endif
