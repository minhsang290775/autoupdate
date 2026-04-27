// Launch.cpp : 定义应用程序的类行为。
//

#include "stdafx.h"
#include "Launch.h"
#include "LaunchDlg.h"

#ifdef _DEBUG
#define new DEBUG_NEW
#endif

// CLaunchApp

BEGIN_MESSAGE_MAP(CLaunchApp, CWinApp)
	ON_COMMAND(ID_HELP, CWinApp::OnHelp)
END_MESSAGE_MAP()


// CLaunchApp 构造

CLaunchApp::CLaunchApp()
{
	// TODO: 在此处添加构造代码，
	// 将所有重要的初始化放置在 InitInstance 中
}


// 唯一的一个 CLaunchApp 对象

CLaunchApp theApp;

bool g_bRunDirect			= false;
// CLaunchApp 初始化

BOOL CLaunchApp::InitInstance()
{
	//分析命令行
	_parserCmdLine();

	if(!g_bRunDirect)
	{
		char szModuleName[1024];
		GetModuleFileName( NULL, szModuleName, 1024 );
		CString strModule = PathFindFileName( szModuleName );
		DWORD dwTimes = 0;
		if( strModule.CompareNoCase( EXE_FILENAME ) == 0 ) {
			if( PathFileExists( RUN_FILENAME ) ) {
				while( true ) {
					SetFileAttributes( RUN_FILENAME, FILE_ATTRIBUTE_NORMAL );
					if( DeleteFile( RUN_FILENAME ) == FALSE ) {
						Sleep( 100 );
						if( dwTimes ++ == 10 ) return FALSE;
						continue;
					}
					break;
				}
			}
			dwTimes = 0;
			while( true ) {
				if( CopyFile( EXE_FILENAME, RUN_FILENAME, FALSE ) ) {
					STARTUPINFO si = {0};
					si.cb = sizeof( STARTUPINFO );
					si.dwFlags = STARTF_FORCEONFEEDBACK;
					PROCESS_INFORMATION ri = {0};
					CreateProcess( RUN_FILENAME, 0, 0, 0, 0, 0, 0, 0, &si, &ri );//运行这个bin
					return FALSE;
				}
				Sleep( 100 );
				if( dwTimes ++ == 10 )  break;
			}
		}

		Sleep( 1*1000 );
	}
	//Sleep( 1*1000 );

	InitCommonControls();

	CWinApp::InitInstance();

	if (!AfxSocketInit())
	{
		AfxMessageBox(IDP_SOCKETS_INIT_FAILED);
		return FALSE;
	}

	AfxEnableControlContainer();

	//Display Main UI
	CLaunchDlg dlg;
	m_pMainWnd = &dlg;
	dlg.DoModal();

	// 由于对话框已关闭，所以将返回 FALSE 以便退出应用程序，
	// 而不是启动应用程序的消息泵。
	return FALSE;
}

//分析命令行
void CLaunchApp::_parserCmdLine(void)
{
	CString strCmdLine = ::GetCommandLine();

	//之际从自身运行，不再生成Launch.bin
	int nDot = strCmdLine.Find("-direct");
	if(nDot != -1)
	{
		g_bRunDirect = true;
	}
}
