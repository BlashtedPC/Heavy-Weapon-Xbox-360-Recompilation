// heavy_weapon_prepare.exe: RecompLauncher's entry to the setup and play scripts.
//   setup: --game=PATH --out=DIR [--accept-vs-license]
//   play:  --play --out=DIR
using System;
using System.Diagnostics;
using System.IO;

public static class HeavyWeaponPrepare
{
    public static int Main(string[] args)
    {
        string game = null, output = null;
        bool play = false;
        foreach (string arg in args)
        {
            if (arg.StartsWith("--game=")) game = arg.Substring(7);
            else if (arg.StartsWith("--out=")) output = arg.Substring(6);
            else if (arg == "--play") play = true;
            else if (arg != "--accept-vs-license") { Console.Error.WriteLine("Unknown option: " + arg); return 2; }
        }
        if (output == null || (!play && game == null)) { Console.Error.WriteLine("Use --game=PATH --out=DIR, or --play --out=DIR."); return 2; }
        foreach (string value in new[] { game, output })
            if (value != null && value.IndexOf('"') >= 0) { Console.Error.WriteLine("A path may not contain quotes."); return 2; }

        string script = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "tools", play ? "Play.ps1" : "Setup.ps1");
        string command = "-NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"" + script + "\" -InstallRoot \"" + output.TrimEnd('\\') + "\"";
        command += play ? " -Wait" : " -Game \"" + game.TrimEnd('\\') + "\"";
        var start = new ProcessStartInfo(Path.Combine(Environment.SystemDirectory, "WindowsPowerShell\\v1.0\\powershell.exe"), command);
        start.UseShellExecute = false;
        using (var process = Process.Start(start))
        {
            process.WaitForExit();
            return process.ExitCode;
        }
    }
}
