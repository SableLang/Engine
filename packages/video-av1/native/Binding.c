// What Sable calls of dav1d: a decoder takes packets and gives pictures, whose
// samples are written where Sable says, with eight bits each.
//
// Av1Picture is that of src/Native/, field for field. One thread at a time uses
// a decoder.

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "dav1d/dav1d.h"

typedef struct Decoder {
    Dav1dContext *context;

    // What was given, until dav1d has room for it.
    Dav1dData packet;
    Dav1dPicture picture;

    // Whether there are no more packets.
    int finished;

    // Whether a picture was asked for since the last packet. Asked once more,
    // dav1d waits for all its threads have, and so for no more than one picture
    // at a time would it use them.
    int asked;
} Decoder;

typedef struct Av1Picture {
    int64_t time;
    int64_t duration;
    int32_t width;
    int32_t height;

    // 0 is of brightness alone, then 4:2:0, 4:2:2 and 4:4:4.
    int32_t layout;
    int32_t bits;
    int32_t matrix;
    int32_t transfer;
    int32_t full;
} Av1Picture;

void *engine_av1_open(int32_t threads, int32_t delay, uint32_t largest) {
    Dav1dSettings settings;
    dav1d_default_settings(&settings);
    settings.n_threads = threads;
    settings.max_frame_delay = delay;
    settings.frame_size_limit = largest;
    settings.all_layers = 0;
    Decoder *decoder = calloc(1, sizeof(Decoder));
    if (decoder && dav1d_open(&decoder->context, &settings) < 0) {
        free(decoder);
        return NULL;
    }

    return decoder;
}

void engine_av1_reset(void *of) {
    Decoder *decoder = of;
    dav1d_data_unref(&decoder->packet);
    dav1d_picture_unref(&decoder->picture);
    dav1d_flush(decoder->context);
    decoder->finished = decoder->asked = 0;
}

void engine_av1_close(void *of) {
    Decoder *decoder = of;
    engine_av1_reset(of);
    dav1d_close(&decoder->context);
    free(decoder);
}

// Copies a packet, of which the one before has to be gone. 0 is that there is
// no memory for it.
int32_t engine_av1_send(void *of, const uint8_t *bytes, int64_t count, int64_t time, int64_t duration) {
    Decoder *decoder = of;
    dav1d_data_unref(&decoder->packet);
    uint8_t *into = dav1d_data_create(&decoder->packet, (size_t)count);
    if (!into) {
        return 0;
    }

    memcpy(into, bytes, (size_t)count);
    decoder->packet.m.timestamp = time;
    decoder->packet.m.duration = duration;
    decoder->finished = 0;
    return 1;
}

void engine_av1_finish(void *of) {
    Decoder *decoder = of;
    decoder->finished = 1;
}

// 1 for a picture, 0 for none before the next packet, -1 for a packet that is
// damaged, -2 for one that is too large or of a kind dav1d does not know, and
// -3 where there is no memory.
int32_t engine_av1_receive(void *of, Av1Picture *found) {
    Decoder *decoder = of;
    int result;
    dav1d_picture_unref(&decoder->picture);
    for (;;) {
        // It takes one only once it is through with the last, and has none of
        // that where it has no picture.
        int waits = 0;
        if (decoder->packet.sz > 0) {
            result = dav1d_send_data(decoder->context, &decoder->packet);
            waits = result == DAV1D_ERR(EAGAIN);
            if (result < 0 && !waits) {
                dav1d_data_unref(&decoder->packet);
                break;
            }

            decoder->asked = 0;
        } else if (decoder->asked && !decoder->finished) {
            return 0;
        }

        const int again = decoder->asked;
        decoder->asked = 1;
        result = dav1d_get_picture(decoder->context, &decoder->picture);
        if (result == 0) {
            const Dav1dPicture *picture = &decoder->picture;
            found->time = picture->m.timestamp;
            found->duration = picture->m.duration;
            found->width = picture->p.w;
            found->height = picture->p.h;
            found->layout = picture->p.layout;
            found->bits = picture->p.bpc;
            found->matrix = picture->seq_hdr->mtrx;
            found->transfer = picture->seq_hdr->trc;
            found->full = picture->seq_hdr->color_range;
            return 1;
        }

        if (result != DAV1D_ERR(EAGAIN)) {
            break;
        }

        // At the end it is asked twice, as the first time it does not wait.
        if (!waits && (!decoder->finished || again)) {
            return 0;
        }
    }

    return result == DAV1D_ERR(ENOMEM) ? -3 : result == DAV1D_ERR(ENOPROTOOPT) || result == DAV1D_ERR(ERANGE) ? -2 : -1;
}

// Writes the picture there is: its planes one after another, with nothing
// between their rows.
void engine_av1_copy(void *of, uint8_t *into) {
    const Dav1dPicture *picture = &((Decoder *)of)->picture;
    const enum Dav1dPixelLayout layout = picture->p.layout;
    for (int plane = 0; plane < (layout == DAV1D_PIXEL_LAYOUT_I400 ? 1 : 3); plane++) {
        const int narrow = plane > 0 && layout != DAV1D_PIXEL_LAYOUT_I444;
        const int low = plane > 0 && layout == DAV1D_PIXEL_LAYOUT_I420;
        const int width = (picture->p.w + narrow) >> narrow;
        const int height = (picture->p.h + low) >> low;
        const ptrdiff_t stride = picture->stride[plane > 0];
        const uint8_t *from = picture->data[plane];
        if (picture->p.bpc == 8) {
            for (int row = 0; row < height; row++, from += stride, into += width) {
                memcpy(into, from, (size_t)width);
            }

            continue;
        }

        const int less = picture->p.bpc - 8;
        const int half = 1 << (less - 1);
        for (int row = 0; row < height; row++, from += stride, into += width) {
            const uint16_t *samples = (const uint16_t *)from;
            for (int column = 0; column < width; column++) {
                const int value = (samples[column] + half) >> less;
                into[column] = (uint8_t)(value > 255 ? 255 : value);
            }
        }
    }
}
