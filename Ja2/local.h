#ifndef __LOCAL_DEFINES_
#define __LOCAL_DEFINES_

#include "Screens.h"





//
// Make sure the application has a name
//

#define APPLICATION_NAME		"Jagged Alliance 2 v1.13"
#define APPLICATION_NAMEW		L"Jagged Alliance 2 v1.13"

//
// Basic defines for the video manager. These represent the starting values
//

extern UINT16	SCREEN_WIDTH;
extern UINT16	SCREEN_HEIGHT;

extern int iResolution;			// Resolution id from the ini file
extern int iPlayIntro;
extern int iUseWinFonts;
extern float fTooltipScaleFactor;
extern int iDisableMouseScrolling;
extern INT16 iScreenWidthOffset;
extern INT16 iScreenHeightOffset;

extern UINT16 xResOffset;			
extern UINT16 yResOffset;

extern UINT16 xResSize;		// 640 / 800 / 1024
extern UINT16 yResSize;		// 480 / 600 / 768

extern INT16 gsCanvasRightX;	// min(xResOffset + xResSize, SCREEN_WIDTH)
extern INT16 gsCanvasBottomY;	// min(yResOffset + yResSize, SCREEN_HEIGHT)

typedef enum
{
	// The 640x480 resolution should always be the FIRST entry in this enum
	_640x480	= 0,

	_960x540	= 1, 

	// Place all resolutions that have both (a lower height AND a lower width) BEFORE the 800x600 resolution
	_800x600	= 2,
	_1024x600	= 3,
	_1280x720	= 4,
	
	// Place all resolutions that have both (a lower height AND a lower width) BEFORE the 1024x768 resolution
	_1024x768	= 5,
	_1280x768	= 6,
	_1360x768	= 7,
	_1366x768	= 8,
	_1280x800	= 9,
	_1440x900	= 10,
	_1600x900	= 11,
	_1280x960	= 12,
	_1440x960	= 13,
	_1770x1000	= 14,
	_1280x1024	= 15,
	_1360x1024	= 16,
	_1600x1024	= 17,
	_1440x1050	= 18,
	_1680x1050	= 19,
	_1920x1080	= 20,
	_1600x1200	= 21,
	_1920x1200	= 22,
	_2560x1440	= 23,
	_2560x1600	= 24,
	_3840x2160	= 25,
	_CustomRes	= 26,

	// Modern wide/ultrawide modes. APPEND-ONLY below _CustomRes: the enum
	// values are persisted as SCREEN_RESOLUTION in user ja2.ini files, so
	// existing numbers must never shift. All of these land in the 1024-class
	// letterbox branch (the ordering rules above only matter up to _1024x768).
	_3440x1440	= 27,
	_3840x2400	= 28,
	_4096x2160	= 29,	// DCI 4K theatre master
	_5120x2880	= 30,	// 5K
} SCREEN_RESOLUTION;

extern BOOLEAN fDisplayOverheadMap;

//--- Window presentation mode (Ja2 Settings WINDOW_MODE / ddraw.ini sync) ---
// Defined in sgp/sgp.cpp. Cycle order: 0 fullscreen, 1 borderless, 2 bordered.
extern INT32 giWindowMode;
void SetWindowModeOption(INT32 iMode);

//--- Screen resolution (Ja2 Settings SCREEN_RESOLUTION) ---
// Defined in sgp/sgp.cpp. The Options screen cycles presets and persists the
// chosen SCREEN_RESOLUTION enum value; it applies on the next launch.
extern INT32 giScreenResolution;
void SetScreenResolutionOption(INT32 iResolution);
INT32 GetNextScreenResolutionPreset(INT32 iCurrent);
STR16 GetScreenResolutionName(INT32 iRes);

//--- Language selection (Language.ini / i18n runtime tables) ---
// Defined in sgp/sgp.cpp. CycleLanguageOption advances i18n::g_lang, rebinds
// every UI string table live, and persists the choice to Language.ini.
void CycleLanguageOption();

#define PIXEL_DEPTH			16

#endif
