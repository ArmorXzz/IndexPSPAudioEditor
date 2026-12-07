/*
 * at3dec - tiny ATRAC3+ (RIFF/WAVE) to 16-bit PCM WAV decoder.
 *
 * Built against a stripped-down FFmpeg (LGPL-2.1+, atrac3p decoder only) and
 * used by IndexPSPAudioEditor as its built-in PSPBGM preview backend: the
 * editor ships this binary inside its own resources and extracts it on demand.
 *
 *   at3dec <in.at3|in.wav> <out.wav> [max_frames]
 *
 * FFmpeg is licensed under the LGPL v2.1 or later; see FFMPEG_LICENSE.txt and
 * the source offer documented in the repository README.
 */
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libavutil/samplefmt.h>
#include <libswresample/swresample.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void put32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}
static void put16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

int main(int argc, char** argv) {
    if (argc > 1 && strcmp(argv[1], "--list") == 0) {
        // Machine readable capability list, used by the editor's "Other" tab so
        // the UI can advertise exactly what this build can open.
        const AVInputFormat* f = NULL;
        void* it = NULL;
        int n = 0;
        while ((f = av_demuxer_iterate(&it)) != NULL) {
            if (!f->name) continue;
            printf("%s\n", f->name);
            ++n;
        }
        fprintf(stderr, "%d demuxers\n", n);
        return 0;
    }
    if (argc < 3) {
        fprintf(stderr, "usage: at3dec <in.at3> <out.wav> [max_frames]\n");
        return 2;
    }
    const long long max_frames = (argc > 3) ? atoll(argv[3]) : 0;

    AVFormatContext* fmt = NULL;
    if (avformat_open_input(&fmt, argv[1], NULL, NULL) < 0) {
        fprintf(stderr, "cannot open %s\n", argv[1]);
        return 3;
    }
    if (avformat_find_stream_info(fmt, NULL) < 0) {
        fprintf(stderr, "no stream info\n");
        avformat_close_input(&fmt);
        return 3;
    }
    const int ai = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0);
    if (ai < 0) {
        fprintf(stderr, "no audio stream\n");
        avformat_close_input(&fmt);
        return 3;
    }
    AVStream* st = fmt->streams[ai];
    const AVCodec* dec = avcodec_find_decoder(st->codecpar->codec_id);
    if (!dec) {
        fprintf(stderr, "no decoder for codec id %d\n", (int)st->codecpar->codec_id);
        avformat_close_input(&fmt);
        return 3;
    }
    AVCodecContext* cc = avcodec_alloc_context3(dec);
    if (!cc || avcodec_parameters_to_context(cc, st->codecpar) < 0 ||
        avcodec_open2(cc, dec, NULL) < 0) {
        fprintf(stderr, "cannot open decoder\n");
        avformat_close_input(&fmt);
        return 3;
    }

    // Decode into memory first: the WAV header needs the final length.
    uint8_t* pcm = NULL;
    size_t pcm_len = 0, pcm_cap = 0;
    SwrContext* swr = NULL;
    uint8_t* conv = NULL;
    const int out_rate = cc->sample_rate ? cc->sample_rate : 44100;
    // Keep the source channel count when it is mono or stereo so that exporting
    // a mono effect (most PSP SE banks) does not silently duplicate it; anything
    // wider is downmixed to stereo.
    int out_ch = st->codecpar->ch_layout.nb_channels;
    if (out_ch < 1) out_ch = 1;
    if (out_ch > 2) out_ch = 2;
    int64_t frames_done = 0;

    AVPacket* pkt = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();
    while (av_read_frame(fmt, pkt) >= 0) {
        if (pkt->stream_index != ai) {
            av_packet_unref(pkt);
            continue;
        }
        if (avcodec_send_packet(cc, pkt) < 0) {
            av_packet_unref(pkt);
            continue;
        }
        av_packet_unref(pkt);
        while (avcodec_receive_frame(cc, frame) == 0) {
            if (!swr) {
                AVChannelLayout outl;
                av_channel_layout_default(&outl, out_ch);
                if (swr_alloc_set_opts2(&swr, &outl, AV_SAMPLE_FMT_S16, out_rate,
                                        &frame->ch_layout, (enum AVSampleFormat)frame->format,
                                        frame->sample_rate, 0, NULL) < 0 ||
                    swr_init(swr) < 0) {
                    fprintf(stderr, "resampler init failed\n");
                    return 4;
                }
            }
            const int cap = (int)av_rescale_rnd(
                swr_get_delay(swr, frame->sample_rate) + frame->nb_samples, out_rate,
                frame->sample_rate, AV_ROUND_UP);
            if ((size_t)cap * out_ch * 2 > pcm_cap - pcm_len) {
                size_t need = pcm_len + (size_t)cap * out_ch * 2 + 65536;
                uint8_t* np = (uint8_t*)realloc(pcm, need);
                if (!np) return 5;
                pcm = np;
                pcm_cap = need;
            }
            conv = pcm + pcm_len;
            const int got = swr_convert(swr, &conv, cap, (const uint8_t**)frame->extended_data,
                                        frame->nb_samples);
            if (got > 0) pcm_len += (size_t)got * out_ch * 2;
            frames_done += frame->nb_samples;
            av_frame_unref(frame);
            if (max_frames > 0 && frames_done >= max_frames) break;
        }
        if (max_frames > 0 && frames_done >= max_frames) break;
    }
    av_packet_free(&pkt);
    av_frame_free(&frame);

    if (max_frames > 0) {
        const size_t want = (size_t)max_frames * out_ch * 2;
        if (pcm_len > want) pcm_len = want;
    }

    FILE* f = fopen(argv[2], "wb");
    if (!f) {
        fprintf(stderr, "cannot write %s\n", argv[2]);
        return 6;
    }
    uint8_t hdr[44];
    memcpy(hdr, "RIFF", 4);
    put32(hdr + 4, (uint32_t)(36 + pcm_len));
    memcpy(hdr + 8, "WAVEfmt ", 8);
    put32(hdr + 16, 16);
    put16(hdr + 20, 1);              // PCM
    put16(hdr + 22, (uint16_t)out_ch);
    put32(hdr + 24, (uint32_t)out_rate);
    put32(hdr + 28, (uint32_t)(out_rate * out_ch * 2));
    put16(hdr + 32, (uint16_t)(out_ch * 2));
    put16(hdr + 34, 16);
    memcpy(hdr + 36, "data", 4);
    put32(hdr + 40, (uint32_t)pcm_len);
    fwrite(hdr, 1, sizeof(hdr), f);
    if (pcm_len) fwrite(pcm, 1, pcm_len, f);
    fclose(f);
    printf("at3dec: %d Hz %d ch, %zu bytes\n", out_rate, out_ch, pcm_len);
    free(pcm);
    if (swr) swr_free(&swr);
    avcodec_free_context(&cc);
    avformat_close_input(&fmt);
    return 0;
}