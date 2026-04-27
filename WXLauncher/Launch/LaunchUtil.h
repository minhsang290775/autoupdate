#pragma once

/*!
\brief
	将一个字符串转化为整数
*/
UINT String2CRC(LPCTSTR szName);

/*!
\brief
	将一段字符串按照回车换行分解成字符串列表

\param szSectionBuf
	字符串指针

\param nLen
	字符内存长度(防止越界)

\param vSectionBuf
	返回的字符串列表

\return 
	字符串列表长度
*/
INT ConvertSectionInVector(LPCTSTR szSectionBuf, INT nLen, std::vector< std::string >& vSectionBuf);

/*!
\brief
	取得一块内存的CRC校验
*/
DWORD Memory32Win32(LPVOID pMemoryBuf, DWORD dwBufSize, DWORD &dwCrc32);

/*!
\brief
	取得一块文件的CRC校验
*/
int File32Win32(LPCTSTR lpszFileName, DWORD &dwCrc32);

/*!
规范版本号

最多支持4个区域
*/
//std::string normalizeVersion(const char* szVersion);

char* CryptName( char* pName, BYTE len );
void CryptOffset( DWORD& dwOffset );
void CryptSize( DWORD& dwSize );
char* DecryptName(char* name, int len);
void  DecryptOffset(unsigned long& dwOffset);
void  DecryptSize(unsigned long& dwSize);

void DecryptHead( char* lpHead, DWORD dwHeadLen );
void CryptHead( char* lpHead, DWORD dwHeadLen );