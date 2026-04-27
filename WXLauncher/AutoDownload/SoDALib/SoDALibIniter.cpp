#include "SoDALibIniter.h"

#include <windows.h>
#include <shlwapi.h>
#pragma comment(lib, "shlwapi.lib")

namespace SODA
{

#define SODALIB_DEFINE(NAME) NAME##_Func * NAME
#define SODALIB_INIT(DLL, NAME) \
	NAME = (NAME##_Func *)GetProcAddress(DLL, #NAME) 
#define SODALIB_FINI(NAME) NAME = NULL

SODALIB_DEFINE(CreateSoDATask);
SODALIB_DEFINE(SoDASetCallback);
SODALIB_DEFINE(SoDASetDownloadMode);
SODALIB_DEFINE(SoDASetPingback);
SODALIB_DEFINE(SoDADownloadUrl);
SODALIB_DEFINE(SoDAResumeFile);
SODALIB_DEFINE(SoDASetFileName);
SODALIB_DEFINE(SoDAPauseDownload);
SODALIB_DEFINE(SoDACancelDownload);
SODALIB_DEFINE(SoDAGetStatusInfo);
SODALIB_DEFINE(SoDAWaitDownload);
SODALIB_DEFINE(DestroySoDATask);

HMODULE hDll;

bool InitSoDALib()
{
	char szResult[256];
	DWORD dwSize = 255;
	DWORD dwType;

	if(SHGetValue(HKEY_LOCAL_MACHINE, "Software\\RedToo\\Download", "", &dwType,
		(void *)&szResult, &dwSize) != ERROR_SUCCESS || dwType != REG_SZ)
		return false;

	strcat(szResult, "\\SoDALib.dll");

	hDll = LoadLibrary(szResult);
	if(!hDll) return false;

	SODALIB_INIT(hDll, CreateSoDATask);
	SODALIB_INIT(hDll, SoDASetCallback);
	SODALIB_INIT(hDll, SoDASetDownloadMode);
	SODALIB_INIT(hDll, SoDASetPingback);
	SODALIB_INIT(hDll, SoDADownloadUrl);
	SODALIB_INIT(hDll, SoDAResumeFile);
	SODALIB_INIT(hDll, SoDASetFileName);
	SODALIB_INIT(hDll, SoDAPauseDownload);
	SODALIB_INIT(hDll, SoDACancelDownload);
	SODALIB_INIT(hDll, SoDAGetStatusInfo);
	SODALIB_INIT(hDll, SoDAWaitDownload);
	SODALIB_INIT(hDll, DestroySoDATask);
	
	return true;
}

bool FiniSoDALib()
{
	FreeLibrary(hDll);

	SODALIB_FINI(CreateSoDATask);
	SODALIB_FINI(SoDASetCallback);
	SODALIB_FINI(SoDASetDownloadMode);
	SODALIB_FINI(SoDASetPingback);
	SODALIB_FINI(SoDADownloadUrl);
	SODALIB_FINI(SoDAResumeFile);
	SODALIB_FINI(SoDASetFileName);
	SODALIB_FINI(SoDAPauseDownload);
	SODALIB_FINI(SoDACancelDownload);
	SODALIB_FINI(SoDAGetStatusInfo);
	SODALIB_FINI(SoDAWaitDownload);
	SODALIB_FINI(DestroySoDATask);
	return true;
}
}