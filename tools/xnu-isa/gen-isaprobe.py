#!/usr/bin/env python3
"""Generate tests/darwin/probes/isaprobe.c: every instruction class kwemu
gained for Apple's arm64e code (FEAT_FP16 scalar/vector, FCMA, BF16, FHM,
FRINTTS, JSCVT, CSSC, ...) run over edge-case inputs under several FPCR
settings, printing result, NZCV and FPSR per case. Run the same binary on
the Mac and in the guest and diff: the Mac is the reference.
   gen-isaprobe.py > tests/darwin/probes/isaprobe.c"""
H = [0x0000, 0x8000, 0x3c00, 0xbc00, 0x4100, 0xc500, 0x7bff, 0xfbff, 0x0400, 0x8400, 0x0001, 0x83ff,
     0x7c00, 0xfc00, 0x7e00, 0x7d00, 0xfe01, 0x3555, 0x5640, 0x1c00, 0x6b00, 0x3800, 0x3e00, 0xc000,
     0x7800, 0x0200, 0x4900, 0x3bff]
S = [0x00000000, 0x80000000, 0x3f800000, 0xbf800000, 0x40200000, 0xc0a00000, 0x7f7fffff, 0x00800000,
     0x00000001, 0x807fffff, 0x7f800000, 0xff800000, 0x7fc00000, 0x7fa00000, 0x3eaaaaab, 0x42c80000,
     0x3f808000, 0x3f818000, 0x3f817fff, 0x477fe000, 0x4f000000, 0xcf000000, 0x4effffff, 0x5f000000,
     0xbf000000, 0x3f400000, 0x4b800001, 0x33800000]
D = [0x0000000000000000, 0x8000000000000000, 0x3ff0000000000000, 0xbff0000000000000, 0x4004000000000000,
     0xc014000000000000, 0x7fefffffffffffff, 0x0010000000000000, 0x0000000000000001, 0x7ff0000000000000,
     0xfff0000000000000, 0x7ff8000000000000, 0x7ff4000000000000, 0x3fd5555555555555, 0x41dfffffffc00000,
     0x41e0000000000000, 0xc1e0000000000000, 0xc1e0000000200000, 0x41efffffffe00000, 0x4330000000000001,
     0x43e0000000000000, 0xc3e0000000000000, 0x3fe0000000000000, 0xbfe8000000000000, 0x4415af1d78b58c40,
     0x41f0000000000001, 0xc1dfffffffc00000, 0x3fb999999999999a]
I = [0, 1, 2, 0xffffffffffffffff, 0x7fffffffffffffff, 0x8000000000000000, 0x80000000, 0x7fffffff,
     0xffffffff, 0x12345678, 0xfedcba9876543210, 0x100, 0x8000, 0xffff8000, 0x7, 0xfffffffffffffff9,
     0xdeadbeef, 0x55aa55aa55aa55aa, 0x10, 0x7ff, 0xf000000000000000, 0x3, 0x40, 0xffffff00]
POOLS = {'h': (H, 16), 's': (S, 32), 'd': (D, 64)}
FPCRS = [0, 1 << 22, 2 << 22, 3 << 22, 1 << 25, 1 << 24, (1 << 24) | (1 << 25) | (3 << 22)]
NCASE = 28

# (name, lane type of the inputs, asm)  v1,v2,v3 inputs, v0 accumulator/result, x1,x2 int inputs, x0 int result
T = []
def t(name, ty, asm): T.append((name, ty, asm))
# ---- FEAT_FP16 scalar
for op in ['fadd', 'fsub', 'fmul', 'fdiv', 'fmax', 'fmin', 'fmaxnm', 'fminnm', 'fnmul', 'fabd', 'fmulx', 'frecps', 'frsqrts', 'fcmeq', 'fcmge', 'fcmgt', 'facge', 'facgt']:
    t(op + '_h', 'h', '%s h0, h1, h2' % op)
for op in ['fmadd', 'fmsub', 'fnmadd', 'fnmsub']:
    t(op + '_h', 'h', '%s h0, h1, h2, h3' % op)
for op in ['fmov', 'fabs', 'fneg', 'fsqrt', 'frintn', 'frintp', 'frintm', 'frintz', 'frinta', 'frintx', 'frinti']:
    t(op + '_h', 'h', '%s h0, h1' % op)
t('fcvt_s_h', 'h', 'fcvt s0, h1'); t('fcvt_d_h', 'h', 'fcvt d0, h1')
t('fcvt_h_s', 's', 'fcvt h0, s1'); t('fcvt_h_d', 'd', 'fcvt h0, d1')
t('fcmp_h', 'h', 'fcmp h1, h2'); t('fcmpe_h', 'h', 'fcmpe h1, h2'); t('fcmp0_h', 'h', 'fcmp h1, #0.0')
t('fccmp_h', 'h', 'fccmp h1, h2, #5, ne'); t('fccmpe_h', 'h', 'fccmpe h1, h2, #9, eq')
t('fcsel_h', 'h', 'fcsel h0, h1, h2, hi')
for imm in ['1.0', '-2.5', '0.125', '31.0', '-0.1875']:
    t('fmov_imm_h_' + imm, 'h', 'fmov h0, #%s' % imm)
for op in ['fcvtzs', 'fcvtzu', 'fcvtns', 'fcvtnu', 'fcvtas', 'fcvtau', 'fcvtms', 'fcvtmu', 'fcvtps', 'fcvtpu']:
    t(op + '_w_h', 'h', '%s w0, h1' % op); t(op + '_x_h', 'h', '%s x0, h1' % op)
t('fcvtzs_w_h_fix', 'h', 'fcvtzs w0, h1, #3'); t('fcvtzu_x_h_fix', 'h', 'fcvtzu x0, h1, #12')
t('scvtf_h_w', 'h', 'scvtf h0, w1'); t('ucvtf_h_x', 'h', 'ucvtf h0, x1'); t('scvtf_h_x_fix', 'h', 'scvtf h0, x1, #5'); t('ucvtf_h_w_fix', 'h', 'ucvtf h0, w1, #20')
t('fmov_w_h', 'h', 'fmov w0, h1'); t('fmov_x_h', 'h', 'fmov x0, h1'); t('fmov_h_w', 'h', 'fmov h0, w1'); t('fmov_h_x', 'h', 'fmov h0, x1')
for op in ['fcvtzs', 'fcvtzu', 'fcvtns', 'scvtf', 'ucvtf', 'frecpe', 'frsqrte', 'frecpx']:
    t(op + '_hh', 'h', '%s h0, h1' % op)
for op in ['fcmgt', 'fcmge', 'fcmeq', 'fcmle', 'fcmlt']:
    t(op + '0_h', 'h', '%s h0, h1, #0.0' % op)
t('faddp_h', 'h', 'faddp h0, v1.2h'); t('fmaxnmp_h', 'h', 'fmaxnmp h0, v1.2h'); t('fminp_h', 'h', 'fminp h0, v1.2h')
t('fmul_h_elem', 'h', 'fmul h0, h1, v2.h[5]'); t('fmla_h_elem', 'h', 'fmla h0, h1, v2.h[7]'); t('fmulx_h_elem', 'h', 'fmulx h0, h1, v2.h[2]')
t('scvtf_hh_fix', 'h', 'scvtf h0, h1, #4'); t('fcvtzu_hh_fix', 'h', 'fcvtzu h0, h1, #2')
# ---- FEAT_FP16 vector
for op in ['fadd', 'fsub', 'fmul', 'fdiv', 'fmax', 'fmin', 'fmaxnm', 'fminnm', 'fabd', 'fmulx', 'frecps', 'frsqrts', 'fcmeq', 'fcmge', 'fcmgt', 'facge', 'facgt', 'faddp', 'fmaxp', 'fminp', 'fmaxnmp', 'fminnmp', 'fmla', 'fmls']:
    t(op + '_8h', 'h', '%s v0.8h, v1.8h, v2.8h' % op)
t('fadd_4h', 'h', 'fadd v0.4h, v1.4h, v2.4h'); t('fmla_4h', 'h', 'fmla v0.4h, v1.4h, v2.4h')
for op in ['fabs', 'fneg', 'fsqrt', 'frintn', 'frintm', 'frintp', 'frintz', 'frinta', 'frintx', 'frinti', 'fcvtzs', 'fcvtzu', 'fcvtns', 'fcvtnu', 'fcvtas', 'fcvtms', 'fcvtps', 'scvtf', 'ucvtf', 'frecpe', 'frsqrte']:
    t(op + '_v8h', 'h', '%s v0.8h, v1.8h' % op)
for op in ['fcmgt', 'fcmge', 'fcmeq', 'fcmle', 'fcmlt']:
    t(op + '0_v8h', 'h', '%s v0.8h, v1.8h, #0.0' % op)
t('fmla_8h_elem', 'h', 'fmla v0.8h, v1.8h, v2.h[3]'); t('fmls_4h_elem', 'h', 'fmls v0.4h, v1.4h, v15.h[6]'); t('fmul_8h_elem', 'h', 'fmul v0.8h, v1.8h, v2.h[7]'); t('fmulx_8h_elem', 'h', 'fmulx v0.8h, v1.8h, v2.h[1]')
for op in ['fmaxnmv', 'fminnmv', 'fmaxv', 'fminv']:
    t(op + '_8h', 'h', '%s h0, v1.8h' % op); t(op + '_4h', 'h', '%s h0, v1.4h' % op)
t('scvtf_8h_fix', 'h', 'scvtf v0.8h, v1.8h, #3'); t('fcvtzs_4h_fix', 'h', 'fcvtzs v0.4h, v1.4h, #2')
t('fcvtl_4s', 'h', 'fcvtl v0.4s, v1.4h'); t('fcvtn_4h', 's', 'fcvtn v0.4h, v1.4s'); t('fmov_v8h_imm', 'h', 'fmov v0.8h, #-1.25'); t('fmov_v4h_imm', 'h', 'fmov v0.4h, #0.5')
# ---- FEAT_FCMA
for rot in [90, 270]:
    t('fcadd_4s_%d' % rot, 's', 'fcadd v0.4s, v1.4s, v2.4s, #%d' % rot); t('fcadd_2d_%d' % rot, 'd', 'fcadd v0.2d, v1.2d, v2.2d, #%d' % rot)
    t('fcadd_8h_%d' % rot, 'h', 'fcadd v0.8h, v1.8h, v2.8h, #%d' % rot); t('fcadd_2s_%d' % rot, 's', 'fcadd v0.2s, v1.2s, v2.2s, #%d' % rot)
for rot in [0, 90, 180, 270]:
    t('fcmla_4s_%d' % rot, 's', 'fcmla v0.4s, v1.4s, v2.4s, #%d' % rot); t('fcmla_2d_%d' % rot, 'd', 'fcmla v0.2d, v1.2d, v2.2d, #%d' % rot)
    t('fcmla_8h_%d' % rot, 'h', 'fcmla v0.8h, v1.8h, v2.8h, #%d' % rot)
    t('fcmla_4s_e_%d' % rot, 's', 'fcmla v0.4s, v1.4s, v2.s[1], #%d' % rot); t('fcmla_8h_e_%d' % rot, 'h', 'fcmla v0.8h, v1.8h, v2.h[3], #%d' % rot)
    t('fcmla_4h_e_%d' % rot, 'h', 'fcmla v0.4h, v1.4h, v2.h[1], #%d' % rot)
# ---- FEAT_FRINTTS, FEAT_JSCVT
for op in ['frint32z', 'frint32x', 'frint64z', 'frint64x']:
    t(op + '_s', 's', '%s s0, s1' % op); t(op + '_d', 'd', '%s d0, d1' % op); t(op + '_4s', 's', '%s v0.4s, v1.4s' % op); t(op + '_2d', 'd', '%s v0.2d, v1.2d' % op)
t('fjcvtzs', 'd', 'fjcvtzs w0, d1')
# ---- FEAT_BF16
t('bfcvt', 's', 'bfcvt h0, s1'); t('bfcvtn', 's', 'bfcvtn v0.4h, v1.4s'); t('bfcvtn2', 's', 'bfcvtn2 v0.8h, v1.4s')
t('bfdot_4s', 's', 'bfdot v0.4s, v1.8h, v2.8h'); t('bfdot_2s_e', 's', 'bfdot v0.2s, v1.4h, v2.2h[1]'); t('bfmmla', 's', 'bfmmla v0.4s, v1.8h, v2.8h')
t('bfmlalb', 's', 'bfmlalb v0.4s, v1.8h, v2.8h'); t('bfmlalt', 's', 'bfmlalt v0.4s, v1.8h, v2.8h'); t('bfmlalb_e', 's', 'bfmlalb v0.4s, v1.8h, v2.h[5]')
# ---- FEAT_FHM
t('fmlal_4s', 'h', 'fmlal v0.4s, v1.4h, v2.4h'); t('fmlal2_4s', 'h', 'fmlal2 v0.4s, v1.4h, v2.4h'); t('fmlsl_2s', 'h', 'fmlsl v0.2s, v1.2h, v2.2h'); t('fmlsl2_4s', 'h', 'fmlsl2 v0.4s, v1.4h, v2.4h')
t('fmlal_4s_e', 'h', 'fmlal v0.4s, v1.4h, v2.h[6]'); t('fmlal2_2s_e', 'h', 'fmlal2 v0.2s, v1.2h, v2.h[3]'); t('fmlsl_4s_e', 'h', 'fmlsl v0.4s, v1.4h, v15.h[1]')
# ---- FEAT_I8MM, FEAT_RDM (integer lanes from the s pool's bit patterns)
t('smmla', 's', 'smmla v0.4s, v1.16b, v2.16b'); t('ummla', 's', 'ummla v0.4s, v1.16b, v2.16b'); t('usmmla', 's', 'usmmla v0.4s, v1.16b, v2.16b')
t('usdot', 's', 'usdot v0.4s, v1.16b, v2.16b'); t('usdot_e', 's', 'usdot v0.4s, v1.16b, v2.4b[2]'); t('sudot_e', 's', 'sudot v0.4s, v1.16b, v2.4b[1]')
t('sqrdmlah_8h', 'h', 'sqrdmlah v0.8h, v1.8h, v2.8h'); t('sqrdmlsh_4s', 's', 'sqrdmlsh v0.4s, v1.4s, v2.4s'); t('sqrdmlah_s', 's', 'sqrdmlah s0, s1, s2'); t('sqrdmlah_4s_e', 's', 'sqrdmlah v0.4s, v1.4s, v2.s[3]')
# ---- FEAT_CSSC
for op in ['umin', 'umax', 'smin', 'smax']:
    t(op + '_x', 'd', '%s x0, x1, x2' % op); t(op + '_w', 'd', '%s w0, w1, w2' % op)
t('umin_ximm', 'd', 'umin x0, x1, #200'); t('smax_wimm', 'd', 'smax w0, w1, #-7'); t('umax_wimm', 'd', 'umax w0, w1, #3'); t('smin_ximm', 'd', 'smin x0, x1, #100')
for op in ['abs', 'cnt', 'ctz']:
    t(op + '_x', 'd', '%s x0, x1' % op); t(op + '_w', 'd', '%s w0, w1' % op)

hdr = r'''// GENERATED by tools/xnu-isa/gen-isaprobe.py: do not edit.
// Instruction classes kwemu implements for Apple's arm64e code, over
// edge-case inputs and FPCR settings: run on the Mac and in the guest, diff.
//   clang -arch arm64e -O1 -march=armv9.2-a+fp16+fp16fml+bf16+i8mm+rdm+cssc+fcma+jscvt+frintts -o isaprobe isaprobe.c
#include <stdio.h>
#include <stdint.h>
#include <string.h>
typedef struct { uint64_t v1[2], v2[2], v3[2], v0[2], x1, x2, nzcv, pad; } In;
typedef struct { uint64_t v0[2], x0, nzcv, fpsr; } Out;
#define RUN(INSN) __asm__ volatile( \
    "ldr q1, [%[i], #0]\n ldr q2, [%[i], #16]\n ldr q3, [%[i], #32]\n ldr q0, [%[i], #48]\n" \
    "mov v15.16b, v2.16b\n ldp x1, x2, [%[i], #64]\n ldr x9, [%[i], #80]\n msr nzcv, x9\n mov x0, #0\n" \
    "msr fpcr, %[f]\n msr fpsr, xzr\n" INSN "\n" \
    "mrs x9, fpsr\n str x9, [%[o], #32]\n mrs x9, nzcv\n str x9, [%[o], #24]\n msr fpcr, xzr\n" \
    "str q0, [%[o], #0]\n str x0, [%[o], #16]\n" \
    : : [i] "r"(in), [o] "r"(out), [f] "r"(fpcr) : "x0", "x1", "x2", "x9", "v0", "v1", "v2", "v3", "v15", "cc", "memory")
'''
out = [hdr]
def pool_c(name, vals, w):
    return 'static const uint%d_t %s[%d] = {%s};' % (w, name, len(vals), ', '.join('0x%x' % v for v in vals))
out.append(pool_c('PH', H, 16)); out.append(pool_c('PS', S, 32)); out.append(pool_c('PD', D, 64)); out.append(pool_c('PI', I, 64))
out.append('static const uint64_t FPCRS[%d] = {%s};' % (len(FPCRS), ', '.join('0x%x' % f for f in FPCRS)))
out.append(r'''
static void fill(In *in, char ty, int k) {
    memset(in, 0, sizeof *in);
    uint64_t *regs[4] = {in->v1, in->v2, in->v3, in->v0};
    for (int r = 0; r < 4; r++) {
        int mul = 2 * r + 1, add = r * 5 + 1;
        if (ty == 'h') { uint16_t *p = (uint16_t *)regs[r]; for (int i = 0; i < 8; i++) p[i] = PH[(k * mul + i * 3 + add) % (sizeof PH / 2)]; }
        else if (ty == 's') { uint32_t *p = (uint32_t *)regs[r]; for (int i = 0; i < 4; i++) p[i] = PS[(k * mul + i * 5 + add) % (sizeof PS / 4)]; }
        else { for (int i = 0; i < 2; i++) regs[r][i] = PD[(k * mul + i * 7 + add) % (sizeof PD / 8)]; }
    }
    in->x1 = ty == 'd' ? PI[k % (sizeof PI / 8)] : PI[(k * 7 + 3) % (sizeof PI / 8)];
    in->x2 = PI[(k * 5 + 11) % (sizeof PI / 8)];
    in->nzcv = (uint64_t)(k & 15) << 28;
}
static void show(const char *name, int k, int f, const Out *o) {
    printf("%s %d %d %016llx%016llx %016llx %llx %llx\n", name, k, f, (unsigned long long)o->v0[1], (unsigned long long)o->v0[0],
        (unsigned long long)o->x0, (unsigned long long)(o->nzcv >> 28), (unsigned long long)o->fpsr);
}
''')
for idx, (name, ty, asm) in enumerate(T):
    out.append('static void t%d(void) { In in_; Out out_; In *in = &in_; Out *out = &out_; for (int k = 0; k < %d; k++) for (int f = 0; f < %d; f++) { uint64_t fpcr = FPCRS[f]; fill(in, \'%s\', k); RUN("%s"); show("%s", k, f, out); } }' % (idx, NCASE, len(FPCRS), ty, asm, name))
out.append('int main(int argc, char **argv) {')
out.append('    const char *only = argc > 1 ? argv[1] : 0;')
out.append('    setvbuf(stdout, 0, _IOLBF, 0); /* a crash keeps what ran */')
for idx, (name, ty, asm) in enumerate(T):
    out.append('    if (!only || strstr("%s", only)) t%d();' % (name, idx))
out.append('    return 0;\n}')
print('\n'.join(out))
