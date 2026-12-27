/* Authenticode signature verification (WinVerifyTrust, CryptQueryObject, CryptMsgGetParam, CryptoAPI hashing). */
#include <windows.h>
#include <wintrust.h>
#include <softpub.h>
#include <wincrypt.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { printf("line %d: %s (err=0x%lx)\n", __LINE__, #x, GetLastError()); ExitProcess(1); } } while (0)

static LONG verify_file(const WCHAR *path) {
    WINTRUST_FILE_INFO fi = {0};
    fi.cbStruct = sizeof(fi);
    fi.pcwszFilePath = path;
    WINTRUST_DATA wd = {0};
    wd.cbStruct = sizeof(wd);
    wd.dwUIChoice = WTD_UI_NONE;
    wd.fdwRevocationChecks = WTD_REVOKE_NONE;
    wd.dwUnionChoice = WTD_CHOICE_FILE;
    wd.pFile = &fi;
    wd.dwStateAction = WTD_STATEACTION_VERIFY;
    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    LONG r = WinVerifyTrust(NULL, &action, &wd);
    wd.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(NULL, &action, &wd);
    return r;
}

static BYTE *read_all(const char *path, DWORD *out_len) {
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return NULL;
    DWORD sz = GetFileSize(f, NULL);
    BYTE *b = (BYTE *)HeapAlloc(GetProcessHeap(), 0, sz ? sz : 1);
    DWORD rd = 0;
    CHECK(ReadFile(f, b, sz, &rd, NULL) && rd == sz);
    CloseHandle(f);
    *out_len = sz;
    return b;
}

int main(void) {
    /* 1. Legacy CryptoAPI SHA-256 test vector ("abc") */
    HCRYPTPROV prov = 0;
    HCRYPTHASH h = 0;
    CHECK(CryptAcquireContextW(&prov, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT));
    CHECK(CryptCreateHash(prov, CALG_SHA_256, 0, 0, &h));
    CHECK(CryptHashData(h, (const BYTE *)"abc", 3, 0));
    DWORD hlen = 0, sz4 = sizeof(hlen);
    CHECK(CryptGetHashParam(h, HP_HASHSIZE, (BYTE *)&hlen, &sz4, 0) && hlen == 32);
    BYTE digest[32];
    CHECK(CryptGetHashParam(h, HP_HASHVAL, digest, &hlen, 0) && hlen == 32);
    static const BYTE exp_abc[32] = {
        0xba,0x78,0x16,0xbf,0x8f,0x01,0xcf,0xea,0x41,0x41,0x40,0xde,0x5d,0xae,0x22,0x23,
        0xb0,0x03,0x61,0xa3,0x96,0x17,0x7a,0x9c,0xb4,0x10,0xff,0x61,0xf2,0x00,0x15,0xad
    };
    CHECK(memcmp(digest, exp_abc, 32) == 0);
    CHECK(CryptDestroyHash(h));
    CHECK(CryptReleaseContext(prov, 0));

    /* 2. Unsigned executable must fail closed with TRUST_E_NOSIGNATURE */
    CHECK(verify_file(L"wt_unsigned.exe") == (LONG)TRUST_E_NOSIGNATURE);

    /* 3. Signed executable BEFORE trusting test CA must fail closed with CERT_E_UNTRUSTEDROOT */
    CHECK(verify_file(L"wt_signed.exe") == (LONG)CERT_E_UNTRUSTEDROOT);

    /* 4. Add disposable test CA to process-local ROOT store */
    DWORD ca_len = 0;
    BYTE *ca_der = read_all("wt_ca.der", &ca_len);
    CHECK(ca_der && ca_len > 0);
    HCERTSTORE root = CertOpenSystemStoreW(0, L"ROOT");
    CHECK(root != NULL);
    CHECK(CertAddEncodedCertificateToStore(root, X509_ASN_ENCODING, ca_der, ca_len, CERT_STORE_ADD_USE_EXISTING, NULL));
    CertCloseStore(root, 0);
    HeapFree(GetProcessHeap(), 0, ca_der);

    /* 5. Now signed executable must verify cleanly */
    LONG ok = verify_file(L"wt_signed.exe");
    CHECK(ok == ERROR_SUCCESS);

    /* 6. Tampered PE body must fail closed with TRUST_E_BAD_DIGEST */
    CHECK(verify_file(L"wt_tampered.exe") == (LONG)TRUST_E_BAD_DIGEST);

    /* 7. Tampered PKCS#7 signature bytes must fail closed with TRUST_E_BAD_DIGEST */
    CHECK(verify_file(L"wt_badsig.exe") == (LONG)TRUST_E_BAD_DIGEST);

    /* 8. CryptQueryObject + CryptMsgGetParam + CertFindCertificateInStore + CertNameToStrW */
    HCERTSTORE hStore = NULL;
    HCRYPTMSG hMsg = NULL;
    DWORD enc = 0, ctype = 0, ftype = 0;
    CHECK(CryptQueryObject(CERT_QUERY_OBJECT_FILE, L"wt_signed.exe",
            CERT_QUERY_CONTENT_FLAG_PKCS7_SIGNED_EMBED,
            CERT_QUERY_FORMAT_FLAG_BINARY, 0, &enc, &ctype, &ftype,
            &hStore, &hMsg, NULL));
    CHECK(hStore && hMsg && ctype == CERT_QUERY_CONTENT_PKCS7_SIGNED_EMBED);
    DWORD cb = 0;
    CHECK(CryptMsgGetParam(hMsg, CMSG_SIGNER_INFO_PARAM, 0, NULL, &cb) && cb >= sizeof(CMSG_SIGNER_INFO));
    PCMSG_SIGNER_INFO si = (PCMSG_SIGNER_INFO)HeapAlloc(GetProcessHeap(), 0, cb);
    CHECK(CryptMsgGetParam(hMsg, CMSG_SIGNER_INFO_PARAM, 0, si, &cb));
    CERT_INFO ci = {0};
    ci.Issuer = si->Issuer;
    ci.SerialNumber = si->SerialNumber;
    PCCERT_CONTEXT cc = CertFindCertificateInStore(hStore, X509_ASN_ENCODING | PKCS_7_ASN_ENCODING,
        0, CERT_FIND_SUBJECT_CERT, &ci, NULL);
    CHECK(cc != NULL);
    WCHAR cn[128] = {0};
    CHECK(CertGetNameStringW(cc, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, NULL, cn, 128) > 1);
    CHECK(wcscmp(cn, L"TestCodeSigner") == 0);
    WCHAR x500[256] = {0};
    CHECK(CertNameToStrW(X509_ASN_ENCODING, &cc->pCertInfo->Subject, CERT_X500_NAME_STR, x500, 256) > 1);
    CHECK(wcsstr(x500, L"CN=TestCodeSigner") != NULL);
    CertFreeCertificateContext(cc);
    HeapFree(GetProcessHeap(), 0, si);
    CHECK(CryptMsgClose(hMsg));
    CHECK(CertCloseStore(hStore, 0));

    puts("wintrust ok");
    return 0;
}
