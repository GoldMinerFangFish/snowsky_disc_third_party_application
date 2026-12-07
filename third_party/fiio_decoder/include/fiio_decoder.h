#ifndef __FIIO_DECODER_H__
#define __FIIO_DECODER_H__

struct MediaInfo {
	int sampleRate;
	int channels;
	int bitRate;
	int bit_per_sample;
	int duration;
	long picSize;

	char *title;
	char *artist;
	char *album;
	char *style;
	char *album_artist;
	char *data;
	char *disc;
	char *track;

#ifdef MAKE_NEW_FIIO_DECODER
	long lrc_size;
	long cue_size;
	char *lrc;
	char *cue_sheet;
	float replaygain_album_gain;	// dB
	float replaygain_album_peak;	// 峰值
	float replaygain_track_gain;	// dB
	float replaygain_track_peak;	// 峰值
#endif
};

typedef struct resample_t
{
    int sample_rate;
    int bits;
    int channels;
    int frame_size; //处理帧大小
} resample_t;

/*
 * player start
 */
extern void wzInitAllFileHandle(void);

/*
 * player stop
 */
extern void WzCloseAllFileHandle(void);

/*
 * @Description:get file infomation
 * @params in char *fileName - songs path or url
 * @params in char *openMode - result info
 * @params in char *openMode - RESAMPLE(44100)|RESAMPLE48000|RESAMPLE_FFMPEG|DSDTOPCM|M7DSD|DSD660|USBDOP|USBDSD
 * @params in char *suffix - dsd type
 * @params in char *suffix - DSF|DFF|DIFF|DST
 * @params in int target_sample - resample rate when openMode is RESAMPLE_FFMPEG 176400
 * @return:file handler
 */
extern int AudioCodecOpen(char *fileName, char *openMode, char *suffix, int target_sample);

/*
 * @Description:close file
 * @params in int fileHandle - song file handler
 * @return:0 successful
 */
extern int AudioCodecClose(int fileHandle);

/*
 * @Description:play seek
 * @params in int fileHandle - song file handler
 * @params in double position - seek position
 * @return:seek position
 */
extern int AudioCodecSeek(int fileHandle, double position);

/*
 * @Description:read audio data form file handle
 * @params in int fileHandle - song file handler
 * @params out char *buffer - audio data
* @params in int bufferLength - audio data buffer size
 * @return:get audio data size
 */
extern int AudioCodecRead(int fileHandIndex, char *buffer, int bufferLength);

extern int AudioCodecGetPicBytes(char *fileName, char **buf);
extern int GetAudioMediaInfo(char *file_name, struct MediaInfo **media_info);

//旧解码库没有GetAudioMediaInfoSimple接口，需要注意
#ifdef MAKE_NEW_FIIO_DECODER
int AudioCodecSetPicSkipSize(int size);   //设置封面跳过阈值(字节), 打开文件前调用
int AudioCodecGetPicSkipSize(void);       //获取当前封面跳过阈值(字节)
extern int GetAudioMediaInfoSimple(char *file_name, struct MediaInfo **media_info);
extern int AudioCodecGetPicBytesNew(char *file_name, char **buf, int max_size);
extern int AudioCodecResampleInit(resample_t *src, resample_t *dst);
extern void AudioCodecResampleUninit();
extern int AudioCodecResample(resample_t *src, resample_t *dst, unsigned char *in_buf, int in_size, unsigned char *out_buf);
#endif

#endif