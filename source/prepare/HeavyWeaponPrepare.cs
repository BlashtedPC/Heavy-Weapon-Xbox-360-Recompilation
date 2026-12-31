// heavy_weapon_prepare.exe: RecompLauncher's entry to the setup and play scripts.
//   setup: --game=PATH --out=DIR [--accept-vs-license]
//   play:  --play --out=DIR
using System;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;

public static class HeavyWeaponPrepare
{
    [DllImport("kernel32.dll")]
    static extern bool FreeConsole();
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern int MessageBoxW(IntPtr owner, string text, string caption, uint type);

    public static int Main(string[] args)
    {
        string game = null, output = null;
        bool play = false, acceptVsLicense = false;
        foreach (string arg in args)
        {
            if (arg.StartsWith("--game=")) game = arg.Substring(7);
            else if (arg.StartsWith("--out=")) output = arg.Substring(6);
            else if (arg == "--play") play = true;
            else if (arg == "--accept-vs-license") acceptVsLicense = true;
            else { Console.Error.WriteLine("Unknown option: " + arg); return 2; }
        }
        if (output == null || (!play && game == null)) { Console.Error.WriteLine("Use --game=PATH --out=DIR, or --play --out=DIR."); return 2; }
        foreach (string value in new[] { game, output })
            if (value != null && value.IndexOf('"') >= 0) { Console.Error.WriteLine("A path may not contain quotes."); return 2; }

        string script = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "tools", play ? "Play.ps1" : "Setup.ps1");
        string command = "-NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"" + script + "\" -InstallRoot \"" + output.TrimEnd('\\') + "\"";
        command += play ? " -Wait" : " -Game \"" + game.TrimEnd('\\') + "\"";
        if (!play && acceptVsLicense) command += " -AcceptVsLicense";
        var start = new ProcessStartInfo(Path.Combine(Environment.SystemDirectory, "WindowsPowerShell\\v1.0\\powershell.exe"), command);
        start.UseShellExecute = false;
        if (play)
        {
            // Nothing to read while the game runs: close this window and keep PowerShell hidden.
            FreeConsole();
            start.CreateNoWindow = true;
        }
        using (var process = Process.Start(start))
        {
            process.WaitForExit();
            if (play && process.ExitCode != 0)
                MessageBoxW(IntPtr.Zero, "Heavy Weapon could not start. Run setup again, and check the logs folder if it keeps happening.",
                            "Heavy Weapon", 0x10);
            return process.ExitCode;
        }
    }
}
