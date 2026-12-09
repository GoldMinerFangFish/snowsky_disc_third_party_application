#define MAKE_NEW_FIIO_DECODER
#include "fiio_decoder.h"
#include "music.h"
#include "audio_out.h"

#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef FIIO_DECODER_PATH
#define FIIO_DECODER_PATH "/usr/lib/libfiio_decoder.so"
#endif

#define PCM_CHANNELS 2
#define BLOCK_FRAMES 512
#define DECODE_EOF (-1)

typedef struct {
    void *library;
    __typeof__(wzInitAllFileHandle) *init;
    __typeof__(WzCloseAllFileHandle) *shutdown;
    __typeof__(GetAudioMediaInfo) *info;
    __typeof__(AudioCodecOpen) *open;
    __typeof__(AudioCodecRead) *read;
    __typeof__(AudioCodecClose) *close;
} decoder_api;

typedef struct {
    disc_hw_audio *audio;
    char path[];
} music_request;

static pthread_t worker;
static bool worker_started;
static atomic_bool stop_requested;
static atomic_int status;
static atomic_uint attenuation = 72;   // DAC 默认衰减，等待应用写入当前音量

static bool load_decoder(decoder_api *decoder)
{
    decoder->library = dlopen(FIIO_DECODER_PATH, RTLD_NOW | RTLD_LOCAL);
    if (!decoder->library) {
        fprintf(stderr, "Load FiiO decoder: %s\n", dlerror());
        return false;
    }

    decoder->init = dlsym(decoder->library, "wzInitAllFileHandle");
    decoder->shutdown = dlsym(decoder->library, "WzCloseAllFileHandle");
    decoder->info = dlsym(decoder->library, "GetAudioMediaInfo");
    decoder->open = dlsym(decoder->library, "AudioCodecOpen");
    decoder->read = dlsym(decoder->library, "AudioCodecRead");
    decoder->close = dlsym(decoder->library, "AudioCodecClose");
    return decoder->init && decoder->shutdown && decoder->info && decoder->open &&
           decoder->read && decoder->close && dlsym(decoder->library, "GetAudioMediaInfoSimple");
}

static void free_media_info(struct MediaInfo *info)
{
    if (!info)
        return;
    free(info->title);
    free(info->artist);
    free(info->album);
    free(info->style);
    free(info->album_artist);
    free(info->data);
    free(info->disc);
    free(info->track);
    free(info->lrc);
    free(info->cue_sheet);
    free(info);
}

static audio_out *open_output(unsigned int rate)
{
    audio_out *output = audio_out_open(rate);
    if (!output)
        fprintf(stderr, "Open music output at %u Hz failed\n", rate);
    return output;
}

static int write_frames(audio_out *output, const int32_t *samples, unsigned int frames)
{
    if (atomic_load(&stop_requested))
        return 0;
    if (audio_out_write(output, samples, frames) != 0) {
        fprintf(stderr, "Write music PCM failed\n");
        return -1;
    }
    return 0;
}

static music_status stream_track(const decoder_api *decoder, int handle, audio_out *output)
{
    int32_t samples[BLOCK_FRAMES * PCM_CHANNELS];
    unsigned int empty_reads = 0;
    bool wrote_audio = false;
    while (!atomic_load(&stop_requested)) {
        int bytes = decoder->read(handle, (char *)samples, sizeof(samples));
        if (bytes == 0 && ++empty_reads <= 20) {
            usleep(5000);
            continue;
        }
        if (bytes == DECODE_EOF && wrote_audio)
            return audio_out_drain(output) == 0 ? MUSIC_FINISHED : MUSIC_OUTPUT_ERROR;
        const int frame_bytes = PCM_CHANNELS * sizeof(samples[0]);
        if (bytes <= 0 || bytes > (int)sizeof(samples) || bytes % frame_bytes != 0)
            return MUSIC_DECODE_ERROR;
        if (write_frames(output, samples, bytes / frame_bytes) != 0)
            return MUSIC_OUTPUT_ERROR;
        if (!wrote_audio)
            atomic_store(&status, MUSIC_PLAYING);
        wrote_audio = true;
        empty_reads = 0;
    }
    return MUSIC_STOPPED;
}

static music_status play_track(const decoder_api *decoder, music_request *request)
{
    struct MediaInfo *info = NULL;
    int result = decoder->info(request->path, &info);
    int rate = result > 0 && info ? info->sampleRate : 0;
    int channels = result > 0 && info ? info->channels : 0;
    free_media_info(info);
    if (rate <= 0 || (channels != 1 && channels != 2))
        return MUSIC_DECODE_ERROR;

    int handle = decoder->open(request->path, NULL, NULL, 0);
    if (handle < 0)
        return MUSIC_DECODE_ERROR;

    music_status final_status = MUSIC_STOPPED;
    if (!atomic_load(&stop_requested)) {
        audio_out *output = NULL;
        result = disc_hw_audio_set_rate(request->audio, rate);
        // 换采样率会重配 DAC，之后按木鱼当前的全局音量重新写入衰减值。
        if (result == 0) {
            unsigned int value = atomic_load(&attenuation);
            result = disc_hw_audio_set_attenuation(request->audio, value, value);
        }
        if (result == 0)
            output = open_output(rate);
        else
            fprintf(stderr, "Configure music output at %d Hz: %s\n", rate, strerror(-result));
        final_status = output ? stream_track(decoder, handle, output) : MUSIC_OUTPUT_ERROR;
        audio_out_close(output);
    }
    decoder->close(handle);
    return final_status;
}

static void *play_worker(void *argument)
{
    music_request *request = argument;
    decoder_api decoder = {0};
    music_status final_status = MUSIC_DECODER_UNAVAILABLE;
    if (load_decoder(&decoder)) {
        decoder.init();
        final_status = play_track(&decoder, request);
        decoder.shutdown();
    }
    if (decoder.library)
        dlclose(decoder.library);
    free(request);
    atomic_store(&status, atomic_load(&stop_requested) ? MUSIC_STOPPED : final_status);
    return NULL;
}

int music_play(disc_hw_audio *audio, const char *path)
{
    music_stop();
    music_request *request = malloc(sizeof(*request) + strlen(path) + 1);
    if (!request)
        return -ENOMEM;
    request->audio = audio;
    strcpy(request->path, path);

    atomic_store(&stop_requested, false);
    atomic_store(&status, MUSIC_OPENING);
    int result = pthread_create(&worker, NULL, play_worker, request);
    if (result != 0) {
        free(request);
        atomic_store(&status, MUSIC_STOPPED);
        return -result;
    }
    worker_started = true;
    return 0;
}

void music_stop(void)
{
    if (worker_started) {
        atomic_store(&stop_requested, true);
        pthread_join(worker, NULL);
        worker_started = false;
    }
    atomic_store(&status, MUSIC_STOPPED);
}

music_status music_get_status(void)
{
    return atomic_load(&status);
}

void music_set_attenuation(unsigned int value)
{
    atomic_store(&attenuation, value);
}
