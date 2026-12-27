/* End-to-end SSPI on a loopback socket; only the guest trusts this test CA. */
#define SECURITY_WIN32
#include <winsock2.h>
#include <windows.h>
#include <security.h>
#include <schannel.h>
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { printf("line %d: %s (status %lx)\n",__LINE__,#x,(ULONG)status); return 1; } } while (0)
int main(void) {
    SECURITY_STATUS status=0;
    char wire[65536];
    FILE *f=fopen("ca.der","rb"); CHECK(f);
    size_t count=fread(wire,1,sizeof wire,f); fclose(f);
    HCERTSTORE roots=CertOpenSystemStoreA(0,"ROOT");
    CHECK(roots && CertAddEncodedCertificateToStore(roots,1,(BYTE *)wire,count,CERT_STORE_ADD_ALWAYS,NULL));
    CertCloseStore(roots,0);
    f=fopen("tls.port","r"); CHECK(f); CHECK(fgets(wire,sizeof wire,f)); fclose(f);
    WSADATA data; CHECK(!WSAStartup(0x202,&data));
    SOCKET fd=socket(AF_INET,SOCK_STREAM,0);
    struct sockaddr_in addr={.sin_family=AF_INET,.sin_port=htons(atoi(wire))};
    addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    CHECK(!connect(fd,(struct sockaddr *)&addr,sizeof addr));
    CredHandle cred; CtxtHandle ctx; TimeStamp expiry;
    SCHANNEL_CRED sch={.dwVersion=SCHANNEL_CRED_VERSION};
    status=AcquireCredentialsHandleW(NULL,UNISP_NAME_W,SECPKG_CRED_OUTBOUND,NULL,&sch,NULL,NULL,&cred,&expiry);
    CHECK(status==SEC_E_OK);
    DWORD attr=0, have=0; int first=1;
    for (;;) {
        SecBuffer input[2]={{have,SECBUFFER_TOKEN,wire},{0}}, output={0,SECBUFFER_TOKEN,NULL};
        SecBufferDesc in={0,2,input},out={0,1,&output};
        status=InitializeSecurityContextW(&cred,first?NULL:&ctx,L"localhost",ISC_REQ_ALLOCATE_MEMORY|ISC_REQ_STREAM|ISC_REQ_CONFIDENTIALITY,
            0,SECURITY_NATIVE_DREP,first?NULL:&in,0,&ctx,&out,&attr,&expiry);
        first=0;
        CHECK(status==SEC_E_OK || status==SEC_I_CONTINUE_NEEDED || status==SEC_E_INCOMPLETE_MESSAGE);
        if (output.cbBuffer) {
            CHECK(send(fd,output.pvBuffer,output.cbBuffer,0)==(int)output.cbBuffer); FreeContextBuffer(output.pvBuffer);
        }
        if (status!=SEC_E_INCOMPLETE_MESSAGE) {
            DWORD extra=input[1].BufferType==SECBUFFER_EXTRA ? input[1].cbBuffer : 0;
            if (extra) memmove(wire,wire+have-extra,extra);
            have=extra;
        }
        if (status==SEC_E_OK) break;
        if (have && status!=SEC_E_INCOMPLETE_MESSAGE) continue;
        int n=recv(fd,wire+have,sizeof wire-have,0); CHECK(n>0); have+=n;
    }
    PCCERT_CONTEXT peer=NULL;
    CHECK(!QueryContextAttributesW(&ctx,SECPKG_ATTR_REMOTE_CERT_CONTEXT,&peer) && peer && peer->hCertStore);
    DWORD bytes = 0;
    CHECK(CertGetEnhancedKeyUsage(peer, CERT_FIND_EXT_ONLY_ENHKEY_USAGE_FLAG, NULL, &bytes));
    CHECK(bytes > sizeof(CERT_ENHKEY_USAGE));
    CERT_ENHKEY_USAGE *eku = malloc(bytes);
    CHECK(eku && CertGetEnhancedKeyUsage(peer, 0, eku, &bytes));
    CHECK(eku->cUsageIdentifier == 1 && !strcmp(eku->rgpszUsageIdentifier[0], szOID_PKIX_KP_SERVER_AUTH));
    free(eku);
    CertFreeCertificateContext(peer);
    SecPkgContext_StreamSizes sizes;
    CHECK(!QueryContextAttributesA(&ctx,SECPKG_ATTR_STREAM_SIZES,&sizes));
    char msg[1024], request[]="GET / HTTP/1.0\r\nHost: localhost\r\n\r\n";
    DWORD len=strlen(request);
    memcpy(msg+sizes.cbHeader,request,len);
    SecBuffer sendbuf[4]={{sizes.cbHeader,SECBUFFER_STREAM_HEADER,msg},{len,SECBUFFER_DATA,msg+sizes.cbHeader},
        {sizes.cbTrailer,SECBUFFER_STREAM_TRAILER,msg+sizes.cbHeader+len},{0}};
    SecBufferDesc desc={0,4,sendbuf};
    status=EncryptMessage(&ctx,0,&desc,0); CHECK(!status);
    len+=sendbuf[0].cbBuffer+sendbuf[2].cbBuffer;
    CHECK(send(fd,msg,len,0)==(int)len);
    int read_more=!have;
    for (;;) {
        if (read_more) { int n=recv(fd,wire+have,sizeof wire-have,0); CHECK(n>0); have+=n; }
        SecBuffer recvbuf[4]={{have,SECBUFFER_DATA,wire},{0},{0},{0}};
        desc.pBuffers=recvbuf; status=DecryptMessage(&ctx,&desc,0,NULL);
        if (status==SEC_E_INCOMPLETE_MESSAGE) { read_more=1; continue; }
        CHECK(status==SEC_E_OK);
        if (recvbuf[1].cbBuffer) {
            CHECK(recvbuf[1].cbBuffer>=12 && !memcmp(recvbuf[1].pvBuffer,"HTTP/1.0 200",12)); break;
        }
        have=recvbuf[3].cbBuffer;
        if (have) memmove(wire,recvbuf[3].pvBuffer,have);
        read_more=!have;
    }
    CHECK(!DeleteSecurityContext(&ctx) && !FreeCredentialsHandle(&cred));
    closesocket(fd); WSACleanup(); puts("all checks passed"); return 0;
}
