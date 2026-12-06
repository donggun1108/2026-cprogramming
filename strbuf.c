/* 동적 문자열 버퍼: 필요할 때마다 용량을 2배씩 늘린다 */

#include "auth.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

int sb_init(StringBuffer *sb, size_t initial_capacity) {
    if (!sb) return -1;
    if (initial_capacity == 0) initial_capacity = 1024;
    sb->data = (char *)malloc(initial_capacity);
    sb->length = 0;
    sb->capacity = 0;
    if (!sb->data) return -1;
    sb->data[0] = '\0';
    sb->capacity = initial_capacity;
    return 0;
}

int sb_append(StringBuffer *sb, const char *str, size_t len) {
    if (!sb || !sb->data || (!str && len > 0)) return -1;

    /* length + len + 1 오버플로 방지 */
    if (len > SIZE_MAX - sb->length - 1) return -1;
    size_t need = sb->length + len + 1;

    if (need > sb->capacity) {
        size_t new_cap = sb->capacity;
        while (new_cap < need) {
            if (new_cap == 0 || new_cap > SIZE_MAX / 2) {
                new_cap = need;
                break;
            }
            new_cap *= 2;
        }
        char *resized = (char *)realloc(sb->data, new_cap);
        if (!resized) return -1;   /* 실패해도 기존 sb->data는 그대로 유효 */
        sb->data = resized;
        sb->capacity = new_cap;
    }

    if (len > 0) memcpy(sb->data + sb->length, str, len);
    sb->length += len;
    sb->data[sb->length] = '\0';
    return 0;
}

void sb_free(StringBuffer *sb) {
    if (!sb) return;
    free(sb->data);
    sb->data = NULL;
    sb->length = 0;
    sb->capacity = 0;
}
