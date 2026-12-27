/* ARM64 system-register and privileged instruction handling for Windows on ARM64.
 * Windows EL0 traps and emulates CurrentEL (as EL0 = 0), feature ID registers
 * (MIDR_EL1, REVIDR_EL1, ID_AA64*_EL1, MVFR*_EL1) and selected timer reads,
 * and reports truly privileged system-register accesses as STATUS_PRIVILEGED_INSTRUCTION. */
typedef struct ArmFeatures {
    u64 midr, pfr0, pfr1, dfr0, isar0, isar1, isar2, mmfr0, mmfr1, mmfr2;
    u64 pf_mask;
} ArmFeatures;

static ArmFeatures g_arm_feat;
static pthread_once_t g_arm_feat_once = PTHREAD_ONCE_INIT;

#ifdef __APPLE__
static bool arm_sysctl_flag(const char *name) {
    int v = 0;
    size_t len = sizeof v;
    return sysctlbyname(name, &v, &len, NULL, 0) == 0 && v != 0;
}
#endif

static void arm_features_init_once(void) {
    bool aes = false, pmull = false, sha1 = false, sha256 = false, sha512 = false, sha3 = false;
    bool crc32 = false, lse = false, rdm = false, dotprod = false, fhm = false, fp16 = false;
    bool jscvt = false, fcma = false, lrcpc = false, lrcpc2 = false, frintts = false;
    bool dpb = false, dpb2 = false, bf16 = false, i8mm = false, sb = false, bti = false;
    bool flagm = false, flagm2 = false;
#ifdef __APPLE__
    aes = arm_sysctl_flag("hw.optional.arm.FEAT_AES");
    pmull = arm_sysctl_flag("hw.optional.arm.FEAT_PMULL");
    sha1 = arm_sysctl_flag("hw.optional.arm.FEAT_SHA1");
    sha256 = arm_sysctl_flag("hw.optional.arm.FEAT_SHA256");
    sha512 = arm_sysctl_flag("hw.optional.arm.FEAT_SHA512");
    sha3 = arm_sysctl_flag("hw.optional.arm.FEAT_SHA3");
    crc32 = arm_sysctl_flag("hw.optional.arm.FEAT_CRC32");
    lse = arm_sysctl_flag("hw.optional.arm.FEAT_LSE");
    rdm = arm_sysctl_flag("hw.optional.arm.FEAT_RDM");
    dotprod = arm_sysctl_flag("hw.optional.arm.FEAT_DotProd");
    fhm = arm_sysctl_flag("hw.optional.arm.FEAT_FHM");
    fp16 = arm_sysctl_flag("hw.optional.arm.FEAT_FP16");
    jscvt = arm_sysctl_flag("hw.optional.arm.FEAT_JSCVT");
    fcma = arm_sysctl_flag("hw.optional.arm.FEAT_FCMA");
    lrcpc = arm_sysctl_flag("hw.optional.arm.FEAT_LRCPC");
    lrcpc2 = arm_sysctl_flag("hw.optional.arm.FEAT_LRCPC2");
    frintts = arm_sysctl_flag("hw.optional.arm.FEAT_FRINTTS");
    dpb = arm_sysctl_flag("hw.optional.arm.FEAT_DPB");
    dpb2 = arm_sysctl_flag("hw.optional.arm.FEAT_DPB2");
    bf16 = arm_sysctl_flag("hw.optional.arm.FEAT_BF16");
    i8mm = arm_sysctl_flag("hw.optional.arm.FEAT_I8MM");
    sb = arm_sysctl_flag("hw.optional.arm.FEAT_SB");
    bti = arm_sysctl_flag("hw.optional.arm.FEAT_BTI");
    flagm = arm_sysctl_flag("hw.optional.arm.FEAT_FlagM");
    flagm2 = arm_sysctl_flag("hw.optional.arm.FEAT_FlagM2");
#elif defined(__linux__)
    unsigned long h1 = getauxval(AT_HWCAP);
#ifdef AT_HWCAP2
    unsigned long h2 = getauxval(AT_HWCAP2);
#else
    unsigned long h2 = 0;
#endif
#ifdef HWCAP_AES
    aes = !!(h1 & HWCAP_AES);
#endif
#ifdef HWCAP_PMULL
    pmull = !!(h1 & HWCAP_PMULL);
#endif
#ifdef HWCAP_SHA1
    sha1 = !!(h1 & HWCAP_SHA1);
#endif
#ifdef HWCAP_SHA2
    sha256 = !!(h1 & HWCAP_SHA2);
#endif
#ifdef HWCAP_SHA512
    sha512 = !!(h1 & HWCAP_SHA512);
#endif
#ifdef HWCAP_SHA3
    sha3 = !!(h1 & HWCAP_SHA3);
#endif
#ifdef HWCAP_CRC32
    crc32 = !!(h1 & HWCAP_CRC32);
#endif
#ifdef HWCAP_ATOMICS
    lse = !!(h1 & HWCAP_ATOMICS);
#endif
#ifdef HWCAP_ASIMDRDM
    rdm = !!(h1 & HWCAP_ASIMDRDM);
#endif
#ifdef HWCAP_ASIMDDP
    dotprod = !!(h1 & HWCAP_ASIMDDP);
#endif
#ifdef HWCAP_ASIMDFHM
    fhm = !!(h1 & HWCAP_ASIMDFHM);
#endif
#ifdef HWCAP_FPHP
    fp16 = !!(h1 & HWCAP_FPHP);
#endif
#ifdef HWCAP_JSCVT
    jscvt = !!(h1 & HWCAP_JSCVT);
#endif
#ifdef HWCAP_FCMA
    fcma = !!(h1 & HWCAP_FCMA);
#endif
#ifdef HWCAP_LRCPC
    lrcpc = !!(h1 & HWCAP_LRCPC);
#endif
#ifdef HWCAP_ILRCPC
    lrcpc2 = !!(h1 & HWCAP_ILRCPC);
#endif
#ifdef HWCAP_DCPOP
    dpb = !!(h1 & HWCAP_DCPOP);
#endif
#ifdef HWCAP_SB
    sb = !!(h1 & HWCAP_SB);
#endif
#ifdef HWCAP_FLAGM
    flagm = !!(h1 & HWCAP_FLAGM);
#endif
#ifdef HWCAP2_DCPODP
    dpb2 = !!(h2 & HWCAP2_DCPODP);
#endif
#ifdef HWCAP2_FRINT
    frintts = !!(h2 & HWCAP2_FRINT);
#endif
#ifdef HWCAP2_BF16
    bf16 = !!(h2 & HWCAP2_BF16);
#endif
#ifdef HWCAP2_I8MM
    i8mm = !!(h2 & HWCAP2_I8MM);
#endif
#ifdef HWCAP2_BTI
    bti = !!(h2 & HWCAP2_BTI);
#endif
#ifdef HWCAP2_FLAGM2
    flagm2 = !!(h2 & HWCAP2_FLAGM2);
#endif
    (void)h2;
#endif
    ArmFeatures f = {0};
    f.midr = 0x410FD030ULL;
    f.pfr0 = 0x11ULL | (fp16 ? ((1ULL << 16) | (1ULL << 20)) : 0ULL);
    f.pfr1 = bti ? 1ULL : 0ULL;
    f.isar0 = ((u64)(pmull ? 2 : aes ? 1 : 0) << 4)
            | ((u64)(sha1 ? 1 : 0) << 8)
            | ((u64)(sha512 ? 2 : sha256 ? 1 : 0) << 12)
            | ((u64)(crc32 ? 1 : 0) << 16)
            | ((u64)(lse ? 2 : 0) << 20)
            | ((u64)(rdm ? 1 : 0) << 28)
            | ((u64)(sha3 ? 1 : 0) << 32)
            | ((u64)(dotprod ? 1 : 0) << 44)
            | ((u64)(fhm ? 1 : 0) << 48)
            | ((u64)(flagm2 ? 2 : flagm ? 1 : 0) << 52);
    f.isar1 = ((u64)(dpb2 ? 2 : dpb ? 1 : 0) << 0)
            | ((u64)(jscvt ? 1 : 0) << 12)
            | ((u64)(fcma ? 1 : 0) << 16)
            | ((u64)(lrcpc2 ? 2 : lrcpc ? 1 : 0) << 20)
            | ((u64)(frintts ? 1 : 0) << 32)
            | ((u64)(sb ? 1 : 0) << 36)
            | ((u64)(bf16 ? 1 : 0) << 44)
            | ((u64)(i8mm ? 1 : 0) << 52);
    f.mmfr0 = 0x0000000000001124ULL;
    u64 pf = (1ULL << 12) | (1ULL << 18) | (1ULL << 19) | (1ULL << 23)
           | (1ULL << 24) | (1ULL << 25) | (1ULL << 27) | (1ULL << 29);
    if (aes && sha1 && sha256) pf |= 1ULL << 30;
    if (crc32) pf |= 1ULL << 31;
    if (lse) pf |= 1ULL << 34;
    if (dotprod) pf |= 1ULL << 43;
    if (jscvt) pf |= 1ULL << 44;
    if (lrcpc) pf |= 1ULL << 45;
    f.pf_mask = pf;
    g_arm_feat = f;
}

static void arm_features_init(void) { pthread_once(&g_arm_feat_once, arm_features_init_once); }

u64 ps_arm_pf_mask(void) {
    arm_features_init();
    return g_arm_feat.pf_mask;
}

static inline void arm_put_gpr(u32 rt, u64 v, u64 *x, u64 *fp, u64 *lr) {
    if (rt < 29) x[rt] = v;
    else if (rt == 29) *fp = v;
    else if (rt == 30) *lr = v;
}

static bool arm_sysreg_step(u32 insn, u64 *x, u64 *fp, u64 *lr, u64 teb, u32 *fcode) {
    if ((insn & 0xFFF00000u) == 0xD5300000u) {
        u32 rt = insn & 31u;
        u32 sys = (insn >> 5) & 0x7FFFu;
        u32 op0 = 2u + (sys >> 14), op1 = (sys >> 11) & 7u, crn = (sys >> 7) & 15u, crm = (sys >> 3) & 15u, op2 = sys & 7u;
        u64 val = 0;
        if (op0 == 3 && op1 == 0 && crn == 4 && crm == 2 && op2 == 2) {
            val = 0; /* CurrentEL: user mode is EL0 */
        } else if (op0 == 3 && op1 == 3 && crn == 14 && crm == 0 && op2 == 0) {
            __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(val));
        } else if ((op0 == 3 && op1 == 3 && crn == 14 && crm == 0 && op2 == 1)
                || (op0 == 3 && op1 == 3 && crn == 9 && crm == 13 && op2 == 0)) {
            __asm__ volatile("mrs %0, cntvct_el0" : "=r"(val));
        } else if (op0 == 3 && op1 == 3 && crn == 0 && crm == 0 && op2 == 1) {
            val = 0x8444C004ULL; /* CTR_EL0 */
        } else if (op0 == 3 && op1 == 3 && crn == 0 && crm == 0 && op2 == 7) {
            val = 0x14ULL; /* DCZID_EL0: DZP=1, 64B */
        } else if (op0 == 3 && op1 == 3 && crn == 13 && crm == 0 && (op2 == 2 || op2 == 3)) {
            val = teb; /* TPIDR_EL0 / TPIDRRO_EL0 */
        } else if (op0 == 3 && op1 == 0 && crn == 0) {
            if (crm == 0 && op2 == 0) val = g_arm_feat.midr;
            else if (crm == 0 && op2 == 5) val = 0x80000000ULL;
            else if (crm == 0 && op2 == 6) val = 0;
            else if (crm == 3 && op2 == 0) val = 0x10110222ULL;
            else if (crm == 3 && op2 == 1) val = 0x13211111ULL;
            else if (crm == 3 && op2 == 2) val = 0x00000043ULL;
            else if (crm == 4 && op2 == 0) val = g_arm_feat.pfr0;
            else if (crm == 4 && op2 == 1) val = g_arm_feat.pfr1;
            else if (crm == 5 && op2 == 0) val = g_arm_feat.dfr0;
            else if (crm == 6 && op2 == 0) val = g_arm_feat.isar0;
            else if (crm == 6 && op2 == 1) val = g_arm_feat.isar1;
            else if (crm == 6 && op2 == 2) val = g_arm_feat.isar2;
            else if (crm == 7 && op2 == 0) val = g_arm_feat.mmfr0;
            else if (crm == 7 && op2 == 1) val = g_arm_feat.mmfr1;
            else if (crm == 7 && op2 == 2) val = g_arm_feat.mmfr2;
            else if (crm >= 4 && crm <= 7) val = 0; /* ARMv8-A unallocated ID space is RAZ */
            else { *fcode = 0xC0000096u; return false; }
        } else {
            *fcode = 0xC0000096u; /* STATUS_PRIVILEGED_INSTRUCTION */
            return false;
        }
        arm_put_gpr(rt, val, x, fp, lr);
        return true;
    }
    if ((insn & 0xFFF00000u) == 0xD5100000u
     || (insn & 0xFFF8F01Fu) == 0xD500401Fu
     || (insn & 0xFFD80000u) == 0xD5080000u
     || insn == 0xD69F03E0u
     || (insn & 0xFFE0001Fu) == 0xD4000002u
     || (insn & 0xFFE0001Fu) == 0xD4000003u) {
        *fcode = 0xC0000096u; /* STATUS_PRIVILEGED_INSTRUCTION */
        return false;
    }
    return false;
}
