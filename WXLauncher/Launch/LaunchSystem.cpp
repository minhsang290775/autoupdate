#include "StdAfx.h"
#include "Launch.h"
#include "LaunchSystem.h"
#include "LaunchUtil.h"
#include "AutoDownload.h"
#include "Resource.h"
#include "UpdateSystem.h"
//#include "FixSystem.h"
#include  <io.h>
#include <zzip/zzip.h>

/***************************************************
	全局数据
****************************************************/
LaunchSystem* LaunchSystem::s_pMe = 0;

/***************************************************
	构造
****************************************************/
LaunchSystem::LaunchSystem() :
	m_theProcedure(PRO_NONE), 
	m_hWorkThread(0),
	//m_hFixThread(0),
	m_hNotifyWnd(0),
	m_pUpdateSystem(0),
	//m_pFixSystem(0),
	m_dwInternetState(-1),
	m_nUpdateExit(-1)
{
	s_pMe = this;

	//尝试创建soda下载器
	//m_pAutodownload = CAutoDownload::createInstance(CAutoDownload::AT_SODA);
	//失败,可能是用户没有安装Sogou Toolbar
	//if(0 == m_pAutodownload)
	//{
		m_pAutodownload = CAutoDownload::createInstance(CAutoDownload::AT_ANT); 
	//}
}

/***************************************************
	析构
****************************************************/
LaunchSystem::~LaunchSystem()
{
	CAutoDownload::destroyInsance(m_pAutodownload);
	m_pAutodownload = 0;

	delete m_pUpdateSystem;
	m_pUpdateSystem = 0;

	s_pMe = 0;
	if( m_hWorkThread ) { ::CloseHandle( m_hWorkThread ); m_hWorkThread = 0; }
	//if( m_hFixThread ) { ::CloseHandle( m_hFixThread ); m_hFixThread = 0; }
}

/***************************************************
	系统初始化
****************************************************/
void LaunchSystem::init(HWND hWnd, const char* szIniFile)
{
	CHAR szTemp[MAX_PATH] = {0};

	m_hNotifyWnd = hWnd;

	//当前目录
	CHAR szCurrentDir[MAX_PATH] = {0};
	::GetCurrentDirectory(MAX_PATH, szCurrentDir);

	//创建临时目录
	strncpy(szTemp, szCurrentDir, MAX_PATH);
	PathAppend(szTemp, "Patch");
	PathAddBackslash(szTemp);
	m_strPatchDir = szTemp;
	CreateDirectory(m_strPatchDir.c_str(), 0);

	//读入设置
	CHAR szFullIni[MAX_PATH] = {0};
	strncpy(szFullIni, szCurrentDir, MAX_PATH);
	PathAppend(szFullIni, szIniFile);
	m_strIniFile = szFullIni;

	//信息文件URL
	::GetPrivateProfileString("WXLaunch", "WXMAINPAGE", "", szTemp, MAX_PATH, szFullIni);
	m_strHelpURL = szTemp;

	//游戏exe
	::GetPrivateProfileString("WXLaunch", "WXCLIENT", "", szTemp, MAX_PATH, szFullIni);
	m_strGameExe = szTemp;

	//游戏配置文件
	::GetPrivateProfileString("WXLaunch", "WXCONFIG", "", szTemp, MAX_PATH, szFullIni);
	m_strGameConfig = szTemp;

	//Patch文件
	::GetPrivateProfileString("WXLaunch", "WXPATCH", "", szTemp, MAX_PATH, szFullIni);
	m_strPatchFile.first = szTemp;
	m_strPatchFile.second = m_strPatchDir + "WXPatchInfo.txt";

	//LoginServer文件
	::GetPrivateProfileString("WXLaunch", "WXLOGINSERVER", "", szTemp, MAX_PATH, szFullIni);
	m_strServerInfo.first = szTemp;
	m_strServerInfo.second = m_strPatchDir + "WXLoginServer.txt";

	//FairyResources配置文件,用于读包信息
	::GetPrivateProfileString("WXLaunch", "WXRESOURCE", "", szTemp, MAX_PATH, szFullIni);
	m_strFairyConfig = szTemp;

	//Lanch最新版本
	::GetPrivateProfileString("WXLaunch", "WXLAUNCH", "", szTemp, MAX_PATH, szFullIni);
	m_strLanchFile.first = szTemp;
	m_strLanchFile.second = m_strPatchDir + "WXLaunch.zip";

	//启动工作线程
	UINT nThreadID;
	m_hWorkThread = (HANDLE)_beginthreadex(0, 0, _workThread, this, CREATE_SUSPENDED, &nThreadID);
	::ResumeThread(m_hWorkThread);
}
/*
void LaunchSystem::fix()
{
	if( m_hNotifyWnd == 0 ) {
		//没有调用init，不能进行FIX
		return;
	}
	//if( m_nUpdateExit == 0 ) {
	//	//正常退出，不用FIX
	//	return;
	//}
	if( ::WaitForSingleObject( m_hWorkThread, 1 ) != WAIT_OBJECT_0 ) {
		//下载升级线程还没有执行完，不能进行FIX
		return;
	}

	UINT nThreadID;
	m_hFixThread = (HANDLE)_beginthreadex(0, 0, _fixThread, this, CREATE_SUSPENDED, &nThreadID);
	::ResumeThread(m_hFixThread);
}
*/
/***************************************************
	工作线程
****************************************************/
unsigned int LaunchSystem::_workThread(void* lpParam)
{
	((LaunchSystem*)lpParam)->workThread();
	return 0;
}

/***************************************************
	工作线程
****************************************************/
//unsigned int LaunchSystem::_fixThread(void* lpParam)
//{
//	((LaunchSystem*)lpParam)->fixThread();
//	return 0;
//}

void LaunchSystem::workThread(void)
{
	m_nUpdateExit = -2;

	//----------------------------------------------
	//创建下载控制窗口
	WNDCLASSEX wcex;
	ZeroMemory(&wcex, sizeof(WNDCLASSEX));

	HINSTANCE hInstance =  ::GetModuleHandle(0);
	wcex.cbSize = sizeof(WNDCLASSEX); 
	wcex.lpfnWndProc	= (WNDPROC)downloadWndProc;
	wcex.hInstance		= hInstance;
	wcex.lpszClassName	= "LAUNCH_CMD_WINDOW_CLASS";
	RegisterClassEx(&wcex);
	
	m_hDownloadWnd = CreateWindow("LAUNCH_CMD_WINDOW_CLASS", "", 0,
		0, 0, 0, 0, NULL, NULL, hInstance, NULL);
	UpdateWindow(m_hDownloadWnd);

	::SetWindowLong(m_hDownloadWnd, GWL_USERDATA, (LONG)(DWORD_PTR)this);

	do {
	//----------------------------------------------
	//进入流程 "检查网络"
	if( enterProcedure_CheckInternetState() == false ) {
		CString strErrInfo;
		strErrInfo.LoadString( IDS_LOCAL_NET_ERR );
		::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)(LPCTSTR)strErrInfo, 0);
		m_nUpdateExit = -2;
		break;
	}

	//----------------------------------------------
	//进入流程 "检查磁盘空间"
	if( enterProcedure_CheckDiskState() == false ) {
		CString strErrInfo;
		strErrInfo.Format( IDS_NOT_ENOUGH_SPACE, MAX_NEED_SPACE/1024/1024 );
		//strErrInfo.LoadString( IDS_NOT_ENOUGH_SPACE );
		::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)(LPCTSTR)strErrInfo, 0);
		m_nUpdateExit = -5;
		break;
	}

	//----------------------------------------------
	//进入流程 "下载最新版本信息"
	if(!enterProcedure_DownloadPatchInfo()) {
		m_nUpdateExit = -3;
		break;
	}
	else {
		//创建更新系统
		CString strErrInfo;
		m_pUpdateSystem = new UpdateSystem;
		if( !(m_pUpdateSystem->Init( m_hNotifyWnd, PRO_INSTALL_PATCH, m_strPatchFile.second.c_str(), m_strFairyConfig.c_str(), strErrInfo )) )
		{
			m_nUpdateExit = -3;
			CString strAnsysPatchFault;
			strAnsysPatchFault.Format( IDS_ANSYS_PATCH_INFO, strErrInfo );
			::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)(LPCTSTR)strAnsysPatchFault, 0);
			break;
		}
	}

	//----------------------------------------------
	//进入流程 "下载最新Launch"
	if( m_pUpdateSystem->GetLastLaunchVersion() != LAUNCH_VER )
	{
		if( enterProcedure_DownloadLaunch() )
		{
			m_nUpdateExit = 1;
			::SendMessage(m_hNotifyWnd, NM_OK, 0, 0);
			break;
		}
	}

	//----------------------------------------------
	//进入流程 "下载最新版本"
	if(!enterProcedure_DownloadPatch()) {
		m_nUpdateExit = -3;
		break;
	}

	//----------------------------------------------
	//进入流程 "下载最新服务器负载信息"
	if(!enterProcedure_DownloadServerInfo()) {
		m_nUpdateExit = -3;
		break;
	}

	//----------------------------------------------
	//进入流程 "安装最新版本"
	if(!enterProcedure_Install()) {
		m_nUpdateExit = -4;
		break;
	}

	//正常结束
	m_nUpdateExit = 2;		
	::SendMessage(m_hNotifyWnd, NM_OK, 0, 0);

	}while(false);

	//----------------------------------------------
	//关闭窗口
	::DestroyWindow(m_hDownloadWnd);
	m_hDownloadWnd = 0;
}
/*
void LaunchSystem::fixThread(void)
{
	//----------------------------------------------
	//创建下载控制窗口
	WNDCLASSEX wcex;
	ZeroMemory(&wcex, sizeof(WNDCLASSEX));

	HINSTANCE hInstance =  ::GetModuleHandle(0);
	wcex.cbSize = sizeof(WNDCLASSEX); 
	wcex.lpfnWndProc	= (WNDPROC)downloadWndProc;
	wcex.hInstance		= hInstance;
	wcex.lpszClassName	= "LAUNCH_CMD_WINDOW_CLASS";
	RegisterClassEx(&wcex);

	m_hDownloadWnd = CreateWindow("LAUNCH_CMD_WINDOW_CLASS", "", 0,
		0, 0, 0, 0, NULL, NULL, hInstance, NULL);
	UpdateWindow(m_hDownloadWnd);

	::SetWindowLong(m_hDownloadWnd, GWL_USERDATA, (LONG)(DWORD_PTR)this);

	//----------------------------------------------
	//进入流程 "检查网络"
	if( enterProcedure_CheckInternetState() == false ) {
		CString strErrInfo;
		strErrInfo.LoadString( IDS_LOCAL_NET_ERR );
		::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)(LPCTSTR)strErrInfo, 0);
		return;
	}

	//----------------------------------------------
	//进入流程 "下载最新版本信息"
	if( enterProcedure_DownloadPatchInfo() == false ) {
		return; 
	}
	else {
		//创建FIX系统
		CString strErrInfo;
		m_pFixSystem = new FixSystem;
		if( !(m_pFixSystem->Init( m_hNotifyWnd, PRO_INSTALL_PATCH, m_strPatchFile.second.c_str(), m_strFairyConfig.c_str(), strErrInfo )) )
		{
			CString strAnsysPatchFault;
			strAnsysPatchFault.Format( IDS_FIXSYS_START_ERR, strErrInfo );
			::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)(LPCTSTR)strAnsysPatchFault, 0);
			return;
		}
	}

	//----------------------------------------------
	//进入流程 "分析并且下载"
	if( enterProcedure_ParseFiles() == false ) {
		return;
	}

	//----------------------------------------------
	//关闭窗口
	::DestroyWindow(m_hDownloadWnd);
	m_hDownloadWnd = 0;
}
*/
/*******************************************************
		下载工作命令接收窗口
********************************************************/
LRESULT CALLBACK LaunchSystem::downloadWndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	LaunchSystem* pThis = (LaunchSystem*)(DWORD_PTR)::GetWindowLong(hWnd, GWL_USERDATA);
	if(pThis)
	{
		CAutoDownload* pDownload = pThis->m_pAutodownload;
		UpdateSystem* pUpdateSystem = pThis->m_pUpdateSystem;

		if(message == CAutoDownload::AM_BEGIN)
		{
			//开始工作...

			return TRUE;
		}
		else if(message == CAutoDownload::AM_STATUSUPDATE)
		{
			//开始连接服务器...
			if(pDownload->getState() == CAutoDownload::AS_BUSY_QUERY)
			{
				CString strTemp;
				strTemp.Format(IDS_DOWNLOADING, pDownload->getUrlFileName().c_str());
				::SendMessage(pThis->m_hNotifyWnd, NM_STATUS, (WPARAM)(LPCTSTR)strTemp, 0);

				strTemp.LoadString(IDS_DOWNLOAD_QUER);
				::SendMessage(pThis->m_hNotifyWnd, NM_FILE, (WPARAM)(LPCTSTR)(LPCTSTR)strTemp, 0);
			}
			//成功结束!
			else if(pDownload->getStateCategory() == CAutoDownload::AC_FINISH_SUCCESS)
			{
				//...
				//::SendMessage(pThis->m_hNotifyWnd, NM_FILE, (WPARAM)(LPCTSTR)"下载结束", 0);
			}
			//失败结束!
			else if(pDownload->getStateCategory() == CAutoDownload::AC_FINISH_FAILED)
			{
				//...
			}

			return TRUE;
		}
		else if(message == CAutoDownload::AM_SIZEUPDATE)
		{
			__int64 nFileSize, nReadSize;

			//刷新进度条
			pDownload->getFileSize(nFileSize, nReadSize);
			::SendMessage(pThis->m_hNotifyWnd, NM_PROCESS1, (WPARAM)(int)(nReadSize*100.0/nFileSize), 0);

			//刷新速度显示
			static DWORD nLast = 0;
			DWORD nTimeNow  = ::GetTickCount();
			if(nTimeNow - nLast > 1000)
			{
				int nSpeed = pDownload->getSpeedInfo();

				CString strTemp;
				strTemp.Format(IDS_DOWNLOAD_SPEED, 
						CAutoDownload::fileSize2String(nReadSize).c_str(), 
						CAutoDownload::fileSize2String(nFileSize).c_str(), 
						CAutoDownload::fileSize2String(nSpeed).c_str());

				::SendMessage(pThis->m_hNotifyWnd, NM_FILE, (WPARAM)(LPCTSTR)strTemp, 0);
				nLast = nTimeNow;
			}

			return TRUE;
		}
	}

	return DefWindowProc(hWnd, message, wParam, lParam);
}

/*******************************************************
	进入某一个指定流程(检查网络状况)
********************************************************/
bool LaunchSystem::enterProcedure_CheckInternetState(void)
{
	if( InternetGetConnectedState( &m_dwInternetState, 0 ) == TRUE ) {
		return true;
	}
	return false;
}

/*******************************************************
	进入某一个指定流程(检查磁盘空间)
********************************************************/
bool LaunchSystem::enterProcedure_CheckDiskState(void)
{
	char szTemp[1024] = {0};
	if( ::GetModuleFileName( NULL, szTemp, 1000 ) ) {
		char szDriver[10] = {0};
		_splitpath( szTemp, szDriver, 0, 0, 0 );
		ULARGE_INTEGER uSpaceSize;
		if( GetDiskFreeSpaceEx( szDriver, &uSpaceSize, 0, 0) )
		{
			if( uSpaceSize.HighPart>0 || uSpaceSize.LowPart > MAX_NEED_SPACE ) {
				return true;
			}
			else 
			{
				return false;
			}
		}
	}
	return true;
}

/***************************************************
	进入某一个指定流程(下载最新版本信息)
****************************************************/
bool LaunchSystem::enterProcedure_DownloadPatchInfo(void)
{
	//设定工作状态
	m_theProcedure = PRO_DOWNLOAD_PATCH_INFO;

	CString strDownloadingPatchInfo;
	strDownloadingPatchInfo.LoadString(IDS_DOWNLOADING_PATCH_INFO);
	::SendMessage(m_hNotifyWnd, NM_STATUS, (WPARAM)(LPCTSTR)strDownloadingPatchInfo, 0);

	//下载最新版本信息
	m_pAutodownload->init(m_strPatchFile.first.c_str(), m_strPatchFile.second.c_str(), 
		m_hDownloadWnd, PRO_DOWNLOAD_PATCH_INFO);
	m_pAutodownload->begin();

	//阻塞下载
	m_pAutodownload->waitStop(true);

	//是否成功，暂时默认是成功的
	if(CAutoDownload::AC_FINISH_SUCCESS != m_pAutodownload->getStateCategory())
	{
		CString strDownloadPatchFault;
		strDownloadPatchFault.LoadString(IDS_DOWNLOAD_PATCH_INFO_FAULT);
		::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)(LPCTSTR)strDownloadPatchFault, 0);
		return false;
	}

	//重置
	m_pAutodownload->reset();

	strDownloadingPatchInfo.LoadString(IDS_DOWNLOADING_PATCH_INFO_OK);
	::SendMessage(m_hNotifyWnd, NM_STATUS, (WPARAM)(LPCTSTR)strDownloadingPatchInfo, 0);

	return true;
}

/***************************************************
进入某一个指定流程(下载最新Launch)
****************************************************/
bool LaunchSystem::enterProcedure_DownloadLaunch(void)
{
	//设定工作状态
	m_theProcedure = PRO_DOWNLOAD_LAUNCH;

	//没有新的Launch版本
	//if( m_pUpdateSystem->GetLastLaunchVersion() == LAUNCH_VER )
	//	return true;

	if( PathFileExists( m_strLanchFile.second.c_str() ) )
	{
		SetFileAttributes( m_strLanchFile.second.c_str(), FILE_ATTRIBUTE_NORMAL );
		DeleteFile( m_strLanchFile.second.c_str() );
	}

	CString strErrInfo;
	CString strDownloadingPatchInfo;
	strDownloadingPatchInfo.LoadString(IDS_DOWNLOADING_LAUNCH);
	::SendMessage(m_hNotifyWnd, NM_STATUS, (WPARAM)(LPCTSTR)strDownloadingPatchInfo, 0);

	//下载最新版本信息
	m_pAutodownload->init(m_strLanchFile.first.c_str(), m_strLanchFile.second.c_str(), 
		m_hDownloadWnd, PRO_DOWNLOAD_LAUNCH);
	m_pAutodownload->begin();

	//阻塞下载
	m_pAutodownload->waitStop(true);

	//是否成功，暂时默认是成功的
	if(CAutoDownload::AC_FINISH_SUCCESS != m_pAutodownload->getStateCategory())
	{
		strDownloadingPatchInfo.LoadString(IDS_UPDATE_LAUNCHERR);
		::SendMessage(m_hNotifyWnd, NM_STATUS, (WPARAM)(LPCTSTR)strDownloadingPatchInfo, 0);
		m_pAutodownload->reset();

		return false;
	}

	//重置
	strDownloadingPatchInfo.LoadString(IDS_UPDATE_LAUNCHSUC);
	::SendMessage(m_hNotifyWnd, NM_STATUS, (WPARAM)(LPCTSTR)strDownloadingPatchInfo, 0);
	m_pAutodownload->reset();

	//打开新Launch(zip)
	zzip_error_t zzipError;
	ZZIP_DIR* mZzipDir = zzip_dir_open(m_strLanchFile.second.c_str(), &zzipError );
	if (zzipError != ZZIP_NO_ERROR) {
		strErrInfo.Format(IDS_NEW_LANCH_ERR);
		::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)(LPCTSTR)strErrInfo, 0);
		return false;
	}
	ZZIP_FILE* zzipFile = zzip_file_open( mZzipDir, "wxlaunch.exe", ZZIP_ONLYZIP | ZZIP_CASELESS );
	if( zzipFile == 0 ) {
		strErrInfo.Format( IDS_NEW_LANCH_ERR );
		::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)(LPCTSTR)strErrInfo, 0);
		return( false );
	}

	ZZIP_STAT zstat;
	int zip_err = zzip_dir_stat( mZzipDir, "wxlaunch.exe", &zstat, ZZIP_CASEINSENSITIVE );
	if( zip_err != 0 )
	{
		zzip_file_close( zzipFile );
		zzip_dir_close( mZzipDir );
		strErrInfo.Format( IDS_NEW_LANCH_ERR );
		::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)(LPCTSTR)strErrInfo, 0);
		return( false );
	}
	LPSTR lpFile = new CHAR[zstat.st_size];
	if( !lpFile ) 
	{
		zzip_file_close( zzipFile );
		zzip_dir_close( mZzipDir );
		strErrInfo.Format( IDS_NEW_LANCH_ERR );
		::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)(LPCTSTR)strErrInfo, 0);
		delete [] lpFile;
		return( false );
	}
	zip_err = zzip_file_read( zzipFile, lpFile, zstat.st_size );
	if( zip_err != zstat.st_size )
	{
		zzip_file_close( zzipFile );
		zzip_dir_close( mZzipDir );
		strErrInfo.Format( IDS_NEW_LANCH_ERR );
		::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)(LPCTSTR)strErrInfo, 0);
		delete [] lpFile;
		return( false );
	}
	zzip_file_close( zzipFile );
	zzip_dir_close( mZzipDir );

	DWORD dwTimes = 0;
	if( PathFileExists( EXE_FILENAME ) ) {
		while( true ) {
			SetFileAttributes( EXE_FILENAME, FILE_ATTRIBUTE_NORMAL );
			if( DeleteFile( EXE_FILENAME ) == FALSE ) {
				Sleep( 10 );
				if( dwTimes ++ == 10 ) {
					strErrInfo = "无法删除WXlaunch.exe";
					::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)(LPCTSTR)strErrInfo, 0);
					delete [] lpFile;
					return false;
				}
				continue;
			}
			break;
		}
	}

	FILE* fp=fopen( EXE_FILENAME, "wb" );
	if( !fp )
	{
		strErrInfo.Format( IDS_NEW_LANCH_ERR );
		::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)(LPCTSTR)strErrInfo, 0);
		delete [] lpFile;
		return( false );
	}
	fwrite( lpFile, 1, zstat.st_size, fp );
	fclose( fp );
	delete [] lpFile;

	strDownloadingPatchInfo.LoadString(IDS_DOWNLOADING_LAUNCH_OK);
	::SendMessage(m_hNotifyWnd, NM_STATUS, (WPARAM)(LPCTSTR)strDownloadingPatchInfo, 0);

	return true;
}

/***************************************************
	进入某一个指定流程(下载最新版本)
****************************************************/
bool LaunchSystem::enterProcedure_DownloadPatch(void)
{
	m_theProcedure = PRO_DOWNLOAD_PATCH;

	if( m_pUpdateSystem->IfUpdateOK() ) {
		::SendMessage(m_hNotifyWnd, NM_PROCESS1, (WPARAM)100, 0);
		CString strErrInfo;
		strErrInfo.LoadString( IDS_DOWNLOAD_END );
		::SendMessage(m_hNotifyWnd, NM_STATUS, (WPARAM)(LPCTSTR)strErrInfo, 0);
		::SendMessage(m_hNotifyWnd, NM_FILE, (WPARAM)"", 0);
		return true;
	}

	if( m_pUpdateSystem->IfInit() == FALSE ) {
		CString strErrInfo;
		strErrInfo.LoadString( IDS_ERR_US_INIT );
		::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)(LPCTSTR)strErrInfo, 0);
		return( false );
	}

	//循环得到要下载的Patch包信息，然后下载
	char szPath[1024], szFile[1024], szTemp[1024];
	_splitpath( m_strPatchFile.second.c_str(), szPath, szTemp, NULL, NULL );
	PathAppend( szPath, szTemp );
	for( int n = 0; n < m_pUpdateSystem->GetUpdateStep(); n ++ ) {
		const PatchInfo* ppi = m_pUpdateSystem->GetUpdateInfo( n );
		strcpy( szTemp, ppi->urlInfo[0].strURL.c_str() );

		//检查URL
		CString strServer, strObject;
		INTERNET_PORT nPort;
		DWORD dwServiceType = AFX_INET_SERVICE_HTTP;
		if( AfxParseURL( szTemp, dwServiceType, strServer, strObject, nPort ) == FALSE ) {
			CString strErrInfo;
			strErrInfo.LoadString( IDS_ERR_US_URL );
			::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)(LPCTSTR)strErrInfo, 0);
			return( false );
		}

		//检查文件名
		CString strFileName = PathFindFileName( strObject );
		if( strFileName == strObject ) {
			CString strErrInfo;
			strErrInfo.LoadString( IDS_ERR_US_URL );
			::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)(LPCTSTR)strErrInfo, 0);
			return( false );
		}

		szFile[0] = 0;
		PathAppend( szFile, szPath );
		PathAppend( szFile, strFileName );

		CString strDownloadingPatchInfo;
		strDownloadingPatchInfo.Format(IDS_DOWNLOAD_FILE, strFileName );
		::SendMessage(m_hNotifyWnd, NM_STATUS, (WPARAM)(LPCTSTR)strDownloadingPatchInfo, 0);

		///////////////////////////////////////////////////////////////
		// parse crc for zip file, 
		if( PathFileExists( szFile ) ) {
			FILE* fp=fopen( szFile, "rb" );
			if( fp == NULL ) 
			{
				SetFileAttributes( szFile, FILE_ATTRIBUTE_NORMAL );
				if( DeleteFile( szFile ) == FALSE )
				{
					sprintf( szTemp, "文件打开错误:%s", szFile );
					::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)szTemp, 0);
					return false;
				}
			}
			else
			{
				fseek( fp, 0, SEEK_END );
				DWORD dwFileLen = (DWORD)ftell( fp );
				if( dwFileLen <= 4 )
				{
					fclose( fp );
					SetFileAttributes( szFile, FILE_ATTRIBUTE_NORMAL );
					if( DeleteFile( szFile ) == FALSE )
					{
						sprintf( szTemp, "文件打开错误:%s", szFile );
						::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)szTemp, 0);
						return false;
					}
				}
				else
				{
					char* pZipFile = new char[dwFileLen];
					fseek( fp, 0, SEEK_SET );
					fread( pZipFile, 1, dwFileLen, fp );
					fclose( fp );

					DWORD dwZipCRC = 0;
					if( Memory32Win32( pZipFile, dwFileLen - 4, dwZipCRC ) != NO_ERROR )
					{
						SetFileAttributes( szFile, FILE_ATTRIBUTE_NORMAL );
						if( DeleteFile( szFile ) == FALSE )
						{
							sprintf( szTemp, "文件打开错误:%s", szFile );
							::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)szTemp, 0);
							return false;
						}
					}
					else
					{
						DWORD dwFileCRC = 0;
						CopyMemory( &dwFileCRC, pZipFile + dwFileLen - 4, 4 );
						if( dwFileCRC != dwZipCRC )
						{
							SetFileAttributes( szFile, FILE_ATTRIBUTE_NORMAL );
							if( DeleteFile( szFile ) == FALSE )
							{
								sprintf( szTemp, "文件打开错误:%s", szFile );
								::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)szTemp, 0);
								return false;
							}
						}
					}
					delete [] pZipFile;
				}
			}
		}
		///////////////////////////////////////////////////////////////
	
		if( PathFileExists( szFile ) == FALSE ) {
			m_pAutodownload->init(ppi->urlInfo[0].strURL.c_str(), szFile, 
				m_hDownloadWnd, PRO_DOWNLOAD_PATCH_INFO);
			m_pAutodownload->begin();

			m_pAutodownload->waitStop(true);

			if(CAutoDownload::AC_FINISH_SUCCESS != m_pAutodownload->getStateCategory())
			{
				CString strErrInfo;
				strErrInfo.Format(IDS_DOWNLOAD_FAULT, strFileName);
				::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)(LPCTSTR)strErrInfo, 0);
				return false;
			}

			m_pAutodownload->reset();

			CString strErrInfo;
			strErrInfo.Format(IDS_DOWNLOAD_OK, strFileName);
			::SendMessage(m_hNotifyWnd, NM_STATUS, (WPARAM)(LPCTSTR)strErrInfo, 0);
		}

		CString strInfo;
		if( m_pUpdateSystem->PreUpdate( n, szFile, strInfo ) == FALSE ) {
			CString strErrInfo;
			strErrInfo.Format(IDS_DOWNLOAD_FILE_ERR, strFileName, strInfo );
			::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)(LPCTSTR)strErrInfo, 0);
			return( false );
		}
	}

	::SendMessage(m_hNotifyWnd, NM_PROCESS1, (WPARAM)100, 0);
	CString strErrInfo;
	strErrInfo.LoadString( IDS_DOWNLOAD_END );
	::SendMessage(m_hNotifyWnd, NM_STATUS, (WPARAM)(LPCTSTR)strErrInfo, 0);
	::SendMessage(m_hNotifyWnd, NM_FILE, (WPARAM)"", 0);
	Sleep( 100 );
	return true;
}

/***************************************************
	进入某一个指定流程(下载最新服务器负载信息)
****************************************************/
bool LaunchSystem::enterProcedure_DownloadServerInfo(void)
{
	//设定工作状态
	m_theProcedure = PRO_DOWNLOAD_SERVER_INFO;

	CString strDownloadingPatchInfo;
	strDownloadingPatchInfo.LoadString(IDS_DOWNLOAD_SRV_INFO);
	::SendMessage(m_hNotifyWnd, NM_STATUS, (WPARAM)(LPCTSTR)strDownloadingPatchInfo, 0);

	//下载最新服务器负载信息
	m_pAutodownload->init(m_strServerInfo.first.c_str(), m_strServerInfo.second.c_str(), 
		m_hDownloadWnd, PRO_DOWNLOAD_PATCH_INFO);
	m_pAutodownload->begin();

	//阻塞下载
	m_pAutodownload->waitStop(true);

	//是否成功，暂时默认是成功的
	if(CAutoDownload::AC_FINISH_SUCCESS != m_pAutodownload->getStateCategory())
	{
		CString strDownloadPatchFault;
		strDownloadPatchFault.LoadString(IDS_DOWNLOAD_SRV_ERR);
		::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)(LPCTSTR)strDownloadPatchFault, 0);
		return false;
	}

	//重置
	m_pAutodownload->reset();

	strDownloadingPatchInfo.LoadString(IDS_DOWNLOAD_SRV_OK);
	::SendMessage(m_hNotifyWnd, NM_STATUS, (WPARAM)(LPCTSTR)strDownloadingPatchInfo, 0);
	::SendMessage(m_hNotifyWnd, NM_FILE, (WPARAM)"", 0);

	return true;
}

/***************************************************
	进入某一个指定流程(安装最新版本)
****************************************************/
bool LaunchSystem::enterProcedure_Install(void)
{
	m_theProcedure = PRO_INSTALL_PATCH;

	CString strUpdateInfo;
	if( m_pUpdateSystem->IfUpdateOK() ) {
		strUpdateInfo.LoadString( IDS_START_UPDATE_OK );
		::SendMessage(m_hNotifyWnd, NM_STATUS, (WPARAM)(LPCTSTR)strUpdateInfo, 0);
		::SendMessage(m_hNotifyWnd, NM_PROCESS2, (WPARAM)100, 0);
		::SendMessage(m_hNotifyWnd, NM_OK, 0, 0);
		return true;
	}

	if( m_pUpdateSystem->IfInit() == FALSE ) {
		CString strErrInfo;
		strErrInfo.LoadString( IDS_ERR_US_INIT );
		::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)(LPCTSTR)strErrInfo, 0);
		return( false );
	}

	strUpdateInfo.LoadString( IDS_START_UPDATE );
	::SendMessage(m_hNotifyWnd, NM_STATUS, (WPARAM)(LPCTSTR)strUpdateInfo, 0);
	::SendMessage(m_hNotifyWnd, NM_DISABLE_CANCEL, 0, 0);
	Sleep( 100 );

	CString strInfo;
	if( m_pUpdateSystem->DoUpdate( strInfo ) == FALSE ) {
		CString strErrInfo;
		strErrInfo.Format( IDS_UPDATE_FAULT, strInfo );
		::SendMessage(m_hNotifyWnd, NM_FAULT, (WPARAM)(LPCTSTR)strErrInfo, 0);
		m_pUpdateSystem->UndoUpdate();
		::SendMessage(m_hNotifyWnd, NM_PROCESS2, (WPARAM)0, 0);
		::SendMessage(m_hNotifyWnd, NM_ENABLE_CANCEL, 0, 0);
		return false;
	}

	strUpdateInfo.LoadString( IDS_START_UPDATE_OK );
	::SendMessage(m_hNotifyWnd, NM_STATUS, (WPARAM)(LPCTSTR)strUpdateInfo, 0);
	::SendMessage(m_hNotifyWnd, NM_FILE, (WPARAM)"", 0);
	::SendMessage(m_hNotifyWnd, NM_PROCESS2, (WPARAM)100, 0);
	::SendMessage(m_hNotifyWnd, NM_ENABLE_CANCEL, 0, 0);
	::SendMessage(m_hNotifyWnd, NM_OK, 0, 0);
	return true;
}

/***************************************************
	运行游戏
****************************************************/
void LaunchSystem::runGame(void)
{
	//当前路径
	CHAR szCurrentDir[MAX_PATH] = {0};
	::GetCurrentDirectory(MAX_PATH, szCurrentDir);

	//游戏exe
	CHAR szGameExe[MAX_PATH];
	strncpy(szGameExe, szCurrentDir, MAX_PATH);
	PathAppend(szGameExe, m_strGameExe.c_str());

	//游戏运行目录
	CHAR szGamePath[MAX_PATH];
	strncpy(szGamePath, szGameExe, MAX_PATH);
	::PathRemoveFileSpec(szGamePath);

	//命令行
	CHAR szGameCommand[MAX_PATH*2];
	_snprintf(szGameCommand, MAX_PATH*2, "%s -fl -finderror", szGameExe);
//	_snprintf(szGameCommand, MAX_PATH*2, "%s", szGameExe);

	//启动进程
	STARTUPINFO			si;
	PROCESS_INFORMATION pi;
	
	ZeroMemory(&si,sizeof(STARTUPINFO));
	ZeroMemory(&pi,sizeof(PROCESS_INFORMATION));
	
	si.cb = sizeof(STARTUPINFO);
	si.dwFlags = STARTF_USESHOWWINDOW;
	si.wShowWindow = SW_SHOW;
	
	if (CreateProcess(NULL, szGameCommand, NULL, NULL, 
		FALSE,CREATE_DEFAULT_ERROR_MODE, NULL,
		szGamePath, &si, &pi) == FALSE)
	{
		//启动失败
		//TODO...
		return;
	}
}

void LaunchSystem::FormatErrorMessage( LPSTR lpMessage )
{
	if (!FormatMessage( 
		FORMAT_MESSAGE_ALLOCATE_BUFFER | 
		FORMAT_MESSAGE_FROM_SYSTEM | 
		FORMAT_MESSAGE_IGNORE_INSERTS,
		NULL,
		GetLastError(),
		MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), // Default language
		(LPTSTR) &lpMessage,
		0,
		NULL ))
	{
		// Handle the error.
		return;
	}

}
