#include "audio.h"
#include "audio_out.h"

#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define SAMPLE_RATE 48000U
#define CHANNELS 2U
#define KNOCK_FRAMES 3840U
#define STREAM_FRAMES 960U   // 20 ms，蓝牙输出按这个块大小持续写
#define IDLE_POLL_MS 100U
#define KNOCK_LEVEL 0.45   // 峰值约 -7 dBFS，与曲目共用 DAC 音量时响度接近

static audio_out *output;
static unsigned int output_version;
static int32_t samples[KNOCK_FRAMES][CHANNELS];
static int32_t stream_block[STREAM_FRAMES][CHANNELS];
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

static void wait_for_event(unsigned int milliseconds)
{
    struct timespec deadline;
    clock_gettime(CLOCK_REALTIME, &deadline);
    deadline.tv_nsec += (long)milliseconds * 1000000L;
    if (deadline.tv_nsec >= 1000000000L) {
        deadline.tv_sec += deadline.tv_nsec / 1000000000L;
        deadline.tv_nsec %= 1000000000L;
    }
    pthread_cond_timedwait(&event, &lock, &deadline);
}

static int write_knock(void)
{
    if (audio_out_write(output, &samples[0][0], KNOCK_FRAMES) != 0)
        return -1;
    return audio_out_drain(output);
}

/*
 * A2DP 的启停都要走一次 BlueALSA 的 Resume，代价很高；敲击音只有 80 ms，
 * 写完就 drain/drop 很容易被链路的启动缓冲吞掉。这里像曲目一样持续写，
 * 没有敲击时用静音补齐，敲击直接混进同一条流里。
 */
static void stream_bluetooth(void)
{
    unsigned int position = KNOCK_FRAMES;
    unsigned int tail = 0;
    bool active = false;

    for (;;) {
        pthread_mutex_lock(&lock);
        bool stop = stopping;
        if (pending) {
            pending = false;
            position = 0;
            tail = 0;
            active = true;
            playing = true;
        }
        pthread_mutex_unlock(&lock);
        if (stop)
            break;

        memset(stream_block, 0, sizeof(stream_block));
        if (active) {
            unsigned int frames = KNOCK_FRAMES - position;
            if (frames > STREAM_FRAMES)
                frames = STREAM_FRAMES;
            memcpy(stream_block, &samples[position][0],
                   (size_t)frames * CHANNELS * sizeof(samples[0][0]));
            position += frames;
            if (position == KNOCK_FRAMES) {
                active = false;
                tail = 8;   // 再写约 160 ms 静音，等敲击走出蓝牙缓冲
            }
        } else if (tail > 0 && --tail == 0) {
            pthread_mutex_lock(&lock);
            playing = false;
            pthread_cond_broadcast(&event);
            pthread_mutex_unlock(&lock);
        }

        if (audio_out_write(output, &stream_block[0][0], STREAM_FRAMES) != 0) {
            pthread_mutex_lock(&lock);
            failed = true;
            playing = false;
            pthread_cond_broadcast(&event);
            pthread_mutex_unlock(&lock);
            break;
        }
        if (!audio_out_is_bluetooth(output) ||
            audio_out_route_version() != output_version)
            break;
    }

    // 链路切换或停止时结束测试等待。
    pthread_mutex_lock(&lock);
    if (playing) {
        playing = false;
        pthread_cond_broadcast(&event);
    }
    pthread_mutex_unlock(&lock);
}

static void *play_worker(void *arg)
{
    (void)arg;
    pthread_mutex_lock(&lock);
    while (!stopping && !failed) {
        // 蓝牙页连上或断开后换一次输出，敲击音效跟着切到耳机或回本机。
        unsigned int version = audio_out_route_version();
        if (version != output_version) {
            pthread_mutex_unlock(&lock);
            audio_out_close(output);
            output = audio_out_open(SAMPLE_RATE);
            pthread_mutex_lock(&lock);
            output_version = version;
            continue;
        }
        if (output && audio_out_is_bluetooth(output)) {
            pthread_mutex_unlock(&lock);
            stream_bluetooth();
            pthread_mutex_lock(&lock);
            continue;
        }
        if (!pending) {
            // 空闲也要定时醒来，蓝牙链路建立后好提前把流打开。
            wait_for_event(IDLE_POLL_MS);
            continue;
        }
        pending = false;
        playing = true;
        pthread_mutex_unlock(&lock);

        int result = output ? write_knock() : -1;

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
    audio_out_set_local(card, device);
    output = audio_out_open(SAMPLE_RATE);
    if (!output)
        return -1;
    output_version = audio_out_route_version();

    make_knock();
    pending = false;
    playing = false;
    stopping = false;
    failed = false;
    errno = pthread_create(&worker, NULL, play_worker, NULL);
    if (errno != 0) {
        perror("pthread_create");
        audio_out_close(output);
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
    audio_out_close(output);
    output = NULL;
    return failed ? -1 : 0;
}
