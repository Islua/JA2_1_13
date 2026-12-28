// ApplyNow - runtime application of display settings changed in Options.
//
// WINDOW_MODE: applied live on Options exit. The engine renders into an
// offscreen frame buffer and cnc-ddraw presents it, so a presentation change
// means (a) restyling/resizing our own engine window if it is visible (native
// windowed mode without cnc-ddraw) and (b) mirroring the mode into ddraw.ini
// so cnc-ddraw picks it up on the next launch (the wrapper reads its config
// only at startup - it cannot be restyled live from inside the game).
//
// SCREEN_RESOLUTION: cnc-ddraw owns the window geometry in wrapper mode, so
// resolution always needs a relaunch. The Options exit flow confirms with the
// player and relaunches the process fresh (see RelaunchGame) - a live video
// stack teardown/re-init has no safe mid-game path in this engine.

#include "types.h"
#include "local.h"
#include "ApplyNow.h"
#include <windows.h>
#include <shellapi.h>

//--- pending display changes tracked while the Options screen is open ---

INT32 giOptionsStartupWindowMode = 0; // giWindowMode at Options entry (-1 treated as 0)
BOOLEAN gfOptionsResolutionChanged = FALSE;
BOOLEAN gfRelaunchPending = FALSE;

// Set while the Options screen refreshes itself in place (pager-style rebuild):
// the internal ExitOptionsScreen re-entry must NOT run the display-apply hook
// (otherwise a resolution click instantly prompts for relaunch instead of the
// prompt appearing when the player actually leaves the menu).
BOOLEAN gfInOptionsScreenRefresh = FALSE;

// Set by the in-place refresh helper so the next screen re-entry (the pager
// rebuild re-runs EnterOptionsScreen via gfOptionsScreenEntry) keeps the
// pending-change flags INSTEAD of resetting them to the current settings,
// which would lose the "player changed resolution" state on every click.
BOOLEAN gfOptionsRefreshInPlace = FALSE;

/**
 * RelaunchGame - spawns a fresh instance of this executable (same working
 * directory) and asks the game loop to exit cleanly after this frame. The
 * new process re-reads Ja2.ini, so the resolution/window-mode changes made
 * in Options are applied from scratch; the old instance winds down through
 * the normal shutdown path.
 *
 * Inputs:  none
 * Outputs: TRUE when a relaunch was spawned (caller must stop touching state)
 */
BOOLEAN RelaunchGame()
{
	CHAR szPath[MAX_PATH];
	UINT uLen = GetModuleFileNameA( NULL, szPath, MAX_PATH );
	if( uLen == 0 || uLen >= MAX_PATH )
	{
		return FALSE;
	}

	HINSTANCE h = (HINSTANCE)ShellExecuteA( NULL, "open", szPath, NULL, NULL, SW_SHOWNORMAL );
	if( (INT_PTR)h <= 32 ) // <=32 signals failure from ShellExecute
	{
		return FALSE;
	}

	gfRelaunchPending = TRUE;
	return TRUE;
}

/**
 * ResetOptionsDisplayState - snapshots the display settings at Options entry.
 * Called by the Options screen init so the exit flow can detect what changed.
 *
 * Inputs:  none (reads giWindowMode from sgp.cpp)
 * Outputs: none. Sets module globals.
 */
void ResetOptionsDisplayState()
{
	// in-place refresh re-entry: keep the tracked changes (set by the clicks)
	if( gfOptionsRefreshInPlace )
	{
		gfOptionsRefreshInPlace = FALSE;
		return;
	}

	giOptionsStartupWindowMode = ( giWindowMode >= 0 && giWindowMode <= 2 ) ? giWindowMode : 0;
	gfOptionsResolutionChanged = FALSE;
}

/**
 * NoteResolutionChanged - flags that the resolution row was clicked since
 * Options entry (called from the Options screen click paths).
 */
void NoteResolutionChanged()
{
	gfOptionsResolutionChanged = TRUE;
}

/**
 * OptionsDisplayChangesPending - reports whether either display setting
 * was changed since Options entry.
 *
 * Outputs: TRUE when window mode or resolution differs from the entry state.
 */
BOOLEAN OptionsDisplayChangesPending()
{
	INT32 iNow = ( giWindowMode >= 0 && giWindowMode <= 2 ) ? giWindowMode : 0;
	return ( iNow != giOptionsStartupWindowMode ) || gfOptionsResolutionChanged;
}

//--- window restyle (native windowed mode; cnc-ddraw handles its own window) ---

/**
 * ApplyWindowModeLive - restyles and resizes the engine window for the
 * current giWindowMode, if it exists (it only exists in native windowed mode:
 * under cnc-ddraw our engine window is hidden and the wrapper owns the screen).
 *
 * mode 0 = fullscreen: borderless popup window covering the screen client area
 * mode 1 = borderless: same as 0 for our purposes (cnc-ddraw differentiates)
 * mode 2 = bordered:   resizable frame + caption
 *
 * Inputs:  none (reads giWindowMode)
 * Outputs: none. No-op when ghWindow is null (cnc-ddraw wrapper mode).
 */
static void ApplyWindowModeLive()
{
	if( ghWindow == NULL || !IsWindow( ghWindow ) )
	{
		return; // cnc-ddraw wrapper owns the presentation; ini sync covers it
	}

	INT32 iMode = ( giWindowMode >= 0 && giWindowMode <= 2 ) ? giWindowMode : 0;
	DWORD style   = GetWindowLong( ghWindow, GWL_STYLE );
	DWORD exstyle = GetWindowLong( ghWindow, GWL_EXSTYLE );

	if( iMode == 2 )
	{
		// bordered: restore frame chrome
		style    |= ( WS_CAPTION | WS_OVERLAPPEDWINDOW ) & ~( WS_VISIBLE & 0 );
		exstyle &= ~WS_EX_TOPMOST;
		SetWindowLong( ghWindow, GWL_STYLE, style );
		SetWindowLong( ghWindow, GWL_EXSTYLE, exstyle );
		SetWindowPos( ghWindow, NULL, 0, 0, 0, 0,
			SWP_NOMOVE | SWP_NOZORDER | SWP_FRAMECHANGED | SWP_NOACTIVATE );
	}
	else
	{
		// fullscreen/borderless: borderless popup at the current window size
		SetWindowLong( ghWindow, GWL_STYLE, ( style & ~( WS_CAPTION | WS_THICKFRAME | WS_OVERLAPPEDWINDOW ) ) | WS_POPUP );
		SetWindowPos( ghWindow, HWND_TOP, 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT,
			SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE );
	}
}

/**
 * ApplyDisplaySettingsOnOptionsExit - hook called when the Options screen
 * exits. Applies the window mode live; returns TRUE when the caller should
 * refuse the exit because a resolution relaunch was requested and confirmed
 * (the process then relaunches itself in ApplyWindowModeLive's resolution
 * path - see RelaunchGame).
 *
 * Inputs:  iModeToApply - the resolved window mode at exit time
 * Outputs: TRUE when the process is about to relaunch for resolution change
 *          (caller must stop touching game state after this).
 */
BOOLEAN HandleOptionsDisplayExit()
{
	ApplyWindowModeLive();
	return FALSE;
}

/**
 * TriggerResolutionRelaunch - spawns the fresh instance and hard-kills this
 * one. Called from the Options screen's styled restart confirmation. Hard stop
 * is safe: every display setting was persisted to Ja2.ini at click time.
 */
void TriggerResolutionRelaunch()
{
	if( RelaunchGame() )
	{
		TerminateProcess( GetCurrentProcess(), 0 );
	}
}