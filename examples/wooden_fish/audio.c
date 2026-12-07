#include "audio.h"

#include <asoundlib.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <sound/asound.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/ioctl.h>

#define SAMPLE_RATE 48000U
#define CHANNELS 2U
#define PERIOD_FRAMES 1920U
#define KNOCK_FRAMES (PERIOD_FRAMES * 2)
#define KNOCK_LEVEL 0.45   // 峰值约 -7 dBFS，与曲目共用 DAC 音量时响度接近

static struct pcm *output;
static int32_t samples[KNOCK_FRAMES][CHANNELS];
static pthread_t worker;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t event = PTHREAD_COND_INITIALIZER;
static bool pending;
static bool playing;
static bool stopping;
static bool failed;

static void make_knock(void)
{
    for (unsigned int frame = 0; frame < KNOCK_FRAMES; ++frame) {
        double seconds = (double)frame / SAMPLE_RATE;
        double attack = fmin(1.0, frame / 48.0);
        double tone = 0.72 * sin(2 * M_PI * 760 * seconds) * exp(-70 * seconds)
                    + 0.28 * sin(2 * M_PI * 1710 * seconds) * exp(-155 * seconds);
        int32_t sample = (int32_t)(KNOCK_LEVEL * INT32_MAX * attack * tone);
        samples[frame][0] = sample;
        samples[frame][1] = sample;
    }
}

static int write_knock(void)
{
    // tinyalsa 1.1.1 reports zero after a successful initial blocking write.
    int frames = pcm_writei(output, samples, KNOCK_FRAMES);
    if (frames < 0 || (frames > 0 && frames != KNOCK_FRAMES)) {
        fprintf(stderr, "PCM write failed (%d): %s\n", frames, pcm_get_error(output));
        return -1;
    }

    int result;
    do {
        result = ioctl(pcm_get_file_descriptor(output), SNDRV_PCM_IOCTL_DRAIN);
    } while (result < 0 && errno == EINTR);
    if (result < 0) {
        perror("PCM drain");
        return -1;
    }
    // Reset tinyalsa's stream state after the kernel drains playback.
    if (pcm_stop(output) < 0) {
        fprintf(stderr, "PCM stop failed: %s\n", pcm_get_error(output));
        return -1;
    }
    return 0;
}

static void *play_worker(void *arg)
{
    (void)arg;
    pthread_mutex_lock(&lock);
    while (!stopping && !failed) {
        while (!pending && !stopping)
            pthread_cond_wait(&event, &lock);
        if (stopping)
            break;
        pending = false;
        playing = true;
        pthread_mutex_unlock(&lock);
        int result = write_knock();
        pthread_mutex_lock(&lock);
        failed = result < 0;
        playing = false;
        pthread_cond_broadcast(&event);
    }
    pthread_mutex_unlock(&lock);
    return NULL;
}

int knock_audio_open(unsigned int card, unsigned int device)
{
    struct pcm_config config = {
        .channels = CHANNELS,
        .rate = SAMPLE_RATE,
        .period_size = PERIOD_FRAMES,
        .period_count = 2,
        .format = PCM_FORMAT_S32_LE,
        .start_threshold = PERIOD_FRAMES,
    };
    output = pcm_open(card, device, PCM_OUT | PCM_NORESTART, &config);
    if (output == NULL || !pcm_is_ready(output)) {
        fprintf(stderr, "Cannot open hw:%u,%u: %s\n", card, device,
                output ? pcm_get_error(output) : "out of memory");
        if (output)
            pcm_close(output);
        output = NULL;
        return -1;
    }
    // Keep the initial blocking write within the kernel buffer.
    if (pcm_get_buffer_size(output) < KNOCK_FRAMES) {
        fprintf(stderr, "PCM buffer too small (need %u frames)\n", KNOCK_FRAMES);
        pcm_close(output);
        output = NULL;
        return -1;
    }

    make_knock();
    pending = false;
    playing = false;
    stopping = false;
    failed = false;
    errno = pthread_create(&worker, NULL, play_worker, NULL);
    if (errno != 0) {
        perror("pthread_create");
        pcm_close(output);
        output = NULL;
        return -1;
    }
    return 0;
}

int knock_audio_play(void)
{
    pthread_mutex_lock(&lock);
    int result = failed ? -1 : 0;
    if (!failed) {
        pending = true;
        pthread_cond_signal(&event);
    }
    pthread_mutex_unlock(&lock);
    return result;
}

int knock_audio_test(void)
{
    if (knock_audio_play() < 0)
        return -1;
    pthread_mutex_lock(&lock);
    while (pending || playing)
        pthread_cond_wait(&event, &lock);
    int result = failed ? -1 : 0;
    pthread_mutex_unlock(&lock);
    return result;
}

int knock_audio_close(void)
{
    pthread_mutex_lock(&lock);
    stopping = true;
    pthread_cond_signal(&event);
    pthread_mutex_unlock(&lock);
    pthread_join(worker, NULL);
    pcm_close(output);
    output = NULL;
    return failed ? -1 : 0;
}
