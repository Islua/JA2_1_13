#ifndef _APPLY_NOW_H_
#define _APPLY_NOW_H_

// Runtime application of Options display settings (see ApplyNow.cpp).
// Tracked globals + hooks used by the Options screen and the game loop.

extern BOOLEAN gfOptionsResolutionChanged;
extern INT32   giOptionsStartupWindowMode;
extern BOOLEAN gfRelaunchPending;
extern BOOLEAN gfInOptionsScreenRefresh;
extern BOOLEAN gfOptionsRefreshInPlace;

BOOLEAN RelaunchGame();
void TriggerResolutionRelaunch();

void    ResetOptionsDisplayState();
void    NoteResolutionChanged();
BOOLEAN OptionsDisplayChangesPending();

// Called when Options exits: applies window mode live, confirms resolution
// restart. Returns TRUE when the process is relaunching (caller must abort).
BOOLEAN HandleOptionsDisplayExit();

#endif