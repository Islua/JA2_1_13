# JA2 Button Position Reference

This document maps clickable UI elements and their screen coordinates for automated testing and mouse control.

All coordinates are **absolute pixel positions** at native resolution. Adjust with `iScreenWidthOffset` and `iScreenHeightOffset` if running at a scaled resolution (see sgp.cpp lines 245–255).

---

## Main Menu

**Source:** `Ja2/MainMenuScreen.cpp` lines 690–695

Buttons are vertically stacked and horizontally centered at `MAINMENU_X`.

### Button Layout
```
MAINMENU_X = (SCREEN_WIDTH * gMainMenulayout[0].MAINMENU_X) / 640
MAINMENU_Y = (SCREEN_HEIGHT * gMainMenulayout[0].MAINMENU_Y) / 480
MAINMENU_Y_SPACE = gMainMenulayout[0].MAINMENU_Y_SPACE
```

### Button Positions (count = 0..5)
| Index | Action    | Y Position                          | Notes |
|-------|-----------|-------------------------------------|-------|
| 0     | New Game  | `MAINMENU_Y + (0 * MAINMENU_Y_SPACE)` | Keyboard: `n` |
| 1     | Multiplayer | `MAINMENU_Y + (1 * MAINMENU_Y_SPACE)` | Keyboard: `m` |
| 2     | Load Game | `MAINMENU_Y + (2 * MAINMENU_Y_SPACE)` | Keyboard: `c` |
| 3     | Options   | `MAINMENU_Y + (3 * MAINMENU_Y_SPACE)` | Keyboard: `o` |
| 4     | Credits   | `MAINMENU_Y + (4 * MAINMENU_Y_SPACE)` | Keyboard: `s` |
| 5     | Quit      | `MAINMENU_Y + (5 * MAINMENU_Y_SPACE)` | - |

**X center:** `MAINMENU_X - (button_width / 2)` for each button

### Default XML Layout values (from `XML_Layout_MainMenu.cpp`)
Load from `Data\LoadScreens\MainMenu.edt` — typical values:
- `MAINMENU_X`: ~450 (at 1024 width)
- `MAINMENU_Y`: ~200 (at 768 height)
- `MAINMENU_Y_SPACE`: ~30 (vertical spacing)

---

## Laptop Screen

**Source:** `Laptop/laptop.cpp` lines 150–200

### Laptop Program Icons (Left Sidebar)
```cpp
#define LAPTOP_ICONS_X                 (iScreenWidthOffset + 33)
#define LAPTOP_ICONS_MAIL_Y            (iScreenHeightOffset + 30)
#define LAPTOP_ICONS_WWW_Y             (iScreenHeightOffset + 87)
#define LAPTOP_ICONS_FINANCIAL_Y       (iScreenHeightOffset + 157)
#define LAPTOP_ICONS_PERSONNEL_Y       (iScreenHeightOffset + 238)
#define LAPTOP_ICONS_HISTORY_Y         (iScreenHeightOffset + 305)
#define LAPTOP_ICONS_FILES_Y           (iScreenHeightOffset + 355)
```

**Hit regions:** 80×50 pixels per icon (approximate)

### Laptop Main Screen Boundary
```cpp
#define LAPTOP_UL_X                    (iScreenWidthOffset + 24)
#define LAPTOP_UL_Y                    (iScreenHeightOffset + 27)
#define LAPTOP_SCREEN_LR_X             (iScreenWidthOffset + 613)
#define LAPTOP_SCREEN_LR_Y             (iScreenHeightOffset + 427)
```

**Screen bounds:** (24, 27) to (613, 427) at 800×600 base resolution

### Title Bar Icons (Top Right)
```cpp
#define LAPTOP_TITLE_ICONS_X           (iScreenWidthOffset + 113)
#define LAPTOP_TITLE_ICONS_Y           (iScreenHeightOffset + 27)
```

**Typical layout:** Close (X), Maximize/Restore, Minimize buttons from left to right

---

## Laptop Sub-Programs

Each program mode opens a web-like browser interface within the laptop screen bounds.

### AIM (Anonymous Info Merchant)
Program icons vary by sub-page but stay within `LAPTOP_SCREEN` bounds.

### Bobby R's (Gun Store)
Filter buttons along the top:
- Guns, Ammo, Used, Armour, Misc — typical x-spacing ~80px from `LAPTOP_SCREEN_UL_X`

### Email
Navigation buttons:
- Next Page: `LAPTOP_UL_X + 562` (from `email.cpp` line 23)

---

## Strategic Map

**Source:** `Strategic/Strategic.cpp`

Top bar buttons (from left to right):
- **Exit Laptop:** Top-left corner area
- **Time Controls:** Center (Play/Pause, Speed buttons)
- **Inventory:** Top-right area

**Note:** Strategic map UI positions are dynamically calculated based on sector map viewport. Most interactions use mouse clicks on the tactical map rather than fixed buttons.

---

## Tactical Interface

**Source:** `Tactical/Tactical.cpp`, `TileEngine/overhead map.cpp`

### Overhead UI Panels
- **Character Portrait:** Bottom-left
- **Action Buttons:** Bottom-center (Turn End, Fire Mode, etc.)
- **Minimap:** Top-right corner
- **Turn Timer:** Center-top

**Coordinate system:** Relative to tactical viewport; not fixed absolute positions.

---

## Offset Constants

**Source:** `sgp/sgp.cpp` lines 240–260

When running at non-native resolution (scaled by cnc-ddraw or direct mode), the engine applies offsets:

```cpp
xResOffset = (SCREEN_WIDTH - 640) / 2;   // for 640x480 base
yResOffset = (SCREEN_HEIGHT - 480) / 2;

xResOffset = (SCREEN_WIDTH - 800) / 2;   // for 800x600 base
yResOffset = (SCREEN_HEIGHT - 600) / 2;

xResOffset = (SCREEN_WIDTH - 1024) / 2;  // for 1024x768 base
yResOffset = (SCREEN_HEIGHT - 768) / 2;
```

**Current build:** Likely running at 1024×768 with `SCREEN_RESOLUTION = 5` (see tests/CoreLogic.cpp), so:
- `iScreenWidthOffset` = 0
- `iScreenHeightOffset` = 0

For automated clicks, **assume native 1024×768 coordinate space**.

---

## MASTER CONTROL TABLE — all controls found

### ✅ LIVE-VERIFIED (tested against running client, 2026-12-27)

| # | Screen | Key | Action | Verified |
|---|--------|-----|--------|----------|
| 1 | Main menu | `n` | New Game → game-init screen | ✅ |
| 2 | Main menu | `Escape` | Skip intro / splash | ✅ |
| 3 | Main menu | `q` | Quit → app exits cleanly | ✅ |
| 4 | Strategic map | `l` | Open laptop | ✅ (close+reopen cycle ×2) |
| 5 | Strategic map | `o` | Open Options screen | ✅ |
| 6 | Laptop | `Tab` | Cycle programs (see order below) | ✅ full cycle |
| 7 | Laptop | `Escape` | Shut down laptop → strategic map | ✅ |
| 8 | Options | `q` | Confirm dialog "Return to main menu?" | ✅ |
| 9 | Options (dialog) | `y` | Confirm → Main Menu | ✅ |
| 10 | Intro/movie | `Escape` | Skip | ✅ |

**Verified laptop Tab cycle order:**
```
Email → Web (WWW) → Files → History → Personnel → Finances → (Email...)
```
`Tab` from laptop desktop reaches Email first. 6 programs, fully cyclic.

**Verified full smoke-test loop (blind, keyboard-only):**
```
launch → splash (Esc) → main menu
       → n → game init → Esc (skip intro) → laptop
       → Tab ×6 (visit all programs) → Esc (shutdown)
       → strategic map → l → laptop → Esc → map   (repeatable)
       → o → options → q → y → main menu → q → exit
```

### 📖 CODE-VERIFIED (found in source, not yet clicked live)

| Screen | Key | Action | Source |
|--------|-----|--------|--------|
| Main menu | `m` | Multiplayer game | MainMenuScreen.cpp:~470 |
| Main menu | `c` | Load Game | MainMenuScreen.cpp:477 |
| Main menu | `o` | Options/Preferences | MainMenuScreen.cpp |
| Main menu | `s` | Credits | MainMenuScreen.cpp |
| Main menu | `i` | Replay intro | MainMenuScreen.cpp (test builds) |
| Options | `s` / `S` | Save game screen | Options Screen.cpp:~975 |
| Options | `l` / `L` | Load game screen | Options Screen.cpp |
| Options | `Tab` | Toggle Options ↔ Features screens | Options Screen.cpp |
| Options | `Esc` | Back to previous screen | Options Screen.cpp:973 |
| Strategic map | `Esc` | Context menu / pause | mapscreen.cpp |
| Laptop | `Ctrl+Tab` | Cycle programs in reverse | HandleShiftAltTabKeyInLaptop |
| Laptop | `Alt+X` | Exit laptop immediately | HandleShortCutExitState |
| Laptop | `H` | Help screen | HandleKeyBoardShortCutsForLapTop |
| Laptop | `Ctrl+Z` | Toggle mouse cursor restriction | laptop.cpp:6477 |
| Laptop (email) | typing | Text input in reply windows | BriefingRoom/IMP screens |

### 🖱️ MOUSE-ONLY CONTROLS (no keyboard equivalent found)

| Screen | Control | Position |
|--------|---------|----------|
| Main menu | all buttons | vertical stack at MAINMENU_X (see above) |
| Laptop desktop | program icons | left sidebar, x=offset+33 (see below) |
| Strategic map | bottom bar buttons | see "Strategic Map Bottom Bar" below |
| Email | message list items | mouse clicks only — Enter/arrows do nothing |
| Laptop | title bar minimize | LAPTOP_PROGRAM_ICON (top-left of program window) |
| **Power light** | **NOT clickable** | decorative only, no mouse region |

### 🎮 CHEAT KEYS (debug/test/beta builds only — NOT in release)

| Build | Key | Action | Guard |
|-------|-----|--------|-------|
| laptop | `=` | +$10,000 | CHEATER_CHEAT_LEVEL() |
| laptop | `+` | +$100,000 | CHEATER_CHEAT_LEVEL() |
| laptop | `-` | −$10,000 | CHEATER_CHEAT_LEVEL() |
| laptop | `_` | −$100,000 | CHEATER_CHEAT_LEVEL() |
| JA2TESTVERSION | `Alt+M` | Get all 5 mercs | #ifdef |
| JA2TESTVERSION | `q` | Auto-hire mercs (if team empty) | #ifdef |
| JA2TESTVERSION | `1`–`5` | Hire N mercs | #ifdef |
| JA2BETAVERSION | `Alt+E` | Add all emails | #ifdef |

### ⚠️ COMPUTER-USE LIMITATIONS (blind-control notes)

- Bare keys work in background; **modifier chords (Alt+X, Ctrl+Z) require foreground** and fail in background sessions — use Escape fallbacks instead.
- Coordinate `click([x,y])` needs a fresh `getScreenshot()` in the SAME evaluation; screenshots aren't interpretable in image-less sessions, so prefer keyboard routing.
- JA2 reads keyboard via `GetAsyncKeyState`-style polling → injected keys always land when the window exists.

---

## Keyboard Shortcuts Summary (per-screen reference)

### Main Menu
- `n` → New Game
- `m` → Multiplayer
- `c` → Load Game
- `o` → Options
- `s` → Credits
- `q` → Quit

### Laptop
- `ESC` → Context-dependent (close dialog, shutdown laptop, etc.)
- `Tab` → Cycle through laptop programs
- `Ctrl+Tab` → Cycle programs in reverse
- `Alt+X` → Exit laptop immediately
- `H` → Help screen
- `Ctrl+Z` → Toggle mouse cursor restriction

### Verified Laptop Tab Cycle (2026-12-27, live test)
```
Email → Web(WWW) → Files → History → Personnel → Finances → (Email...)
```
Pressing `Tab` from the laptop desktop reached Email first. Each subsequent
`Tab` advances one program. This gives blind keyboard-only navigation across
all 6 main laptop programs — verified live against the running client.

### Verified Main Menu Keys (2026-12-27, live test)
- `n` reached New Game setup → confirmed working
- `Escape` skips intros / closes dialogs → confirmed working

### Verified Strategic Map Keys (2026-12-27, live test)
- `l` → opens the laptop (keyboard-only, no click needed)
- `o` → opens Options/Preferences screen (keyboard-only)
- `Escape` in laptop → shuts laptop down, back to strategic map
- Close/reopen cycle (`Escape` → `l`) verified working repeatedly

### Verified Options Screen Keys (2026-12-27, live test)
Source: `Ja2/Options Screen.cpp` GetOptionsScreenUserInput() (~line 951)
- `q` → "Return to main menu?" Yes/No confirm dialog → `y` confirms → Main Menu ✅
- `s` / `S` → Save game screen (button must be enabled)
- `l` / `L` → Load game screen
- `Tab` → toggle between Options and Features screens
- `Esc` → back to previous screen (game)

### Verified Main Menu Quit (2026-12-27, live test)
- `q` → QUIT → process exits cleanly (MainMenuScreen.cpp line 477)
- Full exit path: Options `q` → dialog `y` → Main Menu `q` → app closed

### Double-Escape nuance (2026-12-28, live smoke test)
When a dialog is open inside the laptop (e.g. the new-game briefing email),
the **first** `Escape` dismisses the dialog; a **second** `Escape` shuts the
laptop down. Scripted smoke loops should press Escape twice (or check state
between presses) before expecting the strategic map.

### Full smoke loop verified on post-cleanup build (2026-12-28)
launch → Esc → `n` → Enter → Esc (intro) → laptop (briefing email) →
Esc ×2 → strategic map → `o` (options) → `q` → `y` (dialog) → main menu →
`q` → clean exit (sound.log shows normal FMOD shutdown, no crash report).
Tactical-map leg not covered — requires mouse-driven travel.

### Laptop Button, Strategic Map Bottom Bar (mouse)
From `Strategic/Map Screen Interface Bottom.cpp` lines 2175/2209:
- 1280-wide layout: `UI_BOTTOM.Button.Laptop = { x + 1096, y + 48 }`
- 1024 layout: `UI_BOTTOM.Button.Laptop = { x + (width - 184), y + 51 }`
  where `y = SCREEN_HEIGHT - 121` → at 1024×768 ≈ **(840, 698)**
- Sibling buttons: Options `(x + width - 182, y + 13)`, Tactical `(x + width - 144, y + 51)`,
  CompressTime `(x + width - 112, y + 97)`, CompressLess `(x + width - 174, y + 97)`

### Power Light (decorative — NOT clickable)
`ShowLights()` in `laptop.cpp` draws power/HD LEDs at `(offset + 44, offset + 466)` and
`(offset + 88, offset + 466)`. No mouse region is registered over them; there is no
clickable shutdown button on the laptop chassis — shutdown is `Escape`/`Alt+X` only.
`Alt+X` chords cannot be delivered in background Computer Use sessions (modifier
combos need foreground); bare `Escape` reaches the same exit flow.

**Note:** Main menu and email list bodies are mouse-driven; Enter/arrow keys
do NOT navigate email lists. Email content selection requires mouse clicks —
see UI_CONTROL_REFERENCE positions or user-guided coordinate testing.

---

## Usage Notes

1. **Resolution sensitivity:** All positions assume 1024×768 native. Scale coordinates if resolution differs.
2. **Dynamic layouts:** Some screens (email, AIM, Bobby R) have scrollable content and variable button positions.
3. **Offset application:** Always add `iScreenWidthOffset`/`iScreenHeightOffset` when calculating absolute screen coordinates at runtime.
4. **Mouse regions:** The engine uses `MSYS_DefineRegion` for hit-testing; coordinates in this doc correspond to those regions.

---

## Future Enhancements

- Add smoke test suite that navigates Main Menu → New Game → Laptop → Strategic map
- Map all Bobby R filter buttons and email pagination controls
- Extract more precise coordinates from runtime debug output