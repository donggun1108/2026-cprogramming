/* 외부 서버 없이 실행되는 단위 테스트 (assert 기반) */

#include "../auth.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks = 0;

#define CHECK(cond) do { \
    ++g_checks; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

static void test_strbuf(void) {
    StringBuffer sb;
    CHECK(sb_init(&sb, 4) == 0);
    for (int i = 0; i < 1000; ++i) CHECK(sb_append(&sb, "abc", 3) == 0);   /* 여러 번 재할당 */
    CHECK(sb.length == 3000);
    CHECK(sb.data[3000] == '\0');
    CHECK(sb_append(&sb, NULL, 0) == 0);
    CHECK(sb_append(&sb, NULL, 5) == -1);
    CHECK(sb_append(&sb, "x", (size_t)-1) == -1);                          /* 오버플로 방어 */
    sb_free(&sb);
    CHECK(sb.data == NULL && sb.length == 0);
    CHECK(sb_append(&sb, "a", 1) == -1);                                   /* 해제 후 사용 거부 */
}

static void test_html_parser(void) {
    const char *html =
        "<form>"
        "<INPUT type=\"hidden\" data-name=\"mid\" name=\"other\" value=\"WRONG\">"
        "<input type='hidden' name='mid' value='INIiasTest'/>"
        "<input name=\"authHash\" value=\"a>b=c\" />"                 /* 값 안에 '>' */
        "<input value=\"x\" name=unquoted>"
        "<input name=\"empty\" value=\"\">"
        "<input name=\"novalue\">"
        "<inputfoo name=\"fake\" value=\"no\">"
        "<input name = \"spaced\" value = \"ok\">"
        "<input name=\"long\" value=\"0123456789ABCDEF\">"
        "</form>";
    char buf[64];

    CHECK(extract_input_value_by_name(html, "mid", buf, sizeof(buf)) == 0);
    CHECK(strcmp(buf, "INIiasTest") == 0);                       /* data-name / 다른 값에 속지 않음 */
    CHECK(extract_input_value_by_name(html, "authHash", buf, sizeof(buf)) == 0);
    CHECK(strcmp(buf, "a>b=c") == 0);
    CHECK(extract_input_value_by_name(html, "unquoted", buf, sizeof(buf)) == 0);
    CHECK(strcmp(buf, "x") == 0);
    CHECK(extract_input_value_by_name(html, "empty", buf, sizeof(buf)) == 0);
    CHECK(buf[0] == '\0');
    CHECK(extract_input_value_by_name(html, "novalue", buf, sizeof(buf)) == -1);
    CHECK(extract_input_value_by_name(html, "fake", buf, sizeof(buf)) == -1);
    CHECK(extract_input_value_by_name(html, "spaced", buf, sizeof(buf)) == 0);
    CHECK(strcmp(buf, "ok") == 0);
    CHECK(extract_input_value_by_name(html, "missing", buf, sizeof(buf)) == -1);

    char small[8];
    CHECK(extract_input_value_by_name(html, "long", small, sizeof(small)) == 0);
    CHECK(strcmp(small, "0123456") == 0);                        /* 잘려도 NUL 종료 */

    CHECK(extract_input_value_by_name(NULL, "mid", buf, sizeof(buf)) == -1);
    CHECK(extract_input_value_by_name(html, "mid", buf, 0) == -1);
}

static void test_json_parser(void) {
    char buf[64];

    CHECK(extract_json_string_value("{\"resultCode\":\"0000\",\"resultMessage\":\"성공\"}",
                                    "resultMessage", buf, sizeof(buf)) == 0);
    CHECK(strcmp(buf, "성공") == 0);

    /* \uXXXX 이스케이프 → UTF-8 ("성공" = U+C131 U+ACF5) */
    CHECK(extract_json_string_value("{\"resultMessage\" : \"\\uC131\\uACF5\"}",
                                    "resultMessage", buf, sizeof(buf)) == 0);
    CHECK(strcmp(buf, "성공") == 0);

    /* 서로게이트 쌍 (U+1F600) */
    CHECK(extract_json_string_value("{\"k\":\"\\uD83D\\uDE00\"}", "k", buf, sizeof(buf)) == 0);
    CHECK(strcmp(buf, "\xF0\x9F\x98\x80") == 0);

    CHECK(extract_json_string_value("{\"k\":\"a\\\"b\\\\c\\n\"}", "k", buf, sizeof(buf)) == 0);
    CHECK(strcmp(buf, "a\"b\\c\n") == 0);

    /* 키 이름이 다른 값 안에 먼저 나오는 경우 */
    CHECK(extract_json_string_value("{\"a\":\"resultMessage\",\"resultMessage\":\"OK\"}",
                                    "resultMessage", buf, sizeof(buf)) == 0);
    CHECK(strcmp(buf, "OK") == 0);

    CHECK(extract_json_string_value("{\"n\":123}", "n", buf, sizeof(buf)) == -1);        /* 문자열 아님 */
    CHECK(extract_json_string_value("{\"k\":\"unterminated", "k", buf, sizeof(buf)) == -1);
    CHECK(extract_json_string_value("{}", "k", buf, sizeof(buf)) == -1);

    char small[5];
    CHECK(extract_json_string_value("{\"k\":\"가나다\"}", "k", small, sizeof(small)) == 0);
    CHECK(strcmp(small, "가") == 0);                              /* 한글이 중간에서 잘리지 않음 */
}

static void test_url_encode(void) {
    char *s = url_encode_dup("a b&c=한");
    CHECK(s != NULL);
    CHECK(strcmp(s, "a+b%26c%3D%ED%95%9C") == 0);
    free(s);

    s = url_encode_dup("");
    CHECK(s != NULL && s[0] == '\0');
    free(s);

    s = url_encode_dup("AZaz09-_.~");
    CHECK(s != NULL && strcmp(s, "AZaz09-_.~") == 0);
    free(s);

    CHECK(url_encode_dup(NULL) == NULL);
}

static void test_validators(void) {
    CHECK(is_valid_telecom("SKT") && is_valid_telecom("lgr"));
    CHECK(!is_valid_telecom("ABC") && !is_valid_telecom("") && !is_valid_telecom(NULL));

    CHECK(is_valid_gender("male") && is_valid_gender("FEMALE"));
    CHECK(!is_valid_gender("man") && !is_valid_gender(NULL));

    CHECK(is_valid_name("홍길동") && is_valid_name("Kim Min Su"));
    CHECK(!is_valid_name("") && !is_valid_name("   ") && !is_valid_name("a\tb") && !is_valid_name(NULL));

    CHECK(is_valid_birthday("19990101") && is_valid_birthday("20000229"));
    CHECK(!is_valid_birthday("19990229"));      /* 평년 2/29 */
    CHECK(!is_valid_birthday("19991301"));      /* 13월 */
    CHECK(!is_valid_birthday("19990431"));      /* 4월 31일 */
    CHECK(!is_valid_birthday("18991231"));      /* 1900 이전 */
    CHECK(!is_valid_birthday("20991231"));      /* 미래 */
    CHECK(!is_valid_birthday("1999010") && !is_valid_birthday("1999010a"));

    CHECK(is_valid_phone("01012345678") && is_valid_phone("0111234567"));
    CHECK(!is_valid_phone("02012345678") && !is_valid_phone("010123") && !is_valid_phone("0101234567a"));

    CHECK(is_valid_sms_code("1234") && is_valid_sms_code("12345678"));
    CHECK(!is_valid_sms_code("123") && !is_valid_sms_code("123456789") && !is_valid_sms_code("12a4"));
}

static void test_string_utils(void) {
    char a[] = "  hello \r\n";
    trim_newline(a);
    CHECK(strcmp(a, "  hello ") == 0);
    trim_spaces(a);
    CHECK(strcmp(a, "hello") == 0);

    char b[] = "   ";
    trim_spaces(b);
    CHECK(b[0] == '\0');

    char c[] = "SkT";
    str_to_upper(c);
    CHECK(strcmp(c, "SKT") == 0);
    str_to_lower(c);
    CHECK(strcmp(c, "skt") == 0);
}

static void test_audit_log(void) {
    const char *path = "test_audit.tmp.log";
    remove(path);

    UserInput u;
    memset(&u, 0, sizeof(u));
    snprintf(u.telecom, sizeof(u.telecom), "SKT");
    snprintf(u.name, sizeof(u.name), "홍길동");
    snprintf(u.gender, sizeof(u.gender), "male");
    snprintf(u.birthday, sizeof(u.birthday), "19990101");
    snprintf(u.phone, sizeof(u.phone), "01012345678");

    CHECK(append_audit_log(path, &u, "TX123", "SUCCESS") == 0);
    CHECK(append_audit_log(path, &u, NULL, "FAIL") == 0);

    char line[256];
    FILE *fp = fopen(path, "r");
    CHECK(fp != NULL);
    CHECK(fgets(line, sizeof(line), fp) != NULL);
    CHECK(strstr(line, "status=SUCCESS") != NULL);
    CHECK(strstr(line, "birth=1999****") != NULL);
    CHECK(strstr(line, "19990101") == NULL);          /* 생년월일 원문 미기록 */
    CHECK(strstr(line, "01012345678") == NULL);       /* 전화번호 미기록 */
    CHECK(strstr(line, "홍길동") == NULL);             /* 이름 미기록 */
    CHECK(strstr(line, "txId=TX123") != NULL);
    CHECK(fgets(line, sizeof(line), fp) != NULL);
    CHECK(strstr(line, "txId=N/A") != NULL);
    fclose(fp);
    remove(path);

    CHECK(append_audit_log("/nonexistent_dir/x.log", &u, "T", "S") == -1);
}

int main(void) {
    test_strbuf();
    test_html_parser();
    test_json_parser();
    test_url_encode();
    test_validators();
    test_string_utils();
    test_audit_log();
    printf("모든 테스트 통과 (%d개 검사)\n", g_checks);
    return 0;
}
