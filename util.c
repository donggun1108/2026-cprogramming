/* 콘솔 입력, 입력값 검증, 감사 로그 */

#include "auth.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h>
#endif

int g_verbose = 0;

/* Windows 콘솔에서 한글이 깨지지 않도록 UTF-8로 설정 */
void console_init(void) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
}

/* ---------- 문자열 유틸 ---------- */

void trim_newline(char *str) {
    if (!str) return;
    size_t len = strlen(str);
    while (len > 0 && (str[len - 1] == '\n' || str[len - 1] == '\r')) {
        str[--len] = '\0';
    }
}

void trim_spaces(char *str) {
    if (!str) return;
    size_t len = strlen(str);
    while (len > 0 && isspace((unsigned char)str[len - 1])) {
        str[--len] = '\0';
    }
    size_t start = 0;
    while (str[start] != '\0' && isspace((unsigned char)str[start])) ++start;
    if (start > 0) memmove(str, str + start, len - start + 1);
}

void str_to_upper(char *str) {
    if (!str) return;
    for (; *str; ++str) *str = (char)toupper((unsigned char)*str);
}

void str_to_lower(char *str) {
    if (!str) return;
    for (; *str; ++str) *str = (char)tolower((unsigned char)*str);
}

static int equals_ignore_case(const char *a, const char *b) {
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

/* ---------- 입력 ---------- */

/*
 * 한 줄을 읽는다.
 *  0  : 성공
 * -1  : EOF / 입력 오류
 * -2  : 버퍼보다 긴 입력 (남은 글자는 모두 버려 다음 입력에 영향을 주지 않음)
 */
int read_line_prompt(const char *prompt, char *buf, size_t size) {
    if (!buf || size < 2) return -1;
    printf("%s", prompt);
    fflush(stdout);

    if (!fgets(buf, (int)size, stdin)) {
        buf[0] = '\0';
        return -1;
    }

    size_t len = strlen(buf);
    if (len > 0 && buf[len - 1] == '\n') {
        trim_newline(buf);
        return 0;
    }

    /* 개행이 없다 = 입력이 너무 길거나 마지막 줄이다. 남은 글자를 비운다. */
    int overflow = 0;
    int c;
    while ((c = getchar()) != '\n' && c != EOF) {
        overflow = 1;
    }
    trim_newline(buf);
    return overflow ? -2 : 0;
}

/* 검증 함수(함수 포인터)를 통과할 때까지 최대 max_tries번 다시 입력받는다. */
int prompt_validated(const char *prompt, const char *err_msg,
                     char *buf, size_t size, validator_fn check, int max_tries) {
    for (int attempt = 1; attempt <= max_tries; ++attempt) {
        int rc = read_line_prompt(prompt, buf, size);
        if (rc == -1) return -1;
        if (rc == 0) {
            trim_spaces(buf);
            if (check(buf)) return 0;
        }
        fprintf(stderr, "%s (남은 기회: %d회)\n", err_msg, max_tries - attempt);
    }
    return -1;
}

/* ---------- 검증 ---------- */

int is_valid_telecom(const char *telecom) {
    static const char *const valid[] = {"SKT", "KTF", "LGT", "SKR", "KTR", "LGR"};
    if (!telecom) return 0;
    for (size_t i = 0; i < sizeof(valid) / sizeof(valid[0]); ++i) {
        if (equals_ignore_case(telecom, valid[i])) return 1;
    }
    return 0;
}

int is_valid_name(const char *name) {
    if (!name) return 0;
    size_t len = strlen(name);
    if (len == 0 || len >= sizeof(((UserInput *)0)->name)) return 0;
    int has_visible = 0;
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)name[i];
        if (c < 0x20 || c == 0x7F) return 0;   /* 제어문자 금지 */
        if (!isspace(c)) has_visible = 1;
    }
    return has_visible;
}

int is_valid_gender(const char *gender) {
    if (!gender) return 0;
    return equals_ignore_case(gender, "male") || equals_ignore_case(gender, "female");
}

int is_digits_only(const char *str, size_t min_len, size_t max_len) {
    if (!str) return 0;
    size_t len = strlen(str);
    if (len < min_len || len > max_len) return 0;
    for (size_t i = 0; i < len; ++i) {
        if (!isdigit((unsigned char)str[i])) return 0;
    }
    return 1;
}

static int days_in_month(int year, int month) {
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int leap = (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
    if (month == 2 && leap) return 29;
    return days[month - 1];
}

int is_valid_birthday(const char *birthday) {
    if (!is_digits_only(birthday, 8, 8)) return 0;

    int year  = (birthday[0] - '0') * 1000 + (birthday[1] - '0') * 100 +
                (birthday[2] - '0') * 10   + (birthday[3] - '0');
    int month = (birthday[4] - '0') * 10 + (birthday[5] - '0');
    int day   = (birthday[6] - '0') * 10 + (birthday[7] - '0');

    if (year < 1900 || month < 1 || month > 12) return 0;
    if (day < 1 || day > days_in_month(year, month)) return 0;

    /* 미래 날짜 금지 */
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    if (t) {
        long today = (long)(t->tm_year + 1900) * 10000L + (t->tm_mon + 1) * 100L + t->tm_mday;
        long given = (long)year * 10000L + month * 100L + day;
        if (given > today) return 0;
    }
    return 1;
}

int is_valid_phone(const char *phone) {
    return is_digits_only(phone, 10, 11) && phone[0] == '0' && phone[1] == '1';
}

int is_valid_sms_code(const char *code) {
    return is_digits_only(code, 4, 8);
}

/* ---------- 감사 로그 ---------- */

/* 생년월일은 앞 4자리(연도)만 남기고 가린다. 이름/전화번호는 기록하지 않는다. */
void mask_birthday(const char *birthday, char *out, size_t out_size) {
    if (!out || out_size == 0) return;
    out[0] = '\0';
    if (!birthday) return;
    if (strlen(birthday) >= 4) {
        snprintf(out, out_size, "%.4s****", birthday);
    } else {
        snprintf(out, out_size, "****");
    }
}

int append_audit_log(const char *filepath, const UserInput *user, const char *tx_id, const char *status) {
    if (!filepath) return -1;
    FILE *fp = fopen(filepath, "a");
    if (!fp) return -1;

    time_t now = time(NULL);
    struct tm *tm_info = localtime(&now);
    char time_buf[32] = "unknown";
    if (tm_info) {
        strftime(time_buf, sizeof(time_buf), "%Y-%m-%d %H:%M:%S", tm_info);
    }

    char birth_masked[16];
    mask_birthday(user ? user->birthday : NULL, birth_masked, sizeof(birth_masked));

    int rc = fprintf(fp, "[%s] status=%s | telecom=%s | gender=%s | birth=%s | txId=%s\n",
                     time_buf,
                     status ? status : "UNKNOWN",
                     user ? user->telecom : "",
                     user ? user->gender : "",
                     birth_masked,
                     (tx_id && tx_id[0]) ? tx_id : "N/A");
    if (fclose(fp) != 0) return -1;
    return rc < 0 ? -1 : 0;
}
