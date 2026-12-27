/* ==== wintrust.dll & PKCS#7 Authenticode verification ==== */
/* Real PE Authenticode digest, PKCS#7 SignedData signature & chain verification.
 * Fails closed on any missing/malformed/tampered/untrusted signature. */

typedef struct Pkcs7Cert {
    const u8 *der;
    size_t len;
    const u8 *issuer;
    size_t issuer_len;
    const u8 *serial;
    size_t serial_len;
    bool has_eku;
    bool eku_codesign;
    bool eku_timestamp;
} Pkcs7Cert;

typedef struct Pkcs7Signer {
    const u8 *issuer;
    size_t issuer_len;
    const u8 *serial;
    size_t serial_len;
    int digest_len;         /* 16=MD5, 20=SHA1, 32=SHA256, 48=SHA384, 64=SHA512 */
    const u8 *digest_oid;
    size_t digest_oid_len;
    const u8 *sig_oid;
    size_t sig_oid_len;
    const u8 *auth_attrs;   /* inner bytes of [0] IMPLICIT authenticatedAttributes */
    size_t auth_attrs_len;
    const u8 *msg_digest;   /* messageDigest attribute OCTET STRING value */
    size_t msg_digest_len;
    const u8 *enc_digest;   /* encryptedDigest signature bytes */
    size_t enc_digest_len;
    const u8 *unauth_attrs; /* inner bytes of [1] IMPLICIT unauthenticatedAttributes */
    size_t unauth_attrs_len;
    const u8 *rfc3161_der;  /* nested RFC 3161 timestamp SignedData ContentInfo DER */
    size_t rfc3161_len;
    const u8 *nested_der;   /* nested Authenticode signature ContentInfo DER */
    size_t nested_len;
} Pkcs7Signer;

typedef struct Pkcs7Data {
    u8 *buf;                /* owned copy of PKCS#7 ContentInfo DER */
    size_t buf_len;
    const u8 *content_oid;
    size_t content_oid_len;
    const u8 *content_inner; /* inner bytes of [0] EXPLICIT content (hashed for messageDigest) */
    size_t content_inner_len;
    /* SpcIndirectDataContent digest (if present) */
    bool has_spc;
    int spc_digest_len;
    const u8 *spc_digest;
    size_t spc_digest_len_bytes;
    /* Certificates */
    Pkcs7Cert *certs;
    size_t cert_n;
    /* SignerInfos */
    Pkcs7Signer *signers;
    size_t signer_n;
} Pkcs7Data;

static bool der_oid_eq(const u8 *p, size_t n, const u8 *ref, size_t rlen) {
    return n == rlen && p && !memcmp(p, ref, rlen);
}

static int der_oid_to_hash_len(const u8 *p, size_t n) {
    static const u8 oid_md5[]    = {0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D, 0x02, 0x05};
    static const u8 oid_sha1[]   = {0x2B, 0x0E, 0x03, 0x02, 0x1A};
    static const u8 oid_sha256[] = {0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x02, 0x01};
    static const u8 oid_sha384[] = {0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x02, 0x02};
    static const u8 oid_sha512[] = {0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x02, 0x03};
    if (der_oid_eq(p, n, oid_md5, sizeof oid_md5)) return 16;
    if (der_oid_eq(p, n, oid_sha1, sizeof oid_sha1)) return 20;
    if (der_oid_eq(p, n, oid_sha256, sizeof oid_sha256)) return 32;
    if (der_oid_eq(p, n, oid_sha384, sizeof oid_sha384)) return 48;
    if (der_oid_eq(p, n, oid_sha512, sizeof oid_sha512)) return 64;
    return 0;
}

static const char *der_oid_to_str(const u8 *p, size_t n, char *buf, size_t cap) {
    if (!p || !n || !cap) { if (cap) buf[0] = 0; return buf; }
    size_t off = (size_t)snprintf(buf, cap, "%u.%u", p[0] / 40u, p[0] % 40u);
    u64 val = 0;
    for (size_t i = 1; i < n; i++) {
        val = (val << 7) | (p[i] & 0x7fu);
        if (!(p[i] & 0x80u)) {
            if (off < cap) off += (size_t)snprintf(buf + off, cap - off, ".%llu", (unsigned long long)val);
            val = 0;
        }
    }
    return buf;
}

/* DER reader that also tolerates indefinite-length BER (0x80) inside PKCS#7 SignedData. */
static bool ber_read(Der *in, u8 *tag, Der *val, Der *raw) {
    if (in->n < 2) return false;
    const u8 *start = in->p;
    u8 t = in->p[0];
    size_t pos = 1;
    u8 lb = in->p[pos++];
    if (lb != 0x80) {
        size_t len = lb;
        if (lb & 0x80) {
            size_t nb = lb & 0x7fu;
            if (!nb || nb > 4 || pos + nb > in->n) return false;
            len = 0;
            for (size_t i = 0; i < nb; i++) len = (len << 8) | in->p[pos++];
        }
        if (pos + len > in->n) return false;
        if (tag) *tag = t;
        if (val) { val->p = in->p + pos; val->n = len; }
        if (raw) { raw->p = start; raw->n = pos + len; }
        in->p += pos + len; in->n -= pos + len;
        return true;
    }
    /* Indefinite length: only valid for constructed tags (bit 5 set). */
    if (!(t & 0x20)) return false;
    Der sub = {in->p + pos, in->n - pos};
    const u8 *vstart = sub.p;
    while (sub.n >= 2) {
        if (sub.p[0] == 0x00 && sub.p[1] == 0x00) {
            size_t vlen = (size_t)(sub.p - vstart);
            size_t total = (size_t)(sub.p + 2 - start);
            if (tag) *tag = t;
            if (val) { val->p = vstart; val->n = vlen; }
            if (raw) { raw->p = start; raw->n = total; }
            in->p = start + total; in->n -= total;
            return true;
        }
        u8 ct; Der cv;
        if (!ber_read(&sub, &ct, &cv, NULL)) return false;
    }
    return false;
}

static bool pkcs7_parse_cert_meta(const u8 *der, size_t len, Pkcs7Cert *out) {
    static const u8 oid_eku[]       = {0x55, 0x1D, 0x25};                         /* 2.5.29.37 */
    static const u8 oid_codesign[]  = {0x2B, 0x06, 0x01, 0x05, 0x05, 0x07, 0x03, 0x03}; /* 1.3.6.1.5.5.7.3.3 */
    static const u8 oid_timestamp[] = {0x2B, 0x06, 0x01, 0x05, 0x05, 0x07, 0x03, 0x08}; /* 1.3.6.1.5.5.7.3.8 */
    static const u8 oid_any_eku[]   = {0x55, 0x1D, 0x25, 0x00};                   /* 2.5.29.37.0 */
    memset(out, 0, sizeof *out);
    out->der = der; out->len = len;
    Der top = {der, len}, cert, tbs, fld, raw;
    u8 tag = 0;
    if (!der_read(&top, &tag, &cert, NULL) || tag != 0x30 || top.n) return false;
    if (!der_read(&cert, &tag, &tbs, NULL) || tag != 0x30) return false;
    if (tbs.n && tbs.p[0] == 0xA0) { if (!der_read(&tbs, &tag, &fld, NULL)) return false; }
    if (!der_read(&tbs, &tag, &fld, NULL) || tag != 0x02 || !fld.n) return false; /* serial */
    out->serial = fld.p; out->serial_len = fld.n;
    if (!der_read(&tbs, &tag, &fld, NULL) || tag != 0x30) return false; /* sig alg */
    if (!der_read(&tbs, &tag, &fld, &raw) || tag != 0x30) return false; /* issuer */
    out->issuer = raw.p; out->issuer_len = raw.n;
    if (!der_read(&tbs, &tag, &fld, NULL) || tag != 0x30) return false; /* validity */
    if (!der_read(&tbs, &tag, &fld, NULL) || tag != 0x30) return false; /* subject */
    if (!der_read(&tbs, &tag, &fld, NULL) || tag != 0x30) return false; /* spki */
    /* Scan optional extensions ([3] EXPLICIT SEQUENCE OF Extension) */
    while (tbs.n) {
        if (!der_read(&tbs, &tag, &fld, NULL)) break;
        if (tag == 0xA3) {
            Der exts, ext;
            if (!der_read(&fld, &tag, &exts, NULL) || tag != 0x30) break;
            while (exts.n) {
                if (!der_read(&exts, &tag, &ext, NULL) || tag != 0x30) break;
                Der eoid, eval;
                if (!der_read(&ext, &tag, &eoid, NULL) || tag != 0x06) continue;
                if (!der_read(&ext, &tag, &eval, NULL)) continue;
                if (tag == 0x01) { /* critical BOOLEAN */
                    if (!der_read(&ext, &tag, &eval, NULL)) continue;
                }
                if (tag != 0x04) continue; /* extnValue OCTET STRING */
                if (der_oid_eq(eoid.p, eoid.n, oid_eku, sizeof oid_eku)) {
                    out->has_eku = true;
                    Der ekuseq, kp;
                    if (der_read(&eval, &tag, &ekuseq, NULL) && tag == 0x30) {
                        while (ekuseq.n) {
                            if (!der_read(&ekuseq, &tag, &kp, NULL) || tag != 0x06) break;
                            if (der_oid_eq(kp.p, kp.n, oid_codesign, sizeof oid_codesign) ||
                                der_oid_eq(kp.p, kp.n, oid_any_eku, sizeof oid_any_eku))
                                out->eku_codesign = true;
                            if (der_oid_eq(kp.p, kp.n, oid_timestamp, sizeof oid_timestamp))
                                out->eku_timestamp = true;
                        }
                    }
                }
            }
        }
    }
    return true;
}

static bool serial_be_eq(const u8 *a, size_t an, const u8 *b, size_t bn) {
    while (an > 1 && a[0] == 0) { a++; an--; }
    while (bn > 1 && b[0] == 0) { b++; bn--; }
    return an == bn && an > 0 && !memcmp(a, b, an);
}

static void pkcs7_free(Pkcs7Data *d) {
    if (!d) return;
    free(d->buf);
    free(d->certs);
    free(d->signers);
    memset(d, 0, sizeof *d);
}

/* Parse a PKCS#7 ContentInfo (SignedData) DER/BER buffer. Makes an owned copy of data. */
static bool pkcs7_parse(const u8 *data, size_t len, Pkcs7Data *out) {
    static const u8 oid_signed_data[] = {0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D, 0x01, 0x07, 0x02};
    static const u8 oid_spc_indirect[] = {0x2B, 0x06, 0x01, 0x04, 0x01, 0x82, 0x37, 0x02, 0x01, 0x04};
    static const u8 oid_msg_digest[]  = {0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D, 0x01, 0x09, 0x04};
    static const u8 oid_rfc3161[]     = {0x2B, 0x06, 0x01, 0x04, 0x01, 0x82, 0x37, 0x03, 0x03, 0x01};
    static const u8 oid_nested_sig[]  = {0x2B, 0x06, 0x01, 0x04, 0x01, 0x82, 0x37, 0x02, 0x04, 0x01};
    memset(out, 0, sizeof *out);
    if (!data || len < 16) return false;
    out->buf = need(malloc(len));
    memcpy(out->buf, data, len);
    out->buf_len = len;

    Der top = {out->buf, len}, ci, ct, ctx0, sd, fld;
    u8 tag = 0;
    if (!ber_read(&top, &tag, &ci, NULL) || tag != 0x30) goto fail;
    if (!ber_read(&ci, &tag, &ct, NULL) || tag != 0x06) goto fail;
    if (!der_oid_eq(ct.p, ct.n, oid_signed_data, sizeof oid_signed_data)) goto fail;
    if (!ber_read(&ci, &tag, &ctx0, NULL) || tag != 0xA0) goto fail;
    if (!ber_read(&ctx0, &tag, &sd, NULL) || tag != 0x30) goto fail;

    /* version */
    if (!ber_read(&sd, &tag, &fld, NULL) || tag != 0x02) goto fail;
    /* digestAlgorithms */
    if (!ber_read(&sd, &tag, &fld, NULL) || tag != 0x31) goto fail;
    /* encapContentInfo / contentInfo */
    {
        Der eci, ecoid, ecwrap, eccontent;
        if (!ber_read(&sd, &tag, &eci, NULL) || tag != 0x30) goto fail;
        if (!ber_read(&eci, &tag, &ecoid, NULL) || tag != 0x06) goto fail;
        out->content_oid = ecoid.p; out->content_oid_len = ecoid.n;
        if (eci.n && ber_read(&eci, &tag, &ecwrap, NULL) && tag == 0xA0) {
            u8 inner_tag = 0;
            Der inner_raw;
            if (ber_read(&ecwrap, &inner_tag, &eccontent, &inner_raw)) {
                /* Per PKCS#7 / Authenticode: messageDigest hashes the inner value bytes
                 * of the SEQUENCE (for SpcIndirectDataContent) or OCTET STRING (for TSTInfo). */
                out->content_inner = eccontent.p;
                out->content_inner_len = eccontent.n;
                if (der_oid_eq(ecoid.p, ecoid.n, oid_spc_indirect, sizeof oid_spc_indirect) && (inner_tag == 0x30 || inner_tag == 0x04)) {
                    Der spc = eccontent, sdata, dinfo, dalg, doid, digest;
                    if (inner_tag == 0x04) { Der tmp = eccontent; if (!ber_read(&tmp, &tag, &spc, NULL) || tag != 0x30) spc.n = 0; }
                    if (ber_read(&spc, &tag, &sdata, NULL) && tag == 0x30 &&
                        ber_read(&spc, &tag, &dinfo, NULL) && tag == 0x30 &&
                        ber_read(&dinfo, &tag, &dalg, NULL) && tag == 0x30 &&
                        ber_read(&dalg, &tag, &doid, NULL) && tag == 0x06 &&
                        ber_read(&dinfo, &tag, &digest, NULL) && tag == 0x04) {
                        out->spc_digest_len = der_oid_to_hash_len(doid.p, doid.n);
                        out->spc_digest = digest.p;
                        out->spc_digest_len_bytes = digest.n;
                        out->has_spc = (out->spc_digest_len > 0 && digest.n == (size_t)out->spc_digest_len);
                    }
                }
            }
        }
    }

    /* Optional [0] certificates and [1] crls */
    while (sd.n) {
        u8 next_tag = sd.p[0];
        if (next_tag == 0xA0) {
            Der certs;
            if (!ber_read(&sd, &tag, &certs, NULL)) goto fail;
            size_t cap = 0;
            while (certs.n) {
                Der cval, craw;
                if (!ber_read(&certs, &tag, &cval, &craw)) break;
                if (tag != 0x30) continue;
                Pkcs7Cert meta;
                if (pkcs7_parse_cert_meta(craw.p, craw.n, &meta)) {
                    if (out->cert_n >= cap) { cap = cap ? cap * 2 : 8; out->certs = need(realloc(out->certs, cap * sizeof *out->certs)); }
                    out->certs[out->cert_n++] = meta;
                }
            }
        } else if (next_tag == 0xA1) {
            if (!ber_read(&sd, &tag, &fld, NULL)) goto fail;
        } else if (next_tag == 0x31) {
            /* signerInfos SET OF SignerInfo */
            Der sinfos;
            if (!ber_read(&sd, &tag, &sinfos, NULL)) goto fail;
            size_t scap = 0;
            while (sinfos.n) {
                Der si, ver, ias, iss, iss_raw, ser, dalg, doid, salg, soid, encd;
                if (!ber_read(&sinfos, &tag, &si, NULL) || tag != 0x30) goto fail;
                if (!ber_read(&si, &tag, &ver, NULL) || tag != 0x02) goto fail;
                if (!ber_read(&si, &tag, &ias, NULL) || tag != 0x30) goto fail;
                if (!ber_read(&ias, &tag, &iss, &iss_raw) || tag != 0x30) goto fail;
                if (!ber_read(&ias, &tag, &ser, NULL) || tag != 0x02) goto fail;
                if (!ber_read(&si, &tag, &dalg, NULL) || tag != 0x30) goto fail;
                if (!ber_read(&dalg, &tag, &doid, NULL) || tag != 0x06) goto fail;
                Pkcs7Signer s = {0};
                s.issuer = iss_raw.p; s.issuer_len = iss_raw.n;
                s.serial = ser.p; s.serial_len = ser.n;
                s.digest_oid = doid.p; s.digest_oid_len = doid.n;
                s.digest_len = der_oid_to_hash_len(doid.p, doid.n);
                /* optional [0] authenticatedAttributes */
                if (si.n && si.p[0] == 0xA0) {
                    Der aa;
                    if (!ber_read(&si, &tag, &aa, NULL)) goto fail;
                    s.auth_attrs = aa.p; s.auth_attrs_len = aa.n;
                    Der scan = aa;
                    while (scan.n) {
                        Der attr, aoid, aset, aval;
                        if (!ber_read(&scan, &tag, &attr, NULL) || tag != 0x30) break;
                        if (!ber_read(&attr, &tag, &aoid, NULL) || tag != 0x06) continue;
                        if (!ber_read(&attr, &tag, &aset, NULL) || tag != 0x31) continue;
                        if (der_oid_eq(aoid.p, aoid.n, oid_msg_digest, sizeof oid_msg_digest)) {
                            if (ber_read(&aset, &tag, &aval, NULL) && tag == 0x04) {
                                s.msg_digest = aval.p; s.msg_digest_len = aval.n;
                            }
                        }
                    }
                }
                /* digestEncryptionAlgorithm */
                if (!ber_read(&si, &tag, &salg, NULL) || tag != 0x30) goto fail;
                if (!ber_read(&salg, &tag, &soid, NULL) || tag != 0x06) goto fail;
                s.sig_oid = soid.p; s.sig_oid_len = soid.n;
                /* encryptedDigest */
                if (!ber_read(&si, &tag, &encd, NULL) || tag != 0x04) goto fail;
                s.enc_digest = encd.p; s.enc_digest_len = encd.n;
                /* optional [1] unauthenticatedAttributes */
                if (si.n && si.p[0] == 0xA1) {
                    Der ua;
                    if (!ber_read(&si, &tag, &ua, NULL)) goto fail;
                    s.unauth_attrs = ua.p; s.unauth_attrs_len = ua.n;
                    Der scan = ua;
                    while (scan.n) {
                        Der attr, aoid, aset, aval, araw;
                        if (!ber_read(&scan, &tag, &attr, NULL) || tag != 0x30) break;
                        if (!ber_read(&attr, &tag, &aoid, NULL) || tag != 0x06) continue;
                        if (!ber_read(&attr, &tag, &aset, NULL) || tag != 0x31) continue;
                        if (der_oid_eq(aoid.p, aoid.n, oid_rfc3161, sizeof oid_rfc3161)) {
                            if (ber_read(&aset, &tag, &aval, &araw) && tag == 0x30) {
                                s.rfc3161_der = araw.p; s.rfc3161_len = araw.n;
                            }
                        } else if (der_oid_eq(aoid.p, aoid.n, oid_nested_sig, sizeof oid_nested_sig)) {
                            if (ber_read(&aset, &tag, &aval, &araw) && tag == 0x30) {
                                s.nested_der = araw.p; s.nested_len = araw.n;
                            }
                        }
                    }
                }
                if (out->signer_n >= scap) { scap = scap ? scap * 2 : 4; out->signers = need(realloc(out->signers, scap * sizeof *out->signers)); }
                out->signers[out->signer_n++] = s;
            }
            break;
        } else {
            break;
        }
    }
    return out->signer_n > 0;
fail:
    pkcs7_free(out);
    return false;
}

typedef struct PeSecSpan { u32 raw_off; u32 raw_sz; } PeSecSpan;

static int cmp_pe_sec(const void *a, const void *b) {
    u32 oa = ((const PeSecSpan *)a)->raw_off, ob = ((const PeSecSpan *)b)->raw_off;
    return oa < ob ? -1 : oa > ob ? 1 : 0;
}

/* Compute the Microsoft Authenticode PE image hash (PE32 and PE32+) and extract the
 * embedded WIN_CERTIFICATE PKCS#7 SignedData slice. Fails closed on malformed PE headers. */
static bool pe_authenticode_extract_and_hash(const u8 *img, size_t sz, int hash_len,
                                             u8 *digest_out,
                                             const u8 **pkcs7_out, size_t *pkcs7_len_out) {
    if (!img || sz < 0x100 || img[0] != 'M' || img[1] != 'Z') return false;
    u32 pe_off = 0; memcpy(&pe_off, img + 0x3c, 4);
    if ((u64)pe_off + 24 + 96 > sz) return false;
    if (memcmp(img + pe_off, "PE\0\0", 4) != 0) return false;
    u16 num_sec = 0, opt_sz = 0;
    memcpy(&num_sec, img + pe_off + 6, 2);
    memcpy(&opt_sz, img + pe_off + 20, 2);
    size_t opt_off = (size_t)pe_off + 24;
    if (opt_off + opt_sz > sz || opt_sz < 96) return false;
    u16 magic = 0; memcpy(&magic, img + opt_off, 2);
    bool pe64 = (magic == 0x20b);
    if (!pe64 && magic != 0x10b) return false;
    size_t checksum_off = opt_off + 64;
    size_t size_of_hdrs_off = opt_off + 60;
    u32 size_of_hdrs = 0; memcpy(&size_of_hdrs, img + size_of_hdrs_off, 4);
    size_t num_rva_off = opt_off + (pe64 ? 108 : 92);
    size_t dd_off = opt_off + (pe64 ? 112 : 96);
    if (dd_off + 40 > opt_off + opt_sz) return false;
    u32 num_rva = 0; memcpy(&num_rva, img + num_rva_off, 4);
    size_t sec_dir_off = dd_off + 4 * 8; /* IMAGE_DIRECTORY_ENTRY_SECURITY = 4 */
    u32 cert_off = 0, cert_sz = 0;
    if (num_rva > 4 && sec_dir_off + 8 <= opt_off + opt_sz) {
        memcpy(&cert_off, img + sec_dir_off, 4);
        memcpy(&cert_sz, img + sec_dir_off + 4, 4);
    }
    if (pkcs7_out && pkcs7_len_out) {
        *pkcs7_out = NULL; *pkcs7_len_out = 0;
        if (cert_off && cert_sz >= 8 && (u64)cert_off + cert_sz <= sz) {
            /* Walk WIN_CERTIFICATE entries (8-byte aligned) for WIN_CERT_TYPE_PKCS_SIGNED_DATA (2). */
            size_t pos = cert_off, end = (size_t)cert_off + cert_sz;
            while (pos + 8 <= end) {
                u32 wlen = 0; u16 wrev = 0, wtype = 0;
                memcpy(&wlen, img + pos, 4);
                memcpy(&wrev, img + pos + 4, 2);
                memcpy(&wtype, img + pos + 6, 2);
                if (wlen < 8 || pos + wlen > end) break;
                if (wtype == 2 && (wrev == 0x0200 || wrev == 0x0100)) {
                    *pkcs7_out = img + pos + 8;
                    *pkcs7_len_out = wlen - 8;
                    break;
                }
                pos = (pos + wlen + 7) & ~(size_t)7;
            }
        }
    }
    if (!digest_out || !hash_len) return true;

    if (size_of_hdrs > sz || size_of_hdrs < opt_off + opt_sz) return false;
    size_t sec_tbl_off = opt_off + opt_sz;
    if (sec_tbl_off + (size_t)num_sec * 40 > size_of_hdrs) return false;

    Digest d;
    sha_init(&d, hash_len);
    /* 1. From start of file up to CheckSum */
    sha_add(&d, img, checksum_off);
    /* 2. Skip 4-byte CheckSum, hash up to Certificate Table entry in DataDirectory */
    sha_add(&d, img + checksum_off + 4, sec_dir_off - (checksum_off + 4));
    /* 3. Skip 8-byte Certificate Table entry, hash remainder of headers up to SizeOfHeaders */
    sha_add(&d, img + sec_dir_off + 8, size_of_hdrs - (sec_dir_off + 8));

    /* 4. Sort sections by PointerToRawData and hash each section's raw bytes */
    PeSecSpan *secs = num_sec ? need(calloc(num_sec, sizeof *secs)) : NULL;
    size_t nvalid = 0;
    for (u16 i = 0; i < num_sec; i++) {
        const u8 *sh = img + sec_tbl_off + (size_t)i * 40;
        u32 rsz = 0, roff = 0;
        memcpy(&rsz, sh + 16, 4);
        memcpy(&roff, sh + 20, 4);
        if (rsz == 0) continue;
        if ((u64)roff + rsz > sz) { free(secs); return false; }
        secs[nvalid].raw_off = roff;
        secs[nvalid].raw_sz = rsz;
        nvalid++;
    }
    if (nvalid > 1) qsort(secs, nvalid, sizeof *secs, cmp_pe_sec);
    size_t sum_hashed = size_of_hdrs;
    for (size_t i = 0; i < nvalid; i++) {
        sha_add(&d, img + secs[i].raw_off, secs[i].raw_sz);
        sum_hashed += secs[i].raw_sz;
    }
    free(secs);

    /* 5. Hash any extra overlay bytes excluding the certificate table at the end */
    size_t extra_end = sz;
    if (cert_off && cert_sz && (u64)cert_off + cert_sz == sz) extra_end = cert_off;
    else if (cert_off && cert_sz && (u64)cert_off + cert_sz < sz) {
        /* Certificate table not at EOF: fail closed unless cert_sz == 0 */
        return false;
    }
    if (extra_end > sum_hashed) {
        sha_add(&d, img + sum_hashed, extra_end - sum_hashed);
    }
    sha_end(&d, digest_out);
    return true;
}

/* Re-wrap authenticatedAttributes inner bytes with DER SET tag (0x31) + length for signature verification. */
static u8 *der_wrap_set(const u8 *inner, size_t n, size_t *out_len) {
    u8 hdr[6];
    size_t hl = 0;
    hdr[hl++] = 0x31;
    if (n < 128) hdr[hl++] = (u8)n;
    else if (n < 256) { hdr[hl++] = 0x81; hdr[hl++] = (u8)n; }
    else if (n < 65536) { hdr[hl++] = 0x82; hdr[hl++] = (u8)(n >> 8); hdr[hl++] = (u8)n; }
    else { hdr[hl++] = 0x83; hdr[hl++] = (u8)(n >> 16); hdr[hl++] = (u8)(n >> 8); hdr[hl++] = (u8)n; }
    u8 *buf = need(malloc(hl + n));
    memcpy(buf, hdr, hl);
    memcpy(buf + hl, inner, n);
    *out_len = hl + n;
    return buf;
}

/* Verify a single PKCS#7 SignerInfo cryptographically (messageDigest + public-key sig).
 * Returns the matched signer cert index, or -1 on failure. */
static int pkcs7_verify_signer_crypto(const Pkcs7Data *pk, const Pkcs7Signer *s) {
    if (!s->digest_len || !s->enc_digest || !s->enc_digest_len || !pk->content_inner) return -1;
    int leaf_idx = -1;
    for (size_t i = 0; i < pk->cert_n; i++) {
        if (pk->certs[i].issuer_len == s->issuer_len &&
            !memcmp(pk->certs[i].issuer, s->issuer, s->issuer_len) &&
            serial_be_eq(pk->certs[i].serial, pk->certs[i].serial_len, s->serial, s->serial_len)) {
            leaf_idx = (int)i;
            break;
        }
    }
    if (leaf_idx < 0) return -1;

    if (s->auth_attrs && s->auth_attrs_len) {
        /* Must have messageDigest matching hash(content_inner). */
        if (!s->msg_digest || s->msg_digest_len != (size_t)s->digest_len) return -1;
        u8 md[64];
        Digest d;
        sha_init(&d, s->digest_len);
        sha_add(&d, pk->content_inner, pk->content_inner_len);
        sha_end(&d, md);
        if (memcmp(md, s->msg_digest, (size_t)s->digest_len) != 0) return -1;
        /* Verify signature over SET OF authenticatedAttributes. */
        size_t set_len = 0;
        u8 *set_der = der_wrap_set(s->auth_attrs, s->auth_attrs_len, &set_len);
        bool ok = ps_host_verify_sig(pk->certs[leaf_idx].der, pk->certs[leaf_idx].len,
                                     s->digest_len, set_der, set_len,
                                     s->enc_digest, s->enc_digest_len);
        free(set_der);
        return ok ? leaf_idx : -1;
    } else {
        /* Direct signature over content_inner */
        bool ok = ps_host_verify_sig(pk->certs[leaf_idx].der, pk->certs[leaf_idx].len,
                                     s->digest_len, pk->content_inner, pk->content_inner_len,
                                     s->enc_digest, s->enc_digest_len);
        return ok ? leaf_idx : -1;
    }
}

/* Verify an RFC 3161 timestamp token (SignedData with TSTInfo) over the signer's encryptedDigest.
 * Returns verified Unix timestamp (> 0) ONLY if cryptographic signature, imprint hash, TSA EKU,
 * and TSA certificate chain all verify. Otherwise returns 0 (fail closed). */
static i64 pkcs7_verify_rfc3161(const u8 *ts_der, size_t ts_len, const u8 *sig_bytes, size_t sig_len) {
    static const u8 oid_tst_info[] = {0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D, 0x01, 0x09, 0x10, 0x01, 0x04};
    Pkcs7Data ts;
    if (!pkcs7_parse(ts_der, ts_len, &ts)) return 0;
    i64 verified_time = 0;
    if (!der_oid_eq(ts.content_oid, ts.content_oid_len, oid_tst_info, sizeof oid_tst_info) ||
        !ts.content_inner || !ts.content_inner_len || !ts.signer_n) goto done;

    /* Parse TSTInfo SEQUENCE inside content_inner */
    Der in = {ts.content_inner, ts.content_inner_len}, seq, fld, mi, alg, aoid, hval, gt;
    u8 tag = 0;
    if (!der_read(&in, &tag, &seq, NULL) || tag != 0x30) goto done;
    if (!der_read(&seq, &tag, &fld, NULL) || tag != 0x02) goto done; /* version */
    if (!der_read(&seq, &tag, &fld, NULL) || tag != 0x06) goto done; /* policy */
    if (!der_read(&seq, &tag, &mi, NULL) || tag != 0x30) goto done;  /* messageImprint */
    if (!der_read(&mi, &tag, &alg, NULL) || tag != 0x30) goto done;
    if (!der_read(&alg, &tag, &aoid, NULL) || tag != 0x06) goto done;
    if (!der_read(&mi, &tag, &hval, NULL) || tag != 0x04) goto done;
    int mlen = der_oid_to_hash_len(aoid.p, aoid.n);
    if (!mlen || hval.n != (size_t)mlen) goto done;
    u8 computed[64];
    Digest d;
    sha_init(&d, mlen); sha_add(&d, sig_bytes, sig_len); sha_end(&d, computed);
    if (memcmp(computed, hval.p, (size_t)mlen) != 0) goto done;
    if (!der_read(&seq, &tag, &fld, NULL) || tag != 0x02) goto done; /* serialNumber */
    if (!der_read(&seq, &tag, &gt, NULL) || (tag != 0x18 && tag != 0x17)) goto done; /* genTime */
    u64 ft = der_time_to_ft(tag, gt.p, gt.n);
    i64 t_unix = ft_to_unix(ft);
    if (t_unix <= 0) goto done;

    int leaf = pkcs7_verify_signer_crypto(&ts, &ts.signers[0]);
    if (leaf < 0) goto done;
    if (ts.certs[leaf].has_eku && !ts.certs[leaf].eku_timestamp) goto done;

    /* Verify TSA certificate chain against host + custom roots */
    const u8 **ed = NULL; size_t *el = NULL; size_t en = 0;
    if (ts.cert_n > 1) {
        ed = need(malloc(ts.cert_n * sizeof *ed));
        el = need(malloc(ts.cert_n * sizeof *el));
        for (size_t i = 0; i < ts.cert_n; i++) {
            if ((int)i == leaf) continue;
            ed[en] = ts.certs[i].der; el[en] = ts.certs[i].len; en++;
        }
    }
    u8 **ad = NULL; size_t *al = NULL; size_t an = 0;
    pthread_mutex_lock(&g_roots_mu);
    if (g_custom_root_n) {
        ad = need(malloc(g_custom_root_n * sizeof *ad));
        al = need(malloc(g_custom_root_n * sizeof *al));
        for (size_t i = 0; i < g_custom_root_n; i++) {
            ad[an] = need(malloc(g_custom_root_lens[i]));
            memcpy(ad[an], g_custom_roots[i], g_custom_root_lens[i]);
            al[an] = g_custom_root_lens[i];
            an++;
        }
    }
    pthread_mutex_unlock(&g_roots_mu);
    PsChainOut ch;
    bool ok = ps_host_verify_chain(ts.certs[leaf].der, ts.certs[leaf].len, ed, el, en,
                                   (const u8 *const *)ad, al, an, NULL, t_unix, &ch);
    ps_host_chain_free(&ch);
    free(ed); free(el);
    for (size_t i = 0; i < an; i++) free(ad[i]);
    free(ad); free(al);
    if (ok) verified_time = t_unix;
done:
    pkcs7_free(&ts);
    return verified_time;
}

/* Verify one PKCS#7 Authenticode SignedData against the PE image bytes. Returns Windows HRESULT/status. */
static u32 authenticode_verify_pkcs7(const u8 *img, size_t img_len, const u8 *p7, size_t p7_len, int depth) {
    if (depth > 2) return 0x80096010u; /* TRUST_E_BAD_DIGEST */
    Pkcs7Data pk;
    if (!pkcs7_parse(p7, p7_len, &pk)) return 0x80096010u; /* TRUST_E_BAD_DIGEST */
    u32 err = 0x80096010u;
    if (!pk.has_spc || !pk.spc_digest_len || !pk.signer_n) goto done;

    /* 1. Compute PE Authenticode hash with SpcIndirectDataContent's digest algorithm and compare. */
    u8 pe_hash[64];
    if (!pe_authenticode_extract_and_hash(img, img_len, pk.spc_digest_len, pe_hash, NULL, NULL)) {
        err = 0x80096010u;
        goto done;
    }
    if (memcmp(pe_hash, pk.spc_digest, (size_t)pk.spc_digest_len) != 0) {
        err = 0x80096010u; /* TRUST_E_BAD_DIGEST */
        goto done;
    }

    /* 2. Verify signer cryptographic signature (messageDigest + RSA/ECDSA verify). */
    const Pkcs7Signer *s = &pk.signers[0];
    int leaf = pkcs7_verify_signer_crypto(&pk, s);
    if (leaf < 0) {
        err = 0x80096010u; /* TRUST_E_BAD_DIGEST */
        goto done;
    }

    /* 3. Require Code Signing EKU if EKU extension is present on leaf cert. */
    if (pk.certs[leaf].has_eku && !pk.certs[leaf].eku_codesign) {
        err = 0x800B0110u; /* CERT_E_WRONG_USAGE */
        goto done;
    }

    /* 4. Verify certificate chain against host roots + process-local custom roots. */
    const u8 **ed = NULL; size_t *el = NULL; size_t en = 0;
    if (pk.cert_n > 1) {
        ed = need(malloc(pk.cert_n * sizeof *ed));
        el = need(malloc(pk.cert_n * sizeof *el));
        for (size_t i = 0; i < pk.cert_n; i++) {
            if ((int)i == leaf) continue;
            ed[en] = pk.certs[i].der; el[en] = pk.certs[i].len; en++;
        }
    }
    u8 **ad = NULL; size_t *al = NULL; size_t an = 0;
    pthread_mutex_lock(&g_roots_mu);
    if (g_custom_root_n) {
        ad = need(malloc(g_custom_root_n * sizeof *ad));
        al = need(malloc(g_custom_root_n * sizeof *al));
        for (size_t i = 0; i < g_custom_root_n; i++) {
            ad[an] = need(malloc(g_custom_root_lens[i]));
            memcpy(ad[an], g_custom_roots[i], g_custom_root_lens[i]);
            al[an] = g_custom_root_lens[i];
            an++;
        }
    }
    pthread_mutex_unlock(&g_roots_mu);

    PsChainOut ch;
    bool ok = ps_host_verify_chain(pk.certs[leaf].der, pk.certs[leaf].len, ed, el, en,
                                   (const u8 *const *)ad, al, an, NULL, 0, &ch);
    err = ok ? 0 : (ch.win_err ? ch.win_err : 0x800B0109u);
    ps_host_chain_free(&ch);

    /* If expired now, allow verification at the cryptographically verified RFC 3161 timestamp time. */
    if (!ok && err == 0x800B0101u && s->rfc3161_der && s->rfc3161_len) {
        i64 ts_time = pkcs7_verify_rfc3161(s->rfc3161_der, s->rfc3161_len, s->enc_digest, s->enc_digest_len);
        if (ts_time > 0) {
            ok = ps_host_verify_chain(pk.certs[leaf].der, pk.certs[leaf].len, ed, el, en,
                                      (const u8 *const *)ad, al, an, NULL, ts_time, &ch);
            err = ok ? 0 : (ch.win_err ? ch.win_err : 0x800B0109u);
            ps_host_chain_free(&ch);
        }
    }
    free(ed); free(el);
    for (size_t i = 0; i < an; i++) free(ad[i]);
    free(ad); free(al);

    /* If primary signature failed due to weak/expired cert but there is a nested SHA-256 signature, try it. */
    if (err != 0 && s->nested_der && s->nested_len && depth < 2) {
        u32 nerr = authenticode_verify_pkcs7(img, img_len, s->nested_der, s->nested_len, depth + 1);
        if (nerr == 0) err = 0;
    }
done:
    pkcs7_free(&pk);
    return err;
}

/* ---- HCRYPTMSG for CryptQueryObject / CryptMsgGetParam / CryptMsgClose ---- */
typedef struct WinCryptMsg {
    u32 magic;
    Pkcs7Data pk;
} WinCryptMsg;
#define WIN_CRYPT_MSG_MAGIC 0x4D534737u

static WinCryptMsg *crypt_msg_from_pkcs7(const u8 *p7, size_t p7_len, WinCertStore **out_store) {
    WinCryptMsg *m = need(calloc(1, sizeof *m));
    m->magic = WIN_CRYPT_MSG_MAGIC;
    if (!pkcs7_parse(p7, p7_len, &m->pk)) { free(m); return NULL; }
    if (out_store) {
        WinCertStore *st = cert_store_new("PKCS7", false);
        for (size_t i = 0; i < m->pk.cert_n; i++) {
            WinCertContext *cc = cert_store_add_der(st, m->pk.certs[i].der, m->pk.certs[i].len, 2);
            if (cc) cert_ctx_free(cc);
        }
        *out_store = st;
    }
    return m;
}

static bool wintrust_query_pkcs7_file(const u8 *data, size_t len, u32 expected_content,
                                      u32 *out_content_type, WinCertStore **out_store,
                                      WinCryptMsg **out_msg) {
    const u8 *p7 = NULL; size_t p7_len = 0;
    u32 ctype = 0;
    if ((expected_content & 0x400u) && len >= 0x100 && data[0] == 'M' && data[1] == 'Z') {
        if (pe_authenticode_extract_and_hash(data, len, 0, NULL, &p7, &p7_len) && p7 && p7_len)
            ctype = 10; /* CERT_QUERY_CONTENT_PKCS7_SIGNED_EMBED */
    }
    if (!p7 && (expected_content & 0x100u)) {
        p7 = data; p7_len = len;
        ctype = 8; /* CERT_QUERY_CONTENT_PKCS7_SIGNED */
    }
    if (!p7 || !p7_len) return false;
    WinCertStore *st = NULL;
    WinCryptMsg *m = crypt_msg_from_pkcs7(p7, p7_len, out_store ? &st : NULL);
    if (!m) return false;
    if (out_content_type) *out_content_type = ctype;
    if (out_store) *out_store = st;
    if (out_msg) *out_msg = m; else { pkcs7_free(&m->pk); free(m); }
    return true;
}

API(CryptMsgClose) {
    WinCryptMsg *m = P(WinCryptMsg, 0);
    if (!m || m->magic != WIN_CRYPT_MSG_MAGIC) return fail(c, E_HANDLE);
    m->magic = 0;
    pkcs7_free(&m->pk);
    free(m);
    return 1;
}

API(CryptMsgGetParam) {
    WinCryptMsg *m = P(WinCryptMsg, 0);
    u32 param = U(1), idx = U(2);
    u8 *dst = P(u8, 3);
    u32 *pcb = P(u32, 4);
    if (!m || m->magic != WIN_CRYPT_MSG_MAGIC || !pcb) return fail(c, E_PARAM);
    if (param == 5) { /* CMSG_SIGNER_COUNT_PARAM */
        u32 n = (u32)m->pk.signer_n;
        if (!dst) { *pcb = 4; return 1; }
        if (*pcb < 4) { *pcb = 4; return fail(c, E_MORE); }
        memcpy(dst, &n, 4); *pcb = 4; return 1;
    }
    if (param == 11) { /* CMSG_CERT_COUNT_PARAM */
        u32 n = (u32)m->pk.cert_n;
        if (!dst) { *pcb = 4; return 1; }
        if (*pcb < 4) { *pcb = 4; return fail(c, E_MORE); }
        memcpy(dst, &n, 4); *pcb = 4; return 1;
    }
    if (param == 12) { /* CMSG_CERT_PARAM */
        if (idx >= m->pk.cert_n) return fail(c, 0x80091007u);
        u32 need_n = (u32)m->pk.certs[idx].len;
        if (!dst) { *pcb = need_n; return 1; }
        if (*pcb < need_n) { *pcb = need_n; return fail(c, E_MORE); }
        memcpy(dst, m->pk.certs[idx].der, need_n); *pcb = need_n; return 1;
    }
    if (param == 6) { /* CMSG_SIGNER_INFO_PARAM */
        if (idx >= m->pk.signer_n) return fail(c, 0x80091007u);
        const Pkcs7Signer *s = &m->pk.signers[idx];
        char doid_s[64], soid_s[64];
        der_oid_to_str(s->digest_oid, s->digest_oid_len, doid_s, sizeof doid_s);
        der_oid_to_str(s->sig_oid, s->sig_oid_len, soid_s, sizeof soid_s);
        size_t dl = strlen(doid_s) + 1, sl = strlen(soid_s) + 1;
        /* Fixed CMSG_SIGNER_INFO is 136 bytes on x64. */
        size_t need_n = 136 + s->issuer_len + s->serial_len + dl + sl + s->enc_digest_len;
        if (!dst) { *pcb = (u32)need_n; return 1; }
        if (*pcb < need_n) { *pcb = (u32)need_n; return fail(c, E_MORE); }
        memset(dst, 0, need_n);
        u8 *cur = dst + 136;
        u32 ver = 1; memcpy(dst + 0, &ver, 4);
        /* Issuer (offset 8) */
        CryptBlob iss = {(u32)s->issuer_len, 0, (u64)cur};
        memcpy(cur, s->issuer, s->issuer_len); cur += s->issuer_len;
        memcpy(dst + 8, &iss, sizeof iss);
        /* SerialNumber (offset 24, little-endian) */
        CryptBlob ser = {(u32)s->serial_len, 0, (u64)cur};
        for (size_t i = 0; i < s->serial_len; i++) cur[i] = s->serial[s->serial_len - 1 - i];
        cur += s->serial_len;
        memcpy(dst + 24, &ser, sizeof ser);
        /* HashAlgorithm (offset 40) */
        CryptAlgId ha = {(u64)cur, {0, 0, 0}};
        memcpy(cur, doid_s, dl); cur += dl;
        memcpy(dst + 40, &ha, sizeof ha);
        /* HashEncryptionAlgorithm (offset 64) */
        CryptAlgId ea = {(u64)cur, {0, 0, 0}};
        memcpy(cur, soid_s, sl); cur += sl;
        memcpy(dst + 64, &ea, sizeof ea);
        /* EncryptedHash (offset 88) */
        CryptBlob eh = {(u32)s->enc_digest_len, 0, (u64)cur};
        memcpy(cur, s->enc_digest, s->enc_digest_len);
        memcpy(dst + 88, &eh, sizeof eh);
        *pcb = (u32)need_n;
        return 1;
    }
    return fail(c, E_UNSUP);
}

AW(CertNameToStr) {
    const CryptBlob *nb = P(CryptBlob, 1);
    u32 stype = U(2);
    u64 out = A(3); u32 cap = U(4);
    if (!nb || !nb->pb || !nb->cb) return 0;
    char buf[1024] = "";
    size_t pos = 0;
    bool x500 = (stype & 0xff) == 3; /* CERT_X500_NAME_STR */
    const char *sep = (stype & 0x02000000u) ? "; " : ", ";
    Der top = {(const u8 *)nb->pb, nb->cb}, seq, rdn, atv, oid, val;
    u8 tag = 0;
    if (der_read(&top, &tag, &seq, NULL) && tag == 0x30) {
        while (seq.n) {
            if (!der_read(&seq, &tag, &rdn, NULL) || tag != 0x31) break;
            while (rdn.n) {
                if (!der_read(&rdn, &tag, &atv, NULL) || tag != 0x30) break;
                if (!der_read(&atv, &tag, &oid, NULL) || tag != 0x06) continue;
                if (!der_read(&atv, &tag, &val, NULL)) continue;
                const char *key = NULL;
                if (oid.n == 3 && oid.p[0] == 0x55 && oid.p[1] == 0x04) {
                    switch (oid.p[2]) {
                    case 3: key = "CN"; break;
                    case 6: key = "C"; break;
                    case 7: key = "L"; break;
                    case 8: key = "S"; break;
                    case 10: key = "O"; break;
                    case 11: key = "OU"; break;
                    }
                }
                if (pos && pos + 4 < sizeof buf) pos += (size_t)snprintf(buf + pos, sizeof buf - pos, "%s", sep);
                if (x500 && key && pos + 8 < sizeof buf) pos += (size_t)snprintf(buf + pos, sizeof buf - pos, "%s=", key);
                size_t k = val.n < sizeof buf - pos - 1 ? val.n : sizeof buf - pos - 1;
                memcpy(buf + pos, val.p, k); pos += k; buf[pos] = 0;
            }
        }
    }
    u32 need_u = str_units(W, buf);
    if (!out || !cap) return need_u;
    str_cut(W, out, cap, buf);
    return need_u < cap ? need_u : cap;
}

/* ---- WinVerifyTrust (wintrust.dll) ---- */
typedef struct WinTrustFileInfo {
    u32 cb; u32 pad;
    u64 path_w;
    u64 hfile;
    u64 known_subject;
} WinTrustFileInfo;

typedef struct WinTrustData {
    u32 cb; u32 pad0;
    u64 policy_cb;
    u64 sip_data;
    u32 ui_choice;
    u32 rev_checks;
    u32 union_choice;
    u32 pad1;
    u64 union_ptr;
    u32 state_action;
    u32 pad2;
    u64 state_data;
    u64 url_ref;
    u32 prov_flags;
    u32 ui_context;
    u64 sig_settings;
} WinTrustData;

API(WinVerifyTrust) {
    static const u8 guid_generic_v2[16] = {
        0x6b, 0xc5, 0xaa, 0x00, 0x44, 0xcd, 0xd0, 0x11,
        0x8c, 0xc2, 0x00, 0xc0, 0x4f, 0xc2, 0x95, 0xee
    };
    const u8 *action = P(u8, 1);
    WinTrustData *wtd = P(WinTrustData, 2), wide = {0};
    WinTrustFileInfo file = {0};
    u32 *data32 = ps_bias ? P(u32, 2) : NULL;
    if (!action || !wtd || wtd->cb < (ps_bias ? 36u : 64u)) return 0x80070057u; /* E_INVALIDARG */
    if (data32) {
        wide.union_choice = data32[5];
        wide.union_ptr = ptr32(data32[6]);
        wide.state_action = data32[7];
        wtd = &wide;
    }
    if (memcmp(action, guid_generic_v2, 16) != 0) return 0x800B0002u; /* TRUST_E_ACTIONUNKNOWN */

    if (wtd->state_action == 2) { /* WTD_STATEACTION_CLOSE */
        if (data32) data32[8] = 0; else wtd->state_data = 0;
        return 0;
    }
    if (wtd->union_choice != 1 || !wtd->union_ptr) return 0x800B0003u; /* TRUST_E_SUBJECT_FORM_UNKNOWN */
    const WinTrustFileInfo *fi = (const WinTrustFileInfo *)wtd->union_ptr;
    if (fi->cb < (ps_bias ? 16u : 24u)) return 0x80070057u;
    if (data32) {
        const u32 *fi32 = (const u32 *)wtd->union_ptr;
        file.path_w = ptr32(fi32[1]);
        file.hfile = fi32[2] == UINT32_MAX ? ~0ull : fi32[2];
        fi = &file;
    }

    /* Read target file bytes */
    u8 *img = NULL; size_t img_len = 0;
    if (fi->hfile && fi->hfile != ~0ull) {
        HOBJ o = h_get(c, fi->hfile, T_FILE);
        if (!o) return 0x80092003u; /* CRYPT_E_FILE_ERROR */
        struct stat st;
        if (fstat(o->fd, &st) || st.st_size <= 0 || st.st_size > (256 << 20)) return 0x80092003u;
        img = need(malloc((size_t)st.st_size));
        ssize_t r = pread(o->fd, img, (size_t)st.st_size, 0);
        if (r != st.st_size) { free(img); return 0x80092003u; }
        img_len = (size_t)r;
    } else if (fi->path_w) {
        char *hp = host_path(c, str_in(c, true, fi->path_w));
        FILE *f = hp ? fopen(hp, "rb") : NULL;
        if (!f) return 0x80092003u; /* CRYPT_E_FILE_ERROR */
        fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
        if (sz <= 0 || sz > (256 << 20)) { fclose(f); return 0x80092003u; }
        img = need(malloc((size_t)sz));
        img_len = fread(img, 1, (size_t)sz, f);
        fclose(f);
        if (img_len != (size_t)sz) { free(img); return 0x80092003u; }
    } else {
        return 0x80070057u;
    }

    const u8 *p7 = NULL; size_t p7_len = 0;
    if (!pe_authenticode_extract_and_hash(img, img_len, 0, NULL, &p7, &p7_len) || !p7 || !p7_len) {
        free(img);
        return 0x800B0100u; /* TRUST_E_NOSIGNATURE */
    }
    u32 status = authenticode_verify_pkcs7(img, img_len, p7, p7_len, 0);
    free(img);
    if (wtd->state_action == 1) {
        if (data32) data32[8] = 1; else wtd->state_data = 1;
    }
    return status;
}

/* ---- Legacy CryptoAPI hashing (advapi32.dll) ---- */
typedef struct CapiHash {
    u32 alg_id;
    Digest d;
    bool finished;
    u8 out[64];
} CapiHash;

static int capi_alg_len(u32 alg) {
    switch (alg) {
    case 0x8003: return 16; /* CALG_MD5 */
    case 0x8004: return 20; /* CALG_SHA1 */
    case 0x800c: return 32; /* CALG_SHA_256 */
    case 0x800d: return 48; /* CALG_SHA_384 */
    case 0x800e: return 64; /* CALG_SHA_512 */
    default: return 0;
    }
}

API(CryptCreateHash) {
    u32 alg = U(1);
    int k = capi_alg_len(alg);
    if (!k || !A(4)) return fail(c, 0x80090008u); /* NTE_BAD_ALGID */
    CapiHash *h = need(calloc(1, sizeof *h));
    h->alg_id = alg;
    sha_init(&h->d, k);
    *P(u64, 4) = (u64)h;
    return 1;
}

API(CryptHashData) {
    CapiHash *h = P(CapiHash, 0);
    const u8 *p = P(u8, 1);
    u32 n = U(2);
    if (!h || h->finished) return fail(c, E_PARAM);
    if (n && !p) return fail(c, E_PARAM);
    if (n) sha_add(&h->d, p, n);
    return 1;
}

API(CryptGetHashParam) {
    CapiHash *h = P(CapiHash, 0);
    u32 param = U(1);
    u8 *dst = P(u8, 2);
    u32 *len = P(u32, 3);
    if (!h || !len) return fail(c, E_PARAM);
    if (param == 1) { /* HP_ALGID */
        if (!dst) { *len = 4; return 1; }
        if (*len < 4) { *len = 4; return fail(c, E_MORE); }
        memcpy(dst, &h->alg_id, 4); *len = 4; return 1;
    }
    if (param == 4) { /* HP_HASHSIZE */
        u32 k = (u32)h->d.kind;
        if (!dst) { *len = 4; return 1; }
        if (*len < 4) { *len = 4; return fail(c, E_MORE); }
        memcpy(dst, &k, 4); *len = 4; return 1;
    }
    if (param == 2) { /* HP_HASHVAL */
        u32 k = (u32)h->d.kind;
        if (!dst) { *len = k; return 1; }
        if (*len < k) { *len = k; return fail(c, E_MORE); }
        if (!h->finished) { sha_end(&h->d, h->out); h->finished = true; }
        memcpy(dst, h->out, k); *len = k; return 1;
    }
    return fail(c, 0x8009000Au); /* NTE_BAD_TYPE */
}

API(CryptDestroyHash) {
    CapiHash *h = P(CapiHash, 0);
    if (!h) return fail(c, E_PARAM);
    free(h);
    return 1;
}
