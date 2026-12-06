/* 포인터 탐색과 문자 스캔으로 HTML / JSON 에서 필요한 값을 추출한다 */

#include "auth.h"
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------- 공용 보조 함수 ---------- */

static char *case_strstr(const char *haystack, const char *needle) {
    if (!haystack || !needle) return NULL;
    size_t nlen = strlen(needle);
    if (nlen == 0) return (char *)haystack;

    for (const char *p = haystack; *p != '\0'; ++p) {
        size_t i = 0;
        while (i < nlen && p[i] != '\0' &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            ++i;
        }
        if (i == nlen) return (char *)p;
    }
    return NULL;
}

/* 따옴표 안의 '>' 는 무시하고 태그의 끝('>')을 찾는다 */
static const char *find_tag_end(const char *tag_start) {
    char quote = 0;
    for (const char *p = tag_start; *p != '\0'; ++p) {
        if (quote) {
            if (*p == quote) quote = 0;
        } else if (*p == '"' || *p == '\'') {
            quote = *p;
        } else if (*p == '>') {
            return p;
        }
    }
    return NULL;
}

/* 길이 제한을 두고 복사 (항상 NUL 종료) */
static void copy_truncated(char *out, size_t out_size, const char *src, size_t len) {
    size_t n = (len < out_size - 1) ? len : out_size - 1;
    memcpy(out, src, n);
    out[n] = '\0';
}

/*
 * 태그 [tag_start, tag_end) 안의 속성을 앞에서부터 하나씩 읽으며
 * 이름이 attr_name 과 정확히 일치하는 속성의 값을 꺼낸다.
 * (data-name 이나 다른 속성 값 안의 "name" 에는 속지 않는다)
 */
static int extract_attr_value(const char *tag_start, const char *tag_end,
                              const char *attr_name, char *out, size_t out_size) {
    size_t want_len = strlen(attr_name);
    const char *p = tag_start;

    /* "<input" 같은 태그 이름 건너뛰기 */
    if (p < tag_end && *p == '<') ++p;
    while (p < tag_end && !isspace((unsigned char)*p) && *p != '/') ++p;

    while (p < tag_end) {
        while (p < tag_end && (isspace((unsigned char)*p) || *p == '/')) ++p;
        if (p >= tag_end) break;

        /* 속성 이름 */
        const char *name_start = p;
        while (p < tag_end && !isspace((unsigned char)*p) && *p != '=' && *p != '/') ++p;
        size_t name_len = (size_t)(p - name_start);

        while (p < tag_end && isspace((unsigned char)*p)) ++p;

        /* 속성 값 (없을 수도 있음) */
        const char *val_start = p;
        size_t val_len = 0;
        if (p < tag_end && *p == '=') {
            ++p;
            while (p < tag_end && isspace((unsigned char)*p)) ++p;
            if (p < tag_end && (*p == '"' || *p == '\'')) {
                char quote = *p++;
                val_start = p;
                while (p < tag_end && *p != quote) ++p;
                if (p >= tag_end) return -1;          /* 닫는 따옴표 없음 */
                val_len = (size_t)(p - val_start);
                ++p;
            } else {
                val_start = p;
                while (p < tag_end && !isspace((unsigned char)*p)) ++p;
                val_len = (size_t)(p - val_start);
            }
        } else {
            val_start = p;   /* 값 없는 속성 (예: disabled) */
        }

        if (name_len == want_len && name_len > 0) {
            size_t i = 0;
            while (i < name_len &&
                   tolower((unsigned char)name_start[i]) == tolower((unsigned char)attr_name[i])) {
                ++i;
            }
            if (i == name_len) {
                copy_truncated(out, out_size, val_start, val_len);
                return 0;
            }
        }
    }
    return -1;
}

/* ---------- HTML ---------- */

int extract_input_value_by_name(const char *html, const char *target_name, char *out, size_t out_size) {
    if (!html || !target_name || !out || out_size == 0) return -1;
    out[0] = '\0';

    const char *cursor = html;
    while ((cursor = case_strstr(cursor, "<input")) != NULL) {
        char after = cursor[6];
        if (!(isspace((unsigned char)after) || after == '/' || after == '>')) {
            cursor += 6;      /* <inputfoo 같은 다른 태그 */
            continue;
        }

        const char *tag_end = find_tag_end(cursor);
        if (!tag_end) break;

        char found_name[128] = {0};
        if (extract_attr_value(cursor, tag_end, "name", found_name, sizeof(found_name)) == 0 &&
            strcmp(found_name, target_name) == 0 &&
            extract_attr_value(cursor, tag_end, "value", out, out_size) == 0) {
            return 0;
        }
        cursor = tag_end + 1;
    }
    out[0] = '\0';
    return -1;
}

/* ---------- JSON ---------- */

static int hex4(const char *p, unsigned *value) {
    unsigned v = 0;
    for (int i = 0; i < 4; ++i) {
        if (!isxdigit((unsigned char)p[i])) return -1;
        char c = p[i];
        unsigned d = (c >= '0' && c <= '9') ? (unsigned)(c - '0')
                   : (c >= 'a' && c <= 'f') ? (unsigned)(c - 'a' + 10)
                                            : (unsigned)(c - 'A' + 10);
        v = (v << 4) | d;
    }
    *value = v;
    return 0;
}

static size_t utf8_encode(unsigned cp, char buf[4]) {
    if (cp < 0x80) {
        buf[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        buf[0] = (char)(0xC0 | (cp >> 6));
        buf[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        buf[0] = (char)(0xE0 | (cp >> 12));
        buf[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        buf[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    buf[0] = (char)(0xF0 | (cp >> 18));
    buf[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    buf[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    buf[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

/* 한 글자(최대 4바이트)가 통째로 들어갈 때만 추가해 UTF-8 이 중간에 잘리지 않게 한다 */
static void out_put(char *out, size_t out_size, size_t *idx, const char *bytes, size_t n) {
    if (*idx + n < out_size) {
        memcpy(out + *idx, bytes, n);
        *idx += n;
    }
}

/* p 는 여는 따옴표 바로 다음. 이스케이프(\n, \", \uXXXX 등)를 해석한다. */
static int parse_json_string(const char *p, char *out, size_t out_size) {
    size_t idx = 0;
    while (*p != '\0' && *p != '"') {
        if (*p != '\\') {
            /* UTF-8 한 글자(1~4바이트)를 통째로 복사 */
            unsigned char lead = (unsigned char)*p;
            size_t seq = (lead >= 0xF0) ? 4 : (lead >= 0xE0) ? 3 : (lead >= 0xC0) ? 2 : 1;
            size_t avail = 1;
            while (avail < seq && p[avail] != '\0') ++avail;
            out_put(out, out_size, &idx, p, avail);
            p += avail;
            continue;
        }
        ++p;                                  /* 역슬래시 다음 글자 */
        if (*p == '\0') break;
        char simple = 0;
        switch (*p) {
            case 'n': simple = '\n'; break;
            case 't': simple = '\t'; break;
            case 'r': simple = '\r'; break;
            case 'b': simple = '\b'; break;
            case 'f': simple = '\f'; break;
            case '"': simple = '"';  break;
            case '\\': simple = '\\'; break;
            case '/': simple = '/';  break;
            default: break;
        }
        if (simple) {
            out_put(out, out_size, &idx, &simple, 1);
            ++p;
        } else if (*p == 'u') {
            unsigned cp;
            if (hex4(p + 1, &cp) != 0) break;
            p += 5;
            if (cp >= 0xD800 && cp <= 0xDBFF && p[0] == '\\' && p[1] == 'u') {
                unsigned low;
                if (hex4(p + 2, &low) == 0 && low >= 0xDC00 && low <= 0xDFFF) {
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                    p += 6;
                }
            }
            char enc[4];
            size_t n = utf8_encode(cp, enc);
            out_put(out, out_size, &idx, enc, n);
        } else {
            out_put(out, out_size, &idx, p, 1);   /* 알 수 없는 이스케이프는 그대로 */
            ++p;
        }
    }
    out[idx] = '\0';
    return (*p == '"') ? 0 : -1;
}

int extract_json_string_value(const char *json_text, const char *key, char *out, size_t out_size) {
    if (!json_text || !key || !out || out_size == 0) return -1;
    out[0] = '\0';

    char quoted_key[160];
    int n = snprintf(quoted_key, sizeof(quoted_key), "\"%s\"", key);
    if (n < 0 || (size_t)n >= sizeof(quoted_key)) return -1;

    const char *search = json_text;
    const char *p;
    while ((p = strstr(search, quoted_key)) != NULL) {
        const char *q = p + strlen(quoted_key);
        while (*q && isspace((unsigned char)*q)) ++q;
        if (*q == ':') {
            ++q;
            while (*q && isspace((unsigned char)*q)) ++q;
            if (*q == '"') {
                return parse_json_string(q + 1, out, out_size);
            }
        }
        search = p + 1;   /* 키가 값 안에 들어있던 경우 → 계속 탐색 */
    }
    return -1;
}

/* ---------- URL 인코딩 ---------- */

char *url_encode_dup(const char *src) {
    if (!src) return NULL;
    size_t len = strlen(src);
    if (len > (SIZE_MAX - 1) / 3) return NULL;   /* 크기 계산 오버플로 방지 */

    /* 최악의 경우 1바이트 -> %XX (3바이트) */
    char *encoded = (char *)malloc(len * 3 + 1);
    if (!encoded) return NULL;

    static const char hex[] = "0123456789ABCDEF";
    size_t pos = 0;
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)src[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            encoded[pos++] = (char)c;
        } else if (c == ' ') {
            encoded[pos++] = '+';
        } else {
            encoded[pos++] = '%';
            encoded[pos++] = hex[(c >> 4) & 0x0F];
            encoded[pos++] = hex[c & 0x0F];
        }
    }
    encoded[pos] = '\0';
    return encoded;
}
