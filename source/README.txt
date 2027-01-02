Heavy Weapon (Xbox 360) recompilation 1.2.1

This package holds tools and port source only. It has no game files and no built game.
You need your own copy of Heavy Weapon.

You need
 - Windows 64-bit
 - Microsoft Visual Studio Build Tools (C++, a Windows SDK, CMake, Ninja and Clang). Setup installs any that
   are missing after you accept Microsoft's license terms; Windows asks for administrator approval.
 - rexglue-sdk-0.16.0-win-amd64.zip (official ReXGlue release), placed next to this file
 - Your own game: the package file, or a folder with default.xex, ArcadeInfo.xml, Images and resources
 - About 3 GB free disk space

Set up
 1. Run "Setup Heavy Weapon.cmd" and choose your game. An encrypted default.xex, as in the package file,
    is decrypted for the build with the included XexTool; your own files are not changed.
 2. When it finishes, run "Start Heavy Weapon.cmd".

The game and your saves are in the "Installed" folder. Saves are in Installed\data\user.
In the game, the Guide opens with the backtick key or the controller's Guide button.
