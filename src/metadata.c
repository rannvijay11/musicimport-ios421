#include "metadata.h"

#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------------- */
/* ID3v1 genre table (0..125)                                                */
/* ------------------------------------------------------------------------- */

static const char *const kGenres[] = {
    "Blues", "Classic Rock", "Country", "Dance", "Disco", "Funk", "Grunge",
    "Hip-Hop", "Jazz", "Metal", "New Age", "Oldies", "Other", "Pop", "R&B",
    "Rap", "Reggae", "Rock", "Techno", "Industrial", "Alternative", "Ska",
    "Death Metal", "Pranks", "Soundtrack", "Euro-Techno", "Ambient",
    "Trip-Hop", "Vocal", "Jazz+Funk", "Fusion", "Trance", "Classical",
    "Instrumental", "Acid", "House", "Game", "Sound Clip", "Gospel", "Noise",
    "Alternative Rock", "Bass", "Soul", "Punk", "Space", "Meditative",
    "Instrumental Pop", "Instrumental Rock", "Ethnic", "Gothic", "Darkwave",
    "Techno-Industrial", "Electronic", "Pop-Folk", "Eurodance", "Dream",
    "Southern Rock", "Comedy", "Cult", "Gangsta", "Top 40", "Christian Rap",
    "Pop/Funk", "Jungle", "Native American", "Cabaret", "New Wave",
    "Psychedelic", "Rave", "Showtunes", "Trailer", "Lo-Fi", "Tribal",
    "Acid Punk", "Acid Jazz", "Polka", "Retro", "Musical", "Rock & Roll",
    "Hard Rock", "Folk", "Folk-Rock", "National Folk", "Swing", "Fast Fusion",
    "Bebop", "Latin", "Revival", "Celtic", "Bluegrass", "Avantgarde",
    "Gothic Rock", "Progressive Rock", "Psychedelic Rock", "Symphonic Rock",
    "Slow Rock", "Big Band", "Chorus", "Easy Listening", "Acoustic", "Humour",
    "Speech", "Chanson", "Opera", "Chamber Music", "Sonata", "Symphony",
    "Booty Bass", "Primus", "Porn Groove", "Satire", "Slow Jam", "Club",
    "Tango", "Samba", "Folklore", "Ballad", "Power Ballad", "Rhythmic Soul",
    "Freestyle", "Duet", "Punk Rock", "Drum Solo", "A capella", "Euro-House",
    "Dance Hall", "Goa", "Drum & Bass", "Club-House", "Hardcore", "Terror",
    "Indie", "BritPop", "Negerpunk", "Polsk Punk", "Beat", "Christian Gangsta",
    "Heavy Metal", "Black Metal", "Crossover", "Contemporary Christian",
    "Christian Rock", "Merengue", "Salsa", "Thrash Metal", "Anime", "JPop",
    "Synthpop"
};

#define GENRE_COUNT ((int)(sizeof(kGenres) / sizeof(kGenres[0])))

/* ------------------------------------------------------------------------- */
/* Small utilities                                                           */
/* ------------------------------------------------------------------------- */

static int mi_ascii_lower(int c)
{
    if (c >= 'A' && c <= 'Z')
        return c - 'A' + 'a';
    return c;
}

static int mi_strcasecmp_ascii(const char *a, const char *b)
{
    while (*a && *b) {
        int ca = mi_ascii_lower((unsigned char)*a);
        int cb = mi_ascii_lower((unsigned char)*b);
        if (ca != cb)
            return ca - cb;
        a++;
        b++;
    }
    return mi_ascii_lower((unsigned char)*a) - mi_ascii_lower((unsigned char)*b);
}

static int mi_strncasecmp_ascii(const char *a, const char *b, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        int ca = mi_ascii_lower((unsigned char)a[i]);
        int cb = mi_ascii_lower((unsigned char)b[i]);
        if (ca != cb)
            return ca - cb;
        if (!a[i])
            return 0;
    }
    return 0;
}

static uint16_t mi_be16(const unsigned char *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static uint32_t mi_be32(const unsigned char *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint64_t mi_be64(const unsigned char *p)
{
    return ((uint64_t)mi_be32(p) << 32) | (uint64_t)mi_be32(p + 4);
}

static uint32_t mi_synchsafe32(const unsigned char *p)
{
    return ((uint32_t)(p[0] & 0x7f) << 21) |
           ((uint32_t)(p[1] & 0x7f) << 14) |
           ((uint32_t)(p[2] & 0x7f) << 7) |
           (uint32_t)(p[3] & 0x7f);
}

static void mi_set_string(char **dst, char *value)
{
    if (!value)
        return;
    if (value[0] == '\0') {
        free(value);
        return;
    }
    if (*dst) {
        free(value);
        return;
    }
    *dst = value;
}

static void mi_replace_string_if_missing(char **dst, char *value)
{
    mi_set_string(dst, value);
}

static char *mi_strndup_latin1_trimmed(const unsigned char *p, size_t n)
{
    size_t out_len = 0;
    size_t i;
    char *out;
    char *q;

    while (n > 0 && (p[n - 1] == 0 || p[n - 1] == ' ' || p[n - 1] == '\t' ||
                     p[n - 1] == '\r' || p[n - 1] == '\n'))
        n--;
    if (n == 0)
        return NULL;

    /* First pass: determine UTF-8 length. */
    for (i = 0; i < n; i++) {
        unsigned char c = p[i];
        if (c == 0)
            break;
        out_len += (c < 0x80) ? 1 : 2;
    }
    if (out_len == 0)
        return NULL;

    out = (char *)malloc(out_len + 1);
    if (!out)
        return NULL;
    q = out;
    for (i = 0; i < n; i++) {
        unsigned char c = p[i];
        if (c == 0)
            break;
        if (c < 0x80) {
            *q++ = (char)c;
        } else {
            *q++ = (char)(0xc0 | (c >> 6));
            *q++ = (char)(0x80 | (c & 0x3f));
        }
    }
    *q = '\0';
    return out;
}

static char *mi_strndup_utf8_trimmed(const unsigned char *p, size_t n)
{
    size_t out_len;
    char *out;

    while (n > 0 && (p[n - 1] == 0 || p[n - 1] == ' ' || p[n - 1] == '\t' ||
                     p[n - 1] == '\r' || p[n - 1] == '\n'))
        n--;
    out_len = 0;
    while (out_len < n && p[out_len] != 0)
        out_len++;
    if (out_len == 0)
        return NULL;
    out = (char *)malloc(out_len + 1);
    if (!out)
        return NULL;
    memcpy(out, p, out_len);
    out[out_len] = '\0';
    return out;
}

static char *mi_strndup_utf16_trimmed(const unsigned char *p, size_t n,
                                      int default_big_endian)
{
    int little = 0;
    size_t i;
    size_t out_cap;
    size_t out_len = 0;
    char *out;
    uint32_t last_cp = 0;
    size_t last_pos = 0;
    int have_last = 0;

    if (n >= 2 && p[0] == 0xff && p[1] == 0xfe) {
        little = 1;
        p += 2;
        n -= 2;
    } else if (n >= 2 && p[0] == 0xfe && p[1] == 0xff) {
        little = 0;
        p += 2;
        n -= 2;
    } else {
        little = !default_big_endian;
    }

    out_cap = n * 3 + 4;
    if (out_cap < 8)
        out_cap = 8;
    out = (char *)malloc(out_cap);
    if (!out)
        return NULL;

    for (i = 0; i + 1 < n; i += 2) {
        uint32_t u;
        uint32_t cp;
        char tmp[5];
        size_t k;
        if (little)
            u = (uint32_t)p[i] | ((uint32_t)p[i + 1] << 8);
        else
            u = ((uint32_t)p[i] << 8) | (uint32_t)p[i + 1];

        if (u == 0)
            break; /* take first string of a NUL separated list */
        cp = u;
        if (u >= 0xd800 && u <= 0xdbff) {
            if (i + 3 < n) {
                uint32_t u2;
                if (little)
                    u2 = (uint32_t)p[i + 2] | ((uint32_t)p[i + 3] << 8);
                else
                    u2 = ((uint32_t)p[i + 2] << 8) | (uint32_t)p[i + 3];
                if (u2 >= 0xdc00 && u2 <= 0xdfff) {
                    cp = 0x10000 + ((u - 0xd800) << 10) + (u2 - 0xdc00);
                    i += 2;
                } else {
                    cp = 0xfffd;
                }
            } else {
                cp = 0xfffd;
            }
        } else if (u >= 0xdc00 && u <= 0xdfff) {
            cp = 0xfffd;
        }

        if (cp < 0x80) {
            tmp[0] = (char)cp;
            k = 1;
        } else if (cp < 0x800) {
            tmp[0] = (char)(0xc0 | (cp >> 6));
            tmp[1] = (char)(0x80 | (cp & 0x3f));
            k = 2;
        } else if (cp < 0x10000) {
            tmp[0] = (char)(0xe0 | (cp >> 12));
            tmp[1] = (char)(0x80 | ((cp >> 6) & 0x3f));
            tmp[2] = (char)(0x80 | (cp & 0x3f));
            k = 3;
        } else {
            tmp[0] = (char)(0xf0 | (cp >> 18));
            tmp[1] = (char)(0x80 | ((cp >> 12) & 0x3f));
            tmp[2] = (char)(0x80 | ((cp >> 6) & 0x3f));
            tmp[3] = (char)(0x80 | (cp & 0x3f));
            k = 4;
        }
        if (out_len + k + 1 > out_cap) {
            size_t new_cap = (out_len + k + 1) * 2;
            char *new_out = (char *)realloc(out, new_cap);
            if (!new_out) {
                free(out);
                return NULL;
            }
            out = new_out;
            out_cap = new_cap;
        }
        memcpy(out + out_len, tmp, k);
        out_len += k;
        last_cp = cp;
        last_pos = out_len;
        have_last = 1;
    }

    /* Trim trailing spaces/tabs/NUL from the decoded value. */
    while (have_last && out_len > 0) {
        char c = out[out_len - 1];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            out_len--;
            continue;
        }
        break;
    }
    (void)last_cp;
    (void)last_pos;
    out[out_len] = '\0';
    if (out_len == 0) {
        free(out);
        return NULL;
    }
    return out;
}

/* Decode an ID3 text frame payload (first byte is encoding) to UTF-8. */
static char *mi_decode_id3_text(const unsigned char *p, size_t len)
{
    unsigned char enc;
    if (!p || len < 1)
        return NULL;
    enc = p[0];
    p++;
    len--;
    if (len == 0)
        return NULL;
    if (enc == 0)
        return mi_strndup_latin1_trimmed(p, len);
    if (enc == 1)
        return mi_strndup_utf16_trimmed(p, len, 0);
    if (enc == 2)
        return mi_strndup_utf16_trimmed(p, len, 1);
    if (enc == 3)
        return mi_strndup_utf8_trimmed(p, len); /* bytes are already UTF-8 */
    return NULL;
}

static int mi_string_is_digits(const char *s)
{
    if (!s || !*s)
        return 0;
    while (*s) {
        if (*s < '0' || *s > '9')
            return 0;
        s++;
    }
    return 1;
}

static char *mi_copy_string(const char *s)
{
    size_t n;
    char *out;
    if (!s || !*s)
        return NULL;
    n = strlen(s);
    out = (char *)malloc(n + 1);
    if (!out)
        return NULL;
    memcpy(out, s, n + 1);
    return out;
}

static char *mi_normalize_genre(const char *raw)
{
    const char *p = raw;
    char *out;
    int num = 0;
    int have_num = 0;

    if (!raw || !*raw)
        return NULL;

    /* "(17)" or "(17)Rock" */
    if (p[0] == '(') {
        const char *q = p + 1;
        while (*q >= '0' && *q <= '9') {
            if (num < 100000)
                num = num * 10 + (*q - '0');
            have_num = 1;
            q++;
        }
        if (have_num && *q == ')') {
            q++;
            if (*q == '\0') {
                if (num >= 0 && num < GENRE_COUNT)
                    return mi_copy_string(kGenres[num]);
                return mi_copy_string(raw);
            }
            /* "(17)Rock" -> prefer the textual part after the prefix. */
            return mi_copy_string(q);
        }
    }

    if (mi_string_is_digits(raw)) {
        int idx = 0;
        const char *q = raw;
        while (*q >= '0' && *q <= '9') {
            if (idx < 100000)
                idx = idx * 10 + (*q - '0');
            q++;
        }
        if (idx >= 0 && idx < GENRE_COUNT) {
            out = mi_copy_string(kGenres[idx]);
            if (out)
                return out;
        }
    }

    return mi_copy_string(raw);
}

static void mi_parse_int_prefix(const char *s, int *first, int *second)
{
    int a = 0, b = 0;
    int have_a = 0, have_b = 0;
    const char *p = s;
    if (!s)
        return;
    while (*p >= '0' && *p <= '9') {
        a = a * 10 + (*p - '0');
        have_a = 1;
        p++;
    }
    if (*p == '/' || *p == '-') {
        p++;
        while (*p >= '0' && *p <= '9') {
            b = b * 10 + (*p - '0');
            have_b = 1;
            p++;
        }
    }
    if (have_a && first)
        *first = a;
    if (have_b && second)
        *second = b;
}

static void mi_parse_year(const char *s, int *year)
{
    int y = 0;
    int count = 0;
    if (!s)
        return;
    while (*s && count < 4) {
        if (*s >= '0' && *s <= '9') {
            y = y * 10 + (*s - '0');
            count++;
        } else if (count > 0) {
            break;
        }
        s++;
    }
    if (count == 4 && y > 0 && year)
        *year = y;
}

static void mi_set_artwork(mi_metadata *m, const unsigned char *data, size_t size,
                           char type, int front)
{
    char detected = type;
    unsigned char *copy;

    if (!data || size < 4)
        return;
    if (size >= 3 && data[0] == 0xff && data[1] == 0xd8 && data[2] == 0xff)
        detected = 'j';
    else if (size >= 4 && data[0] == 0x89 && data[1] == 0x50 &&
             data[2] == 0x4e && data[3] == 0x47)
        detected = 'p';
    if (detected != 'j' && detected != 'p') {
        if (type == 'j' || type == 'p')
            detected = type;
        else
            return;
    }

    /* Prefer a front cover (APIC picture type 3) over whatever we had. */
    if (m->artwork && !front)
        return;
    if (m->artwork && m->artwork_type == 'j' && detected == 'j' && !front)
        return;

    copy = (unsigned char *)malloc(size);
    if (!copy)
        return;
    memcpy(copy, data, size);
    if (m->artwork)
        free(m->artwork);
    m->artwork = copy;
    m->artwork_size = size;
    m->artwork_type = detected;
}

/* ------------------------------------------------------------------------- */
/* MP3 / ID3                                                                 */
/* ------------------------------------------------------------------------- */

static void mi_parse_apic(mi_metadata *m, const unsigned char *p, size_t len,
                          int v22)
{
    unsigned char enc;
    size_t pos = 1;
    unsigned char pic_type = 0;
    const unsigned char *img;
    size_t img_len;
    char type = 0;

    if (len < 4)
        return;
    enc = p[0];

    if (v22) {
        if (len < 6)
            return;
        if (mi_strncasecmp_ascii((const char *)(p + 1), "PNG", 3) == 0)
            type = 'p';
        else
            type = 'j';
        pos = 4;
    } else {
        /* MIME string, NUL terminated */
        size_t mime_start = pos;
        size_t m;
        while (pos < len && p[pos] != 0)
            pos++;
        if (pos >= len)
            return;
        for (m = mime_start; m + 3 <= pos; m++) {
            if (mi_strncasecmp_ascii((const char *)(p + m), "png", 3) == 0) {
                type = 'p';
                break;
            }
        }
        if (type != 'p')
            type = 'j';
        pos++; /* NUL */
    }
    if (pos >= len)
        return;
    pic_type = p[pos++];

    /* Description: NUL terminated, 2-byte aligned for UTF-16 encodings. */
    if (enc == 1 || enc == 2) {
        while (pos + 1 < len) {
            if (p[pos] == 0 && p[pos + 1] == 0) {
                pos += 2;
                break;
            }
            pos += 2;
        }
    } else {
        while (pos < len && p[pos] != 0)
            pos++;
        if (pos < len)
            pos++;
    }
    if (pos >= len)
        return;
    img = p + pos;
    img_len = len - pos;
    if (len > 0)
        mi_set_artwork(m, img, img_len, type, pic_type == 3);
}

static void mi_handle_id3_frame(mi_metadata *m, const unsigned char *id,
                                const unsigned char *body, size_t len)
{
    int v22 = (id[3] == '\0');
    char idbuf[5];
    if (len == 0)
        return;
    memcpy(idbuf, id, 4);
    idbuf[4] = '\0';

#define ID_IS(four, three) \
    (memcmp(idbuf, (four), 4) == 0 || (v22 && memcmp(idbuf, (three), 3) == 0))

    if (ID_IS("TIT2", "TT2")) {
        mi_replace_string_if_missing(&m->title, mi_decode_id3_text(body, len));
    } else if (ID_IS("TPE1", "TP1")) {
        mi_replace_string_if_missing(&m->artist, mi_decode_id3_text(body, len));
    } else if (ID_IS("TPE2", "TP2")) {
        mi_replace_string_if_missing(&m->album_artist, mi_decode_id3_text(body, len));
    } else if (ID_IS("TALB", "TAL")) {
        mi_replace_string_if_missing(&m->album, mi_decode_id3_text(body, len));
    } else if (ID_IS("TCOM", "TCM")) {
        mi_replace_string_if_missing(&m->composer, mi_decode_id3_text(body, len));
    } else if (ID_IS("TCON", "TCO")) {
        char *raw = mi_decode_id3_text(body, len);
        if (raw) {
            if (!m->genre) {
                char *g = mi_normalize_genre(raw);
                if (g)
                    m->genre = g;
            }
            free(raw);
        }
    } else if (ID_IS("TRCK", "TRK")) {
        char *s = mi_decode_id3_text(body, len);
        if (s) {
            mi_parse_int_prefix(s, &m->track_number, &m->track_count);
            free(s);
        }
    } else if (ID_IS("TPOS", "TPA")) {
        char *s = mi_decode_id3_text(body, len);
        if (s) {
            mi_parse_int_prefix(s, &m->disc_number, &m->disc_count);
            free(s);
        }
    } else if (ID_IS("TYER", "TYE") || memcmp(idbuf, "TDRC", 4) == 0 ||
               memcmp(idbuf, "TDRL", 4) == 0) {
        char *s = mi_decode_id3_text(body, len);
        if (s) {
            if (m->year == 0)
                mi_parse_year(s, &m->year);
            free(s);
        }
    } else if (ID_IS("TCMP", "TCP")) {
        char *s = mi_decode_id3_text(body, len);
        if (s) {
            if (s[0] == '1' || mi_strcasecmp_ascii(s, "true") == 0)
                m->compilation = 1;
            free(s);
        }
    } else if (ID_IS("TLEN", "TLE")) {
        char *s = mi_decode_id3_text(body, len);
        if (s) {
            uint64_t v = 0;
            const char *q = s;
            while (*q >= '0' && *q <= '9') {
                v = v * 10 + (uint64_t)(*q - '0');
                q++;
            }
            if (q != s && m->duration_ms == 0)
                m->duration_ms = v;
            free(s);
        }
    } else if (memcmp(idbuf, "APIC", 4) == 0 || (v22 && memcmp(idbuf, "PIC", 3) == 0)) {
        mi_parse_apic(m, body, len, v22);
    }
#undef ID_IS
}

static int mi_id3_frame_id_ok(const unsigned char *id, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        unsigned char c = id[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')))
            return 0;
    }
    return 1;
}

static unsigned char *mi_unsync_copy(const unsigned char *p, size_t len,
                                     size_t *out_len)
{
    unsigned char *out = (unsigned char *)malloc(len ? len : 1);
    size_t i, o = 0;
    if (!out)
        return NULL;
    for (i = 0; i < len; i++) {
        out[o++] = p[i];
        if (p[i] == 0xff && i + 1 < len && p[i + 1] == 0x00)
            i++;
    }
    *out_len = o;
    return out;
}

static size_t mi_parse_id3v2(mi_metadata *m, const unsigned char *data, size_t len)
{
    unsigned char major, flags;
    uint32_t body_size;
    size_t total, body_off, body_len;
    const unsigned char *body;
    unsigned char *unsynced = NULL;
    size_t pos = 0;

    if (len < 10)
        return 0;
    if (memcmp(data, "ID3", 3) != 0)
        return 0;
    major = data[3];
    if (major < 2 || major > 4)
        return 0;
    flags = data[5];
    if ((data[6] | data[7] | data[8] | data[9]) & 0x80)
        return 0;
    body_size = mi_synchsafe32(data + 6);
    total = 10 + (size_t)body_size;
    if (flags & 0x10)
        total += 10; /* footer present in v2.4 */
    if (total > len)
        total = len;
    body_off = 10;
    body_len = (body_size < len - body_off) ? (size_t)body_size : (len - body_off);
    body = data + body_off;

    if (flags & 0x80) {
        size_t ulen = 0;
        unsynced = mi_unsync_copy(body, body_len, &ulen);
        if (unsynced) {
            body = unsynced;
            body_len = ulen;
        }
    }

    /* Skip extended header. */
    if (flags & 0x40) {
        if (major == 3 && body_len >= 4) {
            uint32_t ext = mi_be32(body);
            size_t skip = 4 + (size_t)ext;
            if (skip <= body_len) {
                body += skip;
                body_len -= skip;
            }
        } else if (major == 4 && body_len >= 4) {
            uint32_t ext = mi_synchsafe32(body);
            if (ext >= 4 && ext <= body_len) {
                body += ext;
                body_len -= ext;
            }
        }
    }

    if (major == 2) {
        while (pos + 6 <= body_len) {
            const unsigned char *id = body + pos;
            uint32_t fsize = ((uint32_t)body[pos + 3] << 16) |
                             ((uint32_t)body[pos + 4] << 8) |
                             (uint32_t)body[pos + 5];
            pos += 6;
            if (!mi_id3_frame_id_ok(id, 3))
                break;
            if (fsize == 0 || pos + fsize > body_len)
                break;
            /* v2.2 frame ids are 3 chars; helper compares with NUL padding. */
            {
                char idbuf[5];
                idbuf[0] = (char)id[0];
                idbuf[1] = (char)id[1];
                idbuf[2] = (char)id[2];
                idbuf[3] = '\0';
                idbuf[4] = '\0';
                mi_handle_id3_frame(m, (const unsigned char *)idbuf, body + pos, fsize);
            }
            pos += fsize;
        }
    } else {
        while (pos + 10 <= body_len) {
            const unsigned char *id = body + pos;
            uint32_t fsize;
            unsigned char f1, f2;
            const unsigned char *fbody;
            size_t flen;
            unsigned char *frame_unsynced = NULL;

            if (!mi_id3_frame_id_ok(id, 4))
                break;
            if (major == 4)
                fsize = mi_synchsafe32(body + pos + 4);
            else
                fsize = mi_be32(body + pos + 4);
            f1 = body[pos + 8];
            f2 = body[pos + 9];
            pos += 10;
            if (fsize == 0 || pos + fsize > body_len)
                break;
            fbody = body + pos;
            flen = fsize;
            pos += fsize;

            if (major == 3) {
                int skip = 0;
                if (f2 & 0xc0) /* compression or encryption */
                    continue;
                if (f2 & 0x20) /* grouping */
                    skip += 1;
                if ((size_t)skip > flen)
                    continue;
                fbody += skip;
                flen -= (size_t)skip;
            } else {
                int skip = 0;
                if (f2 & 0x0c) /* compression or encryption */
                    continue;
                if (f2 & 0x40) /* grouping */
                    skip += 1;
                if (f2 & 0x01) /* data length indicator */
                    skip += 4;
                if ((size_t)skip > flen)
                    continue;
                fbody += skip;
                flen -= (size_t)skip;
                if (f2 & 0x02) {
                    size_t ulen = 0;
                    frame_unsynced = mi_unsync_copy(fbody, flen, &ulen);
                    if (frame_unsynced) {
                        fbody = frame_unsynced;
                        flen = ulen;
                    }
                }
            }
            (void)f1;
            mi_handle_id3_frame(m, id, fbody, flen);
            if (frame_unsynced)
                free(frame_unsynced);
        }
    }

    if (unsynced)
        free(unsynced);
    return total;
}

static void mi_parse_id3v1(mi_metadata *m, const unsigned char *data, size_t len)
{
    const unsigned char *p;
    char *s;

    if (len < 128)
        return;
    p = data + len - 128;
    if (memcmp(p, "TAG", 3) != 0)
        return;

    s = mi_strndup_latin1_trimmed(p + 3, 30);
    if (s)
        mi_replace_string_if_missing(&m->title, s);
    s = mi_strndup_latin1_trimmed(p + 33, 30);
    if (s)
        mi_replace_string_if_missing(&m->artist, s);
    s = mi_strndup_latin1_trimmed(p + 63, 30);
    if (s)
        mi_replace_string_if_missing(&m->album, s);
    s = mi_strndup_latin1_trimmed(p + 93, 4);
    if (s) {
        if (m->year == 0)
            mi_parse_year(s, &m->year);
        free(s);
    }
    if (p[125] == 0 && p[126] != 0) {
        if (!m->track_number)
            m->track_number = p[126];
    }
    if (p[127] < 255U) {
        int idx = (int)p[127];
        if (!m->genre && idx >= 0 && idx < GENRE_COUNT) {
            m->genre = mi_copy_string(kGenres[idx]);
        }
    }
}

static int mi_mp3_header_valid(const unsigned char *p, size_t avail,
                               int *bitrate_kbps, int *sample_rate,
                               int *channels, int *samples_per_frame,
                               int *frame_len, int *is_layer1)
{
    unsigned char b0, b1, b2, b3;
    int version;
    int layer; /* 1, 2, 3 */
    int br_idx, sr_idx, padding;
    int br, sr, spf, flen;
    static const int br_mpeg1_l1[16] = {0, 32, 64, 96, 128, 160, 192, 224, 256, 288, 320, 352, 384, 416, 448, 0};
    static const int br_mpeg1_l2[16] = {0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384, 0};
    static const int br_mpeg1_l3[16] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0};
    static const int br_mpeg25_l1[16] = {0, 32, 48, 56, 64, 80, 96, 112, 128, 144, 160, 176, 192, 224, 256, 0};
    static const int br_mpeg25_l23[16] = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0};
    static const int sr_mpeg1[4] = {44100, 48000, 32000, 0};
    static const int sr_mpeg2[4] = {22050, 24000, 16000, 0};
    static const int sr_mpeg25[4] = {11025, 12000, 8000, 0};

    if (avail < 4)
        return 0;
    b0 = p[0]; b1 = p[1]; b2 = p[2]; b3 = p[3];
    if (b0 != 0xff || (b1 & 0xe0) != 0xe0)
        return 0;
    version = (b1 >> 3) & 3;
    if (version == 1)
        return 0;
    {
        int lbits = (b1 >> 1) & 3;
        if (lbits == 0)
            return 0;
        layer = (lbits == 1) ? 3 : (lbits == 2) ? 2 : 1;
    }
    br_idx = (b2 >> 4) & 0x0f;
    sr_idx = (b2 >> 2) & 3;
    padding = (b2 >> 1) & 1;
    if (br_idx == 0 || br_idx == 15 || sr_idx == 3)
        return 0;

    if (version == 3) {
        sr = sr_mpeg1[sr_idx];
        br = (layer == 1) ? br_mpeg1_l1[br_idx] :
             (layer == 2) ? br_mpeg1_l2[br_idx] : br_mpeg1_l3[br_idx];
    } else {
        sr = (version == 2) ? sr_mpeg2[sr_idx] : sr_mpeg25[sr_idx];
        br = (layer == 1) ? br_mpeg25_l1[br_idx] : br_mpeg25_l23[br_idx];
    }
    if (br <= 0 || sr <= 0)
        return 0;

    if (layer == 1) {
        spf = 384;
        flen = (12 * br * 1000 / sr + padding) * 4;
    } else if (layer == 2) {
        spf = 1152;
        flen = (144 * br * 1000 / sr) + padding;
    } else {
        spf = (version == 3) ? 1152 : 576;
        flen = ((spf / 8) * br * 1000 / sr) + padding;
    }
    if (flen < 4)
        return 0;
    if (bitrate_kbps) *bitrate_kbps = br;
    if (sample_rate) *sample_rate = sr;
    if (channels) *channels = ((b3 >> 6) & 3) == 3 ? 1 : 2;
    if (samples_per_frame) *samples_per_frame = spf;
    if (frame_len) *frame_len = flen;
    if (is_layer1) *is_layer1 = (layer == 1);
    return 1;
}

static uint64_t mi_mp3_duration_ms(const unsigned char *data, size_t len,
                                   size_t audio_start, int has_id3v1)
{
    size_t pos = audio_start;
    size_t limit = len;
    int br = 0, sr = 0, ch = 0, spf = 0, flen = 0, is_l1 = 0;

    if (has_id3v1 && limit >= 128)
        limit -= 128;
    if (limit <= audio_start + 4)
        return 0;

    /* Look for a plausible first frame. */
    {
        size_t scan_end = audio_start + 1024 * 1024;
        if (scan_end > limit)
            scan_end = limit;
        while (pos + 4 <= scan_end) {
            if (mi_mp3_header_valid(data + pos, limit - pos, &br, &sr, &ch, &spf,
                                    &flen, &is_l1)) {
                if (pos + (size_t)flen + 4 <= limit) {
                    int br2, sr2, ch2, spf2, flen2, l12;
                    if (mi_mp3_header_valid(data + pos + (size_t)flen,
                                            limit - (pos + (size_t)flen),
                                            &br2, &sr2, &ch2, &spf2, &flen2, &l12)) {
                        break;
                    }
                    pos++;
                    continue;
                }
                break;
            }
            pos++;
        }
        if (pos + 4 > scan_end)
            return 0;
    }

    /* Check for Xing/Info VBR header. */
    {
        size_t side = (spf == 1152) ? (ch == 1 ? 17 : 32) : (ch == 1 ? 9 : 17);
        size_t xoff = pos + 4 + side;
        if (xoff + 12 <= limit &&
            (memcmp(data + xoff, "Xing", 4) == 0 ||
             memcmp(data + xoff, "Info", 4) == 0)) {
            uint32_t flags = mi_be32(data + xoff + 4);
            if (flags & 1) {
                uint32_t frames = mi_be32(data + xoff + 8);
                if (frames > 0 && sr > 0) {
                    uint64_t total_samples = (uint64_t)frames * (uint64_t)spf;
                    return (total_samples * 1000ULL) / (uint64_t)sr;
                }
            }
        }
    }

    /* CBR estimate. */
    if (br > 0) {
        size_t audio_bytes = (limit > pos) ? limit - pos : 0;
        /* Subtract one ID3v2 tag if there is one at start; audio_start already
         * points past it, but pos may be later due to scanning. */
        uint64_t bits = (uint64_t)audio_bytes * 8ULL;
        return bits / (uint64_t)br; /* kbps == bits per millisecond */
    }
    return 0;
}

static int mi_parse_mp3(const unsigned char *data, size_t len, mi_metadata *m)
{
    size_t id3_size = 0;
    int has_id3v1 = 0;

    if (len < 4)
        return -1;
    if (memcmp(data, "ID3", 3) == 0)
        id3_size = mi_parse_id3v2(m, data, len);

    if (len >= 128 && memcmp(data + len - 128, "TAG", 3) == 0) {
        has_id3v1 = 1;
        mi_parse_id3v1(m, data, len);
    }

    /* Validate that there is at least one MPEG audio frame, unless the file
     * consists only of tags (some tiny test fixtures). */
    {
        size_t start = id3_size;
        size_t limit = len - (has_id3v1 ? 128 : 0);
        size_t i;
        int found = 0;
        if (start < limit) {
            size_t scan_end = start + 1024 * 1024;
            if (scan_end > limit)
                scan_end = limit;
            for (i = start; i + 4 <= scan_end; i++) {
                if (mi_mp3_header_valid(data + i, limit - i, NULL, NULL, NULL,
                                        NULL, NULL, NULL)) {
                    found = 1;
                    break;
                }
            }
        }
        if (!found && id3_size == 0)
            return -1;
    }

    if (m->duration_ms == 0)
        m->duration_ms = mi_mp3_duration_ms(data, len, id3_size, has_id3v1);
    memcpy(m->format, "mp3", 4);
    return 0;
}

/* ------------------------------------------------------------------------- */
/* MP4 / M4A                                                                 */
/* ------------------------------------------------------------------------- */

typedef struct mi_atom {
    uint32_t type;
    const unsigned char *data;
    size_t len;
} mi_atom;

static int mi_next_atom(const unsigned char **cursor, const unsigned char *end,
                        mi_atom *out)
{
    const unsigned char *p = *cursor;
    uint64_t size;
    size_t header = 8;
    uint32_t type;

    if (p + 8 > end)
        return 0;
    size = mi_be32(p);
    type = mi_be32(p + 4);
    if (size == 1) {
        if (p + 16 > end)
            return 0;
        size = mi_be64(p + 8);
        header = 16;
    } else if (size == 0) {
        size = (uint64_t)(end - p);
    }
    if (size < header || size > (uint64_t)(end - p))
        return 0;

    out->type = type;
    out->data = p + header;
    out->len = (size_t)(size - header);
    *cursor = p + (size_t)size;
    return 1;
}

static char *mi_mp4_text(const unsigned char *p, size_t len, uint32_t data_type)
{
    if (len == 0)
        return NULL;
    if (data_type == 2)
        return mi_strndup_utf16_trimmed(p, len, 1);
    return mi_strndup_utf8_trimmed(p, len);
}

static void mi_parse_mp4_ilst_item(mi_metadata *m, uint32_t type,
                                   const unsigned char *payload, size_t len)
{
    /* payload points at the atom's content (e.g. contents of \xa9nam). */
    const unsigned char *cursor = payload;
    const unsigned char *end = payload + len;
    mi_atom child;

    while (mi_next_atom(&cursor, end, &child)) {
        uint32_t data_type;
        const unsigned char *p;
        size_t plen;
        char *s;

        if (child.type != 0x64617461) /* 'data' */
            continue;
        if (child.len < 8)
            continue;
        data_type = mi_be32(child.data);
        p = child.data + 8;
        plen = child.len - 8;
        if (plen == 0)
            continue;

        if (type == 0xa96e616d) { /* (c)nam */
            s = mi_mp4_text(p, plen, data_type);
            mi_replace_string_if_missing(&m->title, s);
        } else if (type == 0xa9415254) { /* (c)ART */
            s = mi_mp4_text(p, plen, data_type);
            mi_replace_string_if_missing(&m->artist, s);
        } else if (type == 0x61415254) { /* aART */
            s = mi_mp4_text(p, plen, data_type);
            mi_replace_string_if_missing(&m->album_artist, s);
        } else if (type == 0xa9616c62) { /* (c)alb */
            s = mi_mp4_text(p, plen, data_type);
            mi_replace_string_if_missing(&m->album, s);
        } else if (type == 0xa9777274) { /* (c)wrt */
            s = mi_mp4_text(p, plen, data_type);
            mi_replace_string_if_missing(&m->composer, s);
        } else if (type == 0xa967656e) { /* (c)gen */
            s = mi_mp4_text(p, plen, data_type);
            if (s && !m->genre) {
                m->genre = mi_normalize_genre(s);
                if (!m->genre)
                    m->genre = s;
                else
                    free(s);
            } else if (s) {
                free(s);
            }
        } else if (type == 0xa9646179) { /* (c)day */
            s = mi_mp4_text(p, plen, data_type);
            if (s) {
                if (m->year == 0)
                    mi_parse_year(s, &m->year);
                free(s);
            }
        } else if (type == 0x74726b6e) { /* trkn */
            if (plen >= 6) {
                m->track_number = mi_be16(p + 2);
                m->track_count = mi_be16(p + 4);
            } else if (plen >= 4) {
                m->track_number = mi_be16(p + 2);
            }
        } else if (type == 0x6469736b) { /* disk */
            if (plen >= 6) {
                m->disc_number = mi_be16(p + 2);
                m->disc_count = mi_be16(p + 4);
            } else if (plen >= 4) {
                m->disc_number = mi_be16(p + 2);
            }
        } else if (type == 0x6370696c) { /* cpil */
            if (p[0])
                m->compilation = 1;
        } else if (type == 0x72746e67) { /* rtng */
            if (p[0] == 4)
                m->explicit_rating = 4;
            else if (p[0] == 2)
                m->explicit_rating = 2;
        } else if (type == 0x676e7265) { /* gnre */
            if (plen >= 2 && !m->genre) {
                int idx = (int)mi_be16(p) - 1;
                if (idx >= 0 && idx < GENRE_COUNT)
                    m->genre = mi_copy_string(kGenres[idx]);
            }
        } else if (type == 0x636f7672) { /* covr */
            char art_type = 0;
            if (data_type == 13)
                art_type = 'j';
            else if (data_type == 14)
                art_type = 'p';
            mi_set_artwork(m, p, plen, art_type, 1);
        }
    }
}

static void mi_parse_mp4_ilst(mi_metadata *m, const unsigned char *p, size_t len)
{
    const unsigned char *cursor = p;
    const unsigned char *end = p + len;
    mi_atom item;

    while (mi_next_atom(&cursor, end, &item))
        mi_parse_mp4_ilst_item(m, item.type, item.data, item.len);
}

static void mi_parse_mp4_meta(mi_metadata *m, const unsigned char *p, size_t len)
{
    /* 'meta' is a full box: 4 bytes version/flags before children. Some
     * encoders omit them, so only skip the prefix when it looks like one. */
    if (len < 4)
        return;
    if (p[0] == 0 && p[1] == 0 && p[2] == 0 && p[3] == 0) {
        p += 4;
        len -= 4;
    }
    {
        const unsigned char *cursor = p;
        const unsigned char *end = p + len;
        mi_atom child;
        while (mi_next_atom(&cursor, end, &child)) {
            if (child.type == 0x696c7374) /* ilst */
                mi_parse_mp4_ilst(m, child.data, child.len);
        }
    }
}

static void mi_parse_mp4_udta(mi_metadata *m, const unsigned char *p, size_t len)
{
    const unsigned char *cursor = p;
    const unsigned char *end = p + len;
    mi_atom child;

    while (mi_next_atom(&cursor, end, &child)) {
        if (child.type == 0x6d657461) /* meta */
            mi_parse_mp4_meta(m, child.data, child.len);
    }
}

static void mi_parse_mp4_mvhd(mi_metadata *m, const unsigned char *p, size_t len)
{
    unsigned int version;
    uint32_t timescale;
    uint64_t duration;
    if (len < 20)
        return;
    version = p[0];
    if (version == 1) {
        if (len < 32)
            return;
        timescale = mi_be32(p + 20);
        duration = mi_be64(p + 24);
    } else {
        timescale = mi_be32(p + 12);
        duration = mi_be32(p + 16);
    }
    if (timescale == 0)
        return;
    m->duration_ms = (duration * 1000ULL) / (uint64_t)timescale;
}

static int mi_parse_mp4_moov(mi_metadata *m, const unsigned char *p, size_t len)
{
    const unsigned char *cursor = p;
    const unsigned char *end = p + len;
    mi_atom child;
    int found = 0;

    while (mi_next_atom(&cursor, end, &child)) {
        if (child.type == 0x6d766864) { /* mvhd */
            mi_parse_mp4_mvhd(m, child.data, child.len);
        } else if (child.type == 0x75647461) { /* udta */
            mi_parse_mp4_udta(m, child.data, child.len);
        } else if (child.type == 0x6d657461) { /* meta (rare, without udta) */
            mi_parse_mp4_meta(m, child.data, child.len);
        } else if (child.type == 0x7472616b || child.type == 0x75647461) {
            /* ignore */
        }
        found = 1;
    }
    return found;
}

static int mi_parse_m4a(const unsigned char *data, size_t len, mi_metadata *m)
{
    const unsigned char *cursor = data;
    const unsigned char *end = data + len;
    mi_atom atom;
    int saw_moov = 0;
    int saw_ftyp = 0;

    while (mi_next_atom(&cursor, end, &atom)) {
        if (atom.type == 0x66747970) { /* ftyp */
            saw_ftyp = 1;
        } else if (atom.type == 0x6d6f6f76) { /* moov */
            saw_moov = 1;
            mi_parse_mp4_moov(m, atom.data, atom.len);
        }
    }
    if (!saw_moov && !saw_ftyp)
        return -1;
    if (!saw_moov)
        return -1;
    memcpy(m->format, "m4a", 4);
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Public entry points                                                       */
/* ------------------------------------------------------------------------- */

static int mi_ext_is(const char *ext, const char *want)
{
    if (!ext)
        return 0;
    return mi_strcasecmp_ascii(ext, want) == 0;
}

int mi_parse_metadata(const unsigned char *data, size_t len, const char *ext_hint,
                      mi_metadata *out)
{
    int prefer_m4a = 0;
    int prefer_mp3 = 0;

    if (!out)
        return -1;
    memset(out, 0, sizeof(*out));
    if (!data || len < 4)
        return -1;

    if (ext_hint) {
        const char *e = ext_hint;
        if (*e == '.')
            e++;
        if (mi_ext_is(e, "m4a") || mi_ext_is(e, "mp4") || mi_ext_is(e, "m4b"))
            prefer_m4a = 1;
        else if (mi_ext_is(e, "mp3"))
            prefer_mp3 = 1;
    }

    /* Content sniffing takes priority when it is conclusive. */
    if (len >= 8 && memcmp(data, "ID3", 3) == 0) {
        return mi_parse_mp3(data, len, out);
    }
    if (len >= 8 && mi_be32(data + 4) == 0x66747970) { /* ftyp */
        return mi_parse_m4a(data, len, out);
    }
    if (prefer_m4a) {
        if (mi_parse_m4a(data, len, out) == 0)
            return 0;
        if (mi_parse_mp3(data, len, out) == 0)
            return 0;
        return -1;
    }
    if (prefer_mp3) {
        if (mi_parse_mp3(data, len, out) == 0)
            return 0;
        if (mi_parse_m4a(data, len, out) == 0)
            return 0;
        return -1;
    }

    /* No extension hint: try to find an MP3 frame sync at the start or a
     * plausible MP4 'moov' atom. */
    if (len >= 8 && mi_be32(data + 4) == 0x6d6f6f76) {
        return mi_parse_m4a(data, len, out);
    }
    {
        size_t i;
        size_t n = len < 4096 ? len : 4096;
        for (i = 0; i + 4 <= n; i++) {
            if (mi_mp3_header_valid(data + i, len - i, NULL, NULL, NULL, NULL,
                                    NULL, NULL))
                return mi_parse_mp3(data, len, out);
        }
    }
    if (mi_parse_m4a(data, len, out) == 0)
        return 0;
    if (mi_parse_mp3(data, len, out) == 0)
        return 0;
    return -1;
}

void mi_metadata_free(mi_metadata *m)
{
    if (!m)
        return;
    if (m->title) free(m->title);
    if (m->artist) free(m->artist);
    if (m->album_artist) free(m->album_artist);
    if (m->album) free(m->album);
    if (m->composer) free(m->composer);
    if (m->genre) free(m->genre);
    if (m->artwork) free(m->artwork);
    memset(m, 0, sizeof(*m));
}
