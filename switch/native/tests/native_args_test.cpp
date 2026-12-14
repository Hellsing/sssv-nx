#include "../src/native_args.h"

#include <cstdio>

namespace {
int g_checks = 0;
int g_failures = 0;
void Check(bool condition, const char* what) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("FAIL: %s\n", what);
    }
}
}  // namespace

int main() {
    Check(sssv_parse_bounded_seconds(nullptr, 5) == 5, "null falls back");
    Check(sssv_parse_bounded_seconds("", 5) == 5, "empty falls back");
    Check(sssv_parse_bounded_seconds("0", 5) == 0, "canonical zero parses");
    Check(sssv_parse_bounded_seconds("00", 5) == 0, "leading-zero zero parses as 0");
    Check(sssv_parse_bounded_seconds("240", 5) == 240, "normal seconds parse");
    Check(sssv_parse_bounded_seconds("3600", 5) == 3600, "upper app bound parses");
    Check(sssv_parse_bounded_seconds("3601", 5) == 5, "over upper bound falls back");
    Check(sssv_parse_bounded_seconds("+0", 5) == 5, "plus sign rejected");
    Check(sssv_parse_bounded_seconds("-0", 5) == 5, "minus sign rejected");
    Check(sssv_parse_bounded_seconds("+240", 5) == 5, "positive sign rejected");
    Check(sssv_parse_bounded_seconds("-1", 5) == 5, "negative rejected");
    Check(sssv_parse_bounded_seconds("0abc", 5) == 5, "trailing junk rejected");
    Check(sssv_parse_bounded_seconds("240 ", 5) == 5, "trailing space rejected");
    Check(sssv_parse_bounded_seconds(" 240", 5) == 5, "leading space rejected");
    Check(sssv_parse_bounded_seconds("0x10", 5) == 5, "hex rejected");
    Check(sssv_parse_bounded_seconds("1e2", 5) == 5, "exponent rejected");
    Check(sssv_parse_bounded_seconds("999999999999999999999", 5) == 5,
          "overflow rejected without wrap");
    std::printf("RESULT: %s checks=%d failures=%d\n",
                g_failures == 0 ? "PASS" : "FAIL", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
