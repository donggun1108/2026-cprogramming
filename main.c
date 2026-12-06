/* 휴대폰 본인확인 클라이언트 - 사용자 입력과 전체 실행 순서를 담당 */

#include "auth.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 프로세스 종료 코드 */
enum { EXIT_AUTH_OK = 0, EXIT_ERROR = 1, EXIT_AUTH_FAILED = 2 };

typedef struct {
    int mock;
    int verbose;
    int show_help;
} Options;

static void print_usage(const char *prog) {
    printf("사용법: %s [--mock] [--verbose] [--help]\n"
           "  --mock     서버에 접속하지 않고 오프라인으로 시뮬레이션 (성공 번호: %s)\n"
           "  --verbose  서버 응답 원문을 출력\n"
           "  --help     이 도움말 출력\n", prog, MOCK_SUCCESS_CODE);
}

static int parse_options(int argc, char **argv, Options *opt) {
    memset(opt, 0, sizeof(*opt));
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--mock") == 0)         opt->mock = 1;
        else if (strcmp(argv[i], "--verbose") == 0) opt->verbose = 1;
        else if (strcmp(argv[i], "--help") == 0)    opt->show_help = 1;
        else {
            fprintf(stderr, "알 수 없는 옵션: %s\n", argv[i]);
            return -1;
        }
    }
    return 0;
}

/* 검증 함수 포인터를 이용해 5개 항목을 같은 방식으로 입력받는다 */
static int collect_user_input(UserInput *user) {
    memset(user, 0, sizeof(*user));

    if (prompt_validated("통신사를 입력해주세요 (SKT/KTF/LGT/SKR/KTR/LGR): ",
                         "잘못된 통신사 코드입니다.",
                         user->telecom, sizeof(user->telecom), is_valid_telecom, MAX_INPUT_TRIES) != 0) return -1;
    str_to_upper(user->telecom);

    if (prompt_validated("이름을 입력해주세요: ",
                         "이름을 올바르게 입력해주세요.",
                         user->name, sizeof(user->name), is_valid_name, MAX_INPUT_TRIES) != 0) return -1;

    if (prompt_validated("성별을 입력해주세요 (male/female): ",
                         "성별은 male 또는 female로 입력해주세요.",
                         user->gender, sizeof(user->gender), is_valid_gender, MAX_INPUT_TRIES) != 0) return -1;
    str_to_lower(user->gender);

    if (prompt_validated("생년월일을 입력해주세요 (예: 19990101): ",
                         "생년월일은 실제 존재하는 날짜를 8자리 숫자로 입력해주세요.",
                         user->birthday, sizeof(user->birthday), is_valid_birthday, MAX_INPUT_TRIES) != 0) return -1;

    if (prompt_validated("전화번호를 입력해주세요 (숫자만, 예: 01012345678): ",
                         "전화번호는 01로 시작하는 10~11자리 숫자로 입력해주세요.",
                         user->phone, sizeof(user->phone), is_valid_phone, MAX_INPUT_TRIES) != 0) return -1;
    return 0;
}

/* 실제 SMS 가 발송되므로 본인 정보인지 반드시 확인받는다 */
static int confirm_consent(int mock) {
    char answer[8];
    const char *msg = mock
        ? "시뮬레이션을 진행할까요? (y/N): "
        : "입력한 정보는 본인 소유이며, 실제 인증 SMS 발송에 동의합니까? (y/N): ";
    if (read_line_prompt(msg, answer, sizeof(answer)) != 0) return 0;
    return answer[0] == 'y' || answer[0] == 'Y';
}

/* 인증번호를 최대 MAX_CODE_ATTEMPTS 번까지 입력받아 확인한다 */
static AuthStatus verify_loop(const Options *opt, const UserInput *user, const AuthSession *session) {
    AuthStatus status = AUTH_REJECTED;
    char sms_code[32];

    for (int attempt = 1; attempt <= MAX_CODE_ATTEMPTS; ++attempt) {
        char prompt[96];
        snprintf(prompt, sizeof(prompt), "인증번호를 입력해주세요 (%d/%d)%s: ",
                 attempt, MAX_CODE_ATTEMPTS, opt->mock ? " [테스트: 123456]" : "");

        if (prompt_validated(prompt, "인증번호는 숫자 4~8자리입니다.",
                             sms_code, sizeof(sms_code), is_valid_sms_code, MAX_INPUT_TRIES) != 0) {
            return AUTH_ERR_INPUT;
        }

        status = opt->mock ? flow_verify_sms_mock(sms_code)
                           : flow_verify_sms(user, session, sms_code);
        if (status == AUTH_OK) return AUTH_OK;
        if (status != AUTH_REJECTED) return status;   /* 네트워크/파싱 오류는 재시도하지 않음 */

        printf("인증번호가 일치하지 않습니다. (남은 기회: %d회)\n", MAX_CODE_ATTEMPTS - attempt);
    }
    return AUTH_REJECTED;
}

static const char *status_text(AuthStatus st) {
    switch (st) {
        case AUTH_OK:           return "SUCCESS";
        case AUTH_REJECTED:     return "FAIL";
        default:                return "ERROR";
    }
}

int main(int argc, char **argv) {
    Options opt;
    if (parse_options(argc, argv, &opt) != 0) {
        print_usage(argv[0]);
        return EXIT_ERROR;
    }
    if (opt.show_help) {
        print_usage(argv[0]);
        return EXIT_AUTH_OK;
    }
    g_verbose = opt.verbose;
    console_init();

    if (opt.mock) {
        printf("[--mock 모드: 오프라인 시뮬레이션 응답을 사용합니다]\n");
    } else {
        printf("※ 실제 본인확인 서버에 접속하며, 입력한 번호로 인증 SMS 가 발송됩니다.\n"
               "  반드시 본인 정보와 본인 번호만 사용하세요.\n");
    }

    UserInput user;
    if (collect_user_input(&user) != 0) {
        fprintf(stderr, "입력이 올바르지 않아 종료합니다.\n");
        return EXIT_ERROR;
    }
    if (!confirm_consent(opt.mock)) {
        printf("취소되었습니다.\n");
        return EXIT_ERROR;
    }

    AuthSession session;
    memset(&session, 0, sizeof(session));
    AuthStatus status;
    int net_ready = 0;

    if (opt.mock) {
        flow_mock_session(&session);
        printf("txId: %s\n", session.tx_id);
        status = AUTH_OK;
    } else {
        if (http_global_init() != 0) {
            fprintf(stderr, "libcurl 초기화 실패\n");
            return EXIT_ERROR;
        }
        net_ready = 1;
        status = flow_fetch_session(&session);
        if (status == AUTH_OK) status = flow_request_sms(&user, &session);
    }

    if (status == AUTH_OK) status = verify_loop(&opt, &user, &session);

    /* 결과 출력과 로그 기록 */
    char log_status[32];
    snprintf(log_status, sizeof(log_status), "%s%s", opt.mock ? "MOCK_" : "", status_text(status));
    if (status == AUTH_OK) {
        printf("본인인증 성공%s\n", opt.mock ? " (MOCK)" : "");
    } else if (status == AUTH_REJECTED) {
        printf("본인인증 실패\n");
    } else {
        fprintf(stderr, "본인인증을 진행하지 못했습니다. (오류 코드 %d)\n", (int)status);
    }
    if (append_audit_log(AUDIT_LOG_FILE, &user, session.tx_id, log_status) != 0) {
        fprintf(stderr, "[경고] 감사 로그를 기록하지 못했습니다.\n");
    }

    /* 정리: 세션 쿠키 파일 삭제, libcurl 종료 */
    if (net_ready) {
        remove(COOKIE_FILE);
        http_global_cleanup();
    }

    if (status == AUTH_OK) return EXIT_AUTH_OK;
    return (status == AUTH_REJECTED) ? EXIT_AUTH_FAILED : EXIT_ERROR;
}
