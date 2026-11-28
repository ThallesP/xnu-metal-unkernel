__attribute__((import_module("env"), import_name("sleep"))) int js_sleep(int);
__attribute__((export_name("run"))) int run(int x) { return js_sleep(x) + js_sleep(x + 1); }
