#pragma once

#include <windows.h>
#include <time.h>

namespace SODA
{

//#ifdef SODALIB_EXPORTS
//#define SODALIB_DECLARE(TYPE, NAME, ARGS) __declspec(dllexport) TYPE NAME##ARGS
//#else 
//#ifdef _LIB
//#define SODALIB_DECLARE(TYPE, NAME, ARGS) TYPE NAME##ARGS
//#else
//#ifdef SODALIB_USE_STATIC
//#define SODALIB_DECLARE(TYPE, NAME, ARGS) TYPE NAME##ARGS
//#else
//#ifdef SODALIB_LOAD_LIBRARY
//#define SODALIB_DECLARE(TYPE, NAME, ARGS) \
//	typedef TYPE NAME##_Func##ARGS; \
//	extern NAME##_Func * NAME
//#else
//#define SODALIB_DECLARE(TYPE, NAME, ARGS) __declspec(dllimport) TYPE NAME##ARGS
//#endif
//#endif
//#endif
//#endif

#define SODALIB_DECLARE(TYPE, NAME, ARGS) \
	typedef TYPE NAME##_Func##ARGS; \
	extern NAME##_Func * NAME

typedef void * SODA_TASK;

enum SODATASKSTATE
{
	SODA_STATE_PREPARE,
	SODA_STATE_DOWNLOADING,
	SODA_STATE_DOWNLOADED,
	SODA_STATE_PAUSED,
	SODA_STATE_FAILED
};

#define STRLENGTH 256

typedef struct
{
	char filename[STRLENGTH];		// 下载任务的本地文件名
	char url[STRLENGTH];			// 原始URL
	
	SYSTEMTIME startTime;			// 开始下载的时间
	SYSTEMTIME endTime;				// 结束下载的时间，当state为STATE_DOWNLOADING时无意义
	
	__int64 fileLength;				// 文件大小(当未知时取值为0)
	__int64 downloadedLength;		// 已下载大小
	
	SODATASKSTATE state;				// 任务状态，详见TASKSTATE的说明
	double acce;					// (仅仅用于SoDA界面显示)加速比
} StatusInfo;

// 这些掩码是给SoDASetPingback使用的。
enum
{
	// 设置了这个标志，则SoDALib会在下载结束后发送一个SoDA1风格的fail1.gif
	// Pingback去描述下载的整体情况。
	SLP_SODA = 1,

	// 设置了这个标志，则SoDALib会对每一个连接过的原站和Mirror，发送一个SoDA1
	// 风格的fail.php Pingback去描述站点是否是死链。
	SLP_DEADLINK = 2,

	// 设置了这个标志，则SoDALib进行下载完成后，会将文件提交给p2psvr进行共享，
	// 提交的协议同SODA1相同。同时，对于普通下载，还会进行原站点的care referer
	// 测试。
	SLP_COMMIT = 4,

	// 设置了这个标志，则SoDALib进行下载完成后，会向专项搜索发送视频文件Pingback，
	// 发送的协议同SoDA1相同。
	SLP_VIDEO = 8
};

extern "C" 
{
	// 生成一个空的SoDA下载任务，其返回值将作为其余调用的参数传递
	SODALIB_DECLARE(SODA_TASK, CreateSoDATask, ());

	// 设置SoDALib的Callback相关参数。SoDALib使用PostThreadMessage作Callback，
	// 通知下载过程中的事件。当事件发生后，Callback消息将发送给HWND为hWnd的窗口，
	// 而每一个消息的wParam参数将为id。
	SODALIB_DECLARE(bool, SoDASetCallback, (SODA_TASK task, HWND hWnd, DWORD id));

	// 设置下载方式，这个函数是同步的，在下载结束之前的任何时候都可以调用。
	SODALIB_DECLARE(bool, SoDASetDownloadMode, (SODA_TASK task, DWORD dlmode));

	// 设置下载的Pingback模式，这个函数是同步的，应该在SoDADownloadUrl之前调用。
	SODALIB_DECLARE(bool, SoDASetPingback, (SODA_TASK task, DWORD mask));

	// 下载一个url到本地文件filename。这个函数是异步的，本身会立即返回，而
	// SoDALib会开启一个新的线程进行下载。可以先不设置文件名，然后用SoDASetFileName
	// 进行设置。
	SODALIB_DECLARE(bool, SoDADownloadUrl, (SODA_TASK task, const char * url, 
		const char * referer, const char * filename));

	// 这个函数是异步的，本身会立即返回，而SoDALib会开启一个新的线程进行下载。
	SODALIB_DECLARE(bool, SoDAResumeFile, (SODA_TASK task, const char * filename));
	
	// 设置下载文件名。
	SODALIB_DECLARE(bool, SoDASetFileName, (SODA_TASK task, const char * filename));
	
	// 暂停下载。这个函数是异步的，本身会立即返回，而暂停的结果会通过Callback
	// 进行通知。
	SODALIB_DECLARE(bool, SoDAPauseDownload, (SODA_TASK task));

	// 停止下载。这个函数是异步的，本身会立即返回，而停止的结果会通过Callback
	// 进行通知。
	SODALIB_DECLARE(bool, SoDACancelDownload, (SODA_TASK task));

	// 取得下载过程的相关信息。这个函数是同步的。
	SODALIB_DECLARE(bool, SoDAGetStatusInfo, (SODA_TASK task, StatusInfo * psi));

	// 等待下载结束。这个函数是同步的。
	SODALIB_DECLARE(bool, SoDAWaitDownload, (SODA_TASK task));
	
	// 删除一个SoDA下载任务。这个函数是同步的，会保证清除所有资源后返回。如果
	// 在下载过程中调用此函数会先确保停止下载后才返回，所以可能有一定的延时。
	SODALIB_DECLARE(bool, DestroySoDATask, (SODA_TASK task));
}
// 下面是回调消息，消息的wParam参数都是SoDASetCallback中的id，lParam或为一个值，
// 或为一个指针；若为指针，消息都是以SendMessage发送的。

// 下载开始消息。lParam值为文件的block块数，方便SoDA显示mapview。
// 注意不是所有的下载都会有下载开始消息，例如高速下载没有取得Peer/Mirror列表，
// 则会直接发送下载失败消息。

#define WM_UI_DOWNLOAD_BEGIN (WM_USER + 0x2000)

// 下载结束消息，这个消息发送过后，SoDALib将不会再发送任何回调消息，且可以用
// SoDAWaitDownload等待它结束并用DestroySoDATask摧毁SODA_TASK对象。
// 下载结束消息的lParam为0则说明下载成功，其它值标明各种类型的错误。
// lParam值和错误的类型：
// 0: 成功
// 1: 下载被Cancel
// 2: 下载被暂停
// 3: 普通下载时原站连接失败
// 4: 本地写文件出错
// 5: 下载过程中的失败
// 6: 启动续传失败
// 10: 高速下载时getfipl失败
// 11: 高速下载时Probe失败

#define WM_UI_DOWNLOAD_END (WM_USER + 0x2001)

// 块消息。专用于SoDA显示blockview。其lParam为指针。

#define WM_UI_BLOCK_START (WM_USER + 0x2010)		// lParam为UIBlockInfo结构指针
#define WM_UI_BLOCK_RECEIVED (WM_USER + 0x2011)		// lParam为UIBlockInfo结构指针
#define WM_UI_BLOCK_SETSTATE (WM_USER + 0x2012)		// lParam为UIRegionInfo结构指针

struct UIBlockInfo
{
	DWORD index;		// block号
	DWORD type;			// 0 = 原站(红点) 1 = Mirror(紫点) 2 = Peer(绿点)
};

struct UIRegionInfo
{
	DWORD beginIndex;
	DWORD endIndex;
	bool downloaded;
};

// 请求文件名消息。请求SoDA提供一个本地的保存路径。lParam为UIRequestFileNameInfo
// 结构的指针

#define WM_UI_REQUEST_FILENAME (WM_USER + 0x2020)

struct UIRequestFileNameInfo
{
	char contentType[STRLENGTH];
	char filename[STRLENGTH];	// 建议的文件名，通常从原站获得
};

// 通知消息

// 开始MD5校验，和校验MD5过程中 lParam为校验百分比(0 - 100)
#define WM_UI_CALCUATE_MD5 (WM_USER + 0x2030) 

// 通知MD5 Mismatch发生，需要重新回到下载状态。lParam为0
#define WM_UI_MD5_MISMATCH (WM_USER + 0x2031)

// 通知该次下载可以被暂停，即通知界面可以打开“暂停”按钮。lParam为0
#define WM_UI_CAN_PAUSE (WM_USER + 0x2032)

// 文件创建消息，表明SoDALib正在创建文件。lParam为0。
#define WM_UI_CREATING_FILE (WM_USER + 0x2033)

}