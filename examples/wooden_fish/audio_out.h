#ifndef WOODEN_FISH_AUDIO_OUT_H
#define WOODEN_FISH_AUDIO_OUT_H

#include <stdbool.h>
#include <stdint.h>

typedef struct audio_out audio_out;

// 蓝牙页连接或断开后调用，address 传空串表示没有蓝牙链路。
// 地址变化只影响之后打开的 PCM，已经在播放的曲目不会中途换路。
void audio_out_set_bluetooth(const char *address);
unsigned int audio_out_route_version(void);

// 本机 PCM 的卡号，默认 hw:0,3。
void audio_out_set_local(unsigned int card, unsigned int device);

// 有蓝牙链路时优先开 BlueALSA 的 a2dp PCM，失败再退回本机输出。
audio_out *audio_out_open(unsigned int rate);
bool audio_out_is_bluetooth(const audio_out *out);
int audio_out_write(audio_out *out, const int32_t *frames, unsigned int count);
int audio_out_drain(audio_out *out);
void audio_out_close(audio_out *out);

#endif
