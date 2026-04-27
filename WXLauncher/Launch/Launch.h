// Launch.h : PROJECT_NAME 应用程序的主头文件
//

#pragma once

#ifndef __AFXWIN_H__
	#error 在包含用于 PCH 的此文件之前包含“stdafx.h”
#endif

#include "resource.h"		// 主符号


// CLaunchApp:
// 有关此类的实现，请参阅 Launch.cpp
//

#define VERSION_FILE	"(version)"
#define COMMAND_FILE	"command"
#define COMMAND_ADD		"+" //"new"
#define COMMAND_DEl		"-" //"del"
#define COMMAND_RPL		"~" //"replace"
#define WXFILE_PATH		"data\\pack"
#define WXFILE_VER		"WXV1"
#define LAUNCH_VER		"0.0.0.3"

CONST CString EXE_FILENAME	= "WXLaunch.exe";
CONST CString RUN_FILENAME	= "WXLaunch.bin";
extern bool g_bRunDirect;

class CLaunchApp : public CWinApp
{
public:
	CLaunchApp();

// 重写
	public:
	virtual BOOL InitInstance();

protected:
	//分析命令行
	void _parserCmdLine(void);

// 实现

	DECLARE_MESSAGE_MAP()
};

extern CLaunchApp theApp;
