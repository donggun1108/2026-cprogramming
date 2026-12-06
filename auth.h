/* 구조체, 상수, 함수 원형 선언 */

#ifndef AUTH_H
#define AUTH_H

#include <stddef.h>

/* ---------- 설정 상수 ---------- */
#define COOKIE_FILE        "inicis_cookies.txt"
#define AUDIT_LOG_FILE     "auth_audit.log"
#define MAX_INPUT_TRIES    3                       /* 항목별 입력 재시도 횟수 */
#define MAX_CODE_ATTEMPTS  3                       /* 인증번호 입력 최대 횟수 */
#define MAX_RESPONSE_BYTES ((size_t)4 * 1024 * 1024) /* 서버 응답 최대 크기 */
#define MOCK_SUCCESS_CODE  "123456"                /* --mock 모드의 성공 번호 */

/* ---------- 자료형 ---------- */
typedef struct {
    char *data;
    size_t length;
    size_t capacity;
} StringBuffer;

typedef struct {
    char telecom[16];
    char name[64];
    char gender[16];
    char birthday[16];
    char phone[32];
} UserInput;

typedef struct {
    char mid[128];
    char req_svc_cd[64];
    char m_tx_id[128];
    char auth_hash[256];
    char tx_id[128];
} AuthSession;

/* 각 단계의 결과 상태 */
typedef enum {
    AUTH_OK = 0,
    AUTH_ERR_INPUT,     /* 입력 오류 / 사용자 취소 */
    AUTH_ERR_NETWORK,   /* HTTP 통신 실패 */
    AUTH_ERR_PARSE,     /* 응답 파싱 실패 */
    AUTH_ERR_MEMORY,    /* 메모리 할당 실패 */
    AUTH_REJECTED       /* 서버가 인증을 거절 (번호 불일치 등) */
} AuthStatus;

/* 입력 검증 함수 포인터 형식 (유효하면 1, 아니면 0) */
typedef int (*validator_fn)(const char *);

/* 전역 옵션: --verbose 일 때 서버 응답 원문을 출력 */
extern int g_verbose;

/* ---------- strbuf.c : 동적 문자열 버퍼 ---------- */
int  sb_init(StringBuffer *sb, size_t initial_capacity);
int  sb_append(StringBuffer *sb, const char *str, size_t len);
void sb_free(StringBuffer *sb);

/* ---------- http_client.c : HTTP 클라이언트 (libcurl) ---------- */
int  http_global_init(void);
void http_global_cleanup(void);
int  http_get_with_cookie(const char *url, const char *cookie_file, StringBuffer *out);
int  http_post_form_with_cookie(
    const char *url,
    const char *cookie_file,
    const char *host_header,
    const char *origin_header,
    const char *referer_header,
    int is_ajax,
    const char *form_body,
    StringBuffer *out
);

/* ---------- parser.c : 파싱 및 URL 인코딩 ---------- */
int   extract_input_value_by_name(const char *html, const char *target_name, char *out, size_t out_size);
int   extract_json_string_value(const char *json_text, const char *key, char *out, size_t out_size);
char *url_encode_dup(const char *src);

/* ---------- util.c : 입력 / 검증 / 로그 ---------- */
void console_init(void);
void trim_newline(char *str);
void trim_spaces(char *str);
void str_to_upper(char *str);
void str_to_lower(char *str);
int  read_line_prompt(const char *prompt, char *buf, size_t size);   /* 0 성공, -1 EOF, -2 길이 초과 */
int  prompt_validated(const char *prompt, const char *err_msg,
                      char *buf, size_t size, validator_fn check, int max_tries);
int  is_valid_telecom(const char *telecom);
int  is_valid_name(const char *name);
int  is_valid_gender(const char *gender);
int  is_valid_birthday(const char *birthday);   /* YYYYMMDD, 실제 존재하는 과거 날짜 */
int  is_valid_phone(const char *phone);         /* 01로 시작하는 10~11자리 */
int  is_valid_sms_code(const char *code);       /* 숫자 4~8자리 */
int  is_digits_only(const char *str, size_t min_len, size_t max_len);
void mask_birthday(const char *birthday, char *out, size_t out_size);
int  append_audit_log(const char *filepath, const UserInput *user, const char *tx_id, const char *status);

/* ---------- auth_flow.c : 인증 단계별 로직 ---------- */
AuthStatus flow_fetch_session(AuthSession *session);
AuthStatus flow_request_sms(const UserInput *user, const AuthSession *session);
AuthStatus flow_verify_sms(const UserInput *user, const AuthSession *session, const char *sms_code);
void       flow_mock_session(AuthSession *session);
AuthStatus flow_verify_sms_mock(const char *sms_code);

#endif
