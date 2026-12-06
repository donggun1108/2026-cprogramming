/* 본인확인 3단계 흐름: 세션 획득 -> SMS 요청 -> 인증번호 확인 */

#include "auth.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define URL_SESSION_PAGE "https://sign-service.inicis.com/sample/request.php?reqSvcCd=03"
#define URL_AUTH         "https://sa.inicis.com/auth"
#define URL_SMS_REQUEST  "https://kssa.inicis.com/id/api/request"
#define URL_SMS_RESULT   "https://kssa.inicis.com/api/result"

#define SIGN_ORIGIN      "https://sign-service.inicis.com"
#define SIGN_REFERER     "https://sign-service.inicis.com/"
#define KSSA_ORIGIN      "https://kssa.inicis.com"
#define KSSA_REFERER     "https://kssa.inicis.com/id/request"


/* key=value (value 는 URL 인코딩) 를 '&' 로 이어 붙임 */
static int form_add(StringBuffer *form, const char *key, const char *value) {
    char *enc = url_encode_dup(value ? value : "");
    if (!enc) return -1;

    int rc = 0;
    if (form->length > 0 && sb_append(form, "&", 1) != 0) rc = -1;
    if (rc == 0 && sb_append(form, key, strlen(key)) != 0) rc = -1;
    if (rc == 0 && sb_append(form, "=", 1) != 0) rc = -1;
    if (rc == 0 && sb_append(form, enc, strlen(enc)) != 0) rc = -1;

    free(enc);
    return rc;
}

typedef struct {
    const char *key;
    const char *value;
} FormField;

static int form_add_all(StringBuffer *form, const FormField *fields, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        if (form_add(form, fields[i].key, fields[i].value) != 0) return -1;
    }
    return 0;
}
#define FIELD_COUNT(arr) (sizeof(arr) / sizeof((arr)[0]))

/* SMS 요청 / 확인 두 폼에서 공통으로 쓰는 사용자 정보 */
static int add_identity_fields(StringBuffer *form, const UserInput *user) {
    const FormField fields[] = {
        {"name", user->name},
        {"nation", "local"},
        {"birth", user->birthday},
        {"gender", user->gender},
        {"telecom", user->telecom},
        {"phone", user->phone},
    };
    return form_add_all(form, fields, FIELD_COUNT(fields));
}

/* 두 폼에서 공통으로 쓰는 서비스 정보. di_key 만 폼마다 이름이 다르다 ("DI_CODE" / "di") */
static int add_service_fields(StringBuffer *form, const AuthSession *session, const char *di_key) {
    const FormField head[] = {
        {"isDirect", "false"},
        {"directAgency", ""},
        {"txId", session->tx_id},
        {"reqSvcCd", session->req_svc_cd},
        {"sa_svc_cd", "DB"},
        {"agency", "SMS"},
        {"agencyDisplayName", "KG파이낸셜"},
        {"myOS", "windows"},
        {"myBrowser", "chrome"},
        {"redirectUrl", ""},
        {di_key, ""},
    };
    const FormField tail[] = {
        {"logoUrl", "/resources/images/logo_INICIS.png"},
        {"resultCode", ""},
        {"resultMsg", ""},
        {"schemeURL", ""},
        {"exceptionFlag", ""},
        {"flgFixedUser", "N"},
        {"userHash", ""},
        {"req_url", SIGN_REFERER},
        {"isBlockBack", ""},
        {"genderAndNation", ""},
    };
    if (form_add_all(form, head, FIELD_COUNT(head)) != 0) return -1;
    return form_add_all(form, tail, FIELD_COUNT(tail));
}

static void print_verbose(const char *title, const StringBuffer *buf) {
    if (g_verbose && buf && buf->data) {
        printf("\n[%s]\n%s\n", title, buf->data);
    }
}

/* ---------- 1단계: 세션 정보 획득 ---------- */

AuthStatus flow_fetch_session(AuthSession *session) {
    StringBuffer page = {NULL, 0, 0};
    StringBuffer reply = {NULL, 0, 0};
    StringBuffer form = {NULL, 0, 0};
    AuthStatus status = AUTH_ERR_MEMORY;

    memset(session, 0, sizeof(*session));
    if (sb_init(&page, 8192) != 0 || sb_init(&reply, 8192) != 0 || sb_init(&form, 1024) != 0) {
        goto done;
    }

    status = AUTH_ERR_NETWORK;
    if (http_get_with_cookie(URL_SESSION_PAGE, COOKIE_FILE, &page) != 0) goto done;

    status = AUTH_ERR_PARSE;
    if (extract_input_value_by_name(page.data, "mid", session->mid, sizeof(session->mid)) != 0 ||
        extract_input_value_by_name(page.data, "mTxId", session->m_tx_id, sizeof(session->m_tx_id)) != 0 ||
        extract_input_value_by_name(page.data, "authHash", session->auth_hash, sizeof(session->auth_hash)) != 0) {
        fprintf(stderr, "[오류] 세션 페이지에서 필수 값(mid/mTxId/authHash)을 찾지 못했습니다.\n");
        goto done;
    }
    if (extract_input_value_by_name(page.data, "reqSvcCd", session->req_svc_cd, sizeof(session->req_svc_cd)) != 0) {
        snprintf(session->req_svc_cd, sizeof(session->req_svc_cd), "03");   /* URL 의 파라미터와 동일 */
    }
    /* 민감한 authHash 는 화면에 출력하지 않는다 */
    printf("세션 파라미터 수신 완료 (mid=%s, reqSvcCd=%s, mTxId=%s)\n",
           session->mid, session->req_svc_cd, session->m_tx_id);

    status = AUTH_ERR_MEMORY;
    const FormField fields[] = {
        {"mid", session->mid},
        {"reqSvcCd", session->req_svc_cd},
        {"mTxId", session->m_tx_id},
        {"authHash", session->auth_hash},
        {"flgFixedUser", "N"},
        {"userName", ""},
        {"userPhone", ""},
        {"userBirth", ""},
        {"userHash", ""},
        {"directAgency", ""},
        {"identifier", "통합인증서비스 체험하기 - 본인확인"},
        {"successUrl", "https://sign-service.inicis.com/sample/result.php"},
        {"failUrl", "https://sign-service.inicis.com/sample/result.php"},
    };
    if (form_add_all(&form, fields, FIELD_COUNT(fields)) != 0) goto done;

    status = AUTH_ERR_NETWORK;
    if (http_post_form_with_cookie(URL_AUTH, COOKIE_FILE, "sa.inicis.com",
                                   SIGN_ORIGIN, SIGN_REFERER, 0, form.data, &reply) != 0) {
        goto done;
    }

    status = AUTH_ERR_PARSE;
    if (extract_input_value_by_name(reply.data, "txId", session->tx_id, sizeof(session->tx_id)) != 0) {
        fprintf(stderr, "[오류] 응답에서 txId 를 찾지 못했습니다.\n");
        goto done;
    }
    printf("txId: %s\n", session->tx_id);
    status = AUTH_OK;

done:
    sb_free(&page);
    sb_free(&reply);
    sb_free(&form);
    return status;
}

/* ---------- 2단계: SMS 발송 요청 ---------- */

AuthStatus flow_request_sms(const UserInput *user, const AuthSession *session) {
    StringBuffer reply = {NULL, 0, 0};
    StringBuffer form = {NULL, 0, 0};
    AuthStatus status = AUTH_ERR_MEMORY;

    if (sb_init(&reply, 4096) != 0 || sb_init(&form, 2048) != 0) goto done;

    const FormField terms[] = {
        {"all_check", "on"},
        {"terms_1", "on"}, {"terms_2", "on"}, {"terms_3", "on"},
        {"terms_4", "on"}, {"terms_5", "on"}, {"terms_6", "on"},
    };
    if (add_identity_fields(&form, user) != 0 ||
        form_add_all(&form, terms, FIELD_COUNT(terms)) != 0 ||
        add_service_fields(&form, session, "DI_CODE") != 0) {
        goto done;
    }

    status = AUTH_ERR_NETWORK;
    if (http_post_form_with_cookie(URL_SMS_REQUEST, COOKIE_FILE, "kssa.inicis.com",
                                   KSSA_ORIGIN, KSSA_REFERER, 1, form.data, &reply) != 0) {
        goto done;
    }
    print_verbose("인증요청 응답", &reply);
    printf("인증번호 SMS 발송을 요청했습니다.\n");
    status = AUTH_OK;

done:
    sb_free(&reply);
    sb_free(&form);
    return status;
}

/* ---------- 3단계: 인증번호 확인 ---------- */

AuthStatus flow_verify_sms(const UserInput *user, const AuthSession *session, const char *sms_code) {
    StringBuffer reply = {NULL, 0, 0};
    StringBuffer form = {NULL, 0, 0};
    AuthStatus status = AUTH_ERR_MEMORY;

    if (sb_init(&reply, 4096) != 0 || sb_init(&form, 2048) != 0) goto done;

    if (form_add(&form, "smsVal", sms_code) != 0 ||
        add_identity_fields(&form, user) != 0 ||
        add_service_fields(&form, session, "di") != 0) {
        goto done;
    }

    status = AUTH_ERR_NETWORK;
    if (http_post_form_with_cookie(URL_SMS_RESULT, COOKIE_FILE, "kssa.inicis.com",
                                   KSSA_ORIGIN, KSSA_REFERER, 1, form.data, &reply) != 0) {
        goto done;
    }
    print_verbose("최종 응답", &reply);

    char result_msg[128] = {0};
    status = AUTH_ERR_PARSE;
    if (extract_json_string_value(reply.data, "resultMessage", result_msg, sizeof(result_msg)) != 0) {
        goto done;
    }
    status = (strcmp(result_msg, "성공") == 0) ? AUTH_OK : AUTH_REJECTED;

done:
    sb_free(&reply);
    sb_free(&form);
    return status;
}

/* ---------- 오프라인 시뮬레이션 (--mock) ---------- */

void flow_mock_session(AuthSession *session) {
    memset(session, 0, sizeof(*session));
    snprintf(session->mid, sizeof(session->mid), "MOCK_MID_001");
    snprintf(session->req_svc_cd, sizeof(session->req_svc_cd), "03");
    snprintf(session->m_tx_id, sizeof(session->m_tx_id), "MOCK_MTX_123456");
    snprintf(session->auth_hash, sizeof(session->auth_hash), "MOCK_HASH_ABCDEF");
    snprintf(session->tx_id, sizeof(session->tx_id), "MOCK_TXID_987654");
}

AuthStatus flow_verify_sms_mock(const char *sms_code) {
    return (sms_code && strcmp(sms_code, MOCK_SUCCESS_CODE) == 0) ? AUTH_OK : AUTH_REJECTED;
}
