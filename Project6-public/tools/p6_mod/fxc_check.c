// Compile a shader with Microsoft's d3dcompiler_47, as the game does. Linux: build with x86_64-w64-mingw32-gcc, run under wine
// next to d3dcompiler_47.dll with WINEDLLOVERRIDES=d3dcompiler_47=n.  fxc_check.exe file.hlsl ps_5_0
#include <windows.h>
#include <d3dcompiler.h>
#include <stdio.h>
typedef HRESULT (WINAPI *PC)(LPCVOID,SIZE_T,LPCSTR,const D3D_SHADER_MACRO*,ID3DInclude*,LPCSTR,LPCSTR,UINT,UINT,ID3DBlob**,ID3DBlob**);
int main(int c,char**v){
  static char src[1<<20]; FILE*f=fopen(v[1],"rb"); size_t n=fread(src,1,sizeof src,f);
  PC comp=(PC)GetProcAddress(LoadLibraryA("d3dcompiler_47.dll"),"D3DCompile");
  ID3DBlob*code=0,*err=0; HRESULT hr=comp(src,n,v[1],0,(ID3DInclude*)1,"main",v[2],D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&err);
  if(err) printf("%s",(char*)err->lpVtbl->GetBufferPointer(err));
  printf("%s %s %s\n",v[1],v[2],FAILED(hr)?"FAILED":"OK"); return FAILED(hr);
}
