/*
 * movie.c - the full screen movies (movie.h).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mixer.h"
#include "movie.h"
#include "ogg.h"
#include "platform.h"
#include "theora.h"
#include "vorbis.h"

#define MOVIE_VOICE (MIXER_VOICES - 1)  /* ours: the speech voice, idle while a movie plays */
#define AUDIO_AHEAD_MS 1000             /* ours: the sound decoded ahead of the clock */
#define AUDIO_RING_MS 2500              /* ours: the feed's ring */
#define VIDEO_QUEUE 128                 /* ours: frame packets read ahead for the sound */
#define HEADERS 3

struct packet {
    u8 *data;
    size_t size;
};

struct movie {
    struct ogg_reader ogg;
    struct theora *video;
    struct vorbis_stream *audio;
    u32 video_serial, audio_serial;
    int width, height, fps_num, fps_den;
    int rate, channels;
    struct mixer_feed feed;
    int feeding;                        /* the feed voice is on the mixer */
    struct packet queue[VIDEO_QUEUE];   /* frame packets not decoded yet */
    int queue_first, queue_count;
    int frames;                         /* decoded */
    int eof;
};

/* "INTRO.AVI" -> "intro/INTRO.ogv" */
static void ogv_name(const char *name, char *out, size_t size)
{
    const char *dot = strrchr(name, '.');
    int stem = dot != NULL ? (int)(dot - name) : (int)strlen(name);

    snprintf(out, size, "intro/%.*s.ogv", stem, name);
}

static int open_streams(struct movie *m)
{
    const u8 *vh[HEADERS] = { NULL, NULL, NULL }, *ah[HEADERS] = { NULL, NULL, NULL };
    size_t vs[HEADERS] = { 0, 0, 0 }, as[HEADERS] = { 0, 0, 0 };
    u8 *copies[2 * HEADERS];
    int vn = 0, an = 0, copied = 0, i, ok = 0;
    int has_video = 0, has_audio = 0;

    /* The headers come first: each stream's first packet names it. */
    while ((!has_video || vn < HEADERS) || (has_audio && an < HEADERS)) {
        u32 serial;
        const u8 *data;
        size_t size;
        u8 *copy;

        if (!ogg_next(&m->ogg, &serial, &data, &size) || copied == 2 * HEADERS) {
            break;
        }
        if (!has_video && size > 7 && memcmp(data, "\x80theora", 7) == 0) {
            has_video = 1;
            m->video_serial = serial;
        } else if (!has_audio && size > 7 && memcmp(data, "\x01vorbis", 7) == 0) {
            has_audio = 1;
            m->audio_serial = serial;
        }
        copy = malloc(size > 0 ? size : 1);
        if (copy == NULL) {
            break;
        }
        memcpy(copy, data, size);
        if (has_video && serial == m->video_serial && vn < HEADERS) {
            vh[vn] = copy;
            vs[vn++] = size;
        } else if (has_audio && serial == m->audio_serial && an < HEADERS) {
            ah[an] = copy;
            as[an++] = size;
        } else {
            free(copy);
            continue;
        }
        copies[copied++] = copy;
    }
    if (has_video && vn == HEADERS) {
        m->video = theora_open(vh, vs);
    }
    if (m->video != NULL && has_audio && an == HEADERS) {
        m->audio = vorbis_stream_open(ah[0], as[0], ah[2], as[2]);
    }
    ok = m->video != NULL;
    for (i = 0; i < copied; i++) {
        free(copies[i]);
    }
    return ok;
}

struct movie *movie_open(const char *name)
{
    struct movie *m = calloc(1, sizeof(*m));
    char path[256];

    if (m == NULL) {
        return NULL;
    }
    ogv_name(name, path, sizeof(path));
    if (!ogg_open(&m->ogg, path) || !open_streams(m)) {
        movie_close(m);
        return NULL;
    }
    theora_info(m->video, &m->width, &m->height, &m->fps_num, &m->fps_den);
    if (m->fps_num <= 0 || m->fps_den <= 0) {
        movie_close(m);
        return NULL;
    }
    if (m->audio != NULL) {
        m->rate = vorbis_stream_rate(m->audio);
        m->channels = vorbis_stream_channels(m->audio);
        m->feed.channels = m->channels;
        m->feed.size = (u32)((u64)m->rate * AUDIO_RING_MS / 1000);
        m->feed.ring = malloc(sizeof(s16) * m->feed.size * (u32)m->channels);
        if (m->feed.ring == NULL || m->channels > 2) {
            vorbis_stream_close(m->audio);
            m->audio = NULL;
        } else if (mixer_is_open()) {
            mixer_start_feed(MOVIE_VOICE, &m->feed, m->rate);
            m->feeding = 1;
        }
    }
    slv_log("movie %s: %d x %d, %d/%d frames a second%s\n", path, m->width, m->height, m->fps_num,
            m->fps_den, m->audio != NULL ? ", with sound" : "");
    return m;
}

/* Reads the next packet: a frame's goes to the queue, the sound's to the
 * feed. 0 at the end of the file or with the queue full. */
static int read_one(struct movie *m)
{
    u32 serial;
    const u8 *data;
    size_t size;

    if (m->eof || m->queue_count == VIDEO_QUEUE) {
        return 0;
    }
    if (!ogg_next(&m->ogg, &serial, &data, &size)) {
        m->eof = 1;
        m->feed.ended = 1;
        return 0;
    }
    if (serial == m->video_serial) {
        struct packet *p = &m->queue[(m->queue_first + m->queue_count) % VIDEO_QUEUE];

        p->data = malloc(size > 0 ? size : 1);
        if (p->data == NULL) {
            return 0;
        }
        memcpy(p->data, data, size);
        p->size = size;
        m->queue_count++;
    } else if (m->audio != NULL && serial == m->audio_serial) {
        const s16 *samples;
        int frames;

        if (vorbis_stream_packet(m->audio, data, size, &samples, &frames) && frames > 0) {
            mixer_feed_write(&m->feed, samples, frames);
        }
    }
    return 1;
}

static u32 audio_ms(const struct movie *m, u64 frames)
{
    return (u32)(frames * 1000 / (u64)m->rate);
}

int movie_update(struct movie *m, u32 ms)
{
    int target;

    if (m->feeding) {
        u64 played = mixer_feed_played(&m->feed);

        ms = audio_ms(m, played);
        /* Keep the sound ahead of its clock. */
        while (audio_ms(m, m->feed.written) < ms + AUDIO_AHEAD_MS && read_one(m)) {
        }
    } else if (m->audio != NULL) {
        m->feed.played = m->feed.written;       /* no output: the sound is dropped */
    }
    target = (int)((u64)ms * (u64)m->fps_num / ((u64)m->fps_den * 1000));
    while (m->frames <= target) {
        struct packet *p;

        while (m->queue_count == 0 && read_one(m)) {
        }
        if (m->queue_count == 0) {
            break;
        }
        p = &m->queue[m->queue_first];
        if (!theora_frame(m->video, p->data, p->size)) {
            slv_log("movie: frame %d is damaged\n", m->frames);
        }
        free(p->data);
        m->queue_first = (m->queue_first + 1) % VIDEO_QUEUE;
        m->queue_count--;
        m->frames++;
    }
    return !(m->eof && m->queue_count == 0
             && (!m->feeding || mixer_feed_played(&m->feed) + 1 >= m->feed.written));
}

void movie_draw(const struct movie *m, u8 *rgbx, int width, int height)
{
    int x = (width - m->width) / 2, y = (height - m->height) / 2;

    memset(rgbx, 0, (size_t)width * (size_t)height * 4);
    if (x < 0 || y < 0) {
        return;
    }
    theora_rgbx(m->video, rgbx + ((size_t)y * (size_t)width + (size_t)x) * 4, width * 4);
}

void movie_close(struct movie *m)
{
    if (m == NULL) {
        return;
    }
    if (m->feeding) {
        mixer_end(MOVIE_VOICE);
    }
    while (m->queue_count > 0) {
        free(m->queue[m->queue_first].data);
        m->queue_first = (m->queue_first + 1) % VIDEO_QUEUE;
        m->queue_count--;
    }
    theora_close(m->video);
    vorbis_stream_close(m->audio);
    free(m->feed.ring);
    ogg_close(&m->ogg);
    free(m);
}

int movie_available(const char *name)
{
    char ogv[256], path[1024];

    ogv_name(name, ogv, sizeof(ogv));
    return platform_find_data_file(ogv, path, sizeof(path));
}

int movie_still(const char *name, int frame, const char *path)
{
    struct movie *m = movie_open(name);
    u8 *rgbx;
    FILE *f;
    int i;

    if (m == NULL) {
        slv_fatal("Cannot play %s", name);
    }
    for (i = 0; i <= frame; i++) {
        movie_update(m, (u32)((u64)i * 1000 * (u64)m->fps_den / (u64)m->fps_num));
    }
    rgbx = malloc((size_t)m->width * (size_t)m->height * 4);
    f = fopen(path, "wb");
    if (rgbx == NULL || f == NULL) {
        slv_fatal("Cannot write %s", path);
    }
    theora_rgbx(m->video, rgbx, m->width * 4);
    fprintf(f, "P6\n%d %d\n255\n", m->width, m->height);
    for (i = 0; i < m->width * m->height; i++) {
        fwrite(rgbx + 4 * i, 1, 3, f);
    }
    fclose(f);
    free(rgbx);
    printf("%s: frame %d of %d decoded\n", name, frame, m->frames);
    movie_close(m);
    return 0;
}
