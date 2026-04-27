#include "AutoDownload_Soda.h"
#include "AutoDownload_Impl.h"

#include <assert.h>

#include "AxTrace.h"


/*******************************************************
		工具函数，计算时间差
********************************************************/
int SystemTimeInteval(const SYSTEMTIME& st1, const SYSTEMTIME& st2)
{
	FILETIME ft1, ft2;
	SystemTimeToFileTime(&st1, &ft1);
	SystemTimeToFileTime(&st2, &ft2);
	
	__int64 t1 = ((__int64)(ft1.dwHighDateTime) << 32) + ft1.dwLowDateTime;
	__int64 t2 = ((__int64)(ft2.dwHighDateTime) << 32) + ft2.dwLowDateTime;
	return (int)((t1 - t2) / 10000);
}

/**********************************************************
	构造
***********************************************************/
CAutoDownload_Soda::CAutoDownload_Soda() :
	CAutoDownload()
{
	m_bInitsuccess = SODA::InitSoDALib();
	if(!m_bInitsuccess) return;

	m_hSodaTask = 0;
	m_sodaState = SODA::SODA_STATE_PREPARE;
	m_hSodaWnd = 0;
	m_hOverHandle = 0;
	m_nFileSize = 0;
	m_nReadSize = 0;

	//创建消息接收窗口
	WNDCLASSEX wcex;
	ZeroMemory(&wcex, sizeof(WNDCLASSEX));

	HINSTANCE hInstance =  ::GetModuleHandle(0);
	wcex.cbSize = sizeof(WNDCLASSEX); 
	wcex.lpfnWndProc	= (WNDPROC)sodaWndProc;
	wcex.hInstance		= hInstance;
	wcex.lpszClassName	= "SODA_CMD_WINDOW_CLASS";
	RegisterClassEx(&wcex);
	
	HWND hWnd = CreateWindow("SODA_CMD_WINDOW_CLASS", "", 0,
		0, 0, 0, 0, NULL, NULL, hInstance, NULL);
	UpdateWindow(hWnd);
	m_hSodaWnd = hWnd;

	::SetWindowLong(m_hSodaWnd, GWL_USERDATA, (LONG)(DWORD_PTR)this);

	setState(AS_IDLE_NOTINIT);
}

/**********************************************************
	析构
***********************************************************/
CAutoDownload_Soda::~CAutoDownload_Soda()
{
	::DestroyWindow(m_hSodaWnd);
	SODA::FiniSoDALib();
}

/**********************************************************
	取得当前状态
***********************************************************/
CAutoDownload::AUTODOWN_STATE CAutoDownload_Soda::getState(void) const
{
	return getConstImpl()->m_state;
}

/**********************************************************
	设置下载任务[异步]
***********************************************************/
bool CAutoDownload_Soda::init(const char* szDownURL, const char* szFileName, HWND hWnd, int nOwnerID)
{
	assert(szDownURL && szFileName);

	//确定工作状态处于Idle
	if(AC_IDLE != getStateCategory()) return false;

	//保存任务信息
	m_pDownImpl->m_strURL = szDownURL;
	m_pDownImpl->m_strLocalFile = szFileName;
	m_pDownImpl->m_hCallbackWnd = hWnd;
	m_pDownImpl->m_nOwnerID = nOwnerID;

	setState(AS_IDLE_INIT_SUCCESS);

	return true;
}

/*******************************************************
		重置工作状态[同步]
********************************************************/
void CAutoDownload_Soda::reset(void)
{
	try
	{
		//停止工作
		stop();
		//清空
		SODA::DestroySoDATask(m_hSodaTask);
	}catch(...) {}

	m_hSodaTask = 0;
	m_sodaState = SODA::SODA_STATE_PREPARE;
	CloseHandle(m_hOverHandle); m_hOverHandle = 0;
	m_nFileSize = 0;
	m_nReadSize = 0;
	m_nSpeed = 0;

	setState(AS_IDLE_NOTINIT);
}

/*******************************************************
		开始工作[异步]
********************************************************/
void CAutoDownload_Soda::begin(void)
{
	//确定状态
	if(AS_IDLE_INIT_SUCCESS != getState()) return;

	//创建p2p任务
	m_hSodaTask = SODA::CreateSoDATask();

	//回调
	SODA::SoDASetCallback(m_hSodaTask, m_hSodaWnd, 0);

	SODA::SoDADownloadUrl(m_hSodaTask, 
		m_pDownImpl->m_strURL.c_str(), "", m_pDownImpl->m_strLocalFile.c_str());
	
	//设置状态
	setState(CAutoDownload::AS_BUSY_QUERY);

	//创建结束通知事件
	m_hOverHandle = CreateEvent(0, TRUE, FALSE, 0);
	::ResetEvent(m_hOverHandle);

}

/*******************************************************
		下载工作命令接收窗口
********************************************************/
LRESULT CALLBACK CAutoDownload_Soda::sodaWndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	CAutoDownload_Soda* pThis = (CAutoDownload_Soda*)(DWORD_PTR)::GetWindowLong(hWnd, GWL_USERDATA);
	if(pThis)
	{
		CAutoDownload::AUTODOWN_IMPL* pImpl = pThis->getImpl();

		switch(message)
		{
		case WM_UI_DOWNLOAD_BEGIN:
			{
				pThis->setState(AS_BUSY_DOWNBEGIN);		

				//开始计时
				::SetTimer(hWnd, 101, 100, 0);

			}
			break;

		case WM_UI_DOWNLOAD_END:
			{
				switch(lParam)
				{
				case 0:
					pThis->setState(CAutoDownload::AS_FINISH_SUCCESS);
					break;

				case 1:
					pThis->setState(AS_FINISH_FAILED_CANCEL);
					break;

				case 2:
					pThis->setState(AS_FINISH_FAILED_PAUSE);
					break;

				case 3:
					pThis->setState(AS_FINISH_FAILED_ERROR);
					break;

				case 4:
					pThis->setState(AS_FINISH_FAILED_LOCAL);
					break;

				default:
					pThis->setState(AS_FINISH_FAILED_ERROR);
					break;
				}

				::KillTimer(hWnd, 101);
				::SetTimer(hWnd, 102, 100, 0);
			}
			break;

		case WM_UI_BLOCK_START:
			{
				SODA::UIBlockInfo* pBlock = (SODA::UIBlockInfo*)lParam;
				if(pBlock)
				{
					AxTrace(0, 0, "%d:%d", pBlock->index, pBlock->type);

				}
			}
			break;

		case WM_UI_BLOCK_RECEIVED:
			{
				SODA::UIBlockInfo* pBlock = (SODA::UIBlockInfo*)lParam;
				if(pBlock)
				{
					AxTrace(0, 0, "%d:%d", pBlock->index, pBlock->type);
				}
			}
			break;

		case WM_UI_BLOCK_SETSTATE:
			{
				SODA::UIRegionInfo* pRegion = (SODA::UIRegionInfo*)lParam;
				if(pRegion)
				{

				}
			}
			break;

		//创建本地文件
		case WM_UI_CREATING_FILE:
			{
				
			}
			break;

		case WM_TIMER:
			{
				if(wParam == 101)
				{
					SODA::StatusInfo sta;
					SODA::SoDAGetStatusInfo(pThis->m_hSodaTask, &sta);

					//状态更新
					if(sta.state != pThis->m_sodaState)
					{
						switch(sta.state)
						{
						case SODA::SODA_STATE_PREPARE: 
							pThis->setState(AS_IDLE_INIT_SUCCESS);
							break;

						case SODA::SODA_STATE_DOWNLOADING:
							pThis->setState(AS_BUSY_DOWNBEGIN);
							break;

						case SODA::SODA_STATE_DOWNLOADED:
							pThis->setState(AS_FINISH_SUCCESS);
							break;

						case SODA::SODA_STATE_PAUSED:
							pThis->setState(AS_FINISH_FAILED_PAUSE);
							break;

						case SODA::SODA_STATE_FAILED:
							pThis->setState(AS_FINISH_FAILED_ERROR);
							break;
						}
					}

					//尺寸更新
					if(	pThis->m_nFileSize != sta.fileLength ||
						pThis->m_nReadSize != sta.downloadedLength)
					{
						pThis->m_nFileSize = sta.fileLength;
						pThis->m_nReadSize = sta.downloadedLength;

						SYSTEMTIME timeNow;
						::GetLocalTime(&timeNow);

						int nTimeSpend = SystemTimeInteval(timeNow, sta.startTime);

						pThis->m_nSpeed = (int)(pThis->m_nReadSize*1000 / nTimeSpend);
						if(pImpl->m_hCallbackWnd)
						{
							::SendMessage(pImpl->m_hCallbackWnd, CAutoDownload::AM_SIZEUPDATE,pImpl->m_nOwnerID, 0);
						}
					}
				}
				else if(wParam == 102)
				{
					::SetEvent(pThis->m_hOverHandle);
					KillTimer(hWnd, 102);
				}
			}
			break;

		}
	}
	return DefWindowProc(hWnd, message, wParam, lParam);
}


/*******************************************************
		等待工作结束[同步]
********************************************************/
bool CAutoDownload_Soda::waitStop(bool bBlock)
{
	if(AC_BUSY != getStateCategory()) return true;

	if(0 == m_hOverHandle) return true;

	if(bBlock)
	{
		while(true)
		{
			if( WAIT_OBJECT_0  == ::MsgWaitForMultipleObjects(1, &m_hOverHandle, 
										FALSE, INFINITE, QS_ALLINPUT))
			{
				break;
			}

			//继续处理消息循环
			MSG msg;
			while(PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) 
			{ 
				TranslateMessage(&msg);
				DispatchMessage(&msg);
			};
		}

		return true;
	}
	else
	{
		return WAIT_OBJECT_0 == ::WaitForSingleObject(m_hOverHandle, 0);
	}
}

/*******************************************************
		取得当前正在下载的文件的大小
********************************************************/
bool CAutoDownload_Soda::getFileSize(__int64& nFileSize, __int64& nReadSize) const
{
	//确定工作状态
	if(AC_IDLE == getStateCategory()) return false;

	nFileSize = m_nFileSize;
	nReadSize = m_nReadSize;

	return (nFileSize != 0);
}

/*******************************************************
		取得当前下载速度相关信息
********************************************************/
int CAutoDownload_Soda::getSpeedInfo(int* pTimeSpend, int* pTimeRemain) const
{
	return m_nSpeed;
}

/*******************************************************
		强制停止工作[异步]
********************************************************/
void CAutoDownload_Soda::stop(void)
{
	if(AC_BUSY != getStateCategory()) return;

	SODA::SoDACancelDownload(m_hSodaTask);
}
