#pragma once
// Uniquement pour les essais sous Wine (compile avec -DNS_WINE) : fonctions absentes de Wine -> "non pris en charge"
#include <windows.h>
#include <cstring>
static LONG WINAPI ns_ko(void*,int){return (LONG)0xC0000002;}
static void ns_iat(const char*mod,const char*fn,void*rep){HMODULE m=LoadLibraryA(mod);if(!m)return;BYTE*b=(BYTE*)m;auto nt=(IMAGE_NT_HEADERS*)(b+((IMAGE_DOS_HEADER*)b)->e_lfanew);
 auto d=(IMAGE_IMPORT_DESCRIPTOR*)(b+nt->OptionalHeader.DataDirectory[1].VirtualAddress);for(;d->Name;d++){auto n=(IMAGE_THUNK_DATA*)(b+d->OriginalFirstThunk);auto t=(IMAGE_THUNK_DATA*)(b+d->FirstThunk);
 for(;n->u1.AddressOfData;n++,t++){if(n->u1.Ordinal>>63)continue;auto i=(IMAGE_IMPORT_BY_NAME*)(b+n->u1.AddressOfData);if(!strcmp((char*)i->Name,fn)){DWORD o;VirtualProtect(t,8,PAGE_READWRITE,&o);t->u1.Function=(ULONGLONG)rep;VirtualProtect(t,8,o,&o);}}}}
static void ns_wine(){ns_iat("libobs-d3d11.dll","D3DKMTSetProcessSchedulingPriorityClass",(void*)ns_ko);}
