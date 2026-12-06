/* libcurl 기반 HTTP 클라이언트 (쿠키 유지) */

#include "auth.h"
#include <curl/curl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *DEFAULT_UA =
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
    "(KHTML, like Gecko) Chrome/133.0.0.0 Safari/537.36";

/* ---------- CA 인증서 ---------- */

static int file_exists_readable(const char *path) {
    if (!path || path[0] == '\0') return 0;
    FILE *fp = fopen(path, "rb");
    if (!fp) return 0;
    fclose(fp);
    return 1;
}

static void configure_ca_bundle(CURL *curl) {
    const char *env_ca = getenv("CURL_CA_BUNDLE");
    if (env_ca && file_exists_readable(env_ca)) {
        curl_easy_setopt(curl, CURLOPT_CAINFO, env_ca);
        return;
    }
#ifdef _WIN32
    /* Windows(MSYS2 등)에서만 흔한 경로를 순서대로 찾아본다. 그 외 OS는 curl 기본값 사용 */
    static const char *const candidates[] = {
        "C:\\msys64\\ucrt64\\etc\\ssl\\certs\\ca-bundle.crt",
        "C:\\msys64\\usr\\ssl\\certs\\ca-bundle.crt",
        "C:\\msys64\\ucrt64\\etc\\pki\\ca-trust\\extracted\\openssl\\ca-bundle.trust.crt",
        "C:\\Program Files\\Git\\mingw64\\etc\\ssl\\certs\\ca-bundle.crt"
    };
    for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); ++i) {
        if (file_exists_readable(candidates[i])) {
            curl_easy_setopt(curl, CURLOPT_CAINFO, candidates[i]);
            return;
        }
    }
#endif
}

/* ---------- 전역 초기화 ---------- */

int http_global_init(void) {
    return (curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK) ? 0 : -1;
}

void http_global_cleanup(void) {
    curl_global_cleanup();
}

/* ---------- 내부 보조 함수 ---------- */

/* 응답을 StringBuffer 에 쌓는 콜백. 크기 제한을 넘으면 0을 반환해 전송을 중단한다. */
static size_t curl_write_cb(void *contents, size_t size, size_t nmemb, void *userp) {
    if (nmemb != 0 && size > SIZE_MAX / nmemb) return 0;
    size_t total = size * nmemb;
    StringBuffer *sb = (StringBuffer *)userp;
    if (sb->length + total > MAX_RESPONSE_BYTES) return 0;
    if (sb_append(sb, (const char *)contents, total) != 0) return 0;
    return total;
}

static int add_header(struct curl_slist **list, const char *line) {
    struct curl_slist *next = curl_slist_append(*list, line);
    if (!next) return -1;
    *list = next;
    return 0;
}

static int add_header_fmt(struct curl_slist **list, const char *name, const char *value) {
    char buf[512];
    int n = snprintf(buf, sizeof(buf), "%s: %s", name, value);
    if (n < 0 || (size_t)n >= sizeof(buf)) return -1;
    return add_header(list, buf);
}

/* 실패하면 NULL 을 반환하고 이미 만든 목록은 모두 해제한다 */
static struct curl_slist *build_common_headers(
    const char *host_header,
    const char *origin_header,
    const char *referer_header,
    int is_form_post,
    int is_ajax
) {
    struct curl_slist *h = NULL;

#define TRY(expr) do { if ((expr) != 0) goto fail; } while (0)
    TRY(add_header(&h, "Accept-Language: ko-KR,ko;q=0.9,en-US;q=0.8,en;q=0.7"));
    TRY(add_header(&h, "Connection: keep-alive"));

    if (host_header && host_header[0] != '\0')       TRY(add_header_fmt(&h, "Host", host_header));
    if (origin_header && origin_header[0] != '\0')   TRY(add_header_fmt(&h, "Origin", origin_header));
    if (referer_header && referer_header[0] != '\0') TRY(add_header_fmt(&h, "Referer", referer_header));

    if (is_form_post && is_ajax) {
        TRY(add_header(&h, "Accept: application/json, text/javascript, */*; q=0.01"));
        TRY(add_header(&h, "Content-Type: application/x-www-form-urlencoded; charset=UTF-8"));
        TRY(add_header(&h, "X-Requested-With: XMLHttpRequest"));
    } else if (is_form_post) {
        TRY(add_header(&h, "Accept: text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8"));
        TRY(add_header(&h, "Content-Type: application/x-www-form-urlencoded"));
    } else {
        TRY(add_header(&h, "Accept: text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8"));
    }
#undef TRY
    return h;

fail:
    curl_slist_free_all(h);
    return NULL;
}

/*
 * GET / POST 공통 처리. headers 의 소유권을 넘겨받아 항상 이 함수에서 해제한다.
 * post_body 가 NULL 이면 GET.
 */
static int http_perform(const char *label, const char *url, const char *cookie_file,
                        struct curl_slist *headers, const char *post_body, StringBuffer *out) {
    char errbuf[CURL_ERROR_SIZE] = {0};
    int result = -1;

    CURL *curl = curl_easy_init();
    if (!curl) {
        curl_slist_free_all(headers);
        return -1;
    }

    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, DEFAULT_UA);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curl_write_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, out);

    if (post_body) {
        curl_easy_setopt(curl, CURLOPT_POST, 1L);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, post_body);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)strlen(post_body));
    }
    if (cookie_file && cookie_file[0] != '\0') {
        curl_easy_setopt(curl, CURLOPT_COOKIEFILE, cookie_file);
        curl_easy_setopt(curl, CURLOPT_COOKIEJAR, cookie_file);
    }
    configure_ca_bundle(curl);

    CURLcode res = curl_easy_perform(curl);
    long status_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status_code);

    if (res == CURLE_OK && status_code >= 200 && status_code < 300) {
        result = 0;
    } else {
        fprintf(stderr, "[%s 오류] curl=%s%s%s, status=%ld\n", label,
                curl_easy_strerror(res),
                errbuf[0] ? " / " : "", errbuf, status_code);
    }

    curl_easy_cleanup(curl);
    curl_slist_free_all(headers);
    return result;
}

/* ---------- 공개 함수 ---------- */

int http_get_with_cookie(const char *url, const char *cookie_file, StringBuffer *out) {
    if (!url || !out) return -1;

    struct curl_slist *headers = build_common_headers(
        "sign-service.inicis.com", NULL, "https://sign-service.inicis.com/", 0, 0);
    if (!headers) return -1;

    return http_perform("HTTP GET", url, cookie_file, headers, NULL, out);
}

int http_post_form_with_cookie(
    const char *url,
    const char *cookie_file,
    const char *host_header,
    const char *origin_header,
    const char *referer_header,
    int is_ajax,
    const char *form_body,
    StringBuffer *out
) {
    if (!url || !out || !form_body) return -1;

    struct curl_slist *headers = build_common_headers(
        host_header, origin_header, referer_header, 1, is_ajax);
    if (!headers) return -1;

    return http_perform("HTTP POST", url, cookie_file, headers, form_body, out);
}
