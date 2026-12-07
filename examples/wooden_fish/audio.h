#ifndef WOODEN_FISH_AUDIO_H
#define WOODEN_FISH_AUDIO_H

int knock_audio_open(unsigned int card, unsigned int device);
int knock_audio_play(void);
int knock_audio_test(void);
int knock_audio_close(void);

#endif
