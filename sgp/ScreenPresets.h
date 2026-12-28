#pragma once
// ============================================================================
// ScreenPresets.h - pure resolution-preset math shared by sgp.cpp (runtime
// video setup) and headless unit tests (tests/ResolutionPresets.cpp).
//
// Deliberately dependency-free: plain int/wchar_t only, no sgp or Ja2 types,
// so it links into the test binary without DirectDraw, game globals, or
// vfs. Preset ids mirror the SCREEN_RESOLUTION enum in Ja2/local.h -- that
// enum is APPEND-ONLY (values persist in user ja2.ini files), so this table
// grows at the end when new presets are added, and tests/ResolutionPresets.cpp
// guards total coverage of 0..30.
// ============================================================================

namespace sgp
{
	// Unset SCREEN_RESOLUTION (-1 in ja2.ini) resolves to the engine default.
	inline constexpr int PRESET_UNSET = -1;
	inline constexpr int DEFAULT_WIDTH = 800;
	inline constexpr int DEFAULT_HEIGHT = 600;

	// Fixed display-label preset ids (everything else is unknown -> "#N").
	inline constexpr int PRESET_CUSTOM_ID = 26;

	// Letterbox design-class boundaries follow the Ja2/local.h enum ordering
	// rules: ids below CLASS_640_END use the 640x480 canvas, ids below
	// CLASS_800_END the 800x600 canvas, all newer presets the 1024x768 one.
	inline constexpr int CLASS_640_END = 2;	// exclusive: 0..1 -> 640 class
	inline constexpr int CLASS_800_END = 5;	// exclusive: 2..4 -> 800 class

	// One table entry: numeric id, fixed pixel size, and fixed display name.
	// Custom/unknown ids have no row; Custom is handled by name lookup only.
	struct PresetRow
	{
		int iId;
		int iWidth;
		int iHeight;
		const wchar_t* szName;
	};

	// Table lookup by numeric preset id.
	// Inputs:  iId - SCREEN_RESOLUTION value.
	// Outputs: row pointer, or nullptr when no fixed row exists.
	inline const PresetRow* FindPresetRow(int iId)
	{
		static const PresetRow sRows[] =
		{
			{  0,  640,  480, L"640x480" },	// _640x480
			{  1,  960,  540, L"960x540" },	// _960x540 (size/name tables used to claim 720x400; runtime always used 960x540)
			{  2,  800,  600, L"800x600" },	// _800x600
			{  3, 1024,  600, L"1024x600" },// _1024x600
			{  4, 1280,  720, L"1280x720" },// _1280x720
			{  5, 1024,  768, L"1024x768" },// _1024x768
			{  6, 1280,  768, L"1280x768" },// _1280x768
			{  7, 1360,  768, L"1360x768" },// _1360x768
			{  8, 1366,  768, L"1366x768" },// _1366x768
			{  9, 1280,  800, L"1280x800" },// _1280x800
			{ 10, 1440,  900, L"1440x900" },// _1440x900
			{ 11, 1600,  900, L"1600x900" },// _1600x900
			{ 12, 1280,  960, L"1280x960" },// _1280x960
			{ 13, 1440,  960, L"1440x960" },// _1440x960
			{ 14, 1770, 1000, L"1770x1000" },// _1770x1000
			{ 15, 1280, 1024, L"1280x1024" },// _1280x1024
			{ 16, 1360, 1024, L"1360x1024" },// _1360x1024
			{ 17, 1600, 1024, L"1600x1024" },// _1600x1024
			{ 18, 1440, 1050, L"1440x1050" },// _1440x1050
			{ 19, 1680, 1050, L"1680x1050" },// _1680x1050
			{ 20, 1920, 1080, L"1920x1080" },// _1920x1080
			{ 21, 1600, 1200, L"1600x1200" },// _1600x1200
			{ 22, 1920, 1200, L"1920x1200" },// _1920x1200
			{ 23, 2560, 1440, L"2560x1440" },// _2560x1440
			{ 24, 2560, 1600, L"2560x1600" },// _2560x1600
			{ 25, 3840, 2160, L"3840x2160" },// _3840x2160 (UHD)
			{ 26,    0,    0, L"Custom" },	// _CustomRes: size comes from ini keys
			{ 27, 3440, 1440, L"3440x1440" },// _3440x1440 (ultrawide)
			{ 28, 3840, 2400, L"3840x2400" },// _3840x2400
			{ 29, 4096, 2160, L"4096x2160" },// _4096x2160 (DCI 4K)
			{ 30, 5120, 2880, L"5120x2880" },// _5120x2880 (5K)
		};

		for (size_t i = 0; i < sizeof(sRows) / sizeof(sRows[0]); ++i)
		{
			if (sRows[i].iId == iId)
			{
				return &sRows[i];
			}
		}
		return nullptr;
	}

	// Pixel dimensions of a preset. Unset resolves to the engine default.
	// Inputs:  iId - SCREEN_RESOLUTION value (-1 = unset).
	// Outputs: TRUE and oWidth/oHeight filled for known presets (Custom does
	//          NOT have a fixed size and reports FALSE); FALSE otherwise.
	inline bool GetPresetResolution(int iId, int& oWidth, int& oHeight)
	{
		if (iId == PRESET_UNSET)
		{
			oWidth = DEFAULT_WIDTH;
			oHeight = DEFAULT_HEIGHT;
			return true;
		}

		const PresetRow* pRow = FindPresetRow(iId);
		if (pRow == nullptr || pRow->iWidth <= 0 || pRow->iHeight <= 0)
		{
			return false;
		}

		oWidth = pRow->iWidth;
		oHeight = pRow->iHeight;
		return true;
	}

	// Fixed display label for the Options screen row.
	// Inputs:  iId - SCREEN_RESOLUTION value (-1 = "Default", 26 = "Custom").
	// Outputs: static name string, or nullptr for unknown ids (caller formats
	//          a fallback such as "#N").
	inline const wchar_t* GetPresetDisplayName(int iId)
	{
		if (iId == PRESET_UNSET)
		{
			return L"Default";
		}
		if (iId == PRESET_CUSTOM_ID)
		{
			return L"Custom";
		}

		const PresetRow* pRow = FindPresetRow(iId);
		return pRow != nullptr ? pRow->szName : nullptr;
	}

	// Letterbox design class of a preset id (0 = 640x480, 1 = 800x600,
	// 2 = 1024x768). Mirrors the enum-ordering rule of ApplyScreenResolution;
	// only valid for ids that survived its default reclassification.
	// Inputs:  iId - (effective) SCREEN_RESOLUTION value, >= 0.
	// Outputs: class index 0..2.
	inline int GetCanvasClass(int iId)
	{
		if (iId < CLASS_640_END)
		{
			return 0;
		}
		return (iId < CLASS_800_END) ? 1 : 2;
	}

	// Letterbox canvas offsets for a screen size: the design canvas is centered
	// inside the window, leaving symmetric borders. Canvas dimensions per class
	// are 640x480 / 800x600 / 1024x768.
	// Inputs:  iId - effective SCREEN_RESOLUTION value.
	//          iScreenWidth/iScreenHeight - window pixel size.
	// Outputs: oXOffset/oYOffset in pixels. Negative when the window is
	//          SMALLER than its design canvas (legacy behaviour, UI then
	//          overflows the letterbox instead of the window).
	inline void GetLetterboxOffsets(int iId, int iScreenWidth, int iScreenHeight, int& oXOffset, int& oYOffset)
	{
		switch (GetCanvasClass(iId))
		{
		case 0:
			oXOffset = (iScreenWidth - 640) / 2;
			oYOffset = (iScreenHeight - 480) / 2;
			break;
		case 1:
			oXOffset = (iScreenWidth - 800) / 2;
			oYOffset = (iScreenHeight - 600) / 2;
			break;
		default:
			oXOffset = (iScreenWidth - 1024) / 2;
			oYOffset = (iScreenHeight - 768) / 2;
			break;
		}
	}

	// Windowed+maximize shrink: pulls the window in so it fits the work area.
	// Only dimensions whose shrunk value still clears the minimum canvas
	// (1024 wide / 768 tall) are reduced; inputs are modified in place.
	// Inputs/Outputs: ioWidth/ioHeight - window pixel size, shrunk if eligible.
	inline void ApplyWindowedMaximizeShrink(int& ioWidth, int& ioHeight)
	{
		if ((ioWidth - 16) >= 1024)
		{
			ioWidth -= 16;
		}
		if ((ioHeight - 70) >= 768)
		{
			ioHeight -= 70;
		}
	}

	// Options-screen resolution cycle. Members in order:
	// 800x600 -> 1024x768 -> 1280x720 -> 1600x900 -> 1920x1080 ->
	// 2560x1440 -> 3440x1440 -> 3840x2160 -> wrap.
	// Inputs:  iCurrent - current SCREEN_RESOLUTION value.
	// Outputs: next preset id; anything not in the cycle (unset, Custom,
	//          unknown) restarts at the first entry.
	inline int GetNextPresetInCycle(int iCurrent)
	{
		static const int sPresets[] =
		{
			2,	// _800x600
			5,	// _1024x768
			4,	// _1280x720
			11,	// _1600x900
			20,	// _1920x1080
			23,	// _2560x1440
			27,	// _3440x1440 (ultrawide)
			25,	// _3840x2160 (UHD 4K)
		};
		const size_t cCount = sizeof(sPresets) / sizeof(sPresets[0]);

		for (size_t i = 0; i < cCount; ++i)
		{
			if (sPresets[i] == iCurrent)
			{
				return sPresets[(i + 1) % cCount];
			}
		}
		return sPresets[0];
	}

	// Custom-resolution fallback classification (the _CustomRes branch of
	// ApplyScreenResolution): clamps the raw ini sizes to the 640x480 floor
	// and picks the effective letterbox preset so downstream class logic is
	// always valid.
	// Inputs:  iRawWidth/iRawHeight - CUSTOM_SCREEN_RESOLUTION_X/Y from ini.
	// Outputs: oWidth/oHeight - clamped pixel sizes.
	// Returns: effective preset id (0 = 640x480, 2 = 800x600, 5 = 1024x768).
	inline int ClassifyCustomResolution(int iRawWidth, int iRawHeight, int& oWidth, int& oHeight)
	{
		oWidth = (iRawWidth < 640) ? 640 : iRawWidth;
		oHeight = (iRawHeight < 480) ? 480 : iRawHeight;

		if (oWidth < 800 || oHeight < 600)
		{
			return 0;	// _640x480
		}
		if (oWidth < 1024 || oHeight < 768)
		{
			return 2;	// _800x600
		}
		return 5;		// _1024x768
	}
}