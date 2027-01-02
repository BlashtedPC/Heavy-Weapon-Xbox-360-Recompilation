# Building from source (Windows)

`source/` is the Windows package without its binaries. From `source/` in PowerShell:

```powershell
.\assemble.ps1 -ReleaseZip C:\Downloads\HeavyWeaponRecomp-v1.2.1-Windows-x64.zip
```

This checks every source file against the release ZIP, copies the runtime DLLs and the VR helper from it and compiles
`heavy_weapon_prepare.exe`. Then run `Setup Heavy Weapon.cmd`. To build the VR helper yourself, run `vr\build-vr.ps1`. The runtime DLLs' own source and relink kit
are in `Licensing.Windows.zip`.
The Discord provider source is `port/host/discord/`; it builds against the Discord Social SDK, which you get from Discord. Never commit game files, generated code, builds or saves.
