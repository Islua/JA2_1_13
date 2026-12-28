# 4K Implementation Plan

Goal: run JA2 1.13 at true 4K (3840×2160) — native-resolution canvas, scaled UI,
and a tactical-map zoom — from the main menu through strategic and tactical
ingame. This plan supersedes the "hi-res status" section of
MODERNIZATION_SUMMARY.md.

Status legend: `[ ]` not started · `[~]` in progress · `[x]` done.

## Decisions (user, 2026-12-28)

1. **Interim `RENDER_SCALE` option: YES** — ship the NN 2×/3× canvas upscale
   before native-4K work; keeps the option permanently.
2. **UI chrome at 4K: NN-upscale everything to 4×** — uniform chunky-pixel
   look consistent with 4× terrain; hitboxes scale mechanically. Hand-redrawn
   hi-res UI is explicitly *not* committed.
3. **Tactical zoom: extend to S=4.0, fully coupled with the 4× art target** —
   one global scale S drives geometry, art-variant selection, mouse inverse,
   Z-levels and clamps (see P5 coupling note). Zoom steps below 4 use NN
   fallback of 1× art.
4. **Fullscreen at 4K (S1): pin ≥4K to windowed/borderless (cnc-ddraw)** and
   make `SetDisplayMode` failure non-fatal everywhere (retry windowed before
   any quit). The in-tree DDraw path stays.
5. **Letterbox canvas aspect at 4K: ~16:9 design canvas** (wide) — use the
   full screen instead of 4:3 side bars. Consequence: the P1/P3 anchoring
   migration must be **aspect-aware**, not just scale-aware; the 1024×768
   4:3 canvas becomes one layout among several (see P1).

> **Audit revision (2026-12-28):** re-verified every anchor/citation in this plan against
> code. Verdict: the architecture can carry 4K in windowed/borderless, but **exclusive
> 4K fullscreen is a potential process-killer** (video.cpp hard-exits on mode-set failure)
> and **P1's "uniform offset scaling" framing was wrong** — there are *three* coexisting
> anchoring conventions, plus a hardcoded `iResolution == _1280x720` widescreen branch.
> Findings are folded into the phases; see `Risk & stopper register` at the bottom.
>
> **Second pass (2026-12-28):** post-refactor diff review of `sgp/sgp.cpp` (5 hunks, all
> in scope) confirmed `ApplyScreenResolution`/preset-table delegation is value-identical
> to the old switch for all 27 presets, custom-resolution clamp/classify, and letterbox
> math. Only *intentional* behavior changes: preset 1 now reports/labels 960×540 (the
> size the runtime always rendered; affects ddraw.ini window sync + Options label), and
> the 8 previously-unsized presets now sync ddraw.ini correctly. Line citations in this
> plan were re-synced after the refactor shrank sgp.cpp (ApplyScreenResolution :1455,
> iScreenWidthOffset :1492, iScreenMode :1670). Test state: headless suite green
> (525/525 after the 4K test-extension pass below; was 513 before); all four
> executables build; startup smoke OK. **Manual spike still pending:** launch at
> `SCREEN_RESOLUTION=25` and eyeball menu/laptop/tactical letterboxing (see P0).
>
> **Third pass (2026-12-28):** render-pipeline walk (frame loop, present path, asset ingest)
> re-verified against current code. Four new findings folded into the phases below:
> 1. **`RENDER_SCALE` has no in-tree scaling primitive.** Presentation is strictly 1:1:
>    `IDirectDrawSurface2_SGPBltFast` (`sgp/DirectDraw Calls.h:89`) is a macro picking DDraw
>    `BltFast` or — under `gfDontUseDDBlits` — the software fallback
>    `BltFastDDSurfaceUsingSoftware`; DDraw stretch `Blt` is not nearest-neighbour, so the
>    hardware path would reintroduce the blur. Target A must be specced against the two real
>    hooks (cnc-ddraw window scaler vs. in-tree software NN blit) — see the P1 Target A item.
> 2. **Second input/chrome choke point: cursor compositing.** It bypasses `sgp/input.cpp` —
>    `GameLoop` takes its own `GetCursorPos`/`ScreenToClient` (`Ja2/gameloop.cpp:233-239`),
>    and `RefreshScreen`'s mouse background save/restore rects (sized from
>    `gusMouseCursorWidth/Height`) key off physical pixels (`sgp/video.cpp:2089+`).
>    Scale-awareness must cover both consumers.
> 3. **Scroll-strip blit path joins the S3 clamp list.** `RefreshScreen`'s scrolling branch
>    blits viewport strips per tick relative to `gsVIEWPORT_WINDOW_START_Y`
>    (`sgp/video.cpp:1098-1434`); at S>1 those offsets are in scaled units.
> 4. **Tile cache is filename-keyed.** `gpTileCache` matches on `zName` with LFU eviction
>    (`TileEngine/Tile Cache.cpp:180+`), so P5's per-zoom surfaces are a cache-key change,
>    not just sizing.
>
> Confirmations: `TILE_ELEMENT.usRegionIndex` exists (`TileEngine/tiledef.h:119`, populated
> per tile at database build, `tiledef.cpp:655`) — P4's region-index variant hook is real;
> and `CreateImage` already prefers same-root `.png`/`.jpc` replacements over original STIs
> via the VFS (`sgp/himage.cpp:100-120`) — an optional maintained ingest path for P4 tooling.
> There is **no UI framework** — every screen draws inline in its `HandleScreen` — so P1's
> shim-first, per-screen migration ordering is confirmed as the only viable route (no global
> panel pass exists to hook `uiScale` into besides the primitives P3 already lists).

---

## Current state (verified 2026-12-28)

* Device layer is **not** the bottleneck: primary/backbuffer/framebuffer are
  allocated at full `SCREEN_WIDTH × SCREEN_HEIGHT` (`sgp/video.cpp:489-500`),
  16 bpp (`PIXEL_DEPTH`, `Ja2/local.h:104`), software blit in system memory.
* The **layout model** is the bottleneck. `ApplyScreenResolution`
  (`sgp/sgp.cpp:1455`, now delegating to `sgp/ScreenPresets.h`) maps every
  preset ≥ `_1024x768` onto a fixed
  **1024×768 letterbox canvas** (`xResSize/yResSize` + `xResOffset/yResOffset`);
  cnc-ddraw then stretches the window. 4K today = bigger window, same image.
* Coordinate usage is mixed: the tactical viewport spans the full window
  (`TileEngine/renderworld.cpp:4476-4494`) while panels use the fixed canvas
  widths and center themselves (`Tactical/Interface Panels.cpp:1387-1448`).
  Mouse input passes through raw client coordinates — no offset/scale
  inversion anywhere (`sgp/input.cpp:125-143`).
* **Three coexisting anchoring conventions (audit)** — P1 must handle all of them:
  1. Letterbox-right: `xResOffset + (xResSize - N)` — dominant in
     `Tactical/Interface Panels.cpp` (~67 sites) and `Tactical/Interface Items.cpp`.
  2. Legacy 640×480 centering: `iScreenWidthOffset` — defined as
     `(SCREEN_WIDTH - 640)/2` at `sgp/sgp.cpp:1492`, INT16 (`Ja2/Screens.cpp:25`).
     ~150 sites: laptop-heavy (`Laptop/finances.cpp` 18, `email.cpp` 15,
     `AimMembers.cpp` 17, `BobbyRMailOrder.cpp` 10) plus
     `Strategic/mapscreen.cpp` (38), all MP/JA2 menu screens, splash.
     Note it centers on a **640×480 design**, inconsistent with the 1024×768
     letterbox canvas — a latent misalignment on every preset ≥ 1024.
  3. Raw full-window coords: `SCREEN_WIDTH - N` top/bottom strips.
* **Partial widescreen branch exists**: `isWidescreenUI()`
  (`Strategic/mapscreen.cpp:17854-17857`) is a bare `iResolution == _1280x720`
  equality. Callers in Tactical (`Interface Panels.cpp:1534,1901`) already swap
  between `SCREEN_WIDTH - 86` and `SCREEN_WIDTH - xResOffset - 86`, and
  `Utils/message.cpp:1041,1134` swap in hardcoded widescreen constants
  (`MAP_LINE_WIDTH = 685`, `MessageEndX = 705`) that would need scaling too.
* Known engine quirks and hard limits (see §Budget & limits below).

## Two targets

**Target A — integer-scaled canvas (interim, ~days).** Keep the 1024-class
logical canvas but render it at 2×/3× (2048×1536 / 3072×2304) into the 4K
framebuffer with nearest-neighbor. Cures the blur; art stays retro. Ships
before Target B and remains available as a `RENDER_SCALE` option.

**Target B — native 4K canvas (the real deal, ~weeks + art).** Logical design
size 1024×768 + global `uiScale`, scaled fonts/cursors, optional hi-res
asset variants, plus the tactical zoom.

Phases are ordered so each ships alone. Execution order after the 2026-12-28
decisions is grouped into **waves** (see next section); the old linear
suggestion P0 → P1 → P2 → P5 → P3 → P4 is superseded by it.

---

## Implementation waves (2026-12-28)

Dependency check after the decisions: wave 5 (wide canvas) forces the P1
canvas contract to be aspect-aware, which pulls the anchoring migration
(P3) *into* the canvas phase's tail instead of after zoom. P2 buffer
hardening touches different files than the UI migration, so it runs as a
parallel track. P5 zoom must precede P4 art delivery for tactical surfaces
(coupling decision 3), but menu/laptop 4× NN variants only need the scaling
path from wave 3 — they can land earlier.

```mermaid
graph LR
    W0[Wave 0 DONE<br/>preset table + tests] --> W1[Wave 1<br/>launch safety + quick wins]
    W1 --> W2[Wave 2<br/>canvas contract<br/>aspect-aware]
    W2 --> W3[Wave 3<br/>consumer migration<br/>anchoring + text]
    W1 -.parallel.-> W4[Wave 4<br/>buffer hardening P2]
    W3 --> W5[Wave 5<br/>tactical zoom S up to 4]
    W4 --> W5
    W3 -.menu/laptop NN 4x early.-> W6[Wave 6<br/>art pipeline P4]
    W5 --> W6
```

| Wave | Contents (phase refs) | Depends on | Ships alone? | Est. |
|---|---|---|---|---|
| **0 — done** | P0 preset table extraction (`ScreenPresets.h`), 20 tests, diff-audited | — | ✅ landed | done |
| **1 — launch safety & quick wins** | S1 fullscreen fix (dec. 4); preset-25 visual spike; wide-canvas size decision (~1365×768 recommended); `RENDER_SCALE` NN option (dec. 1, Target A hook — third pass: spec is a cnc-ddraw NN-scaler spike first, in-tree software NN blit as fallback) | 0 | ✅ yes — each item independent | ~1 wk |
| **2 — canvas contract** | P1 core: aspect-aware `UiLogical*` API as pure `ScreenPresets`-style helpers + tests; preset→design-canvas mapping table (4:3 + wide classes); mouse choke-point `PhysicalToLogical` inversion; wide variant of `isWidescreenUI()` predicate | 1 (decision only) | ⚠️ not user-visible alone | ~1 wk |
| **3 — consumer migration** | P1 consumers + P3: tactical right-anchor (67 sites), laptop/MP `iScreenWidthOffset` (~150, mechanical), strategic bar/inventory, menus; PopUpBox scaled bounds + 480-cap replacement; WinFont UINT16 metrics + `uiScale`; tooltip fold-in; cursors NN 4× | 2 | ✅ per-screen incremental (shims stay) | ~2–3 wk |
| **4 — buffer hardening (parallel track)** | P2: S2 `gsZBufferPitchBYTES` macro + clear-path fix; `RenderTiles` row bound-check; movie-capture budget; startup allocation log; INT16 audit | — (files disjoint from wave 3) | ✅ internal | ~3–5 d |
| **5 — tactical zoom** | P5: `gsRenderZoom` S ∈ {1.0…4.0} (dec. 3), zoom transforms + tests, S3 clamps, camera clamp ("viewport wider than map"), radar, dirty rects, tile cache sizing | 2, 4 | ✅ yes | ~1–2 wk |
| **6 — art pipeline** | P4: shared-palette quantization script; AI 4× terrain + faces; NN 4× UI chrome; region-index variant selection; hitbox scaling. *Menu/laptop NN 4× variants may land at the end of wave 3 instead* | 5 for tactical surfaces; 3 for menus | ✅ incremental per family | ~1–2 wk + gen time |

Wave gates: every wave ends with `ctest` (currently 525) + full 4-exe build +
in-game smoke loop; waves 1, 3, 5, 6 additionally get the manual visual pass
(see Verification strategy).

Order changes vs the old linear plan, and why:
1. **S1 moved to the front** — it is a launch *blocker* today (exclusive-4K
   attempt kills the process); everything else is polish until that's safe.
2. **Anchoring migration (P3) pulled ahead of zoom (P5)** — decision 5
   (wide canvas) makes anchoring aspect-aware, and zoom at S>1 multiplies
   every projected coordinate; migrating anchors first means zoom inherits
   correct geometry instead of doubling broken offsets.
3. **P2 split into its own parallel wave** — it touches sgp/TileEngine
   buffers only; gating all UI work on it was unnecessary serialization.
4. **P4 no longer strictly last as a whole** — menu/laptop NN 4× variants
   ride wave 3's scaling path; only *tactical* surfaces wait for zoom.

---

## Phase 0 — Preset table fixes (bug fix, do first)

GetScreenResolutionSize (`sgp/sgp.cpp`) silently dropped presets
`_1360x768(7)`, `_1366x768(8)`, `_1440x900(10)`, `_1440x960(13)`,
`_1770x1000(14)`, `_1360x1024(16)`, `_1440x1050(18)`, `_1680x1050(19)`
(returns FALSE → no ddraw.ini window-size sync on preset change).
**Audit correction:** the `ApplyScreenResolution` switch was actually *complete*
(all 27 presets + Custom) — only the size table had the gap. Separately, preset
1 (`_960x540`) was mislabelled `720x400` in the size/name tables while the
runtime always rendered 960×540.

- [x] **Shared pure preset table extracted** → `sgp/ScreenPresets.h`
      (dependency-free header; the single source of truth for preset size,
      display name, Options cycle, letterbox class/offsets, windowed shrink,
      and custom-resolution classification). Missing cases added, preset-1
      label unified to 960×540. `sgp.cpp` (`GetScreenResolutionSize`,
      `GetScreenResolutionName`, `GetNextScreenResolutionPreset`,
      `ApplyScreenResolution`) now delegates to it — the duplicated
      140-line switch in `ApplyScreenResolution` is gone, so presets can no
      longer drift between mappings.
- [x] **Unit tests:** `tests/ResolutionPresets.cpp` (20 tests) — total
      coverage of ids 0..30, name↔size consistency (drift guard), the
      previously-missing-8 regression, high-res presets (25/27/28/29/30),
      cycle order + wrap + fallback, letterbox class rule & 4K centering,
      negative-offset and odd-width rounding quirks, windowed-shrink
      boundary edges, custom-resolution clamp/classify.
- [ ] Audit the `xResOffset`/`yResOffset` derivation against the ultrawide/5K
      presets 27–30 in-game (letterbox math is now covered by tests, but the
      *visual* result at 21:9 / 16:9 canvases is not).
- [ ] **Stopper S1 — fullscreen at 4K. DECIDED (2026-12-28): option (a)+(b)** —
      pin ≥4K to windowed/borderless and make the failure path non-fatal;
      the in-tree DDraw path stays. `IDirectDraw2::SetDisplayMode(SCREEN_WIDTH,
      SCREEN_HEIGHT, PIXEL_DEPTH)` (`sgp/video.cpp:355-367`) hard-kills the process on
      `DDERR_*` failure (`MessageBox` + `PostQuitMessage(1)`), and most GPUs refuse
      3840×2160 exclusive @ 16 bpp. Actions:
      (a) never call exclusive mode-set for ≥4K-class presets — force windowed
      (borderless via cnc-ddraw) and note it in the options screen;
      (b) make the failure path non-fatal everywhere: retry windowed, then fall back
      to the previous mode, and only quit after all retries fail (protects today's
      users with odd EDID/dock resolutions);
      (c) `iScreenMode` init already prefers cnc-ddraw fullscreen (`sgp/sgp.cpp:1670`) —
      audit that path stays windowed-through-ddraw for 4K.

## Phase 1 — Canvas abstraction (gates everything else)

Introduce a single logical-canvas contract instead of the three-canvas model.

**Decision 5 consequence (2026-12-28): the design canvas is aspect-aware.**
The chosen 4K target is a ~16:9 wide canvas, not the 1024×768 4:3 letterbox —
so the canvas contract must carry a *design aspect/size family*, not a single
fixed 1024×768. Concretely: the 4:3 canvas stays the layout for classic
presets; 16:9-class presets (and 4K) get a wide design canvas (e.g.
1365×768-proportional or a chosen round size), and every anchored UI element
must resolve against the *active* design canvas rather than baked 4:3
constants. This raises the P1/P3 anchoring migration from "scale-aware" to
"aspect-aware" — the `xResSize - N` right-anchor sites and the
`iScreenWidthOffset` centering must both derive from the active canvas size.
The screen-presets tests (`tests/ResolutionPresets.cpp`) already pin per-class
letterbox math; add wide-canVAS class pins when the API lands.

* [ ] New sgp-level API (pure math, header-only where possible):
      `UiLogicalWidth()/UiLogicalHeight()` (active design canvas — 1024×768
      for classic presets, wide canvas for 16:9-class per decision 5),
      `UiScale()` (float or rational), `UiOffsetX/Y()`,
      `LogicalToPhysicalX/Y()`, `PhysicalToLogicalX/Y()`.
      Keep `xResSize/yResSize/xResOffset/yResOffset` as derived read-only
      values during migration so existing call sites keep working.
* [ ] Decide the exact wide design-canvas size + which presets map to it
      (pure table entry, testable in `ScreenPresets`): candidate ~1365×768
      (16:9 of the 768-tall class) vs 1920×1080-native (bigger rework, all
      panels authored at 1× for 1080-class). Recommended: 1365×768-class —
      keeps existing 768-tall panel geometry, only widens the right/bottom
      anchors.
* [ ] Route **all** mouse input through `PhysicalToLogical` at the single
      choke point (`sgp/input.cpp` event enqueue, ~line 125-143), then
      delete the per-screen offset compensation as it is migrated.
      **Audit note:** keep the offset shims source-compatible until every
      consumer is migrated — with ~200 call sites (right-anchor + 640×480
      centering + raw strips) an in-place sweep is a regression minefield.
      Order: input inversion → Tactical panels right-anchor (67 sites,
      `isWidescreenUI` callers first) → laptop/strategic `iScreenWidthOffset`
      (~150 sites, mechanical: redefine macro against logical canvas).
* [ ] **Replace `isWidescreenUI()`'s hardcoded equality**
      (`iResolution == _1280x720`, `mapscreen.cpp:17854`) with an aspect/
      width-derived predicate from the logical-canvas API, and audit the
      two hardcoded widescreen layouts that branch on it (`Utils/message.cpp`
      `MAP_LINE_WIDTH=685`, `MessageEndX=705`) — constants, not derived values.
* [ ] Resolve the mixed viewport rule: tactical viewport spans
      `SCREEN_WIDTH` today while panels use canvas widths. Decide per screen
      (recommended: everything logical; viewport = logical minus panel strip)
      and document in this file.
* [ ] Options screen: new `UI_SCALE` row (100 / 125 / 150 / 200 %) next to
      the resolution row; persist to Ja2.ini; reuse the existing restart
      prompt (`SetScreenResolutionOption` pattern, `sgp/sgp.cpp:1399-1425`).
* [ ] Target A hook: `RENDER_SCALE` option (1×/2×/3×) implemented as nearest-
      neighbor upscale of the logical canvas in the framebuffer blit path
      (`sgp/video.cpp` flip/fill region). **Third-pass caveat:** this framing has no
      in-tree primitive to hang on — presentation is strictly 1:1
      (`IDirectDrawSurface2_SGPBltFast` macro, `sgp/DirectDraw Calls.h:89`: DDraw `BltFast`
      or software `BltFastDDSurfaceUsingSoftware`; DDraw stretch `Blt` is not NN). Two
      viable hooks: (a) **cnc-ddraw window scaler** — with decision 4 pinning ≥4K to
      windowed/borderless, keep the game window at 1× and let cnc-ddraw upscale
      (near-zero engine code; wave-1 spike must confirm cnc-ddraw can do
      nearest-neighbour); (b) **in-tree software NN blit** hooked into the
      `gfDontUseDDBlits` fallback path — works in both windowed and exclusive modes but
      is real blitter work. Spike (a) first; fall back to (b) only if cnc-ddraw cannot
      do NN. — **DECIDED (2026-12-28): ship this
      first as interim relief** (decision 1), and keep it as a permanent
      option alongside native 4K.

## Phase 2 — Buffer & type hardening for native 4K

Budget & limits (measured/derived at 3840×2160, 16 bpp):

| Item | Where | 4K cost | Action |
|---|---|---|---|
| Frame + back buffer | video.cpp | ~16.6 MB each | none |
| Save buffer (`guiSAVEBUFFER`) | renderworld.cpp save-restore path | ~16.6 MB | none, but see startup budget log below |
| Z buffer `pitch×height` | `sgp/vobject_blitters.cpp:1599`, alloc at `Ja2/gamescreen.cpp:144` | ~16.6 MB | allocation is pitch-correct; see S2 |
| Dirty-rect saved regions | `TileEngine/Render Dirty.cpp:239-263` | 6× per rect vs 1024-class | profile; cap if needed |
| Dirty-rect Z saves | `Render Dirty.cpp:326` restores with `sWidth*2` pitch | silent garbage if pitch padded | tie to S2 pitch rule |
| Movie capture ring (25 frames) | `sgp/video.cpp:3249` | **~395 MB** | scale frame count to budget (≤64 MB) |
| `RenderTiles` row array | `renderworld.cpp:1383` | 500 entries, unchecked | bound-check; size from viewport width |
| Cursor/mouse buffer | `sgp/video.h`, video.cpp:2830 | 64×64 fixed | scale in P3 |
| Screen-coordinate types | INT16/UINT16 across TileEngine | 3840 fits, intermediates may not | audit below |

- [ ] **S2 — pitch coupling audit (concrete, not theoretical).** The Z buffer is
      allocated with the *framebuffer's* locked pitch (`InitZBuffer(uiDestPitchBYTES,
      SCREEN_HEIGHT)`, gamescreen.cpp:144) and the blitters correctly pass
      `uiDestPitchBYTES`, but three clear/restore paths disagree when pitch ≠ width×2:
      `renderworld.cpp:3298` (ScrollBackground) clears with **`SCREEN_WIDTH*2`** while
      the other two clears (`renderworld.cpp:3537,3643`) correctly use
      `uiDestPitchBYTES`, and `Render Dirty.cpp:326` restores Z saves at `sWidth*2`.
      Currently masked because the sysmem backend returns packed pitch. Fix: one
      macro/global `gsZBufferPitchBYTES` set at allocation, used everywhere.
- [ ] Add a startup allocation budget log (frame/back/save/Z/movie totals) so a
      4K-class preset with movie capture enabled (~500 MB peak) is visible, and gate
      movie capture on the scaled frame budget above.
- [ ] Audit INT16 intermediate math in the isometric projection
      (`TileEngine/Isometric Utils.cpp:525-558`) and pitch casts
      (`sgp/vsurface.cpp:1440` `usPixelWidth`). Note `gpZBuffer`-adjacent viewport
      globals (`gsVIEWPORT_*`) are INT16 — 3840 fits, fine.
- [ ] Camera clamping: a full 160×160 map projects to ~3160 px, which now
      fits inside a 3840 viewport — verify edge/off-map drawing and
      `ApplyScrolling` limits at 4K-native.
- [ ] Performance gate: profile `RenderWorld` + dirty-rect memcpy at 4K
      before committing to native rendering; software blit is ~6× the 1024
      fill cost. Fallback: Target A scaling or dirty-region tuning.

## Phase 3 — Text, popups & UI scaling

- [ ] Scale WinFont `lfHeight` by `uiScale` (`sgp/WinFont.cpp:49-72`); keep
      `WIN_FONT_ADJUST` as per-font fine-tune. STI bitmap fonts: keep at
      1× or hide behind `USE_WINFONTS`.
- [ ] Widen UINT8 font metrics (ascent/leading, CJK glyph-width cache) to
      UINT16 (`sgp/WinFont.cpp:34-41`).
- [ ] Fold `TOOLTIP_SCALE_FACTOR` into the global scale (keep the ini key as
      an override; `sgp/mousesystem.cpp:1349-1393`).
- [ ] PopUpBox: replace the hard 480 px height cap with scaled screen
      bounds (`Utils/PopUpBox.cpp:1594-1653`); extend `tests/PopupBoxLayout.cpp`
      (already headless) for scaled bounds. **Prep landed:** `PopupBox4KTest`
      already pins the clamps-follows-screen behaviour at 3840×2160 and the
      480px cap quirk (`HeightCapIgnoresScreenHeight`) — that pin must change
      deliberately with the cap replacement.
- [ ] Migrate the ~20 files with `iResolution` layout branches to derived
      geometry (logical size × uiScale) instead of preset switches. Start
      with: main menu (`Ja2/MainMenuScreen.cpp:624-783`), tactical panels
      (`Tactical/Interface Panels.cpp:1387-1448`), strategic bottom bar +
      inventory columns (`Strategic/Map Screen Interface*.cpp`), laptop
      centering (whole `Laptop/` family via `iScreenWidthOffset`, ~150 sites).
- [ ] Widescreen detection is P1's `isWidescreenUI()` replacement (see Phase 1);
          at native 4K the `SCREEN_WIDTH - xResOffset` branches must become pure
          `SCREEN_WIDTH` or logical-canvas math — verify the tactical clock /
          location-name placement at 4K after migration.
- [ ] Cursors: scale the 64×64 mouse buffer and cursor STIs by `uiScale`
      (nearest-neighbor acceptable). **Third-pass note:** cursor *compositing* is a second
      physical-coordinate consumer outside `sgp/input.cpp` — `GameLoop` polls raw
      `GetCursorPos`/`ScreenToClient` (`Ja2/gameloop.cpp:233-239`) and `RefreshScreen`
      saves/restores the background under the cursor using rects sized from
      `gusMouseCursorWidth/Height` and raw `MousePos` (`sgp/video.cpp:2089+`). These must
      become scale-aware together with the sprite itself, or the restore path will smear
      unscaled background patches at `uiScale` > 1.

## Phase 4 — Hi-res art pipeline (Target B only)

Tooling already exists (STI→PNG converter, sheet packer — recent commits).

**Target scale: 4× (decided 2026-12-28).** Rationale: 4× is the largest
*integer* factor that keeps nearest-neighbour pixel blocks even, matches the
3.75× linear 800/1024-class → 4K ratio closely enough, and stays inside the
planned engine headroom if P5's zoom range is extended (see caveat below).
5× was evaluated and rejected: uneven pixel blocks, and 25× bytes per tile.

**Feasibility assessment (2026-12-28).** Not all asset classes are equal:

| Class | 4× approach | Verdict |
|---|---|---|
| Terrain tiles (organic) | AI super-resolution (Real-ESRGAN, pixel-art-tuned checkpoint) or deterministic 4× NN | **Viable** — detail drift between adjacent tiles is barely visible |
| Portraits / splash art | AI upscale (best candidate — larger, more photographic) | **Viable** |
| UI chrome (panels, buttons, borders) | AI processes images independently → mismatched dithering/fake detail across related subimages; must stay pixel-aligned | **DECIDED: deterministic NN 4×** — uniform chunky look, no AI, no hand-redraw |
| Cursors | ≤64×64, silhouette-critical; AI adds/loses single pixels that change hitbox read | **Deterministic NN only (4×)** |

Pipeline constraints (apply to any AI step):
- **Palette drift**: engine renders 16 bpp RGB565 with shared per-region
  palettes; AI output is full-color. Every image needs quantization back to
  the 8 bpp STI palette — with a *shared* palette per asset family, or
  neighbors shift hue relative to each other. This quantization pass is the
  real engineering work, not the AI step.
- **Memory**: 4× = 16× bytes per image (4× both axes, 8 bpp). Tile Cache
  surfaces per zoom level and `Faces.slf` portraits are the hot spots; size
  the P2 buffer budget against 4× before generating assets.
- **Copyright**: assets are 1994 Sir-Tech property; AI upscaling is a
  derivative work — fine for a private install/mod, public redistribution
  of derivatives deserves caution.

- [x] Decide per class (2026-12-28): terrain + faces → AI 4× (optional
      hi-res variant); UI chrome + cursors → deterministic NN 4×. Hand-redrawn
      UI explicitly not committed.
- [ ] Shared-palette quantization script (PNG batch → 8 bpp STI, palette
      locked per asset family); wire between the STI→PNG converter and the
      sheet packer.
- [ ] Generate 4× variants: `Data/InterFace.slf` (terrain-bearing regions),
      `Faces.slf`; ship as optional hi-res `.slf`.
- [ ] Selection by region-index table at load time, driven by `uiScale`;
      STI subimages already carry UINT16 dimensions, no engine format change.
      **Confirmed (third pass):** `TILE_ELEMENT.usRegionIndex` exists
      (`TileEngine/tiledef.h:119`) and is populated per tile at database build
      (`tiledef.cpp:655`) — the variant-selection hook is real. Additionally,
      `CreateImage` (`sgp/himage.cpp:100-120`) already prefers same-root `.png`/
      `.jpc` replacements over original STIs via the VFS, so the P4 quantization
      script can target the maintained PNG ingest path instead of the legacy STI
      converter (note: same-name replacement is *not* multi-scale selection — the
      region-index table is still required for variant choice).
- [ ] Order: terrain tiles + faces first (best AI return), menus/laptop next
      (NN upscale), tactical and strategic panels last. Hitboxes must scale
      with the artwork.
- [ ] Until variants exist, panels stretch/letterbox gracefully at 200 %
      (verify no clipping in the PopUpBox/panel paths).
- [ ] **Engine caveat (>2×)**: P5's zoom range is being extended to S=4.0
      (decision 3) and tile surfaces are cached per zoom. Displaying 4× art
      natively requires P2 buffer hardening + render pipeline sized for 4×
      tile surfaces (200×100 px sprites, 16× cache bytes) *before* the
      variants ship — otherwise the render path silently assumes 2×-class
      surfaces.

## Phase 5 — Tactical zoom (independent; can ship on any canvas)

No zoom plumbing exists today (`gdScaleX/Y` are radar-only,
`renderworld.cpp:4578`).

- [ ] `gsRenderZoom` render-scale (decision 3, 2026-12-28): steps
      `S ∈ {1.0, 1.25, 1.5, 2.0, 3.0, 4.0}`, extending the earlier
      {1.0–2.0} plan to couple with the 4× art target. Keyboard cycle in
      tactical + Options row; UI-level state only — **never** in savegames.
      S=4 pairs with the 4× tile variants for 1:1 blits; S ∈ {1.25…3.0}
      uses NN fallback of 1× art.
- [ ] Zoom-aware transforms in `TileEngine/Isometric Utils.cpp`
      (`FromCellToScreenCoordinates`, `FromScreenToCellCoordinates`, float
      variants). Cell sizes (10 world units) are gameplay constants and must
      NOT change; only the pixel projection scales. Safety net: extend
      `tests/IsometricGeometry.cpp` (headless) for scaled round-trips — the
      unscaled 4K-range baseline is already pinned there
      (`FullMapProjectionRoundTripsInsideINT16` et al., 2026-12-28).
- [ ] Scale the 40 px tile / 10 px stagger steps and viewport margins in
      `CalcRenderParameters` / `RenderTiles` (`renderworld.cpp:3411-3429,
      8495-8538`); bound the per-row array from Phase 2 for zoomed widths.
- [ ] Tile Cache: pre-scaled surfaces per zoom level, cached for the visible
      zoom only (2× tiles = 4× bytes each); evict on zoom change.
      **Third-pass note:** `gpTileCache` is filename-keyed (`zName` match + LFU
      eviction, `TileEngine/Tile Cache.cpp:180+`), so per-zoom surfaces require a
      cache-key change (scale suffix or per-zoom cache), not just sizing — and
      `LoadTileSurface` currently produces 1× imagery only.
- [ ] Nearest-neighbor sprite scaler for units/items in `sgp/vobject_blitters.cpp`
      (blitters are 1:1 today).
- [ ] Wire mouse inverse-picking (`GetMouseWorldCoords`), camera clamping
      (`ApplyScrolling`), radar viewport rect, and dirty-rect invalidation
      to `S`. Zoom-**in** (S>1) is the useful direction at 4K.
- [ ] **Clamp before scaling (stopper S3):** every projected coordinate that
      feeds INT16/UINT16 render state (`gsVIEWPORT_*`, `sXPos/sYPos` locals,
      dirty-rect INT16s) must be clamped to viewport bounds *after* the S
      transform. 4K-native is already near the INT16 comfort zone; unclamped
      intermediate positions during scroll/zoom will wrap. Start with
      `CalcRenderParameters` output validation in debug builds.
      **Third-pass addition:** the `RefreshScreen` scrolling branch blits viewport
      strips per tick relative to `gsVIEWPORT_WINDOW_START_Y`
      (`sgp/video.cpp:1098-1434`) — with S>1 those strip offsets are in scaled units
      and belong to the clamp/audit list alongside the render-state globals.
- [ ] **Art-scale ↔ zoom-scale coupling (decided 2026-12-28, 4× art
      target):** the 4× art variants and the render zoom are NOT
      independently configurable. Positions come from `CalcRenderParameters`
      / `RenderTiles` fixed 40×20 px steps and the blitter draws 1:1, so
      4× surfaces at S=1.0 would overlap massively and mouse picking would
      invert at the wrong scale. One global `S` must drive projection steps,
      surface-variant selection, mouse inverse, Z-levels and clamps together.
      Rules:
      - S=4 with 4× terrain variants → crisp 1:1 blit, no runtime scaler
        (the 4× art *helps* the zoom path; today's 1.25–2.0 steps always need
        NN upscaling of 1× art).
      - Zoom levels without a matching variant fall back to NN-scaled 1× art;
        avoid offering zoom levels with no usable art.
      - At S=4 a 160×160 map projects to ~12,800 px — viewport sees ~30% of
        the map; `ApplyScrolling`/camera clamp must handle "viewport wider
        than remaining map" (new test when P5 lands). 12,800 fits INT16 but
        intermediates need the S3 clamp discipline.

---

## Verification strategy

* Headless unit tests (`ctest`, 525 currently passing) for every
  pure-logic change. **Test-worthy component inventory** (what to cover, per
  phase — extract first, then consume):
  - **P0 preset/canvas math — DONE**: `sgp/ScreenPresets.h` (pure header) +
    `tests/ResolutionPresets.cpp` (20 tests): table totality, name↔size drift
    guard, cycle, letterbox class/offsets/quirks, windowed shrink, custom
    classification.
  - **4K-range pins on existing suites — DONE (2026-12-28)**: 11 tests pushed
    the current engine to 4K extents *before* any refactor lands:
    `IsometricScreenFixture` at a 3840×2160 viewport (center mapping, mouse
    bounds at 160×160 world, full-map projection round-trip inside INT16,
    gridno at 4K centre); `PopupBox4KTest` (right/bottom/width clamps follow
    3840×2160; the absolute 480px height cap is pinned as *ignoring* screen
    height — the P3 replacement target; letterbox-right-anchored box draws
    unmoved); `RenderZFixture` (far-corner world-Y stays INT16-safe).
  - **4K test extension — DONE (2026-12-28, follow-up pass)**: 13 more tests,
    suite now 525: `Clip4KFixture` + `LineDraw4K` in `tests/LineDraw.cpp`
    (clip math at 3840×2160 — pitch storage, inclusive edges, diagonal
    clamping, 45°-slope preservation — plus full-viewport line/rect raster
    on a real 16.6 MB canvas); `ScaledFontMetrics4x` in `tests/WordWrapLayout.cpp`
    (wrap algorithm is purely metric-driven at 4× char/font sizes — the P3
    `uiScale`/`lfHeight` precondition: line breaks and vertical totals scale
    proportionally). Repairs found en route (both pre-existing at HEAD, suite
    could not link before this pass): missing `gsInterfaceLevel` stub in
    `tests/IsometricGeometry.cpp` (link error since the original import);
    `LoadPcx` underflow guard for files ≤ header+palette (`sgp/PCX.cpp`) that
    the pre-existing `TruncatedFileBelowHeaderPlusPaletteReturnsNull` test
    already pinned.
  - **P1 canvas transforms — when extracted**: `LogicalToPhysical*` /
    `PhysicalToLogical*` round-trips, per-class scaling factors, and the
    anchoring conventions (right-anchor `xResSize - N`, 640-center, raw
    strip) as pure helpers with unit tests before any call site migrates.
  - **P2 pitch macro — when extracted**: `gsZBufferPitchBYTES`-style pitch
    computation as pure math; test packed vs padded pitch cases.
  - **P3 popup/font bounds**: extend `tests/PopupBoxLayout.cpp` (already
    headless, stubbed fonts) for `uiScale`-scaled screen bounds.
  - **P5 zoom projection**: extend `tests/IsometricGeometry.cpp` for
    scaled `FromCellToScreen`/`FromScreenToCell` round-trips at every S in
    the cycle, plus `tests/RenderZ.cpp` at zoomed strides; clamp behavior
    tests for out-of-range inputs (stopper S3).
  - **Not headless-testable** (verify via in-game smoke loop instead): DDraw
    surface allocation, `SetDisplayMode` fallback, cnc-ddraw interaction,
    actual pixel output.
* Build gate: `cmake --preset msvc-debug` + full `ja2_core_tests` target.
* In-game smoke loop per phase (see UI_CONTROL_REFERENCE.md): launch →
  main menu → new game → laptop Tab-cycle → options cycle → quit; then a
  short tactical mission at 3840×2160 with `SCREEN_RESOLUTION=25`.
* Performance checkpoint after P2 and P5: frame time on a 160×160 map at
  4K vs 1024×768 baseline.

## Risk & stopper register (audited 2026-12-28)

**Stopper (must fix before 4K can even launch):**

* **S1 — Exclusive 4K fullscreen kills the process.** `SetDisplayMode` failure
  at `sgp/video.cpp:355-367` is `MessageBox` + `PostQuitMessage(1)`; 3840×2160
  exclusive @ 16 bpp is unsupported on most adapters. Fix in P0 (windowed/
  borderless mandate + non-fatal fallback). *Severity: launch blocker. Cost: ~1 day.*

**High-risk items:**

1. **Anchoring migration breadth (~200 sites, 3 conventions).** The laptop/MP
   screens center on a 640×480 design via `iScreenWidthOffset` while tactical
   right-anchors on the 1024×768 canvas — these do not agree today at 1080p
   either. Mitigation: P1 shim-first ordering (input inversion, then Tactical,
   then mechanical laptop sweep); never delete shims until consumers migrate.
2. **Software-blit fill rate at 4K** (~6× pixels; frame+back+save+Z ≈ 66 MB
   touched per full repaint). Mitigation: P2 profiling gate; Target A scaling
   as fallback; dirty-region tuning.
3. **Pitch assumption in Z/dirty-rect clears (S2).** Works only while backend
   pitch == width×2. Mitigation: P2 `gsZBufferPitchBYTES` macro; cheap, do it
   with the buffer hardening.
4. **Art debt**: without P4, 200 % UI shows stretched 1× bitmaps. Mitigation:
   Phase 4 is optional and incremental; graceful degradation verified in P3.
5. **INT16 overflow near 4K/zoom edges (S3).** 3840 fits INT16, intermediates
   and zoom transforms may not. Mitigation: P2 audit + P5 post-transform
   clamps + clang-cl-asan preset run. Third pass added the `RefreshScreen`
   scroll-strip blit path (`sgp/video.cpp:1098-1434`) to the clamp list.
6. **Memory ceiling with movie capture** (~500 MB peak at 4K). Mitigation: P2
   scaled frame budget + startup allocation log.

**Known-unknowns to probe early (spikes, ≤0.5 day each):**

* P1 spike: run the game at `SCREEN_RESOLUTION=25` windowed with the P0 preset
  fix alone — measure how wrong each screen is before committing to the full
  P1 refactor (may reveal cheaper shortcuts, e.g. most error is letterbox math).
* P2 spike: measure actual `uiDestPitchBYTES` from the sysmem backend at 4K
  (confirms or kills S2 urgency); profile dirty-rect memcpy scaling.
* Target A spike (third pass): verify cnc-ddraw's window scaler can run
  nearest-neighbour (pixel-art crispness) at 2×/3× — decides whether `RENDER_SCALE`
  ships as a cnc-ddraw config or needs the in-tree software NN blit.

## Commit policy

User manages all commits; each phase lands as its own reviewable change
(extract-helper + tests first, then consumers).