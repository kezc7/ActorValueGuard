# ActorValueGuard v1.0.0

**Runtime SKSE64 Fix for Skyrim's Silent Papyrus `ActorValue` Lookup Bug**

## The Real, Unfixed Bug

Skyrim's native Papyrus `Actor` methods (`GetActorValue`, `SetActorValue`, `ForceActorValue`, `ModActorValue`, `DamageActorValue`, `RestoreActorValue`, `GetBaseActorValue`, `GetActorValuePercentage`, `GetActorValueMax`) perform a rigid exact-string lookup on `RE::ActorValueList`.

Whenever **vanilla Skyrim or a mod** passes an `ActorValue` name with a missing leading zero, spaces, a typo, or a Creation Kit display alias, the engine returns `ActorValue::kNone` and **silently no-ops** — returning `0.0` or dropping the write with **zero warning and zero Papyrus log error**.

### Verified Broken Scripts Found in Vanilla Skyrim & Major Mods (JOJ Audit)

Every single entry below was verified directly inside compiled `.pex` bytecode in vanilla Skyrim (`Stock Game\Data`) and installed mods in *Journals of Jyggalag*:

| Source | Script | Actual Call | Bug | Fixed Target |
| --- | --- | --- | --- | --- |
| **Vanilla Skyrim** (`Skyrim - Misc.bsa`, *Blindsighted* `TG08B`) | `tg08bmercerfighttravelcompletescript.pex` | `setAV("Variable7", ...)` | Missing leading zero | `Variable07` |
| **VIGILANT** (`Vigilant.bsa`) | `chsq5d_tif__0212b2de.pex` | `ForceActorValue("Agression", 3)` | Typo | `Aggression` |
| **VIGILANT** (`Vigilant.bsa`) | `qf_zzzaomsubq01_0217576e.pex` | `SetActorValue("Agression", 2)` | Typo | `Aggression` |
| **Gore - A Companion Mod** (`GORE.bsa`) | `gorefightscript.pex` + 3 `hd1_tif__*` scripts | `ForceAV("Agression", 2.0)` | Typo (×4) | `Aggression` |
| **Immersive Kaidan AIO (Kaidan 2)** | `KaidanSancDoorScript.pex` | `GetActorValue("Waiting For Player")` | Extra spaces | `WaitingForPlayer` |
| **Immersive Kaidan AIO (Kaidan 2)** | `kaidanteleportscript.pex` (×2), `kaioptionsscript.pex` (×2) | `ForceActorValue("CombatHealthRegenMultMod", ...)` | Non-existent suffix (×4) | `CombatHealthRegenMult` |
| **Khajiit Will Follow** (`KhajiitWillFollow.bsa`) | `kwfidlecommentarytriggerscript.pex` | `getactorvalue("Waiting for Player")` | Extra spaces | `WaitingForPlayer` |
| **FDE - Fura Bloodmouth** | `aaFu_QF_aaFuraVQ08IsleCombat_05015907.pex` | `SetAV("IsWaiting", 0)` | Wrong name | `WaitingForPlayer` |
| **Legacy of the Dragonborn** (`LegacyoftheDragonborn0.bsa`) | `dbm_ancienttonguesabilityscript.pex` | `ModAv("EquippedStaffCharge", 50)` | Non-existent AV (non-SKSE path) | `RightItemCharge` |

*(No existing SKSE plugin fixes this engine-wide Papyrus `ActorValue` lookup failure.)*

## How ActorValueGuard Fixes It

- **Zero ESP, zero Papyrus scripts, zero trampolines, zero raw code offsets.**
- Installs a **single vtable hook** on `RE::VTABLE_BSScript__Internal__VirtualMachine[0]` slot `0x18` (`BindNativeMethod` — **before** the VR vtable split at `0x1B`, so the slot is identical across SE 1.5.97, AE 1.6.x, and VR 1.4.15).
- Wraps only the 9 native `"Actor"` `*ActorValue` instance methods with a lightweight proxy.
- **Fast path (zero allocations, zero locks):** if Skyrim's own `ActorValueList::LookupActorValueByName(raw)` succeeds, it forwards immediately.
- **Repair path (only when Skyrim returned `kNone`):** resolves through:
  1. User-configured `[CustomAliases]`
  2. Whitespace/underscore/hyphen stripping (`"Waiting For Player"` → `"WaitingForPlayer"`)
  3. Variable zero-padding (`"Variable1"`..`"Variable9"` → `"Variable01"`..`"Variable09"`)
  4. Curated verified alias map (`"Agression"`, `"CombatHealthRegenMultMod"`, `"IsWaiting"`, `"EquippedStaffCharge"`, `"Speech"`, `"Archery"`, `"ShockResist"`, etc.)
  5. Conservative Damerau-Levenshtein distance-1 match (unique match only, length ≥ 6)
- Logs every unique `(CallerScript.CallerFn, Method, RawInput)` **once** (bounded dedup table in `ActorValueGuard.log`) so mod authors and players can spot broken calls without log spam.
- Dynamically merges live `RE::ActorValueList` names on `kDataLoaded` so custom ActorValue mods (such as Actor Value Generator) are respected automatically.

## Companion Tool: `Tools\ActorValueAudit.exe`

A read-only offline scanner that shares the exact same `ActorValueGuardCore` resolver as the DLL:

```powershell
# Scan loose .psc / .pex files in a mod folder (strictly read-only):
.\Tools\ActorValueAudit.exe --scan "G:\modlists\JOJ\mods\Immersive Kaidan AIO - V5.1.2"

# Test how any string resolves:
.\Tools\ActorValueAudit.exe --test-name "Variable7"
```

## Installation (MO2 / Vortex / Manual)

1. Install `ActorValueGuard-1.0.0.zip` via **Mod Organizer 2** or **Vortex** (or copy `SKSE\Plugins\*` to `Data\SKSE\Plugins\`).
2. Requires **SKSE64** and **Address Library for SKSE Plugins**.
3. Safe to install or uninstall at any time (no ESP, no save co-save data).

## Verification Status

- **Verified offline:** Clean C++23 Release build (MSVC x64, `/W4`), Catch2 unit tests covering all 164 canonical ActorValues + all 7 real-world bugs + typos + ambiguity guards + INI parsing + bounded dedup + `.psc`/`.pex` auditor, live read-only `ActorValueAudit.exe` scan against JOJ mod folders, `dumpbin` export/import checks, and MO2 ZIP packaging.
- **Pending user test:** In-game Skyrim SE/AE/VR runtime load and `ActorValueGuard.log` verification.

## License

Copyright (C) 2026 ActorValueGuard Contributors. Licensed under the **GNU General Public License v3.0 or later (`GPL-3.0-or-later`)**. See [LICENSE](LICENSE).
