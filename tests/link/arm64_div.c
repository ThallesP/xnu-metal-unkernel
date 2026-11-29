/* tools/xnu-link/arm64_div.mjs test: every div/rem form, called with arm64's edge cases */
#define EXPORT(n) __attribute__((export_name(#n)))
EXPORT(i32_div_s) int i32_div_s(int a, int b) { return a / b; }
EXPORT(i32_div_u) unsigned i32_div_u(unsigned a, unsigned b) { return a / b; }
EXPORT(i32_rem_s) int i32_rem_s(int a, int b) { return a % b; }
EXPORT(i32_rem_u) unsigned i32_rem_u(unsigned a, unsigned b) { return a % b; }
EXPORT(i64_div_s) long long i64_div_s(long long a, long long b) { return a / b; }
EXPORT(i64_div_u) unsigned long long i64_div_u(unsigned long long a, unsigned long long b) { return a / b; }
EXPORT(i64_rem_s) long long i64_rem_s(long long a, long long b) { return a % b; }
EXPORT(i64_rem_u) unsigned long long i64_rem_u(unsigned long long a, unsigned long long b) { return a % b; }
