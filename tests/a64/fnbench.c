#include <stdio.h>
#include <stdlib.h>
__attribute__((noinline)) long f(long n){ return n<=1? n : f(n-1)+f(n-2); }
int main(int c,char**v){ printf("%ld\n", f(c>1?atol(v[1]):27)); return 0; }
