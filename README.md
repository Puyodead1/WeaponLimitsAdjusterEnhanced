# WeaponLimitsAdjusterEnhanced

ASI plugin for GTA V Enhanced (gen9, build 1.0.1158.x) that raises the hard cap on weapon components.

## Problem
Enhanced stores weapon component info pointers in a static array of 470 entries (exe+0x47CC538, count at exe+0x47CD3E8) and already defines 465. Mods adding more (RDE adds 6, mostly laser sights) overflow it. The legacy WeaponLimitsAdjuster byte patterns do not match Enhanced.

## Fix
At startup the plugin allocates a larger array near the image (layout `[cap*8][16 pad][count+8]`), copies the existing data and re-points every RIP-relative reference (11 array sites, 17 count sites, listed in `src/sites.inc`, each verified before patching). It also patches the `CWeaponComponentInfo` pool default (exe+0x1855FCD) to the new capacity. The gameconfig pool still has to be large enough (RDE uses `cweaponcomponentinfo` 520).

Settings in `WeaponLimitsAdjusterEnhanced.ini`:

    CWeaponComponentInfo = 1024

Writes `WeaponLimitsAdjusterEnhanced.log`. Do not use together with the legacy WeaponLimitsAdjuster.

## Install
Copy the built `.asi` and `WeaponLimitsAdjusterEnhanced.ini` into the game folder (needs an ASI loader).

## Build
Open `WeaponLimitsAdjusterEnhanced.sln` in Visual Studio (toolset v145, x64) and build Release, or:

    msbuild WeaponLimitsAdjusterEnhanced.sln /p:Configuration=Release /p:Platform=x64

Output: `build\Release\WeaponLimitsAdjusterEnhanced.asi`.




