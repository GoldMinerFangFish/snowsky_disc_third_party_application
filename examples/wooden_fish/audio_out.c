#include "audio_out.h"

#include <asoundlib.h>
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <sound/asound.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "disc_hw.h"

#define CHANNELS 2U
#define BT_OPEN_ATTEMPTS 10
#define BT_OPEN_DELAY_US 200000
#define BT_LATENCY_US 150000
#define BT_WRITE_RETRIES 10
#define BT_WRITE_DELAY_US 20000

// libasound 只作为设备上的运行时依赖存在，SDK 里没有头文件和链接库。
// 这里按 C ABI 声明用到的几个接口，应用不必新增构建依赖。
typedef struct {
    void *library;
    int (*pcm_open)(void **pcm, const char *name, int stream, int mode);
    int (*pcm_set_params)(void *pcm, int format, int access, unsigned int channels,
                          unsigned int rate, int soft_resample, unsigned int latency);
    long (*pcm_writei)(void *pcm, const void *buffer, unsigned long frames);
    int (*pcm_start)(void *pcm);
    int (*pcm_drain)(void *pcm);
    int (*pcm_drop)(void *pcm);
    int (*pcm_close)(void *pcm);
} alsa_api;

enum {
    ALSA_STREAM_PLAYBACK = 0,
    ALSA_ACCESS_RW_INTERLEAVED = 3,
    ALSA_FORMAT_S32_LE = 10,
};

struct audio_out {
    bool bluetooth;
    unsigned int rate;
    unsigned int version;
    struct pcm *local;
    void *remote;
};

static alsa_api alsa;
static pthread_mutex_t route_lock = PTHREAD_MUTEX_INITIALIZER;
static char route_address[18];
static unsigned int route_version;
// 某条链路打开或写入失败后不再重试，等下一次连接换了版本号再试。
static unsigned int blocked_version;
static unsigned int local_card = DISC_HW_PCM_CARD;
static unsigned int local_device = DISC_HW_PCM_DEVICE;

static bool load_alsa(void)
{
    if (alsa.library)
        return true;

    void *library = dlopen("libasound.so.2", RTLD_NOW | RTLD_LOCAL);
    if (!library) {
        fprintf(stderr, "Load libasound: %s\n", dlerror());
        return false;
    }

    alsa.pcm_open = dlsym(library, "snd_pcm_open");
    alsa.pcm_set_params = dlsym(library, "snd_pcm_set_params");
    alsa.pcm_writei = dlsym(library, "snd_pcm_writei");
    alsa.pcm_start = dlsym(library, "snd_pcm_start");
    alsa.pcm_drain = dlsym(library, "snd_pcm_drain");
    alsa.pcm_drop = dlsym(library, "snd_pcm_drop");
    alsa.pcm_close = dlsym(library, "snd_pcm_close");
    if (!alsa.pcm_open || !alsa.pcm_set_params || !alsa.pcm_writei ||
        !alsa.pcm_start || !alsa.pcm_drain || !alsa.pcm_drop || !alsa.pcm_close) {
        fprintf(stderr, "libasound is missing the PCM interface\n");
        dlclose(library);
        memset(&alsa, 0, sizeof(alsa));
        return false;
    }
    alsa.library = library;
    return true;
}

static void *open_bluetooth(const char *address, unsigned int rate)
{
    char name[80];
    snprintf(name, sizeof(name), "bluealsa:SRV=org.bluealsa,DEV=%s,PROFILE=a2dp", address);
    if (!load_alsa())
        return NULL;

    int result = -EINVAL;
    for (unsigned int attempt = 0; attempt < BT_OPEN_ATTEMPTS; ++attempt) {
        void *pcm = NULL;
        result = alsa.pcm_open(&pcm, name, ALSA_STREAM_PLAYBACK, 0);
        if (result == 0) {
            // 蓝牙编码器决定收 16 位还是 32 位，pcm.bluealsa 外层的 plug 会做换算。
            result = alsa.pcm_set_params(pcm, ALSA_FORMAT_S32_LE, ALSA_ACCESS_RW_INTERLEAVED,
                                         CHANNELS, rate, 1, BT_LATENCY_US);
            if (result == 0) {
                fprintf(stderr, "Audio output: Bluetooth %s\n", address);
                return pcm;
            }
            fprintf(stderr, "Configure Bluetooth PCM at %u Hz: %s\n", rate, strerror(-result));
            alsa.pcm_close(pcm);
            return NULL;
        }
        usleep(BT_OPEN_DELAY_US);
    }
    fprintf(stderr, "Open Bluetooth PCM at %u Hz: %s\n", rate, strerror(-result));
    return NULL;
}

static struct pcm *open_local(unsigned int rate)
{
    struct pcm_config config = {
        .channels = CHANNELS,
        .rate = rate,
        .period_size = rate / 50,
        .period_count = 4,
        .format = PCM_FORMAT_S32_LE,
        .start_threshold = 1,
    };
    struct pcm *pcm = pcm_open(local_card, local_device, PCM_OUT, &config);
    if (pcm && pcm_is_ready(pcm)) {
        fprintf(stderr, "Audio output: hw:%u,%u\n", local_card, local_device);
        return pcm;
    }
    fprintf(stderr, "Open hw:%u,%u at %u Hz: %s\n", local_card, local_device, rate,
            pcm ? pcm_get_error(pcm) : "out of memory");
    if (pcm)
        pcm_close(pcm);
    return NULL;
}

static int write_local(audio_out *out, const int32_t *frames, unsigned int count)
{
    while (count) {
        int written = pcm_writei(out->local, frames, count);
        if (written < 0) {
            fprintf(stderr, "PCM write failed: %s\n", pcm_get_error(out->local));
            return -1;
        }
        // tinyalsa 1.1.1 在首次阻塞写成功后返回 0，此时整块已经交给内核。
        if (written == 0)
            return 0;
        if ((unsigned int)written > count)
            return -1;
        frames += written * CHANNELS;
        count -= (unsigned int)written;
    }
    return 0;
}

static int write_bluetooth(audio_out *out, const int32_t *frames, unsigned int count)
{
    unsigned int retries = 0;
    while (count) {
        long written = alsa.pcm_writei(out->remote, frames, count);
        if (written < 0) {
            // 耳机刚连上时 A2DP 流可能还没启动，-EPIPE 会持续一小段时间。
            if ((written == -EPIPE || written == -ESTRPIPE) && retries++ < BT_WRITE_RETRIES) {
                usleep(BT_WRITE_DELAY_US);
                continue;
            }
            fprintf(stderr, "Bluetooth PCM write: %s\n", strerror((int)-written));
            return -1;
        }
        if (written == 0)
            return 0;
        if ((unsigned long)written > count)
            return -1;
        frames += written * CHANNELS;
        count -= (unsigned int)written;
    }
    return 0;
}

static int drain_local(audio_out *out)
{
    int result;
    do {
        result = ioctl(pcm_get_file_descriptor(out->local), SNDRV_PCM_IOCTL_DRAIN);
    } while (result < 0 && errno == EINTR);
    if (result < 0) {
        perror("PCM drain");
        return -1;
    }
    // 放完一个整块后内核停在 RUNNING，stop 一次才能接着写下一次敲击。
    if (pcm_stop(out->local) < 0) {
        fprintf(stderr, "PCM stop failed: %s\n", pcm_get_error(out->local));
        return -1;
    }
    return 0;
}

static int drain_bluetooth(audio_out *out)
{
    // 敲击音只有一块数据，常常没到 snd_pcm_set_params 设的启动阈值。
    // 不先 start 的话 drain 会把整块丢掉，这里补一次，已在播放时返回 -EBADFD。
    alsa.pcm_start(out->remote);
    int result;
    do {
        result = alsa.pcm_drain(out->remote);
    } while (result < 0 && errno == EINTR);
    if (result < 0) {
        fprintf(stderr, "Bluetooth PCM drain: %s\n", strerror(-result));
        return -1;
    }
    return 0;
}

void audio_out_set_bluetooth(const char *address)
{
    if (!address)
        address = "";
    // 同一个地址重连也要换版本号，蓝牙输出失败后才允许再次尝试。
    pthread_mutex_lock(&route_lock);
    snprintf(route_address, sizeof(route_address), "%s", address);
    ++route_version;
    pthread_mutex_unlock(&route_lock);
}

bool audio_out_bluetooth_active(void)
{
    pthread_mutex_lock(&route_lock);
    bool active = route_address[0] != '\0';
    pthread_mutex_unlock(&route_lock);
    return active;
}

unsigned int audio_out_route_version(void)
{
    pthread_mutex_lock(&route_lock);
    unsigned int version = route_version;
    pthread_mutex_unlock(&route_lock);
    return version;
}

void audio_out_set_local(unsigned int card, unsigned int device)
{
    local_card = card;
    local_device = device;
}

audio_out *audio_out_open(unsigned int rate)
{
    audio_out *out = calloc(1, sizeof(*out));
    if (!out)
        return NULL;
    out->rate = rate;

    char address[sizeof(route_address)];
    pthread_mutex_lock(&route_lock);
    memcpy(address, route_address, sizeof(address));
    out->version = route_version;
    bool blocked = blocked_version == route_version;
    pthread_mutex_unlock(&route_lock);

    if (address[0] && !blocked) {
        out->remote = open_bluetooth(address, rate);
        if (out->remote) {
            out->bluetooth = true;
            return out;
        }
        // 链路刚断开时 BlueALSA 的 PCM 可能已经消失，退回本机输出继续发声。
    }
    out->local = open_local(rate);
    if (!out->local) {
        free(out);
        return NULL;
    }
    return out;
}

bool audio_out_is_bluetooth(const audio_out *out)
{
    return out && out->bluetooth;
}

int audio_out_write(audio_out *out, const int32_t *frames, unsigned int count)
{
    if (!out)
        return -1;
    return out->bluetooth ? write_bluetooth(out, frames, count)
                          : write_local(out, frames, count);
}

int audio_out_drain(audio_out *out)
{
    if (!out)
        return -1;
    return out->bluetooth ? drain_bluetooth(out) : drain_local(out);
}

void audio_out_close(audio_out *out)
{
    if (!out)
        return;
    if (out->bluetooth) {
        // 丢弃还没编码的帧，避免退出流程被 A2DP 缓冲拖住。
        alsa.pcm_drop(out->remote);
        alsa.pcm_close(out->remote);
    } else {
        pcm_close(out->local);
    }
    free(out);
}
