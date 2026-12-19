#ifndef MI_METADATA_H
#define MI_METADATA_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mi_metadata {
    char *title;
    char *artist;
    char *album_artist;
    char *album;
    char *composer;
    char *genre;

    int track_number;
    int track_count;
    int disc_number;
    int disc_count;
    int year;
    int compilation;
    int explicit_rating; /* 0 = none, 2 = clean, 4 = explicit */

    uint64_t duration_ms;

    unsigned char *artwork;
    size_t artwork_size;
    char artwork_type; /* 'j' = JPEG, 'p' = PNG, 0 = none */

    char format[8]; /* "mp3" or "m4a" */
} mi_metadata;

/* Returns 0 on success, -1 when the buffer is not a supported MP3/M4A file. */
int mi_parse_metadata(const unsigned char *data, size_t len, const char *ext_hint,
                      mi_metadata *out);

void mi_metadata_free(mi_metadata *m);

#ifdef __cplusplus
}
#endif

#endif
