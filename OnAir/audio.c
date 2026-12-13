#include <stdint.h>
#include <string.h>
#include "libavcodec/avcodec.h"
#include "libavutil/mem.h"
// The reference decoder is built without assembly DSP.
int ff_get_cpu_flags_x86(void) {
    return 0;
}
static AVCodecContext *ctx;
static int16_t pcm[AVCODEC_MAX_AUDIO_FRAME_SIZE / 2];
static unsigned char buffer[2048 + FF_INPUT_BUFFER_PADDING_SIZE];
void bs_end(void) {
    if (!ctx)
        return;
    if (ctx->codec)
        avcodec_close(ctx);
    av_free(ctx->extradata);
    av_free(ctx);
    ctx = NULL;
}
int bs_init(const uint8_t *asc) {
    bs_end();
    int head = asc[0] * 256 + asc[1], idx = (head >> 7) & 15;
    if ((head >> 11) != 22 || (idx != 3 && idx != 4) || (head & 127) != 17 || asc[4])
        return 0;
    av_log_set_level(AV_LOG_QUIET);
    avcodec_register_all();
    AVCodec *c = avcodec_find_decoder(CODEC_ID_AAC);
    if (!c || !(ctx = avcodec_alloc_context3(c)))
        return 0;
    ctx->extradata = av_mallocz(5 + FF_INPUT_BUFFER_PADDING_SIZE);
    if (!ctx->extradata) {
        bs_end();
        return 0;
    }
    memcpy(ctx->extradata, asc, 5);
    ctx->extradata_size = 5;
    if (avcodec_open(ctx, c) < 0) {
        bs_end();
        return 0;
    }
    return idx == 3 ? 48000 : 44100;
}
const int16_t *bs_run(const uint8_t *src, int length) {
    if (!ctx || length < 8 || length > 2047 || (src[0] * 8 + (src[1] >> 5)) != length)
        return NULL;
    memset(buffer, 0, sizeof buffer);
    memcpy(buffer, src, length);
    AVPacket pkt;
    av_init_packet(&pkt);
    pkt.data = buffer;
    pkt.size = length;
    int size = sizeof pcm;
    if (avcodec_decode_audio3(ctx, pcm, &size, &pkt) != length || size != 4096 || ctx->channels != 2 ||
        ctx->sample_fmt != AV_SAMPLE_FMT_S16)
        return NULL;
    return pcm;
}
