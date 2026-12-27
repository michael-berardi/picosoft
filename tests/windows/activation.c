/* Same source builds the in-process class server and its registry client. */
#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <stdio.h>
#include <string.h>
static const GUID cls={0xc92aa423,0x01da,0x4204,{0xac,0x02,0x27,0x12,0xbf,0xa2,0xda,0x00}};
#ifdef SERVER
static HRESULT WINAPI query(IClassFactory *self,REFIID id,void **out) {
    if (!IsEqualGUID(id,&IID_IUnknown) && !IsEqualGUID(id,&IID_IClassFactory)) return E_NOINTERFACE;
    *out=self; return S_OK;
}
static ULONG WINAPI add(IClassFactory *self) { (void)self; return 2; }
static ULONG WINAPI release(IClassFactory *self) { (void)self; return 1; }
static HRESULT WINAPI create(IClassFactory *self,IUnknown *outer,REFIID id,void **out) {
    if (outer) return CLASS_E_NOAGGREGATION;
    return query(self,id,out);
}
static HRESULT WINAPI lock(IClassFactory *self,BOOL on) { (void)self; (void)on; return S_OK; }
static IClassFactoryVtbl vt={query,add,release,create,lock};
static IClassFactory factory={&vt};
__declspec(dllexport) HRESULT WINAPI DllGetClassObject(REFCLSID cid, REFIID id,void **out) {
    if (!IsEqualGUID(cid,&cls)) return CLASS_E_CLASSNOTAVAILABLE;
    return query(&factory,id,out);
}
#else
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n",__LINE__,#x); return 1; } } while (0)
int main(void) {
    WCHAR dll[600]; HKEY k; IUnknown *obj=NULL; IClassFactory *factory=NULL;
    CHECK(GetFullPathNameW(L"activation.dll",600,dll,NULL));
    CHECK(!CoInitialize(NULL));
    CHECK(!RegCreateKeyExW(HKEY_CLASSES_ROOT,L"CLSID\\{C92AA423-01DA-4204-AC02-2712BFA2DA00}\\InprocServer32",0,NULL,0,KEY_WRITE,NULL,&k,NULL));
    CHECK(!RegSetValueExW(k,NULL,0,REG_SZ,(BYTE *)dll,(wcslen(dll)+1)*2));
    RegCloseKey(k);
    CHECK(!CoGetClassObject(&cls,CLSCTX_INPROC_SERVER,NULL,&IID_IClassFactory,(void **)&factory));
    CHECK(IClassFactory_Release(factory)==1);
    CHECK(!CoCreateInstance(&cls,NULL,CLSCTX_INPROC_SERVER,&IID_IUnknown,(void **)&obj));
    CHECK(IUnknown_AddRef(obj)==2 && IUnknown_Release(obj)==1);
    CoUninitialize(); puts("all checks passed"); return 0;
}
#endif
