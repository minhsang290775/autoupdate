#include "StdAfx.h"
#include "UpdateSystem.h"
#include "LaunchUtil.h"
#include <direct.h>
#include <io.h>
#include <sys/stat.h>
#include <zzip/zzip.h>
#include "Resource.h"
#include "Launch.h"

UpdateSystem* UpdateSystem::s_pMe = 0;
int UpdateSystem::s_Temp = 100;

unsigned char g_byPubKey[] = 
{
"\x06\x02\x00\x00\x00\x24\x00\x00\x52\x53\x41\x31\x00\x04\x00\x00"
"\x01\x00\x01\x00\xD9\xE6\x2E\x38\x62\x35\xD7\x06\x6F\x8D\x7A\x25"
"\x17\xE5\x7A\xA7\x68\xE1\x32\x52\x50\x8C\xE0\x1F\x2F\x1B\x2C\x85"
"\xA5\xCF\x6C\x2A\x8C\x14\x38\x67\xAE\xCD\x2E\x1F\xA3\xA9\xEF\xD9"
"\x90\xDF\xAE\x26\x85\x86\xF0\xC4\x5A\xA2\x54\x63\x36\x26\xEE\x42"
"\xEA\x9A\x87\x0D\x37\x90\x0C\x19\xDB\x76\x3B\xC4\xD3\x34\xEF\xFA"
"\x43\x7F\xED\xC0\xB0\xB2\x04\xF7\xE4\x16\xEB\x4E\xDE\x8A\xFA\x39"
"\x8E\xAD\x87\x6A\xFE\xC3\x39\x61\xAF\xEB\xF9\x3E\x97\xC7\xBF\x64"
"\xE0\x70\x9F\x61\x0B\x62\x26\x68\xE0\xD7\x30\x2B\x1F\x1E\xD7\x18"
"\x22\xE1\x65\xE2"
};

unsigned int g_nPubKeySize = sizeof(g_byPubKey)/sizeof(unsigned char);

UpdateSystem::UpdateSystem(void)
{
	s_pMe = this;
	m_bInit = FALSE;
	m_bUpdate = FALSE;
	m_bUndo = FALSE;
	m_bFullCheck = FALSE;
	m_nStep = 0;
	m_hNotifyWnd = NULL;
	m_lpThisPackageHead = NULL;
	m_lpPackageSize = NULL;
	m_dwTotalSize = 0;
	m_dwCurrent = 0;
	m_dwLastVersionFilesCount = 0;
	m_LogFile = NULL;//fopen( "WXLaunch.log", "a" );
}

UpdateSystem::~UpdateSystem(void)
{
	if( m_LogFile ) fclose( m_LogFile );
	if( m_lpThisPackageHead ) { delete [] m_lpThisPackageHead; m_lpThisPackageHead = 0; }
	if( m_lpPackageSize ) { delete [] m_lpPackageSize; m_lpPackageSize = 0; }
}

BOOL UpdateSystem::Init(HWND hWnd, int nOwner, LPCSTR szUpdateIniFile, LPCSTR szFairyResourcesIniFile, CString& strErrInfo)
{
	if( szUpdateIniFile == NULL || szFairyResourcesIniFile == NULL ) return( FALSE );

	m_hNotifyWnd = hWnd;
	m_nOwner = nOwner;

	CHAR szTemp[1024] = {0};
	CHAR* p = &szTemp[0];

	// 1. 检查公钥
	if( S_OK != m_keyMath.ImportPubKey( g_byPubKey, g_nPubKeySize ) ) {
		strErrInfo.LoadString( IDS_US_ERR_KEY );
		return( FALSE );
	}

	// 2. 查看当前客户端版本
	if( _access( VERSION_FILE, 4 ) != 0 ) {
		strErrInfo.LoadString( IDS_US_ERR_ACCESS_VERSION );
		return( FALSE );
	}
	CHAR szTempPath[MAX_PATH] = {0};
	::GetTempPath(MAX_PATH, szTempPath);
	CHAR szTempFile[MAX_PATH] = {0};
	::GetTempFileName( szTempPath, itoa( s_Temp++, szTemp, 10 ), MAX_PATH, szTempFile );
	if( S_OK != m_keyMath.UnSignFile( VERSION_FILE, szTempFile, FALSE, TRUE ) ) {
		strErrInfo.LoadString( IDS_US_ERR_VERSION );
		return( FALSE );
	}

	FILE* fp = fopen( szTempFile, "rb" );
	if( fp == NULL ) return( FALSE );
	int read = (int)fread( szTemp, 1, 100, fp );
	if( fclose( fp ) != 0 ) strErrInfo = "关闭文件错误。";
	if( read != 100 )
	{
		strErrInfo.LoadString( IDS_US_ERR_VERSION );
		return( FALSE ); //版本文件错误
	}
	DeleteFile( szTempFile );
	if( ( p = strchr( szTemp, '|' ) ) == 0 ) {
		strErrInfo.LoadString( IDS_US_ERR_VERSION );
		return( FALSE ); //版本文件错误
	}
	*p = 0;
	m_strThisVersion = szTemp;

	// 3. 分析升级信息文件
	if( ReadPatchInfo( szUpdateIniFile, strErrInfo ) == FALSE ) return( FALSE );

	// 4.读取WXResources.cfg
	m_strResourceCfg = szFairyResourcesIniFile;
	_splitpath( szFairyResourcesIniFile, 0, szTemp, 0, 0 );
	m_strResourceCfgBasePath = szTemp;
	if( ReadPackages() == FALSE ) {
		strErrInfo.LoadString( IDS_US_ERR_CFG );
		return( FALSE ); //读配置文件错误
	}

	// 5.初始化正确
	m_bInit = TRUE;
	return( TRUE );
}

BOOL UpdateSystem::ReadPackages()
{
	m_PackageInfo.clear();

	CHAR szTemp[1024*20] = {0};
	CHAR* p = &szTemp[0];
	vector< string > vSections;

	if( _access( m_strResourceCfg.c_str(), 4 ) != 0 ) return( FALSE ); //WXResources.cfg文件无法读取

	if( GetPrivateProfileSectionNames( szTemp, 1024*20, m_strResourceCfg.c_str() ) == 0 ) return( FALSE ); //读取cfg文件错误

	while( *p ) {
		vSections.push_back( p );
		p += strlen( p ) + 1;
	}
	for( int n = 0; n < (int)vSections.size(); n ++ ) {
		p = &szTemp[0]; *p = 0;
		GetPrivateProfileSection( vSections[n].c_str(), szTemp, 1024*20, m_strResourceCfg.c_str() );
		while( *p ) {
			if( strncmp( p, "WXFileSystem=", 13 ) == 0 ) {
				p += 13;
				if( !p ) continue;
				_mbslwr( (byte*)p );
				CHAR* q = strrchr( p, '/' );
				if( !q ) q = strrchr( p, '\\' );
				if( !q ) q = p;
				else q++;
				PackageInfo pi;
				pi.strPath = m_strResourceCfgBasePath + p;
				pi.strName = q;
				m_PackageInfo.insert( m_PackageInfoPair( pi.strName, pi ) );
			}
			p += strlen( p ) + 1;
		}
	}
	return( TRUE );
}

BOOL UpdateSystem::RereadPackages(LPSTR lpData, DWORD dwSize)
{
	if( lpData == NULL || dwSize == 0 ) return( FALSE );

	CHAR* p = lpData;
	CHAR* q;
	while( ( q = strstr( p, "WXFileSystem=" ) ) != NULL ) {
		p = strchr( q, '\r' );
		if( p ) *p = 0;
		_mbslwr( (byte*)q );
		CHAR* r = strrchr( q, '/' );
		if( !r ) r = strrchr( q, '\\' );
		if( !r ) r = q;
		else r++;
		map<string,PackageInfo >::iterator it = m_PackageInfo.find( r );
		if( it == m_PackageInfo.end() ) { //有新的WXFileSystem
			PackageInfo pi;
			pi.strPath = m_strResourceCfgBasePath + q;
			pi.strName = r;
			m_PackageInfo.insert( m_PackageInfoPair( pi.strName, pi ) );

			// 创建这个新的包文件
			FILE* fp = fopen( ( pi.strPath + ".wx0" ).c_str(), "w" );
			if( fp ) {
				if( fseek( fp, 4, SEEK_END ) != 0 ||
					fwrite( WXFILE_VER, 4, 1, fp ) != 4 ||//skip file tag
					fwrite( "\0", 4, 1, fp ) != 4 )
				{
					fclose( fp );
					return( FALSE );
				}
				fclose( fp );
			}
			else
				return( FALSE );
			fp = fopen( ( pi.strPath + ".wx1" ).c_str(), "w" );
			if( fp ) {
				if( fwrite( "\0", 4, 1, fp ) != 4 )
				{
					fclose( fp );
					return( FALSE );
				}
				fclose( fp );
			}
			else
				return( FALSE );
		}

		if( p ) p += 2;
		else break;
	}

	return( TRUE );
}

BOOL UpdateSystem::PushCommand( LPCSTR cmd, LPCSTR name, LPCSTR from, LPCSTR pak, DWORD dwCRC, LPCSTR zip, BOOL bWXFile )
{
	PackageOper po;
	po.strFName = name;
	po.strZip = zip;
	po.dwCRC = dwCRC;
	map< string, PackageInfo >::iterator itInfo;
	map< string, PackageOper >::iterator itOper;

	if( strcmp( cmd, COMMAND_DEl ) == 0 && bWXFile ) {
		if( pak[0] == 0 || name[0] == 0 ) return( FALSE );
		itInfo = m_PackageInfo.find( pak );
		if( itInfo != m_PackageInfo.end() ) {
			//要从此包中删除name文件
			PackageInfo* pi = (PackageInfo*)&itInfo->second;
			itOper = pi->vNew.find( name );
			if( itOper != pi->vNew.end() ) {
				pi->vNew.erase( itOper );//前面不增加了，后面也不删除了
			}
			else {
				itOper = pi->vRpl.find( name );
				if( itOper != pi->vRpl.end() ) {
					pi->vRpl.erase( itOper );//前面不修改了，后面直接删除
				}
				itOper = pi->vDel.find( name );
				if( itOper == pi->vDel.end() ) {
					pi->vDel.insert( m_PackageOperPair( name, po ) );
				}
				else {
					return( FALSE ); //command文件逻辑错误
				}
			}
		}
	}
	else if( strcmp( cmd, COMMAND_RPL ) == 0 && bWXFile ) {
		if( pak[0] == 0 || name[0] == 0 ) return( FALSE );
		itInfo = m_PackageInfo.find( pak );
		if( itInfo != m_PackageInfo.end() ) {
			//要从此包中替换name文件
			PackageInfo* pi = (PackageInfo*)&itInfo->second;
			itOper = pi->vNew.find( name );
			if( itOper != pi->vNew.end() ) {
				PackageOper* ppo = (PackageOper*)&itOper->second;
				ppo->strZip = zip;
				ppo->dwCRC = dwCRC;
			}
			else {
				itOper = pi->vRpl.find( name );
				if( itOper != pi->vRpl.end() ) {
					PackageOper* ppo = (PackageOper*)&itOper->second;
					ppo->strZip = zip;
					ppo->dwCRC = dwCRC;
				}
				else {
					itOper = pi->vDel.find( name );
					if( itOper == pi->vDel.end() ) {
						pi->vRpl.insert( m_PackageOperPair( name, po ) );
					}
					else {
						return( FALSE ); //command文件逻辑错误
					}
				}
			}
		}
	}
	else if( strcmp( cmd, COMMAND_ADD ) == 0 && bWXFile ) {
		if( pak[0] == 0 || name[0] == 0 ) return( FALSE );
		itInfo = m_PackageInfo.find( pak );
		if( itInfo != m_PackageInfo.end() ) {
			//要在此包中加入name文件
			PackageInfo* pi = (PackageInfo*)&itInfo->second;
			itOper = pi->vNew.find( name );
			if( itOper != pi->vNew.end() ) {
				return( FALSE ); //command文件逻辑错误
			}
			else {
				itOper = pi->vRpl.find( name );
				if( itOper != pi->vRpl.end() ) {
					return( FALSE ); //command文件逻辑错误
				}
				else {
					itOper = pi->vDel.find( name );
					if( itOper != pi->vDel.end() ) {
						pi->vDel.erase( itOper );
						itOper->second.dwCRC = dwCRC;
						pi->vRpl.insert( m_PackageOperPair( name, po ) );
					}
					else {
						pi->vNew.insert( m_PackageOperPair( name, po ) );
					}
				}
			}
		}
	}
	else if( strcmp( cmd, COMMAND_DEl ) == 0 && !bWXFile ) {
		if( name[0] == 0 ) return( FALSE );
		itOper = m_NewFile.find( name );
		if( itOper != m_NewFile.end() ) {
			m_NewFile.erase( itOper );//前面不增加了，后面也不删除了
		}
		else {
			itOper = m_ReplaceFile.find( name );
			if( itOper != m_ReplaceFile.end() ) {
				m_ReplaceFile.erase( itOper );//前面不修改了，后面直接删除
			}
			itOper = m_DeleteFile.find( name );
			if( itOper == m_DeleteFile.end() ) {
				m_DeleteFile.insert( m_FilePair( name, po ) );
			}
			else {
				return( FALSE ); //command文件逻辑错误
			}
		}
	}
	else if( strcmp( cmd, COMMAND_RPL ) == 0 && !bWXFile ) {
		if( name[0] == 0 ) return( FALSE );
		itOper = m_NewFile.find( name );
		if( itOper != m_NewFile.end() ) {
			PackageOper* ppo = (PackageOper*)&itOper->second;
			ppo->strZip = zip;
		}
		else {
			itOper = m_ReplaceFile.find( name );
			if( itOper != m_ReplaceFile.end() ) {
				PackageOper* ppo = (PackageOper*)&itOper->second;
				ppo->strZip = zip;
			}
			else {
				itOper = m_DeleteFile.find( name );
				if( itOper == m_DeleteFile.end() ) {
					m_ReplaceFile.insert( m_FilePair( name, po ) );
				}
				else {
					return( FALSE ); //command文件逻辑错误
				}
			}
		}
	}
	else if( strcmp( cmd, COMMAND_ADD ) == 0 && !bWXFile ) {
		if( name[0] == 0 ) return( FALSE );
		itOper = m_NewFile.find( name );
		if( itOper != m_NewFile.end() ) {
			return( FALSE ); //command文件逻辑错误
		}
		else {
			itOper = m_ReplaceFile.find( name );
			if( itOper != m_ReplaceFile.end() ) {
				return( FALSE ); //command文件逻辑错误
			}
			else {
				itOper = m_DeleteFile.find( name );
				if( itOper != m_DeleteFile.end() ) {
					m_DeleteFile.erase( itOper );
					m_ReplaceFile.insert( m_PackageOperPair( name, po ) );
				}
				else {
					m_NewFile.insert( m_PackageOperPair( name, po ) );
				}
			}
		}
	}
	return( TRUE );
}

BOOL UpdateSystem::ClearBackup()
{
	for( vector< BackupDelete >::iterator it = m_BackupDelFiles.begin(); it != m_BackupDelFiles.end(); ++ it ) {
		DeleteFile( ((*it).strBackFile).c_str() );
		m_dwCurrent++;
		m_strCurDealFile = "";
		if( m_hNotifyWnd ) ::SendMessage( m_hNotifyWnd, US_UPDATESYSTEM, m_nOwner, (LPARAM)0 );
	}
	return( TRUE );
}

BOOL UpdateSystem::BackupAddFile( string& strFileName )
{
	m_BackupAddFiles.push_back( strFileName );
	return( TRUE );
}

BOOL UpdateSystem::BackupDeleteFile( string strFileName )
{
	m_dwCurrent++;
	m_strCurDealFile = PathFindFileName( strFileName.c_str() );
	if( m_hNotifyWnd ) ::SendMessage( m_hNotifyWnd, US_BACKUPFILE, m_nOwner, (LPARAM)0 );

	BackupDelete bi;

	CHAR szBuf[2048];
	CHAR szTempPath[MAX_PATH] = {0};
	::GetTempPath(MAX_PATH, szTempPath);
	CHAR szTempFile[MAX_PATH] = {0};
	::GetTempFileName(szTempPath, itoa( s_Temp++, szBuf, 10 ), MAX_PATH, szTempFile);

	//if( !MyCopyFile( szTempFile, strFileName ) ) return( FALSE );
	if( MyCopyFile( szTempFile, strFileName ) ) {
		bi.strFile = strFileName;
		bi.strBackFile = szTempFile;
		m_BackupDelFiles.push_back( bi );
	}
	else {
		sprintf( szBuf, "备份文件%s，错误!\n", strFileName.c_str() );
		Log( szBuf, (DWORD)strlen( szBuf ) );
		//return( FALSE ); 这里不退出，仍然在界面上显示???
	}

	return( TRUE );
}

BOOL UpdateSystem::PreparePackage( string strPackage, CString& strErrInfo )
{
	char szBuf[1024];
	m_dwCurrent++;

	//读取头文件
	if( m_lpThisPackageHead ) { delete [] m_lpThisPackageHead; m_lpThisPackageHead = 0; }
	string strHead = strPackage + ".wx0";
	FILE* fp;
	fp = fopen( strHead.c_str(), "rb" );
	if( !fp ) return( FALSE );
	if( fseek( fp, 4, SEEK_SET ) != 0 ||
		fread( &m_dwHeadSize, 1, 4, fp ) != 4 ||
		m_dwHeadSize > MAX_PACKAGE_SIZE )
	{
		fclose( fp );
		return( FALSE );
	}
	//if( m_dwHeadSize > 4 ) m_dwHeadSize -= 4; //skip file tag
	m_lpThisPackageHead = new CHAR[m_dwHeadSize];
	if( m_lpThisPackageHead == NULL )
	{
		fclose( fp );
		return( FALSE );
	}
	if( fread( m_lpThisPackageHead, 1, m_dwHeadSize, fp ) != m_dwHeadSize )
	{
		delete [] m_lpThisPackageHead;
		m_lpThisPackageHead = NULL;
		fclose( fp );
		return( FALSE );
	}
	fclose( fp );
	m_dwHeadSizeAfter = m_dwHeadSize;
	DecryptHead( m_lpThisPackageHead, m_dwHeadSize );

	//读每一个文件
	char* lpHead = m_lpThisPackageHead;
	BYTE Length;
	FileInfo fi;
	while( (DWORD)( lpHead - m_lpThisPackageHead ) < m_dwHeadSize ) {
		Length = *lpHead ++;
		fi.strName = string("data/pack/") + string( lpHead, Length ); lpHead += Length;
		CopyMemory( &fi.dwOffset, lpHead, 4 ); lpHead += 4;
		CopyMemory( &fi.dwSize, lpHead, 4 ); lpHead += 4;
		CopyMemory( &fi.dwCRC, lpHead, 4 ); lpHead += 4;
		m_PackFileMap.insert( m_PackFilePair( fi.strName, fi ) );
	}
	sprintf( szBuf, "读取包%s头，共解析%d个文件\n", strPackage.c_str(), m_PackFileMap.size() );
	Log( szBuf, (DWORD)strlen( szBuf ) );
	return( TRUE );
}

BOOL UpdateSystem::BeginingPackage( string strPackage, CString& strErrInfo )
{
	//CHAR szBuf[100];
	CHAR szFileName[1024] = {0};
	//CHAR szTempPath[MAX_PATH] = {0};
	//::GetTempPath(MAX_PATH, szTempPath);
	CHAR szTempFile[MAX_PATH] = {0};
	//::GetTempFileName(szTempPath, itoa( s_Temp++, szBuf, 10 ), MAX_PATH, szTempFile);

	BackupPackageDelete bi;
	bi.bDirty = false;

	//备份包头
	if( sprintf( szFileName, "%s.wx0", strPackage.c_str() ) == -1 )
	{
		strErrInfo = CString("头文件：")+strPackage.c_str()+"错误。";
		return( FALSE );
	}
	m_dwCurrent++;
	m_strCurDealFile = PathFindFileName( szFileName );
	if( m_hNotifyWnd ) ::SendMessage( m_hNotifyWnd, US_BACKUPFILE, m_nOwner, (LPARAM)0 );
	if( sprintf( szTempFile, "%s.%s.bak", szFileName, m_strThisVersion.c_str() ) != -1 )
	{
		if( MyCopyFile( szTempFile, szFileName ) ) bi.strBackFile = szTempFile;
		else bi.strBackFile = "";
	}
	else bi.strBackFile = "";
	m_PackDeleteFile.insert( m_PackDeleteFilePair( bi.strPackName, bi ) );

	//备份包文件
	for( int n = 1; n < 100; n ++ ) {
		if( sprintf( szFileName, "%s.w%s", strPackage.c_str(), ConvertNumber(n) ) == -1 ||
			sprintf( szTempFile, "%s.%s.bak", szFileName, m_strThisVersion.c_str() ) == -1 )
		{
			strErrInfo = CString("文件：")+strPackage.c_str()+"错误。";
			return( FALSE );
		}

		FILE* fp = fopen( szFileName, "rb" );
		if( !fp ) { m_nThisPackageNum = n - 1; break; }
		fclose( fp );

		m_dwCurrent++;
		m_strCurDealFile = PathFindFileName( szFileName );
		if( m_hNotifyWnd ) ::SendMessage( m_hNotifyWnd, US_BACKUPFILE, m_nOwner, (LPARAM)0 );

		//::GetTempFileName(szTempPath, itoa( s_Temp++, szBuf, 10 ), MAX_PATH, szTempFile);
		bi.strPackName = szFileName;
		if( MyCopyFile( szTempFile, szFileName ) ) bi.strBackFile = szTempFile;
		else bi.strBackFile = "";
		m_PackDeleteFile.insert( m_PackDeleteFilePair( bi.strPackName, bi ) );
	}

	//读取每个包文件的长度
	if( m_lpPackageSize ) { delete [] m_lpPackageSize; m_lpPackageSize = 0; }
	m_lpPackageSize = new pair<INT, INT>[m_nThisPackageNum];
	for( int n = 0; n < m_nThisPackageNum; n ++ ) {
		if( sprintf( szFileName, "%s.w%s", strPackage.c_str(), ConvertNumber(n + 1) ) == -1 ) return( FALSE );
		FILE* fp = fopen( szFileName, "rb" );
		if( !fp ) { strErrInfo.Format( IDS_US_ERR_PACK_NOTFOUND, szFileName ); return( FALSE ); }
		if( fread( &m_lpPackageSize[n].first, 1, 4, fp ) != 4 ||
			fseek( fp, 0, SEEK_END ) != 0 ) return( FALSE );
		m_lpPackageSize[n].second = (INT)ftell( fp );
		fclose( fp );
	}

	return( TRUE );
}

BOOL UpdateSystem::AppendFilesFromPackage( string strPackage, vector<PackageOper>& vecFiles, CString& strErrInfo )
{
	DWORD dwNeedSize = 0;
	CHAR szFileName[1024];
	CHAR szBuf[1024];
	for( int n = 0; n < (int)vecFiles.size(); n ++ ) {
		strcpy( szFileName, vecFiles[n].strFName.c_str() );
		CHAR* p = strstr( szFileName, "data\\pack" );
		if( !p ) p = strstr( szFileName, "data/pack" );
		if( p ) p += 10;
		else 
			continue;
		dwNeedSize += (DWORD)strlen( p ) + 13;
	}

	if( ( m_dwHeadSizeAfter + dwNeedSize ) > m_dwHeadSize ) {
		char* p = new char[m_dwHeadSizeAfter + dwNeedSize];
		CopyMemory( p, m_lpThisPackageHead, m_dwHeadSizeAfter );
		delete [] m_lpThisPackageHead;
		m_lpThisPackageHead = p;
	}
	m_dwHeadSize = m_dwHeadSizeAfter + dwNeedSize;

	for( int n = 0; n < (int)vecFiles.size(); n ++ ) {
		strcpy( szFileName, vecFiles[n].strFName.c_str() );
		CHAR* p = strstr( szFileName, "data\\pack" );
		if( !p ) p = strstr( szFileName, "data/pack" );
		if( p ) p += 10;
		else 
			continue;

		m_dwCurrent++;
		m_strCurDealFile = PathFindFileName( p );
		if( m_hNotifyWnd ) ::SendMessage( m_hNotifyWnd, US_APPENDPACKFILE, m_nOwner, (LPARAM)0 );

		//BOOL bCrypted = IfZipCrypted( vecFiles[n].strZip.c_str() );

		zzip_error_t zzipError;
		ZZIP_DIR* mZzipDir = zzip_dir_open( vecFiles[n].strZip.c_str(), &zzipError );
		if (zzipError != ZZIP_NO_ERROR) {
			strErrInfo.Format( IDS_US_ERR_PATCH, vecFiles[n].strZip.c_str() );
			return( FALSE );//无法打开Patch文件
		}
		ZZIP_FILE* zzipFile = zzip_file_open( mZzipDir, szFileName, ZZIP_ONLYZIP | ZZIP_CASELESS );
		if( zzipFile == 0 ) {
			strErrInfo.Format( IDS_DOWNLOAD_FILE_ERR, vecFiles[n].strZip.c_str(), szFileName );
			return( FALSE );//Patch文件中没有这个文件
		}

		ZZIP_STAT zstat;
		int zip_err = zzip_dir_stat( mZzipDir, szFileName, &zstat, ZZIP_CASEINSENSITIVE );
		if( zip_err != 0 )
		{
			zzip_file_close( zzipFile );
			zzip_dir_close( mZzipDir );
			strErrInfo = CString("无法访问文件：")+szFileName;
			return( FALSE );
		}
		LPSTR lpFile = new CHAR[zstat.st_size];
		if( !lpFile ) 
		{
			zzip_file_close( zzipFile );
			zzip_dir_close( mZzipDir );
			strErrInfo = CString("无法访问文件：")+szFileName;
			return( FALSE );
		}
		zip_err = zzip_file_read( zzipFile, lpFile, zstat.st_size );
		if( zip_err != zstat.st_size )
		{
			zzip_file_close( zzipFile );
			zzip_dir_close( mZzipDir );
			strErrInfo = CString("无法访问文件：")+szFileName;
			return( FALSE );
		}
		zzip_file_close( zzipFile );
		zzip_dir_close( mZzipDir );

		int nPack = AppendFile( strPackage, m_lpPackageSize, m_nThisPackageNum, lpFile, (DWORD)zstat.st_size );
		if( nPack == -1 ) {
			strErrInfo.Format( IDS_US_ERR_PACK_ADD, p );
			return( FALSE );
		}
		if( AppendHead( m_lpPackageSize, m_nThisPackageNum, nPack, p, (DWORD)zstat.st_size, vecFiles[n].dwCRC, m_lpThisPackageHead, m_dwHeadSizeAfter ) == -1 ) {
			strErrInfo.LoadString( IDS_US_ERR_PACK_LOGIC );
			return( FALSE );
		}

		FileInfo fi;
		fi.strName = vecFiles[n].strFName;
		fi.dwOffset = 0;
		fi.dwSize = zstat.st_size;
		fi.dwCRC = vecFiles[n].dwCRC;

		if( nPack >= m_nThisPackageNum ) {
			pair<INT, INT>* pTemp = new pair<INT, INT>[nPack + 1];
			int i;
			for(i = 0; i < m_nThisPackageNum; i ++ ) {
				pTemp[i].first = m_lpPackageSize[i].first;
				pTemp[i].second = m_lpPackageSize[i].second;
				fi.dwOffset += m_lpPackageSize[i].first;
			}
			pTemp[i].first = zstat.st_size;
			pTemp[i].second = zstat.st_size + 4;

			delete [] m_lpPackageSize;
			m_lpPackageSize = pTemp;
			pTemp = NULL;
			m_nThisPackageNum = nPack + 1;
		}
		else {
			int i;
			for(i = 0; i < nPack + 1; i ++ ) {
				fi.dwOffset += m_lpPackageSize[i].first;
			}
			m_lpPackageSize[nPack].first += zstat.st_size;
		}
		delete [] lpFile;

		m_PackFileMap.insert( m_PackFilePair( fi.strName, fi ) );

		sprintf( szBuf, "向包中添加%s文件\n", m_strCurDealFile.c_str() );
		Log( szBuf, (DWORD)strlen( szBuf ) );
	}

	return( TRUE );
}

BOOL UpdateSystem::DeleteFilesFromPackage( string strPackage, vector<string>& vecFiles, CString& strErrInfo )
{
	CHAR szFileName[1024] = {0};
	char szBuf[1024];

	//处理每个删除
	for( int n = 0; n < (int)vecFiles.size(); n ++ ) {
		strcpy( szFileName, vecFiles[n].c_str() );
		CHAR* p = strstr( szFileName, "data\\pack" );
		if( !p ) p = strstr( szFileName, "data/pack" );
		if( p ) p += 10;
		else 
			continue;

		m_dwCurrent++;
		m_strCurDealFile = PathFindFileName( p );
		if( m_hNotifyWnd ) ::SendMessage( m_hNotifyWnd, US_DELETEPACKFILE, m_nOwner, (LPARAM)0 );

		DWORD dwPackOffset;
		FileInfo fi; fi.dwOffset = 0;
		INT nOffset = FindFile( m_lpThisPackageHead, m_dwHeadSizeAfter, p, fi );
		INT nPack = CalPackOffset( m_lpPackageSize, m_nThisPackageNum, fi.dwOffset, dwPackOffset );
		if( nOffset >= 0 && nPack >= 0 ) {
			if( sprintf( szFileName, "%s.w%s", strPackage.c_str(), ConvertNumber(nPack + 1) ) == -1 )
			{
				strErrInfo.Format( IDS_US_ERR_PACK_DEL, szFileName, p );
				return( FALSE );
			}
			map<string,BackupPackageDelete >::iterator it = m_PackDeleteFile.find( szFileName );
			if( it != m_PackDeleteFile.end() ) {
				string strPack = it->second.strBackFile;//优先更新备份的文件
				if( strPack.empty() ) strPack = szFileName;
				if( MyDeleteFile( strPack, (DWORD)( m_lpPackageSize[nPack].first + 4 ), dwPackOffset + 4, fi.dwSize ) ) {
					m_dwHeadSizeAfter = ReduceHead( m_lpThisPackageHead, m_dwHeadSizeAfter, (DWORD)nOffset );
					m_lpPackageSize[nPack].first -= fi.dwSize;
					if( it->second.strBackFile.empty() == false ) 
						it->second.bDirty = true;//备份文件脏
				}
				else {
					strErrInfo.Format( IDS_US_ERR_PACK_DEL, szFileName, p );
					Log( strErrInfo, strErrInfo.GetLength() );
					//delete [] nSizes;
					//return( FALSE );
				}
			}
		}
		map<string,FileInfo>::iterator InfoIterator = m_PackFileMap.find( vecFiles[n].c_str() );
		if( InfoIterator != m_PackFileMap.end() ) 
			m_PackFileMap.erase( InfoIterator );

		sprintf( szBuf, "从包中删除%s文件\n", m_strCurDealFile.c_str() );
		Log( szBuf, (DWORD)strlen( szBuf ) );
	}

	return( TRUE );
}

BOOL UpdateSystem::MyDeleteFile( string strPackage, DWORD dwValueSize, DWORD dwOffset, DWORD dwSize )
{
	if( MyDeleteFileM( strPackage, dwValueSize, dwOffset, dwSize ) ) return( TRUE );
	return( MyDeleteFileD( strPackage, dwValueSize, dwOffset, dwSize ) );
}

BOOL UpdateSystem::MyDeleteFileM( string& strPackage, DWORD dwValueSize, DWORD dwOffset, DWORD dwSize )
{
	if( dwValueSize < ( dwOffset + dwSize ) ) return( FALSE );
	HANDLE hFile, hFileMapping;
	LPBYTE lpFile;
	DWORD dwTemp;
	hFile = CreateFile( strPackage.c_str(), GENERIC_WRITE | GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL );
	if( hFile == INVALID_HANDLE_VALUE ) {
		SetFileAttributes( strPackage.c_str(), FILE_ATTRIBUTE_NORMAL );
		hFile = CreateFile( strPackage.c_str(), GENERIC_WRITE | GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL );
		if( hFile == INVALID_HANDLE_VALUE ) {
			return( FALSE );
		}
	}
	if( dwValueSize > GetFileSize( hFile, NULL ) ) return( FALSE );
	hFileMapping = CreateFileMapping( hFile, NULL, PAGE_READWRITE, 0, dwValueSize, NULL );
	CloseHandle( hFile ); hFile = INVALID_HANDLE_VALUE;
	if( hFileMapping == NULL ) return( FALSE );
	lpFile = (LPBYTE)MapViewOfFile( hFileMapping, FILE_MAP_ALL_ACCESS, 0, 0, dwValueSize );
	if( lpFile == NULL ) { CloseHandle( hFileMapping ); return( FALSE ); }
	MoveMemory( lpFile + dwOffset, lpFile + dwOffset + dwSize, dwValueSize - dwOffset - dwSize );
	CopyMemory( &dwTemp, lpFile, 4 );
	dwTemp -= dwSize;
	CopyMemory( lpFile, &dwTemp, 4 );
	UnmapViewOfFile( lpFile );
	CloseHandle( hFileMapping );
	return( TRUE );
}

BOOL UpdateSystem::MyDeleteFileD( string& strPackage, DWORD dwValueSize, DWORD dwOffset, DWORD dwSize )
{
	if( dwValueSize < ( dwOffset + dwSize ) ) return( FALSE );
	FILE* fp;
	fp = fopen( strPackage.c_str(), "r+b" );
	if( fp == NULL ) {
		if( ( _chmod( strPackage.c_str(), _S_IREAD | _S_IWRITE ) != 0 ) && ( ( fp = fopen( strPackage.c_str(), "r+b" ) ) == 0 ) ) {
			return( FALSE );
		}
	}

	CHAR s[2] = { 0,0 };
	DWORD dwPoint = dwOffset;
	for( DWORD dw = 0; dw < ( dwValueSize - dwOffset - dwSize ); dw ++ ) {
		if( fseek( fp, dwPoint + dwSize, SEEK_SET ) != 0 ||
			fread( s, 1, 1, fp ) != 1 ||
			fseek( fp, dwPoint, SEEK_SET ) != 0 )
		{
			fclose( fp );
			return( FALSE );
		}
		if( fwrite( s, 1, 1, fp ) != 1 )
		{
			fclose( fp );
			return( FALSE );
		}
		dwPoint ++;
	}
	if( fseek( fp, 0, SEEK_SET ) != 0 ||
		fread( &dwPoint, 1, 4, fp ) != 4 || 
		fseek( fp, 0, SEEK_SET ) != 0 )
	{
		fclose( fp );
		return( FALSE );
	}		
	dwPoint -= dwSize;
	int read = (int)fwrite( &dwPoint, 1, 4, fp );
	fclose( fp );
	if( read != 4 ) return( FALSE );
	return( TRUE );
}

BOOL UpdateSystem::MyCopyFile( string strDest, string strSrc )
{
	if( MyCopyFileM( strDest, strSrc ) ) return( TRUE );
	return( MyCopyFileD( strDest, strSrc ) );
}

BOOL UpdateSystem::MyCopyFile1M( string strDest, LPCSTR lpData, DWORD dwSize )
{
	HANDLE hDst = CreateFile( strDest.c_str(), GENERIC_WRITE | GENERIC_READ, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_FLAG_SEQUENTIAL_SCAN, NULL );
	if( hDst == INVALID_HANDLE_VALUE ) {
		SetFileAttributes( strDest.c_str(), FILE_ATTRIBUTE_NORMAL );
		hDst = CreateFile( strDest.c_str(), GENERIC_WRITE | GENERIC_READ, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_FLAG_SEQUENTIAL_SCAN, NULL );
		if( hDst == INVALID_HANDLE_VALUE ) {
			return( FALSE );
		}
	}
	HANDLE hDstMapping = CreateFileMapping( hDst, NULL, PAGE_READWRITE, 0, dwSize + 8, NULL );
	CloseHandle( hDst ); hDst = INVALID_HANDLE_VALUE;
	if( hDstMapping == NULL ) { return( FALSE ); }
	LPBYTE lpDst = (LPBYTE)MapViewOfFile( hDstMapping, FILE_MAP_ALL_ACCESS, 0, 0, dwSize + 8 );

	CopyMemory( lpDst, WXFILE_VER, 4 );
	CopyMemory( lpDst + 4, &dwSize, 4 );
	CopyMemory( lpDst + 8, lpData, dwSize );

	UnmapViewOfFile( lpDst );
	CloseHandle( hDstMapping );

	return( TRUE );
}

BOOL UpdateSystem::MyCopyFileM( string& strDest, string& strSrc )
{
	HANDLE hSrc = CreateFile( strSrc.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL );
	if( hSrc == INVALID_HANDLE_VALUE ) return( FALSE );
	DWORD dwSrc = GetFileSize( hSrc, NULL );
	HANDLE hSrcMapping = CreateFileMapping( hSrc, NULL, PAGE_READONLY, 0, dwSrc, NULL );
	CloseHandle( hSrc ); hSrc = INVALID_HANDLE_VALUE;
	if( hSrcMapping == NULL ) return( FALSE );
	LPBYTE lpSrc = (LPBYTE)MapViewOfFile( hSrcMapping, FILE_MAP_READ, 0, 0, dwSrc );
	if( lpSrc == NULL ) { CloseHandle( hSrcMapping ); return( FALSE ); }

	HANDLE hDst = CreateFile( strDest.c_str(), GENERIC_WRITE | GENERIC_READ, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_FLAG_SEQUENTIAL_SCAN, NULL );
	if( hDst == INVALID_HANDLE_VALUE ) {
		SetFileAttributes( strDest.c_str(), FILE_ATTRIBUTE_NORMAL );
		hDst = CreateFile( strDest.c_str(), GENERIC_WRITE | GENERIC_READ, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_FLAG_SEQUENTIAL_SCAN, NULL );
		if( hDst == INVALID_HANDLE_VALUE ) {
			UnmapViewOfFile( lpSrc );
			CloseHandle( hSrcMapping );
			return( FALSE );
		}
	}
	HANDLE hDstMapping = CreateFileMapping( hDst, NULL, PAGE_READWRITE, 0, dwSrc, NULL );
	CloseHandle( hDst ); hDst = INVALID_HANDLE_VALUE;
	if( hDstMapping == NULL ) { UnmapViewOfFile( lpSrc ); CloseHandle( hSrcMapping ); return( FALSE ); }
	LPBYTE lpDst = (LPBYTE)MapViewOfFile( hDstMapping, FILE_MAP_ALL_ACCESS, 0, 0, dwSrc );
	if( lpDst == NULL ) { CloseHandle( hDstMapping ); UnmapViewOfFile( lpSrc ); CloseHandle( hSrcMapping ); return( FALSE ); }

	CopyMemory( lpDst, lpSrc, dwSrc );

	UnmapViewOfFile( lpSrc );
	CloseHandle( hSrcMapping );
	UnmapViewOfFile( lpDst );
	CloseHandle( hDstMapping );

	return( TRUE );
}

BOOL UpdateSystem::MyCopyFileD( string& strDest, string& strSrc )
{
	//FILE* f1;
	//FILE* f2;
	//f1 = fopen( strSrc.c_str(), "rb" );
	//if( !f1 ) return( FALSE );
	//fclose( f1 );
	//f2 = fopen( strDest.c_str(), "wb" );
	//if( !f2 ) {
	//	if( ( _chmod( strDest.c_str(), _S_IREAD | _S_IWRITE ) != 0 ) && ( ( f2 = fopen( strDest.c_str(), "wb" ) ) == 0 ) ) {
	//		return( FALSE );
	//	}
	//}
	//fclose( f2 );

	//fseek( f1, 0, SEEK_END );
	//LONG nLen = ftell( f1 );
	//fseek( f1, 0, SEEK_SET );


	//CHAR buf[512];
	//while( nLen > 512 ) {
	//	fread( buf, 1, 512, f1 );
	//	fwrite( buf, 1, 512, f2 );
	//	nLen -= 512;
	//}
	//if( nLen > 0 ) {
	//	fread( buf, 1, nLen, f1 );
	//	fwrite( buf, 1, nLen, f2 );
	//	nLen = 0;
	//}
	//fclose( f1 );
	//fclose( f2 );
	SetFileAttributes( strDest.c_str(), FILE_ATTRIBUTE_NORMAL );
	return( CopyFile( strSrc.c_str(), strDest.c_str(), FALSE ) );
}

int UpdateSystem::GetUpdateStep( void )
{
	if( m_bInit == FALSE ) return( 0 );

	return( m_nStep );
}

const PatchInfo* UpdateSystem::GetUpdateInfo( int nStep )
{
	if( m_bInit == FALSE ) return( NULL );
	if( nStep >= m_nStep ) return( NULL );

	return( &m_PatchInfo[nStep] );
}

BOOL UpdateSystem::PreUpdate( int nStep, LPCSTR szLocalPatchFile, CString& strErrInfo )
{
	if( m_bInit == FALSE ) return( FALSE );
	if( nStep >= m_nStep ) {
		strErrInfo.LoadString( IDS_US_ERR_STEP );
		return( FALSE );
	}
	if( szLocalPatchFile == NULL ) {
		strErrInfo.LoadString( IDS_US_ERR_PARAM );
		return( FALSE );//参数错误
	}

	//BOOL bCrypted = IfZipCrypted( szLocalPatchFile );

	// 读取并分析Version文件
	zzip_error_t zzipError;
	ZZIP_DIR* mZzipDir = zzip_dir_open( szLocalPatchFile, &zzipError );
	if (zzipError != ZZIP_NO_ERROR) {
		strErrInfo.Format( IDS_US_ERR_PATCH, szLocalPatchFile );
		return( FALSE );//无法打开Patch文件
	}
	ZZIP_FILE* zzipFile = zzip_file_open( mZzipDir, VERSION_FILE, ZZIP_ONLYZIP | ZZIP_CASELESS );
	if( zzipFile == 0 ) {
		strErrInfo.LoadString( IDS_US_ERR_ACCESS_VERSION );
		return( FALSE );//Patch文件中没有Version文件
	}
	ZZIP_STAT zstat;
	int zip_err = zzip_dir_stat( mZzipDir, VERSION_FILE, &zstat, ZZIP_CASEINSENSITIVE );
	if( zip_err != 0 )
	{
		zzip_file_close( zzipFile );
		zzip_dir_close( mZzipDir );
		strErrInfo.LoadString( IDS_US_ERR_ACCESS_VERSION );
		return( FALSE );//Patch文件中没有Version文件
	}
	LPSTR lpFile = new CHAR[zstat.st_size];
	if( !lpFile ) 
	{
		zzip_file_close( zzipFile );
		zzip_dir_close( mZzipDir );
		strErrInfo = CString( "申请内存错误。" );
		return( FALSE );
	}
	zip_err = zzip_file_read( zzipFile, lpFile, zstat.st_size );
	if( zip_err != zstat.st_size )
	{
		zzip_file_close( zzipFile );
		zzip_dir_close( mZzipDir );
		strErrInfo.LoadString( IDS_US_ERR_ACCESS_VERSION );
		return( FALSE );//Patch文件中没有Version文件
	}
	zzip_file_close( zzipFile );

	CHAR szTemp[100];
	CHAR szTempPath[MAX_PATH] = {0};
	::GetTempPath(MAX_PATH, szTempPath);
	CHAR szTempFile[MAX_PATH] = {0};
	::GetTempFileName( szTempPath, itoa( s_Temp++, szTemp, 10 ), MAX_PATH, szTempFile );
	if( S_OK != m_keyMath.UnSignFile( (BYTE*)lpFile, zstat.st_size, szTempFile, FALSE, TRUE ) ) {
		strErrInfo.LoadString( IDS_US_ERR_VERSION );
		return( FALSE );//Version文件损坏
	}
	delete [] lpFile;

	map<string, DWORD> mCrc;
	FILE* fp = fopen( szTempFile, "rb" );
	if( fp == 0 ) {
		strErrInfo.LoadString( IDS_US_ERR_VERSION );
		return( FALSE );
	}
	if( fseek( fp, 0, SEEK_END ) != 0 )
	{
		fclose( fp );
		return( FALSE );
	}
	DWORD dwSize = (DWORD)ftell( fp );
	lpFile = new CHAR[dwSize+1];
	if( lpFile == NULL )
	{
		fclose( fp );
		return( FALSE );
	}
	lpFile[dwSize] = 0;
	if( fseek( fp, 0, SEEK_SET ) != 0 ||
		fread( lpFile, 1, dwSize, fp ) != dwSize )
	{
		delete [] lpFile;
		fclose( fp );
		return( FALSE );
	}
	fclose( fp );
	DeleteFile( szTempFile );

	CHAR* token = strtok( lpFile, "\n" );
	token = strtok( NULL, "\n" );
	while( token ) {
		_mbslwr( (byte*)token );
		char* p = token;
		while( *p++ ) { if( *p == '\\' ) *p = '/'; }
		char* dot1 = strchr( token, '|' );
		if( !dot1 ) {
			strErrInfo.LoadString( IDS_US_ERR_VERSION );
			return( FALSE );
		}
		char* dot2 = strchr( dot1 + 1, '|' );
		if( !dot2 ) {
			strErrInfo.LoadString( IDS_US_ERR_VERSION );
			return( FALSE );
		}
		dot2 ++;
		DWORD dwCRC;
		sscanf( dot2, "%x", &dwCRC );
		mCrc.insert( std::make_pair( string( token, ( dot1 - token ) ), dwCRC ) );
		token = strtok( NULL, "\n" );
	}
	delete [] lpFile;

	m_dwLastVersionFilesCount = (DWORD)mCrc.size();

	// 读取并分析WXResources.cfg
	string strRairyResourceCfg = m_strResourceCfgBasePath + "WXResources.cfg";
	while( (int)strRairyResourceCfg.find( "\\" ) != -1 ) { strRairyResourceCfg.replace( strRairyResourceCfg.find( "\\" ), 1, "/" ); }
	zzipFile = zzip_file_open( mZzipDir, strRairyResourceCfg.c_str(), ZZIP_ONLYZIP | ZZIP_CASELESS );
	if( zzipFile != 0 ) {
		int zip_err = zzip_dir_stat( mZzipDir, strRairyResourceCfg.c_str(), &zstat, ZZIP_CASEINSENSITIVE );
		if( zip_err != 0 )
		{
			zzip_file_close( zzipFile );
			zzip_dir_close( mZzipDir );
			strErrInfo = CString( "无法访问文件：" )+strRairyResourceCfg.c_str();
			return( FALSE );
		}
		lpFile = new CHAR[zstat.st_size+1];
		if( lpFile == NULL )
		{
			zzip_file_close( zzipFile );
			zzip_dir_close( mZzipDir );
			strErrInfo = CString( "申请内存错误。" );
			return( FALSE );
		}
		zip_err = zzip_file_read( zzipFile, lpFile, zstat.st_size );
		if( zip_err != zstat.st_size )
		{
			zzip_file_close( zzipFile );
			zzip_dir_close( mZzipDir );
			delete [] lpFile;
			strErrInfo = CString( "无法访问文件：" )+strRairyResourceCfg.c_str();
			return( FALSE );
		}
		zzip_file_close( zzipFile );
		//zzip_dir_close( mZzipDir );

		lpFile[zstat.st_size] = 0;
		BOOL bRead = RereadPackages( lpFile, zstat.st_size );
		delete [] lpFile;
		if( bRead == FALSE )
		{
			strErrInfo = CString( "文件：" )+strRairyResourceCfg.c_str()+"解析错误。";
			return( FALSE );
		}
	}
	else
	{
		//zzip_dir_close( mZzipDir );
		//strErrInfo = CString( "文件：" )+strRairyResourceCfg.c_str()+"解析错误。";
		//return( FALSE );
	}

	// 读取并分析Command文件
	zzipFile = zzip_file_open( mZzipDir, COMMAND_FILE, ZZIP_ONLYZIP | ZZIP_CASELESS );
	if( zzipFile == 0 ) {
		zzip_dir_close( mZzipDir );
		strErrInfo.LoadString( IDS_US_ERR_ACCESS_COMMAND );
		return( FALSE );
	}
	zip_err = zzip_dir_stat( mZzipDir, COMMAND_FILE, &zstat, ZZIP_CASEINSENSITIVE );
	if( zip_err != 0 )
	{
		zzip_file_close( zzipFile );
		zzip_dir_close( mZzipDir );
		strErrInfo.LoadString( IDS_US_ERR_ACCESS_COMMAND );
		return( FALSE );
	}
	lpFile = new CHAR[zstat.st_size];
	if( !lpFile ) 
	{
		zzip_file_close( zzipFile );
		zzip_dir_close( mZzipDir );
		strErrInfo = CString( "申请内存错误。" );
		return( FALSE );
	}
	zip_err = zzip_file_read( zzipFile, lpFile, zstat.st_size );
	if( zip_err != zstat.st_size )
	{
		zzip_file_close( zzipFile );
		zzip_dir_close( mZzipDir );
		strErrInfo.LoadString( IDS_US_ERR_ACCESS_COMMAND );
		return( FALSE );
	}
	zzip_file_close( zzipFile );
	zzip_dir_close( mZzipDir );

	::GetTempFileName( szTempPath, itoa( s_Temp++, szTemp, 10 ), MAX_PATH, szTempFile );
	if( S_OK != m_keyMath.UnSignFile( (BYTE*)lpFile, zstat.st_size, szTempFile, FALSE, TRUE ) ) {
		strErrInfo.LoadString( IDS_US_ERR_COMMAND );
		return( FALSE );//Command文件损坏
	}
	delete [] lpFile;

	fp = fopen( szTempFile, "rb" );
	if( fp == 0 ) {
		strErrInfo.LoadString( IDS_US_ERR_ACCESS_COMMAND );
		return( FALSE );
	}
	if( fseek( fp, 0, SEEK_END ) != 0 )
	{
		fclose( fp );
		return( FALSE );
	}		
	dwSize = (DWORD)ftell( fp );
	lpFile = new CHAR[dwSize+1];
	if( lpFile == NULL )
	{
		strErrInfo = CString( "申请内存错误。" );
		return( FALSE );
	}
	lpFile[dwSize] = 0;
	if( fseek( fp, 0, SEEK_SET ) != 0 ||
		fread( lpFile, 1, dwSize, fp ) != dwSize )
	{
		strErrInfo = CString( "读取文件错误。" );
		delete [] lpFile;
		fclose( fp );
		return( FALSE );
	}		
	fclose( fp );
	DeleteFile( szTempFile );

	CHAR str1[1024], str2[1024], str3[1024], str4[1024];
	token = strtok( lpFile, "\r\n" );
	BOOL bWXFile;
	while( token ) {
		_mbslwr( (byte*)token );
		char* p = token;
		while( *p++ ) { if( *p == '\\' ) *p = '/'; }
		char* pDot = strchr( token, ' ' );
		if( !pDot ) {
			delete [] lpFile;
			strErrInfo.LoadString( IDS_US_ERR_COMMAND );
			return( FALSE );
		}
		strcpy( str1, string( token, ( pDot - token ) ).c_str() );
		pDot ++;
		char* pDot1 = strstr( pDot, " from " );
		if( pDot1 ) {
			strcpy( str2, string( pDot, pDot1 - pDot ).c_str() );
			strcpy( str3, "from" );
			pDot1 += 6;
			strcpy( str4, pDot1 );
			bWXFile = TRUE;
		}
		else {
			strcpy( str2, pDot );
			str3[0] = 0;
			str4[0] = 0;
			bWXFile = FALSE;
		}
		//sscanf( token, "%s %s %s %s", str1, str2, str3, str4 );
		DWORD dwCRC;
		if( ( strcmp( str1, COMMAND_DEl ) == 0 ) || stricmp( str2, VERSION_FILE ) == 0 ) {
			dwCRC = 0;
		}
		else {
			map<string, DWORD>::iterator it = mCrc.find( str2 );
			if( it == mCrc.end() ) {
				strErrInfo.LoadString( IDS_US_ERR_VERSION );
				delete [] lpFile;
				return( FALSE );
			}
			dwCRC = it->second;
		}
		if( PushCommand( str1, str2, str3, str4, dwCRC, szLocalPatchFile, bWXFile ) == FALSE ) {
			strErrInfo.LoadString( IDS_US_ERR_COMMAND_LOGIC );
			strErrInfo = strErrInfo + ":\n" + str2 + "_" + str4 + ")";
			delete [] lpFile;
			return( FALSE );//Command文件逻辑错误
		}
		token = strtok( NULL, "\r\n" );
	}

	delete [] lpFile;
	return( TRUE );
}

BOOL UpdateSystem::ReadPatchInfo( LPCSTR szUpdateIniFile, CString& strErrInfo )
{
	CHAR szTemp[1024] = {0};
	CHAR szIni[1024*20] = {0};
	CHAR* p = &szIni[0];
	int nMaxPath = 0;

	if( GetPrivateProfileSectionNames( szIni, 1024*20, szUpdateIniFile ) == 0 ) {
		strErrInfo.LoadString( IDS_US_ERR_INI );
		return( FALSE ); // 配置文件错误
	}

	map< string, PatchInfo > vPatchInfo;
	while( *p ) {
		if( strcmp( p, "Ver" ) == 0 ) {
			GetPrivateProfileString( p, "Latest", "", szTemp, 1024, szUpdateIniFile );
			m_strLastVersion = szTemp;
			GetPrivateProfileString( p, "WXLaunch", "", szTemp, 1024, szUpdateIniFile );
			m_strLanchVersion = szTemp;
			if( m_strThisVersion == m_strLastVersion ) { //当前就是最新版本，退出
				m_bInit = TRUE;
				m_bUpdate = TRUE;
				return( TRUE );
			}
		}
		else if( strncmp( p, "P", 1 ) == 0 ) {
			PatchInfo pi;
			GetPrivateProfileString( p, "Ver", "", szTemp, 1024, szUpdateIniFile );
			char* pVT = strchr( szTemp, '-' );
			if( pVT == NULL ) 
			{
				strErrInfo.LoadString( IDS_US_ERR_INI );
				return FALSE;
			}
			*pVT ++ = 0;
			pi.strVerFrom = szTemp;
			pi.strVerTo = pVT;

			CHAR szUrl[1024];
			int nUrl = 1;
			sprintf( szUrl, "URL%d", nUrl );
			while( GetPrivateProfileString( p, szUrl, "", szTemp, 1024, szUpdateIniFile ) > 0 ) {
				pi.urlInfo.push_back( URLInfo( "", szTemp ) );
				sprintf( szUrl, "URL%d", ++nUrl );
			}

			//p += 6;
			//int n = atoi( p );
			//vPatchInfo.insert( std::make_pair( pi.strVerFrom + pi.strVerTo,  pi ) );
			vPatchInfo[pi.strVerFrom+"."+pi.strVerTo] = pi;
		}
		p += strlen( p ) + 1;
	}

	nMaxPath = (int)vPatchInfo.size();

	// 计算升级需要几步
	//BOOL bFindThisVer = FALSE;
	//BOOL bFindEndVer = FALSE;
	//for( map< string, PatchInfo >::iterator it = vPatchInfo.begin(); it != vPatchInfo.end(); ++ it ) {
	//	PatchInfo& pi = it->second;
	//	if( m_strThisVersion == pi.strVerFrom ) bFindThisVer = TRUE;
	//	if( m_strLastVersion == pi.strVerTo ) bFindEndVer = TRUE;
	//}
	//if( bFindThisVer == FALSE || bFindEndVer == FALSE ) {
	//	strErrInfo.LoadString( IDS_US_ERR_UPDATE );
	//	return( FALSE ); // 不能从该版本升级到最新版本
	//}

	string strFrom = m_strThisVersion;
	string strTo;
	string strKey;
	map< string, PatchInfo > bResult;
	while( 1 ) {
		strKey = FindMaxTo( vPatchInfo, strFrom, strTo );
		if( strTo.empty() || strKey.empty() ) {
			strErrInfo.LoadString( IDS_US_ERR_UPDATE );
			return( FALSE );// 不能从该版本升级到最新版本
		}
		bResult[strKey] = vPatchInfo[strKey];
		if( strTo == m_strLastVersion ) break;
		strFrom = strTo; strTo.clear(); strKey.clear();
	}
	if( bResult.size() == 0 ) {
		strErrInfo.LoadString( IDS_US_ERR_UPDATE );
		return( FALSE );
	}
	for( map< string, PatchInfo >::iterator it = bResult.begin(); it != bResult.end(); ++ it ) {
		m_PatchInfo.push_back( it->second );
	}

	m_nStep = (int)m_PatchInfo.size();
	return( TRUE );
}

string UpdateSystem::FindMaxTo( map< string, PatchInfo >& vPatchInfo, string strFrom, string& strTo )
{
	string strKey;
	for( map< string, PatchInfo >::iterator it = vPatchInfo.begin(); it != vPatchInfo.end(); ++ it ) {
		if( it->second.strVerFrom == strFrom ) {
			string strComTo, strComVerTo;
			ConvertVer( strTo, strComTo );
			ConvertVer( it->second.strVerTo, strComVerTo );
			//if( strTo < it->second.strVerTo ) {
			if( strComTo < strComVerTo ) {
				strTo  = it->second.strVerTo;
				strKey = it->first;
			}
		}
	}
	return strKey;
}

BOOL UpdateSystem::IfInit( void )
{
	return( m_bInit );
}

BOOL UpdateSystem::IfUpdateOK( void )
{
	return( m_bUpdate );
}

BOOL UpdateSystem::UndoUpdate( void )
{
	Sleep( 3000 );
	m_bUndo = TRUE;
	DWORD dwCurTotalSize = (DWORD)m_BackupAddFiles.size() + (DWORD)m_BackupDelFiles.size()*2;
	DWORD dwCurrent = dwCurTotalSize;
	DWORD dwThisPoint = 0;
	if( m_dwTotalSize > 0 ) dwThisPoint = ( m_dwCurrent * 100 ) / m_dwTotalSize;
	for( int n = 0; n < (int)m_BackupAddFiles.size(); n ++ ) {
		DeleteFile( m_BackupAddFiles[n].c_str() );
		m_dwPoint = dwCurrent-- * dwThisPoint / dwCurTotalSize; // dwCurTotalSize不会是0
		m_strCurDealFile = PathFindFileName( m_BackupAddFiles[n].c_str() );
		if( m_hNotifyWnd ) ::SendMessage( m_hNotifyWnd, US_ROLLBACK, m_nOwner, (LPARAM)0 );
	}
	for( int n = 0; n < (int)m_BackupDelFiles.size(); n ++ ) {
		DeleteFile( m_BackupDelFiles[n].strFile.c_str() );
		MyCopyFile( m_BackupDelFiles[n].strFile.c_str(), m_BackupDelFiles[n].strBackFile.c_str() );
		m_dwPoint = dwCurrent-- * dwThisPoint / dwCurTotalSize; // dwCurTotalSize不会是0
		m_strCurDealFile = PathFindFileName( m_BackupDelFiles[n].strFile.c_str() );
		if( m_hNotifyWnd ) ::SendMessage( m_hNotifyWnd, US_ROLLBACK, m_nOwner, (LPARAM)0 );
	}
	return( TRUE );
}

BOOL UpdateSystem::DoUpdate( CString& strErrInfo )
{
	//if( m_bUpdate == TRUE ) return( TRUE );

	map<string,PackageInfo >::iterator itInfo;
	map<string,PackageOper >::iterator itOper;
	vector<string > vDeleteFiles;
	vector<PackageOper > vNewFiles;
	char szBuf[1024];

	//计算进度条总进度
	m_dwCurrent = 0;
	m_dwTotalSize = (DWORD)m_DeleteFile.size()*2 + (DWORD)m_ReplaceFile.size()*3 +
						(DWORD)m_NewFile.size();
	for( itInfo = m_PackageInfo.begin(); itInfo != m_PackageInfo.end(); ++ itInfo ) {
		PackageInfo* ppi = &itInfo->second;
		if( ppi->vDel.size() == 0 && ppi->vNew.size() == 0 && ppi->vRpl.size() == 0 ) 
			continue;

		m_dwTotalSize += (DWORD)ppi->vDel.size() + (DWORD)ppi->vRpl.size()*2 + (DWORD)ppi->vNew.size();
		DWORD dw = 0;
		char szFileName[1024];
		for( dw = 1; dw < 100; dw ++ ) {
			if( sprintf( szFileName, "%s.w%s", ppi->strPath.c_str(), ConvertNumber(dw) ) == -1 )
				break;
			FILE* fp = fopen( szFileName, "rb" );
			if( !fp ) break;
			fclose( fp );
		}
		m_dwTotalSize += dw;
	}
	if( m_bFullCheck ) m_dwTotalSize += m_dwLastVersionFilesCount;
	sprintf( szBuf, "共%d文件需要删除，共%d文件需要添加，共%d文件需要检测。\n", m_DeleteFile.size() + m_ReplaceFile.size(),
		m_ReplaceFile.size() + m_NewFile.size(), m_dwLastVersionFilesCount );
	Log( szBuf, (DWORD)strlen( szBuf ) );

	for( itInfo = m_PackageInfo.begin(); itInfo != m_PackageInfo.end(); ++ itInfo ) {
		PackageInfo* ppi = &itInfo->second;
		if( ppi->vDel.size() == 0 && ppi->vNew.size() == 0 && ppi->vRpl.size() == 0 ) 
			continue;

		m_PackFileMap.clear();
		if( PreparePackage( ppi->strPath, strErrInfo ) == FALSE ) {//记录文件
			return( FALSE );
		}

		sprintf( szBuf, "更新包%s开始...\n", PathFindFileName( ppi->strPath.c_str() ) );
		Log( szBuf, (DWORD)strlen( szBuf ) );

		//备份包，并读出每个包的长度
		m_PackDeleteFile.clear();
		if( BeginingPackage( ppi->strPath, strErrInfo ) == FALSE ) {
			return( FALSE );
		}

		//计算删除包文件
		vDeleteFiles.clear();
		for( itOper = ppi->vDel.begin(); itOper != ppi->vDel.end(); ++ itOper ) {
			map<string,FileInfo>::iterator it = m_PackFileMap.find( itOper->second.strFName );
			if( it != m_PackFileMap.end() ) {
				vDeleteFiles.push_back( itOper->second.strFName );
			}
		}
		for( itOper = ppi->vRpl.begin(); itOper != ppi->vRpl.end(); ++ itOper ) {
			map<string,FileInfo>::iterator it = m_PackFileMap.find( itOper->second.strFName );
			if( it != m_PackFileMap.end() ) {
				vDeleteFiles.push_back( itOper->second.strFName );
			}
		}

		if( vDeleteFiles.size() > 0 ) {
			if( !DeleteFilesFromPackage( ppi->strPath, vDeleteFiles, strErrInfo ) ) {
				return( FALSE );
			}
		}

		//计算增加新的文件
		vDeleteFiles.clear();
		vNewFiles.clear();
		for( itOper = ppi->vRpl.begin(); itOper != ppi->vRpl.end(); ++ itOper ) {
			map<string,FileInfo>::iterator it = m_PackFileMap.find( itOper->second.strFName );
			if( it == m_PackFileMap.end() ) {
				vNewFiles.push_back( itOper->second );
			}
			else {
				if( it->second.dwCRC != itOper->second.dwCRC ) {
					vDeleteFiles.push_back( itOper->second.strFName );
					vNewFiles.push_back( itOper->second );
				}
			}
		}
		for( itOper = ppi->vNew.begin(); itOper != ppi->vNew.end(); ++ itOper ) {
			map<string,FileInfo>::iterator it = m_PackFileMap.find( itOper->second.strFName );
			if( it == m_PackFileMap.end() ) {
				vNewFiles.push_back( itOper->second );
			}
			else {
				if( it->second.dwCRC != itOper->second.dwCRC ) {
					vDeleteFiles.push_back( itOper->second.strFName );
					vNewFiles.push_back( itOper->second );
				}
			}
		}

		if( vDeleteFiles.size() > 0 ) {
			if( !DeleteFilesFromPackage( ppi->strPath, vDeleteFiles, strErrInfo ) ) {
				return( FALSE );
			}
		}
		if( vNewFiles.size() > 0 ) {
			if( !AppendFilesFromPackage( ppi->strPath, vNewFiles, strErrInfo ) ) {
				return( FALSE );
			}
		}

		EndingPackage( ppi->strPath );

		sprintf( szBuf, "更新%s结束，成功返回\n", PathFindFileName( ppi->strPath.c_str() ) );
		Log( szBuf, (DWORD)strlen( szBuf ) );
	}

	//处理要删除的文件
	vDeleteFiles.clear();
	vNewFiles.clear();
	for( itOper = m_DeleteFile.begin(); itOper != m_DeleteFile.end(); ++ itOper ) {
		vDeleteFiles.push_back( itOper->second.strFName );
		BackupDeleteFile( itOper->second.strFName );
	}
	if( vDeleteFiles.size() > 0 ) {
		DeleteFiles( vDeleteFiles ); vDeleteFiles.clear();
	}

	//处理要替换的文件
	map<string,PackageOper>::iterator VersionIterator = m_ReplaceFile.end();
	for( itOper = m_ReplaceFile.begin(); itOper != m_ReplaceFile.end(); ++ itOper ) {
		if( itOper->second.strFName.compare(VERSION_FILE) == 0 ) { VersionIterator = itOper; continue; }
		vDeleteFiles.push_back( itOper->second.strFName );
		vNewFiles.push_back( itOper->second );
		BackupDeleteFile( itOper->second.strFName );
	}
	if( vDeleteFiles.size() > 0 ) {
		DeleteFiles( vDeleteFiles ); vDeleteFiles.clear();
	}
	if( vNewFiles.size() > 0 ) {
		CString strInfo;
		if( AddFiles( vNewFiles, strInfo ) == FALSE ) {
			strErrInfo.LoadString( IDS_US_ERR_FILE_ADD );
			strErrInfo = strErrInfo + strInfo;
			return( FALSE );
		}
		vNewFiles.clear();
	}

	//处理要添加的文件
	for( itOper = m_NewFile.begin(); itOper != m_NewFile.end(); ++ itOper ) {
		if( itOper->second.strFName == VERSION_FILE ) continue;
		vNewFiles.push_back( itOper->second );
		BackupAddFile( itOper->second.strFName );
	}
	if( vNewFiles.size() > 0 ) {
		CString strInfo;
		if( AddFiles( vNewFiles, strInfo ) == FALSE ) {
			strErrInfo.LoadString( IDS_US_ERR_FILE_ADD );
			strErrInfo = strErrInfo + strInfo;
			return( FALSE );
		}
		vNewFiles.clear();
	}

	if( VersionIterator != m_ReplaceFile.end() ) {
		if( m_bFullCheck )
		{
			if( m_hNotifyWnd ) ::SendMessage( m_hNotifyWnd, US_CHECK_ALL, m_nOwner, (LPARAM)0 );
			int nErr = CheckALL( VersionIterator->second, strErrInfo );
			if( nErr == 1 )
			{
				strErrInfo += "，建议重新安装游戏。";
				return( FALSE );
			}
			else if( nErr == 2 )
			{
				strErrInfo += "，建议重新安装游戏。";
				return( FALSE );
			}
			else if( nErr == 3 )
			{
				strErrInfo += "，发现错误，但仍可正常运行游戏。";
				//////return( FALSE );
			}
			else if( nErr == 4 )
			{
				strErrInfo += "，文件检测失败，请重新运行Launch。";
				return( FALSE );
			}
			else if( nErr == 5 )
			{
				strErrInfo += "，建议重新安装游戏。";
				return( FALSE );
			}
		}
		vDeleteFiles.push_back( VERSION_FILE );
		DeleteFiles( vDeleteFiles ); vDeleteFiles.clear();
		vNewFiles.push_back( VersionIterator->second );
		AddFiles( vNewFiles, strErrInfo ); vNewFiles.clear();
	}
	else
	{
		strErrInfo = CString( "没有找到版本信息文件。" );
		return( FALSE );
	}

	ClearBackup();

	m_dwCurrent = m_dwTotalSize;
	m_bUpdate = TRUE;
	return( TRUE );
}

BOOL UpdateSystem::DeleteFiles( vector<string>& vecFiles )
{
	BOOL bFlag = TRUE;
	for( int n = 0; n < (int)vecFiles.size(); n ++ ) {
		m_dwCurrent++;
		m_strCurDealFile = PathFindFileName( vecFiles[n].c_str() );
		if( m_hNotifyWnd ) ::SendMessage( m_hNotifyWnd, US_DELETEFILE, m_nOwner, (LPARAM)0 );

		if( PathFileExists( vecFiles[n].c_str() ) ) {
			if( SetFileAttributes( vecFiles[n].c_str(), FILE_ATTRIBUTE_NORMAL ) == FALSE ||
				DeleteFile( vecFiles[n].c_str() ) == FALSE )
				bFlag = FALSE;
			if( bFlag == FALSE ) {
				char szBuf[1024];
				sprintf( szBuf, "没有删除的文件%s\n", vecFiles[n].c_str() );
				Log( szBuf, (DWORD)strlen( szBuf ) );
			}
		}
		else {
			char szBuf[1024];
			sprintf( szBuf, "要删除的文件%s不存在\n", vecFiles[n].c_str() );
			Log( szBuf, (DWORD)strlen( szBuf ) );
		}
	}
	return( TRUE );
}

BOOL UpdateSystem::AddFiles( vector<PackageOper>& vecFiles, CString& strFile )
{
	char szFileName[1024];
	for( int n = 0; n < (int)vecFiles.size(); n ++ ) {
		m_dwCurrent++;
		m_strCurDealFile = PathFindFileName( vecFiles[n].strFName.c_str() );
		if( m_hNotifyWnd ) ::SendMessage( m_hNotifyWnd, US_APPENDFILE, m_nOwner, (LPARAM)0 );

		strcpy( szFileName, vecFiles[n].strFName.c_str() );
		strFile = szFileName;
		CreateDirectorys( szFileName );
		HANDLE hFile = CreateFile( szFileName, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL );
		if( hFile == INVALID_HANDLE_VALUE ) {
			SetFileAttributes( szFileName, FILE_ATTRIBUTE_NORMAL );
			hFile = CreateFile( szFileName, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL );
			if( hFile == INVALID_HANDLE_VALUE ) {
				char szBuf[1024];
				sprintf( szBuf, "创建文件%s失败!\n", szFileName );
				Log( szBuf, (DWORD)strlen( szBuf ) );
				return( FALSE );
			}
		}
		//BOOL bCrypted = IfZipCrypted( vecFiles[n].strZip.c_str() );

		zzip_error_t zzipError;
		ZZIP_DIR* mZzipDir = zzip_dir_open( vecFiles[n].strZip.c_str(), &zzipError );
		if (zzipError != ZZIP_NO_ERROR) {
			char szBuf[1024];
			sprintf( szBuf, "打开Patch文件%s失败!\n", vecFiles[n].strZip.c_str() );
			Log( szBuf, (DWORD)strlen( szBuf ) );
			return( FALSE );//无法打开Patch文件
		}
		ZZIP_FILE* zzipFile = zzip_file_open( mZzipDir, szFileName, ZZIP_ONLYZIP | ZZIP_CASELESS );
		if( zzipFile == 0 ) {
			zzip_dir_close( mZzipDir );
			char szBuf[1024];
			sprintf( szBuf, "从Patch文件%s中打开%s失败!\n", vecFiles[n].strZip.c_str(), szFileName );
			Log( szBuf, (DWORD)strlen( szBuf ) );
			return( FALSE );//Patch文件中没有这个文件
		}
		ZZIP_STAT zstat;
		int zip_err = zzip_dir_stat( mZzipDir, szFileName, &zstat, ZZIP_CASEINSENSITIVE );
		if( zip_err != 0 )
		{
			zzip_file_close( zzipFile );
			zzip_dir_close( mZzipDir );
			char szBuf[1024];
			sprintf( szBuf, "无法访问文件%s!\n", szFileName );
			Log( szBuf, (DWORD)strlen( szBuf ) );
			return( FALSE );
		}
		LPSTR lpFile = new CHAR[zstat.st_size];
		if( !lpFile ) {
			zzip_file_close( zzipFile );
			zzip_dir_close( mZzipDir );
			char szBuf[1024];
			sprintf( szBuf, "申请内存%d失败\n", zstat.st_size );
			Log( szBuf, (DWORD)strlen( szBuf ) );
			return( FALSE );
		}
		zip_err = zzip_file_read( zzipFile, lpFile, zstat.st_size );
		if( zip_err != zstat.st_size )
		{
			zzip_file_close( zzipFile );
			zzip_dir_close( mZzipDir );
			char szBuf[1024];
			sprintf( szBuf, "无法访问文件%s!\n", szFileName );
			Log( szBuf, (DWORD)strlen( szBuf ) );
			return( FALSE );
		}
		zzip_file_close( zzipFile );
		zzip_dir_close( mZzipDir );
		DWORD dwSize = 0;
		BOOL bWrite = WriteFile( hFile, lpFile, zstat.st_size, &dwSize, NULL );
		CloseHandle( hFile );
		delete [] lpFile;
		if( bWrite == FALSE ) return( FALSE );
	}
	return( TRUE );
}

BOOL UpdateSystem::CreateDirectorys( LPSTR szPaths )
{
	char szPath[_MAX_PATH];
	_splitpath( szPaths, NULL, szPath, NULL, NULL );
	if( _access( szPath, 6 ) != 0 ) {
		char* p = &szPath[0];
		if( *p == '/' || *p == '\\' ) p ++;
		while( *p ) {
			if( *p == '/' || *p == '\\' ) {
				*p = 0;
				if( _access( szPath, 6 ) != 0 ) {
					if( errno == ENOENT ) {
						if( _mkdir( szPath ) != 0 ) 
							return( FALSE );
					}
					else if( errno == EACCES ) {
						if( _chmod( szPath, _S_IREAD | _S_IWRITE ) != 0 ) 
							return( FALSE );
					}
				}
				*p = '/';
			}
			p++;
		}
	}

	return( TRUE );
}

INT UpdateSystem::FindFile( LPCSTR szFileString, DWORD dwSize, LPCSTR szFileName, FileInfo& fi )
{
	if( szFileString == NULL || dwSize == 0 || szFileName == NULL ) return( FALSE );
	CHAR* p = (CHAR*)szFileString;
	BYTE Length;
	while( (DWORD)( p - szFileString ) < dwSize ) {
		Length = *p;
		if( strcmp( string( p + 1, Length ).c_str(), szFileName ) == 0 ) {
			CopyMemory( &fi.dwOffset, p + Length + 1, 4 );
			CopyMemory( &fi.dwSize, p + Length + 5, 4 );
			CopyMemory( &fi.dwCRC, p + Length + 9, 4 );
			return( (INT)( p - szFileString ) );
		}
		p += Length;
		p += 13;
	}
	return( -1 );
}

INT UpdateSystem::CalPackOffset( pair<INT, INT>* nValueSizes, INT dwPackCount, DWORD dwOffset, DWORD& dwPackOffset )
{
	if( nValueSizes == NULL || dwPackCount == 0 ) return( -1 );
	INT dwTemp = 0;
	for( INT dw = 0; dw < dwPackCount; dw ++ ) {
		if( dwOffset < (DWORD)( dwTemp + nValueSizes[dw].first ) ) {
			dwPackOffset = dwOffset - dwTemp;
			return( dw );
		}
		dwTemp += nValueSizes[dw].first;
	}
	return( -1 );
}

DWORD UpdateSystem::ReduceHead( LPSTR szHead, DWORD dwSize, DWORD dwOffset )
{
	if( szHead == NULL ) return( 0 );

	CHAR* p1 = szHead + dwOffset;
	BYTE Length = *p1;
	CHAR* p2 = p1 + Length + 13;
	DWORD dwFileSize;

	CopyMemory( &dwFileSize, p1 + Length + 5, 4 );
	MoveMemory( p1, p2, dwSize - ( p2 - szHead ) );
	dwSize = dwSize - Length - 13;
	while( (DWORD)( p1 - szHead ) < dwSize ) {
		Length = *p1 ++;
		p1 += Length;
		DWORD dwTemp;
		CopyMemory( &dwTemp, p1, 4 );
		dwTemp -= dwFileSize;
		CopyMemory( p1, &dwTemp, 4 );
		p1 += 12;
	}
	return( dwSize );
}

INT UpdateSystem::AppendHead( pair<INT, INT>* nSizes, INT dwPackCount, INT nPack, LPCSTR szFileName, 
							 DWORD dwSize, DWORD dwCRC, LPSTR lpHead, DWORD& dwHeadSize )
{
	DWORD dwOffset = 0;
	if( nPack >= dwPackCount ) {
		for( int n = 0; n < dwPackCount; n ++ ) {
			dwOffset += nSizes[n].first;
		}
		char* p = lpHead + dwHeadSize;
		*p = (char)strlen( szFileName ); p ++;
		CopyMemory( p, szFileName, strlen( szFileName ) ); p += strlen( szFileName );
		CopyMemory( p, &dwOffset, 4 ); p += 4;
		CopyMemory( p, &dwSize, 4 ); p += 4;
		CopyMemory( p, &dwCRC, 4 ); p += 4;
		dwHeadSize += (DWORD)strlen( szFileName ) + 13;
	}
	else {
		for( int n = 0; n < nPack + 1; n ++ ) {
			dwOffset += nSizes[n].first;
		}
		char* p = lpHead;
		BOOL bFind = FALSE;
		if( dwHeadSize == 0 ) {
			bFind = TRUE;
			*p = (char)strlen( szFileName ); p ++;
			CopyMemory( p, szFileName, strlen( szFileName ) ); p += strlen( szFileName );
			CopyMemory( p, &dwOffset, 4 ); p += 4;
			CopyMemory( p, &dwSize, 4 ); p += 4;
			CopyMemory( p, &dwCRC, 4 ); p += 4;
			dwHeadSize += (DWORD)strlen( szFileName ) + 13;
		}
		else {
			while( (DWORD)( p - lpHead ) < dwHeadSize ) {
				if( bFind ) {
					char* q = p + *p + 1;
					DWORD dwTemp;
					CopyMemory( &dwTemp, q, 4 );
					dwTemp += dwSize;
					CopyMemory( q, &dwTemp, 4 );
				}
				byte Len = *p ++; // NameLen
				p += Len; // FileName
				//p += ( *p + 1 );
				DWORD dw1, dw2;
				CopyMemory( &dw1, p, 4 ); p += 4; // Offset
				CopyMemory( &dw2, p, 4 ); p += 4; // Size
				p += 4; // CRC
				if( ( dw1 + dw2 ) == dwOffset && bFind == FALSE ) {
					bFind = TRUE;
					DWORD dwBackupSize = dwHeadSize - (DWORD)( p - lpHead );
					char* pTempHead = new char[dwBackupSize];
					CopyMemory( pTempHead, p, dwBackupSize );
					//CopyMemory( p + strlen( szFileName ) + 13, p, (DWORD)( dwHeadSize - ( p - lpHead ) ) );
					*p = (char)strlen( szFileName ); p ++;
					CopyMemory( p, szFileName, strlen( szFileName ) ); p += strlen( szFileName );
					CopyMemory( p, &dwOffset, 4 ); p += 4;
					CopyMemory( p, &dwSize, 4 ); p += 4;
					CopyMemory( p, &dwCRC, 4 ); p += 4;
					CopyMemory( p, pTempHead, dwBackupSize );// p += dwBackupSize;
					dwHeadSize += (DWORD)strlen( szFileName ) + 13;
					delete [] pTempHead;
				}
			}
		}
		if( bFind == FALSE ) {
			return( -1 );
		}
	}
	
	return( nPack );
}

INT UpdateSystem::AppendFile( string strPackage, pair<INT, INT>* nSizes, INT dwPackCount, LPCSTR lpFile, DWORD dwSize )
{
	CHAR szFileName[1024];
	int n;
	for( n = 0; n < dwPackCount; n ++ ) {
		if( (DWORD)( nSizes[n].second - nSizes[n].first ) > ( dwSize + 4 ) ) {
			if( sprintf( szFileName, "%s.w%s", strPackage.c_str(), ConvertNumber(n + 1) ) == -1 ) return( -1 );
			map<string,BackupPackageDelete >::iterator it = m_PackDeleteFile.find( szFileName );
			if( it != m_PackDeleteFile.end() ) {
				string strPack = it->second.strBackFile;
				if( strPack.empty() ) strPack = szFileName;
				if( MyAppendFile( strPack, lpFile, dwSize ) ) {
					if( it->second.strBackFile.empty() == false ) it->second.bDirty = true;
					return( n );
				}
				else {
					return( -1 );
				}
			}
			else {			
				return( -1 );
			}
		}
		else if( (DWORD)( nSizes[n].first + 4 + dwSize ) < MAX_PACKAGE_SIZE ) {
			if( sprintf( szFileName, "%s.w%s", strPackage.c_str(), ConvertNumber(n + 1) ) == -1 ) return( -1 );
			map<string,BackupPackageDelete >::iterator it = m_PackDeleteFile.find( szFileName );
			if( it != m_PackDeleteFile.end() ) {
				string strPack = it->second.strBackFile;
				if( strPack.empty() ) strPack = szFileName;
				if( MyAppendFile( strPack, lpFile, dwSize, (DWORD)( ( nSizes[n].first + 4 + dwSize ) - nSizes[n].second ) ) ) {
					if( it->second.strBackFile.empty() == false ) 
						it->second.bDirty = true;
				}
				else {
					return( -1 );
				}
			}
			else {
				return( -1 );
			}
			nSizes[n].second += ( nSizes[n].first + 4 + dwSize ) - nSizes[n].second;
			return( n );
		}
	}


	CHAR szTempFile[MAX_PATH] = {0};
	if( sprintf( szFileName, "%s.w%s", strPackage.c_str(), ConvertNumber(n + 1) ) == -1 ||
		sprintf( szTempFile, "%s.%s.bak", szFileName, m_strThisVersion.c_str() ) == -1 )
	{
		return( -1 );
	}

	BackupPackageDelete bi;
	bi.bDirty = true;
	bi.strPackName = szFileName;

	DeleteFile( szTempFile );
	FILE* fp;
	fp = fopen( szTempFile, "a" );
	if( fp == NULL ) {
		if( ( _chmod( strPackage.c_str(), _S_IREAD | _S_IWRITE ) != 0 ) && ( ( fp = fopen( szTempFile, "a" ) ) == 0 ) ) {
			return( -1 );
		}
	}
	char szWrite[4] = {0};
	if( fwrite( szWrite, 1, 4, fp ) != 4 )
	{
		fclose( fp );
		return( -1 );
	}
	fclose( fp );

	if( MyAppendFile( szTempFile, lpFile, dwSize, dwSize ) ) {
		bi.strBackFile = szTempFile;
		m_PackDeleteFile.insert( m_PackDeleteFilePair( bi.strPackName, bi ) );
		m_BackupAddFiles.push_back( bi.strPackName );
	}
	else {
		return( -1 );
	}
	return( n );
}

BOOL UpdateSystem::MyAppendFile( string strPackage, LPCSTR lpFile, DWORD dwSize, DWORD dwAppend )
{
	if( MyAppendFileM( strPackage, lpFile, dwSize, dwAppend ) ) return( TRUE );
	return( MyAppendFileD( strPackage, lpFile, dwSize, dwAppend ) );
}

BOOL UpdateSystem::MyAppendFileM( string& strPackage, LPCSTR lpData, DWORD dwSize, DWORD dwAppend )
{
	if( lpData == NULL || dwSize == 0 ) return( FALSE );

	HANDLE hFile, hFileMapping;
	LPBYTE lpFile;
	hFile = CreateFile( strPackage.c_str(), GENERIC_WRITE | GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL );
	if( hFile == INVALID_HANDLE_VALUE ) {
		SetFileAttributes( strPackage.c_str(), FILE_ATTRIBUTE_NORMAL );
		hFile = CreateFile( strPackage.c_str(), GENERIC_WRITE | GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL );
		if( hFile == INVALID_HANDLE_VALUE ) {
			return( FALSE );
		}
	}
	DWORD dwPakSize = GetFileSize( hFile, NULL );
	DWORD dwValueSize = dwPakSize + dwAppend;
	hFileMapping = CreateFileMapping( hFile, NULL, PAGE_READWRITE, 0, dwValueSize, NULL );
	CloseHandle( hFile ); hFile = INVALID_HANDLE_VALUE;
	if( hFileMapping == NULL ) return( FALSE );
	lpFile = (LPBYTE)MapViewOfFile( hFileMapping, FILE_MAP_ALL_ACCESS, 0, 0, dwValueSize );
	if( lpFile == NULL ) { CloseHandle( hFileMapping ); return( FALSE ); }

	DWORD dwAvailed = 0;
	if( dwPakSize > 0 ) {
		CopyMemory( &dwAvailed, lpFile, 4 );
	}
	CopyMemory( lpFile + dwAvailed + 4, lpData, dwSize );
	dwAvailed += dwSize;
	CopyMemory( lpFile, &dwAvailed, 4 );

	UnmapViewOfFile( lpFile );
	CloseHandle( hFileMapping );
	return( TRUE );
}

BOOL UpdateSystem::MyAppendFileD( string& strPackage, LPCSTR lpFile, DWORD dwSize, DWORD dwAppend )
{
	if( lpFile == NULL || dwSize == 0 ) return( FALSE );

	FILE* fp;
	fp = fopen( strPackage.c_str(), "a" );
	if( fp == NULL ) {
		if( ( _chmod( strPackage.c_str(), _S_IREAD | _S_IWRITE ) != 0 ) && ( ( fp = fopen( strPackage.c_str(), "a" ) ) == 0 ) ) {
			return( FALSE );
		}
	}
	if( dwAppend > 0 ) 
	{
		if( fwrite( lpFile, 1, dwAppend, fp ) != dwAppend )
		{
			fclose( fp );
			return( FALSE );
		}
	}
	fclose( fp );

	fp = fopen( strPackage.c_str(), "r+b" );
	if( fp == NULL ) {
		if( ( _chmod( strPackage.c_str(), _S_IREAD | _S_IWRITE ) != 0 ) && ( ( fp = fopen( strPackage.c_str(), "r+b" ) ) == 0 ) ) {
			return( FALSE );
		}
	}
	DWORD dwAvailed;

	if( fread( &dwAvailed, 1, 4, fp ) != 4 ||
		fseek( fp, dwAvailed + 4, SEEK_SET ) != 0 ||
		fwrite( lpFile, 1, dwSize, fp ) != dwSize )
	{
		fclose( fp );
		return( FALSE );
	}		
	dwAvailed += dwSize;
	if( fseek( fp, 0, SEEK_SET ) != 0 ||
		fwrite( &dwAvailed, 1, 4, fp ) != 4 )
	{
		fclose( fp );
		return( FALSE );
	}		
	fclose( fp );

	return( TRUE );
}

DWORD UpdateSystem::GetProcess( void )
{
	if( m_dwTotalSize == 0 ) return( 0 );
	if( m_bUndo ) return( m_dwPoint );
	return( ( m_dwCurrent * 100 ) / m_dwTotalSize );
}

LPCSTR UpdateSystem::GetCurrentFileName( void )
{
	return( m_strCurDealFile.c_str() );
}

void UpdateSystem::Log( LPCSTR pData, DWORD dwSize )
{
	if( m_LogFile ) {
		fwrite( pData, 1, dwSize, m_LogFile );
	}
}

BOOL UpdateSystem::EndingPackage( string strPackage )
{
	char szBuf[1024];
	sprintf( szBuf, "\t更新包头文件..." );
	Log( szBuf, (DWORD)strlen( szBuf ) );
	string strHead = strPackage + ".wx0";
	CryptHead( m_lpThisPackageHead, m_dwHeadSize );
	if( MyCopyFile1M( strHead.c_str(), m_lpThisPackageHead, m_dwHeadSize ) == FALSE ) return( FALSE );
	DecryptHead( m_lpThisPackageHead, m_dwHeadSize );
	sprintf( szBuf, "成功!\n" );
	Log( szBuf, (DWORD)strlen( szBuf ) );

	//更新脏了的包文件
	for( map<string,BackupPackageDelete >::iterator it = m_PackDeleteFile.begin(); it != m_PackDeleteFile.end(); ++ it ) {
		if( it->second.strBackFile.empty() == false && it->second.bDirty == true ) {
			sprintf( szBuf, "\t更新包文件%s...", PathFindFileName( it->second.strPackName.c_str() ) );
			Log( szBuf, (DWORD)strlen( szBuf ) );
			DeleteFile( it->second.strPackName.c_str() );
			if( rename( it->second.strBackFile.c_str(), it->second.strPackName.c_str() ) != 0 ) {
			//if( MyCopyFile( it->second.strPackName, it->second.strBackFile ) == FALSE ) {
				char szBuf[1024];
				sprintf( szBuf, "拷贝包文件%s到%s失败!\n", it->second.strBackFile, it->second.strPackName );
				Log( szBuf, (DWORD)strlen( szBuf ) );
			}
			sprintf( szBuf, "成功!\n" );
			Log( szBuf, (DWORD)strlen( szBuf ) );
		}
		else if( it->second.strBackFile.empty() == false ) {
			DeleteFile( it->second.strBackFile.c_str() );
		}
		m_dwCurrent ++;
	}

	//清除备份文件
	for( map<string,BackupPackageDelete >::iterator it = m_PackDeleteFile.begin(); it != m_PackDeleteFile.end(); ++ it ) {
		if( it->second.strBackFile.empty() == false ) {
			DeleteFile( it->second.strBackFile.c_str() );
		}
		m_dwCurrent ++;
	}

	m_PackDeleteFile.clear();
	m_PackFileMap.clear();

	delete [] m_lpPackageSize; m_lpPackageSize = 0;
	delete [] m_lpThisPackageHead; m_lpThisPackageHead = 0;

	return( TRUE );
}

void UpdateSystem::ConvertVer(const string& strStringVer, string& strComVer)
{
	INT nVer[4];
	char *pStart = NULL, *pDot = NULL;
	string strExt;

	TCHAR szTemp[MAX_PATH] = {0};
	_snprintf(szTemp, MAX_PATH, "%s", strStringVer.c_str());
	nVer[0] = nVer[1] = nVer[2] = nVer[3] = -1;

	pStart = szTemp;
	int nSecNum = 0;

	int i = 0;
	for(i=0; i<4; i++)
	{
		if(*pStart == 0)  break;
		if(i==3)
		{
			nVer[3] = atoi(pStart);
			nSecNum++;
			break;
		}
		pDot = strchr(pStart, '.');
		if(pDot == NULL) 
		{ 
			nVer[i] = atoi(pStart); 
			nSecNum++;
			break; 
		}
		*pDot = 0;
		nVer[i] = atoi(pStart);
		nSecNum++;
		pStart = pDot+1;
	}

	string strRet;
	CHAR szNode[MAX_PATH] = {0};
	for(i=0; i<4; i++)
	{
		if(i<4-nSecNum)
		{
			_snprintf(szNode, MAX_PATH, "%010d", 0);
		}
		else
		{
			_snprintf(szNode, MAX_PATH, "%010d", nVer[i-(4-nSecNum)]);
		}
		strRet += szNode;
	}
	if( strStringVer.size() > 0 )
	{
		if( strStringVer[strStringVer.size()-1] >= 'a' &&
			strStringVer[strStringVer.size()-1] <= 'z' )
			strExt = strStringVer[strStringVer.size()-1];
		if( strStringVer[strStringVer.size()-1] >= 'A' &&
			strStringVer[strStringVer.size()-1] <= 'Z' )
			strExt = strStringVer[strStringVer.size()-1];
	}
	if( strExt.size() > 0 ) strRet += strExt;

	strComVer = strRet;	
}

//1.Version文件错误，只能重新安装了
//2.zip文件本身错误
//3.一些文件校验错误，但是不影响游戏
//4.一些文件校验错误，影响正常游戏
//5.其他错误
int UpdateSystem::CheckALL(PackageOper& Version, CString& strErrInfo)
{
	//BOOL bCrypted = IfZipCrypted( Version.strZip.c_str() );

	//1 得到 Version
	zzip_error_t zzipError;
	ZZIP_DIR* mZzipDir = zzip_dir_open( Version.strZip.c_str(), &zzipError );
	if (zzipError != ZZIP_NO_ERROR) { strErrInfo = "patch文件无法打开"; return( 2 );}
	ZZIP_FILE* zzipFile = zzip_file_open( mZzipDir, Version.strFName.c_str(), ZZIP_ONLYZIP | ZZIP_CASELESS );
	if( zzipFile == 0 ) 
	{
		zzip_dir_close( mZzipDir );
		strErrInfo = "在打开的patch文件中没有找到版本信息文件";
		return( 2 );
	}
	ZZIP_STAT zstat;
	int zip_err = zzip_dir_stat( mZzipDir, Version.strFName.c_str(), &zstat, ZZIP_CASEINSENSITIVE );
	if( zip_err != 0 )
	{
		zzip_file_close( zzipFile );
		zzip_dir_close( mZzipDir );
		strErrInfo = "版本信息文件状态错误";
		return( 2 );
	}
	LPSTR lpFile = new CHAR[zstat.st_size];
	if( !lpFile ) 
	{
		zzip_file_close( zzipFile );
		zzip_dir_close( mZzipDir );
		strErrInfo = "申请内存失败";
		return( 5 );
	}
	zip_err = zzip_file_read( zzipFile, lpFile, zstat.st_size );
	if( zip_err != zstat.st_size )
	{
		delete [] lpFile;
		zzip_file_close( zzipFile );
		zzip_dir_close( mZzipDir );
		strErrInfo = "从patch文件中读取版本信息文件错误";
		return( 2 );
	}
	zzip_file_close( zzipFile );
	zzip_dir_close( mZzipDir );

	//2 读取Version
	CHAR szTemp[100];
	CHAR szTempPath[MAX_PATH] = {0};
	::GetTempPath(MAX_PATH, szTempPath);
	CHAR szTempFile[MAX_PATH] = {0};
	::GetTempFileName( szTempPath, itoa( s_Temp++, szTemp, 10 ), MAX_PATH, szTempFile );
	if( S_OK != m_keyMath.UnSignFile( (BYTE*)lpFile, zstat.st_size, szTempFile, FALSE, TRUE ) ) 
	{
		strErrInfo = "版本信息文件被损坏";
		delete [] lpFile;
		return( 1 );
	}
	delete [] lpFile;

	FILE* fp = fopen( szTempFile, "rb" );
	if( fp == 0 ) return( 1 );
	if( fseek( fp, 0, SEEK_END ) != 0 )
	{
		strErrInfo = "版本信息文件被损坏";
		fclose( fp );
		return( 1 );
	}
	DWORD dwSize = (DWORD)ftell( fp );
	lpFile = new CHAR[dwSize+1];
	if( lpFile == NULL )
	{
		strErrInfo = "版本信息文件被损坏";
		fclose( fp );
		return( 1 );
	}
	lpFile[dwSize] = 0;
	if( fseek( fp, 0, SEEK_SET ) != 0 ||
		fread( lpFile, 1, dwSize, fp ) != dwSize )
	{
		strErrInfo = "版本信息文件被损坏";
		delete [] lpFile;
		fclose( fp );
		return( 1 );
	}
	fclose( fp );
	DeleteFile( szTempFile );

	//3 分析Version
	map<string, DWORD> mCrc;
	CHAR* token = strtok( lpFile, "\n" );
	token = strtok( NULL, "\n" );
	while( token ) {
		_mbslwr( (byte*)token );
		char* p = token;
		while( *p++ ) { if( *p == '\\' ) *p = '/'; }
		char* dot1 = strchr( token, '|' );
		if( dot1 == NULL ) { delete [] lpFile; strErrInfo = "版本信息文件被损坏"; return( 1 ); }
		*dot1 = 0; dot1++;
		char* dot2 = strchr( dot1, '|' );
		if( dot2 == NULL ) { delete [] lpFile; strErrInfo = "版本信息文件被损坏"; return( 1 ); }
		*dot2 = 0; dot2++;
		char* dot3 = strchr( dot2, '|' );
		if( dot3 == NULL ) { delete [] lpFile; strErrInfo = "版本信息文件被损坏"; return( 1 ); }
		*dot3 = 0; dot3++;
		char* dot4 = strchr( dot3, '\r' );
		if( dot4 == NULL ) { delete [] lpFile; strErrInfo = "版本信息文件被损坏"; return( 1 ); }
		*dot4 = 0;

		DWORD dwCRC, dwSize;
		sscanf( dot1, "%x", &dwSize );
		sscanf( dot2, "%x", &dwCRC );

		m_dwCurrent ++;
		m_strCurDealFile = PathFindFileName( token );
		if( m_hNotifyWnd ) ::SendMessage( m_hNotifyWnd, US_CHECK_ALL, m_nOwner, (LPARAM)0 );

		int nErr = CheckFile( token, dot3, dwSize, dwCRC );
		if( nErr == -1 ) { delete [] lpFile; strErrInfo = "版本信息文件内部错误"; return( 1 ); }
		else if( nErr == 1 || nErr == 2 )
		{
			strErrInfo = CString("文件")+token+"错误";
			delete [] lpFile;
			return( 4 );
		}
		else if( nErr == 5 )
		{
			delete [] lpFile; strErrInfo = "内部错误";
			return( 1 );
		}
		token = strtok( NULL, "\n" );
	}
	delete [] lpFile;
	return( 0 );
}

//返回值：
// -1：参数错误
// 0：没有错误
// 1：检查的时候，发现某个文件的size错误
// 3：检查的时候，发现size正确，crc错误
// 5：检查的时候，发生其他错误，比如一些必须的包文件无法找到什么的，建议重新安装客户端
int UpdateSystem::CheckFile( LPCSTR szFileName, LPCSTR szPackage, DWORD dwSize, DWORD dwCRC )
{
	if( szFileName == NULL || strlen( szFileName ) == 0 ) return( -1 );
	if( dwSize == 0 || dwCRC == 0 ) return( -1 );

	//忽略以下文件
	char szExt[512] = {0};
	_splitpath( szFileName, 0, 0, 0, szExt );
	if( stricmp( szExt, ".log" ) == 0 ) return( 0 );
	if( stricmp( szExt, ".ini" ) == 0 ) return( 0 );
	if( stricmp( szExt, ".htm" ) == 0 ) return( 0 );
	if( stricmp( szExt, ".scc" ) == 0 ) return( 0 );
	if( strstr( szFileName, "wxsystem.cfg" ) ) return( 0 );

	char szTemp[512];
	BOOL bCheck = FALSE;
	if( szPackage == NULL || strlen( szPackage ) == 0 )
	{
		HANDLE hFile, hFileMapping;
		LPSTR lpFile;
		SetFileAttributes( szFileName, FILE_ATTRIBUTE_NORMAL );
		hFile = CreateFile( szFileName, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL );
		if( hFile != INVALID_HANDLE_VALUE )
		{
			DWORD dwFileSize = GetFileSize( hFile, NULL );
			if( dwSize != dwFileSize ) 
			{
				CloseHandle( hFile ); hFile = INVALID_HANDLE_VALUE;
				return( 1 );
			}
			hFileMapping = CreateFileMapping( hFile, NULL, PAGE_READONLY, 0, dwFileSize, NULL );
			CloseHandle( hFile ); hFile = INVALID_HANDLE_VALUE;
			if( hFileMapping != NULL ) 
			{
				lpFile = (LPSTR)MapViewOfFile( hFileMapping, FILE_MAP_READ, 0, 0, dwFileSize );
				if( lpFile != NULL ) 
				{
					DWORD dwThisCRC;
					DWORD dwErr = Memory32Win32( lpFile, dwFileSize, dwThisCRC );
					UnmapViewOfFile( lpFile );
					CloseHandle( hFileMapping );
					if( dwErr != NO_ERROR || dwThisCRC != dwCRC ) return( 3 );
					else return( 0 );
				}
				CloseHandle( hFileMapping );
			}
		}

		FILE* fp=fopen( szFileName, "rb" );
		if( fp == 0 ) return( FALSE );
		if( fseek( fp, 0, SEEK_END ) != 0 )
		{
			fclose( fp );
			return( FALSE );
		}
		DWORD dwFileSize = (DWORD)ftell( fp );
		if( dwSize != dwFileSize ) return( 1 );
		lpFile = new char[dwFileSize];
		if( lpFile == 0 )
		{
			fclose( fp );
			return( FALSE );
		}
		if( fseek( fp, 0, SEEK_SET ) != 0 ||
			fread( lpFile, 1, dwFileSize, fp ) != dwFileSize )
		{
			delete [] lpFile;
			fclose( fp );
			return( FALSE );
		}
		fclose( fp );

		DWORD dwThisCRC;
		DWORD dwErr = Memory32Win32( lpFile, dwFileSize, dwThisCRC );
		delete [] lpFile;
		if( dwErr != NO_ERROR || dwThisCRC != dwCRC ) return( 3 );
		else return( 0 );
	}
	else
	{
		map<string,PackageInfo >::const_iterator it = m_PackageInfo.find( (char*)( _mbslwr( (byte*)szPackage ) ) );
		if( it == m_PackageInfo.end() ) return( FALSE );
		PackageInfo* pi = (PackageInfo*)&it->second;
		if( m_strThisPack != it->first )
		{
			m_strThisPack = it->first;
			if( m_lpThisPackageHead ) { delete [] m_lpThisPackageHead; m_lpThisPackageHead = 0; }
			string strHead = it->second.strPath + ".wx0";
			FILE* fp = fopen( strHead.c_str(), "rb" );
			if( !fp ) return( 5 );
			if( fseek( fp, 4, SEEK_SET ) != 0 ||
				fread( &m_dwHeadSize, 1, 4, fp ) != 4 ||
				m_dwHeadSize > MAX_PACKAGE_SIZE )
			{
				fclose( fp );
				return( 5 );
			}
			//if( m_dwHeadSize > 4 ) m_dwHeadSize -= 4; //skip file tag
			m_lpThisPackageHead = new CHAR[m_dwHeadSize];
			if( m_lpThisPackageHead == NULL )
			{
				fclose( fp );
				return( 5 );
			}
			if( fread( m_lpThisPackageHead, 1, m_dwHeadSize, fp ) != m_dwHeadSize )
			{
				delete [] m_lpThisPackageHead; m_lpThisPackageHead = NULL;
				fclose( fp );
				return( 5 );
			}
			fclose( fp );
			m_dwHeadSizeAfter = m_dwHeadSize;
			DecryptHead( m_lpThisPackageHead, m_dwHeadSize );

			m_PackFileMap.clear();
			char* lpHead = m_lpThisPackageHead;
			BYTE Length;
			FileInfo fi;
			while( (DWORD)( lpHead - m_lpThisPackageHead ) < m_dwHeadSize ) {
				Length = *lpHead ++;
				fi.strName = string("data/pack/") + string( lpHead, Length ); lpHead += Length;
				CopyMemory( &fi.dwOffset, lpHead, 4 ); lpHead += 4;
				CopyMemory( &fi.dwSize, lpHead, 4 ); lpHead += 4;
				CopyMemory( &fi.dwCRC, lpHead, 4 ); lpHead += 4;
				m_PackFileMap.insert( m_PackFilePair( fi.strName, fi ) );
			}

			for( int n = 1; n < 100; n ++ )
			{
				if( sprintf( szTemp, "%s.w%s", it->second.strPath.c_str(), ConvertNumber(n) ) == -1 ) return( 5 );
				fp = fopen( szTemp, "rb" );
				if( !fp ) { m_nThisPackageNum = n - 1; break; }
				fclose( fp );
			}

			if( m_nThisPackageNum == 0 ) return( 5 );
			if( m_lpPackageSize ) { delete [] m_lpPackageSize; m_lpPackageSize = 0; }
			m_lpPackageSize = new pair<INT, INT>[m_nThisPackageNum];
			if( m_lpPackageSize == NULL ) return( 5 );
			for( int n = 0; n < m_nThisPackageNum; n ++ ) {
				if( sprintf( szTemp, "%s.w%s", it->second.strPath.c_str(), ConvertNumber(n + 1) ) == -1 ) return( 5 );
				FILE* fp = fopen( szTemp, "rb" );
				if( !fp ) { return( 5 ); }
				if( fread( &m_lpPackageSize[n].first, 1, 4, fp ) != 4 ||
					fseek( fp, 0, SEEK_END ) != 0 ) return( 5 );
				m_lpPackageSize[n].second = (INT)ftell( fp );
				fclose( fp );
			}
		}

		map<string,FileInfo >::iterator itFile = m_PackFileMap.find( szFileName );
		if( itFile == m_PackFileMap.end() ) return( 1 );
		FileInfo& fi = itFile->second;
		if( dwSize != fi.dwSize ) return( 1 );
		DWORD dwPackOffset;
		INT nPack = CalPackOffset( m_lpPackageSize, m_nThisPackageNum, fi.dwOffset, dwPackOffset );
		if( nPack < 0 ) return( 5 );
		if( sprintf( szTemp, "%s.w%s", it->second.strPath.c_str(), ConvertNumber(nPack + 1) ) == -1 ) return( 5 );
		char* lpFile = new char[dwSize];
		if( lpFile == 0 ) return( 5 );
		FILE* fp=fopen( szTemp, "rb" );
		if( fp == 0 ) return( 5 );
		if( fseek( fp, dwPackOffset + 4, SEEK_SET ) != 0 ) { delete [] lpFile; return( 5 ); }
		if( fread( lpFile, 1, dwSize, fp ) != dwSize ) { delete [] lpFile; return( 5 ); }
		fclose( fp );

		DWORD dwThisCRC;
		DWORD dwErr = Memory32Win32( lpFile, dwSize, dwThisCRC );
		delete [] lpFile;
		if( dwErr != NO_ERROR || dwThisCRC != dwCRC ) return( 3 );
		else return( 0 );
	}
	return( 5 );
}

char* UpdateSystem::ConvertNumber( DWORD num )
{
	static char result[3] = {'x','0', 0};
	if( num >= 100 ) return "";

	DWORD b1 = num / 10;
	DWORD b2 = num % 10;

	switch( b1 )
	{
	case 0:
		result[0] = 'x';
		break;
	case 1:
		result[0] = 'y';
		break;
	case 2:
		result[0] = 'z';
		break;
	case 3:
		result[0] = 'h';
		break;
	case 4:
		result[0] = 'j';
		break;
	case 5:
		result[0] = 'l';
		break;
	case 6:
		result[0] = 'n';
		break;
	case 7:
		result[0] = 'p';
		break;
	case 8:
		result[0] = 'r';
		break;
	case 9:
		result[0] = 't';
		break;
	}

	switch( b2 )
	{
	case 0:
		result[1] = '0';
		break;
	case 1:
		result[1] = '1';
		break;
	case 2:
		result[1] = '2';
		break;
	case 3:
		result[1] = '3';
		break;
	case 4:
		result[1] = '4';
		break;
	case 5:
		result[1] = '5';
		break;
	case 6:
		result[1] = '6';
		break;
	case 7:
		result[1] = '7';
		break;
	case 8:
		result[1] = '8';
		break;
	case 9:
		result[1] = '9';
		break;
	}

	return result;
}

BOOL UpdateSystem::IfZipCrypted(LPCSTR szFileName)
{
	FILE* fp = fopen( szFileName, "rb" );
	if( fp )
	{
		char sz[3] = {0};
		fread(sz, 1, 2, fp);
		fclose( fp );
		if( sz[0] == 'W' && sz[1] == 'X' )
			return TRUE;
	}
	return FALSE;
}



