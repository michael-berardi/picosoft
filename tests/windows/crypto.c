/* System trust, deferred-close stores, CNG known-answer tests. */
#define _WIN32_WINNT 0x0a00
#include <windows.h>
#include <wincrypt.h>
#include <bcrypt.h>
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { printf("line %d: %s (%lx)\n",__LINE__,#x,GetLastError()); return 1; } } while (0)
static int matches(BYTE *b, const char *s) {
    const char *hex="0123456789abcdef";
    for (; *s; s+=2,b++) if (hex[*b>>4]!=s[0] || hex[*b&15]!=s[1]) return 0;
    return 1;
}
int main(void) {
    HCERTSTORE roots=CertOpenSystemStoreW(0,L"ROOT");
    CHECK(roots);
    PCCERT_CONTEXT ctx=NULL;
    unsigned count=0, trusted=0;
    CERT_CHAIN_PARA para={.cbSize=sizeof para};
    CERT_CHAIN_POLICY_PARA pp={.cbSize=sizeof pp};
    CERT_CHAIN_POLICY_STATUS status={.cbSize=sizeof status};
    while ((ctx=CertEnumCertificatesInStore(roots,ctx))) {
        CHECK(ctx->pbCertEncoded && ctx->cbCertEncoded>100 && ctx->pCertInfo);
        count++;
        if (!trusted) {
            PCCERT_CHAIN_CONTEXT chain=NULL;
            CHECK(CertGetCertificateChain(NULL,ctx,NULL,NULL,&para,0,NULL,&chain));
            CHECK(chain && chain->cChain && chain->rgpChain[0]->cElement);
            CHECK(CertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_BASE,chain,&pp,&status));
            if (!status.dwError) trusted++;
            CertFreeCertificateChain(chain);
        }
    }
    CHECK(count && trusted);
    ctx=CertFindCertificateInStore(roots,X509_ASN_ENCODING,0,CERT_FIND_ANY,NULL,NULL);
    WCHAR name[512];
    CHECK(ctx && CertGetNameStringW(ctx,CERT_NAME_SIMPLE_DISPLAY_TYPE,0,NULL,name,512)>1);
    HCERTSTORE temp=CertOpenStore(CERT_STORE_PROV_MEMORY,0,0,CERT_STORE_DEFER_CLOSE_UNTIL_LAST_FREE_FLAG,NULL);
    PCCERT_CONTEXT copy=NULL;
    CHECK(temp && CertAddEncodedCertificateToStore(temp,1,ctx->pbCertEncoded,ctx->cbCertEncoded,CERT_STORE_ADD_NEW,&copy));
    CHECK(CertCloseStore(temp,0) && copy->hCertStore==temp);
    CHECK(CertDuplicateCertificateContext(copy)==copy);
    CertFreeCertificateContext(copy); CertFreeCertificateContext(copy);
    CertFreeCertificateContext(ctx); CertCloseStore(roots,0);
    BYTE der[]={4,2,3,4}; CRYPT_DATA_BLOB *blob=NULL; DWORD len=0;
    CHECK(CryptDecodeObjectEx(1,X509_OCTET_STRING,der,sizeof der,CRYPT_DECODE_ALLOC_FLAG,NULL,&blob,&len));
    CHECK(blob && blob->cbData==2 && blob->pbData[1]==4); LocalFree(blob);
    BCRYPT_ALG_HANDLE a; BCRYPT_HASH_HANDLE h; BCRYPT_KEY_HANDLE k;
    BYTE d[64], key[16]={0}, iv[12]={0}, tag[16], plain[16]={0}, cipher[32], back[32];
    CHECK(!BCryptOpenAlgorithmProvider(&a,L"SHA256",NULL,0));
    CHECK(!BCryptCreateHash(a,&h,NULL,0,NULL,0,0));
    CHECK(!BCryptHashData(h,(BYTE *)"abc",3,0) && !BCryptFinishHash(h,d,32,0));
    CHECK(matches(d,"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    BCryptDestroyHash(h); BCryptCloseAlgorithmProvider(a,0);
    CHECK(!BCryptOpenAlgorithmProvider(&a,L"SHA256",NULL,BCRYPT_ALG_HANDLE_HMAC_FLAG));
    CHECK(!BCryptHash(a,(BYTE *)"key",3,(BYTE *)"abc",3,d,32));
    CHECK(matches(d,"9c196e32dc0175f86f4b1cb89289d6619de6bee699e4c378e68309ed97a1a6ab"));
    CHECK(!BCryptDeriveKeyPBKDF2(a,(BYTE *)"password",8,(BYTE *)"salt",4,2,d,32,0));
    CHECK(matches(d,"ae4d0c95af6b46d32d0adff928f06dd02a303f8ef3c251dfd6e2d85a95474c43"));
    BCryptCloseAlgorithmProvider(a,0);
    CHECK(!BCryptOpenAlgorithmProvider(&a,L"AES",NULL,0));
    CHECK(!BCryptGenerateSymmetricKey(a,&k,NULL,0,key,sizeof key,0));
    ULONG n=0;
    CHECK(!BCryptEncrypt(k,plain,16,NULL,NULL,0,cipher,32,&n,BCRYPT_BLOCK_PADDING) && n==32);
    CHECK(matches(cipher,"66e94bd4ef8a2c3b884cfa59ca342b2e"));
    CHECK(!BCryptDecrypt(k,cipher,32,NULL,NULL,0,back,32,&n,BCRYPT_BLOCK_PADDING) && n==16 && !memcmp(back,plain,16));
    BCryptDestroyKey(k);
    CHECK(!BCryptSetProperty(a,BCRYPT_CHAINING_MODE,(BYTE *)BCRYPT_CHAIN_MODE_GCM,sizeof BCRYPT_CHAIN_MODE_GCM,0));
    CHECK(!BCryptGenerateSymmetricKey(a,&k,NULL,0,key,sizeof key,0));
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO auth;
    BCRYPT_INIT_AUTH_MODE_INFO(auth);
    auth.pbNonce=iv; auth.cbNonce=sizeof iv; auth.pbTag=tag; auth.cbTag=16;
    CHECK(!BCryptEncrypt(k,plain,16,&auth,NULL,0,cipher,16,&n,0) && n==16);
    CHECK(matches(cipher,"0388dace60b6a392f328c2b971b2fe78") && matches(tag,"ab6e47d42cec13bdf53a67b21257bddf"));
    CHECK(!BCryptDecrypt(k,cipher,16,&auth,NULL,0,back,16,&n,0) && !memcmp(back,plain,16));
    tag[0]^=1;
    CHECK((DWORD)BCryptDecrypt(k,cipher,16,&auth,NULL,0,back,16,&n,0)==0xc000a002);
    BCryptDestroyKey(k); BCryptCloseAlgorithmProvider(a,0);
    puts("all checks passed"); return 0;
}
