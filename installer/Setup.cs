// NordLabAI setup launcher.
//
// The plugin ships as two MSI packages, Russian and English. This launcher reads the
// Archicad installations of the current user (HKCU\Software\Graphisoft\Archicad),
// picks the package that matches the Archicad UI language and runs msiexec with it.
// No matching language - English, as agreed.
//
// Built by tools\build-installer.ps1 with csc; the MSI packages are embedded as
// resources (NordLabAI-ru.msi / NordLabAI-en.msi) and extracted to %TEMP% only for
// the duration of the install.

using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using Microsoft.Win32;

static class Setup
{
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern int MessageBoxW(IntPtr hWnd, string text, string caption, uint type);

    private const uint MB_ICONERROR = 0x10;

    private sealed class AcInstall
    {
        public string Version;
        public string Language;
    }

    [STAThread]
    private static int Main(string[] args)
    {
        bool quiet = false;
        bool detectOnly = false;
        foreach (string arg in args)
        {
            if (string.Equals(arg, "/quiet", StringComparison.OrdinalIgnoreCase) ||
                string.Equals(arg, "/qn", StringComparison.OrdinalIgnoreCase))
            {
                quiet = true;
            }
            if (string.Equals(arg, "/detect", StringComparison.OrdinalIgnoreCase))
            {
                detectOnly = true;
            }
        }

        string tempDir = null;
        string language = "en";
        try
        {
            List<AcInstall> found = FindArchicads();
            language = ChooseLanguage(found);
            Log("detected: " + Describe(found) + "; package: " + language);
            if (detectOnly)
            {
                return 0;
            }

            string resource = language == "ru" ? "NordLabAI-ru.msi" : "NordLabAI-en.msi";
            tempDir = Path.Combine(WritableFolder(), "NordLabAI-Setup-" + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(tempDir);

            string msi = Path.Combine(tempDir, resource);
            ExtractResource(resource, msi);

            string arguments = "/i \"" + msi + "\"" + (quiet ? " /qn /norestart" : "");
            ProcessStartInfo info = new ProcessStartInfo("msiexec.exe", arguments);
            info.UseShellExecute = false;
            Process process = Process.Start(info);
            if (process == null)
            {
                throw new InvalidOperationException("msiexec.exe did not start");
            }
            process.WaitForExit();
            Log("msiexec exit code: " + process.ExitCode);
            return process.ExitCode;
        }
        catch (Exception ex)
        {
            Log("ERROR " + ex);
            if (!quiet)
            {
                string message = language == "ru"
                    ? "\u041d\u0435 \u0443\u0434\u0430\u043b\u043e\u0441\u044c \u0437\u0430\u043f\u0443\u0441\u0442\u0438\u0442\u044c \u0443\u0441\u0442\u0430\u043d\u043e\u0432\u043a\u0443.\n\n" +
                      "\u041f\u043e\u0434\u0440\u043e\u0431\u043d\u043e\u0441\u0442\u0438: %TEMP%\\NordLabAI-setup.log"
                    : "Could not start the installation.\n\nDetails: %TEMP%\\NordLabAI-setup.log";
                MessageBoxW(IntPtr.Zero, message, "NordLabAI", MB_ICONERROR);
            }
            return 1;
        }
        finally
        {
            if (tempDir != null)
            {
                try { Directory.Delete(tempDir, true); }
                catch { }
            }
        }
    }

    private static List<AcInstall> FindArchicads()
    {
        List<AcInstall> result = new List<AcInstall>();
        using (RegistryKey baseKey = Registry.CurrentUser.OpenSubKey(@"Software\Graphisoft\Archicad"))
        {
            if (baseKey == null)
            {
                return result;
            }
            foreach (string name in baseKey.GetSubKeyNames())
            {
                Match match = Regex.Match(name, @"^Archicad\s+(\d+)\.(\d+)\.(\d+)\s+([A-Za-z]+)");
                if (match.Success)
                {
                    AcInstall install = new AcInstall();
                    install.Version = match.Groups[1].Value;
                    install.Language = match.Groups[4].Value.ToUpperInvariant();
                    result.Add(install);
                }
            }
        }
        result.Sort(delegate(AcInstall a, AcInstall b) { return string.CompareOrdinal(a.Version, b.Version); });
        return result;
    }

    // Russian package when any installed Archicad runs in Russian; English otherwise.
    private static string ChooseLanguage(List<AcInstall> found)
    {
        foreach (AcInstall install in found)
        {
            if (install.Language == "RUS")
            {
                return "ru";
            }
        }
        return "en";
    }

    private static string Describe(List<AcInstall> found)
    {
        if (found.Count == 0)
        {
            return "no Archicad keys";
        }
        StringBuilder text = new StringBuilder();
        foreach (AcInstall install in found)
        {
            if (text.Length > 0)
            {
                text.Append(", ");
            }
            text.Append("Archicad ").Append(install.Version).Append(" ").Append(install.Language);
        }
        return text.ToString();
    }

    private static void ExtractResource(string resourceName, string path)
    {
        using (Stream stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(resourceName))
        {
            if (stream == null)
            {
                throw new InvalidOperationException("Resource not found: " + resourceName);
            }
            using (FileStream file = File.Create(path))
            {
                stream.CopyTo(file);
            }
        }
    }

    // %TEMP% is the normal place, but locked-down machines sometimes deny it; the
    // per-user application data folder is the fallback.
    private static string WritableFolder()
    {
        string[] candidates = new string[]
        {
            Path.GetTempPath(),
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "NordLabAI", "Setup")
        };
        foreach (string candidate in candidates)
        {
            try
            {
                Directory.CreateDirectory(candidate);
                string probe = Path.Combine(candidate, "nordlab-write-test.tmp");
                File.WriteAllText(probe, "ok");
                File.Delete(probe);
                return candidate;
            }
            catch
            {
            }
        }
        throw new IOException("no writable folder for the setup files");
    }

    private static void Log(string message)
    {
        try
        {
            string path = Environment.GetEnvironmentVariable("NORDLAB_SETUP_LOG");
            if (string.IsNullOrEmpty(path))
            {
                path = Path.Combine(WritableFolder(), "NordLabAI-setup.log");
            }
            File.AppendAllText(path, DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss") + "  " + message + Environment.NewLine, Encoding.UTF8);
        }
        catch
        {
        }
    }
}
