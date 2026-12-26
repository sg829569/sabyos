# UE4SS for LOCKDOWN Protocol (sabyOS Hotfix 35)

`UE4SS_v3.0.1-1012-gc838a8ac.zip` is the UE4SS experimental build that
`sabyos-lockdown-ue4ss` installs for LOCKDOWN Protocol (Steam app 2780980).

- sha256: `4cbb48e18d5d7d920df7c742a871749b725116241b7b9e33788e191e891a73ff`
- size: 7,181,826 bytes
- version string: v3.0.1-1012-gc838a8ac (UE4SS commit c838a8ac)
- upstream project: https://github.com/UE4SS-RE/RE-UE4SS
- license: MIT (see `LICENSE`; the zip also has `ue4ss/LICENSE`)

The file is the zip from the user's own link (Discord CDN, December 2026).
The ISO has no room for the 7.2 MB zip (about 4.8 MB free in the 1.5 GB
limit), so it is kept here instead of in `overlay/`. Installed systems
download it once into `/var/lib/sabyos/lockdown-ue4ss/` and check its size
and sha256 before use.

The zip holds `dwmapi.dll` (proxy) and `ue4ss/` (`UE4SS.dll`,
`UE4SS-settings.ini`, `LICENSE`, built-in `Mods/`, `mods.json`,
`mods.txt`). `sabyos-lockdown-ue4ss` extracts both into
`LOCKDOWN Protocol/LockdownProtocol/Binaries/Win64/` and sets
`"dwmapi"="native,builtin"` in the game's Proton prefix `user.reg`.

Do not replace this zip with another build without updating `ZIP_NAME`,
`ZIP_SHA256`, `ZIP_SIZE`, `UE4SS_VERSION`, `CORE_SHA256` and `UE4SS_FILES`
in `overlay/usr/local/bin/sabyos-lockdown-ue4ss` (and the sha256 in
`BUILD.md` / the release notes if needed). Other UE4SS zips can be
installed on a machine with `sabyos-lockdown-ue4ss install ZIP`.

Hotfix 37: this zip is not changed. `sabyos-lockdown-ue4ss` writes guarded
copies of `ue4ss/Mods/ConsoleEnablerMod/Scripts/main.lua` and
`ue4ss/Mods/CheatManagerEnablerMod/Scripts/main.lua` after it extracts the
zip (and in place for an existing install). The stock ConsoleEnablerMod
calls `UnregisterHook()` inside its own `ClientRestart` hook; with this
UE4SS build the next `ClientRestart` (server join, map travel) then runs
through a freed callback and can freeze or crash the game.
