#include <stdio.h>
int main(void){ const unsigned char *p=(const void*)0x0000000FFFFFC000ULL;
  for(int i=0;i<4096;i+=16){printf("%04x:",i);for(int j=0;j<16;j++)printf(" %02x",p[i+j]);printf("\n");} }
