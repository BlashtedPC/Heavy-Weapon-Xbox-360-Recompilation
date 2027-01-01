# Third-party notices

- ReXGlue SDK 0.16.0 (runtime DLLs rebuilt with accessibility, HDR, mono and frame-timing changes). Licence,
  dependency licences, matching source and LGPL relink kit: `Licensing.Windows.zip`.
- RexLiveless Guide port code and art, inherited from the UNO recompilation. No general upstream licence was
  found for the Guide source, its icons or its gamerpics. See the release owner's rights review.
- The Guide's gamerpics 0 to 8 are by u/EKAJ13.
- Selawik fonts (SIL OFL), Kenney Input Prompts (CC0), nlohmann/json (MIT), stb (MIT/public domain).
  Licence texts sit beside the files under `source/port/host/guide/guide-source/`.
- Khronos OpenXR SDK loader 1.1.53 (Apache-2.0) and JsonCpp (public domain), in the VR helper: `vr/`.
- XexTool (`tools/XexTool.exe` in the Windows ZIP), xorloser's work as published by Team Resurgent; decrypts your `default.xex` during Setup. Its README states GPL v3. Source: https://github.com/Team-Resurgent/XexTool (release "latest" of 2026-10-02).
- Discord Social SDK (runtime DLL, Rich Presence). Notices: `Licensing.Windows.zip`.
- Country flags from Flagpedia (public domain): `source/port/host/career/COUNTRY-FLAGS-NOTICE.txt`.
- Heavy Weapon is the property of its owners. No game files are distributed.

## HarfBuzz

The Guide shapes Arabic, Indic and other joined scripts with HarfBuzz 15.2.0, under its "Old MIT" licence (`source/port/host/guide/guide-source/lang/harfbuzz/COPYING`).

## Voice chat

Voice chat is built from Opus 1.6.1 (BSD), WebRTC audio processing 2.1 (BSD, with its patent grant in `PATENTS`) and Abseil 20240722.0 (Apache-2.0). Their sources and licence texts are under `source/port/host/guide/guide-source/voice_dsp/libs/`.
