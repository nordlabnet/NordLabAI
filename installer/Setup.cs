// NordLabAI setup launcher.
//
// The plugin ships as four MSI packages (Russian, English, German, Spanish). This
// launcher reads the Archicad installations of the current user
// (HKCU\Software\Graphisoft\Archicad), shows the versions it found with a checkbox
// for each, and runs the package that matches the newest supported language. The
// checked versions are passed to the MSI as NORDLABAI_VERSIONS so that only those
// installations are registered.
//
// Built by tools\build-installer.ps1 with csc; the packages are embedded as resources
// (NordLabAI-<lang>.msi) and unpacked to %LOCALAPPDATA%\NordLabAI\Setup so that the
// elevated msiexec can always read them.
//
// Switches:
//   /detect   find Archicad, write the log, do not install
//   /quiet    install for every found Archicad, no windows
//   LICENSEKEY=NLAI-XXXX-XXXX-XXXX-XXXX   team key, activated at the first Archicad start
//
// Log: %LOCALAPPDATA%\NordLabAI\Setup\setup.log (fallbacks: %TEMP%\NordLabAI,
// <exe folder>\NordLabAI-setup); NORDLAB_SETUP_LOG overrides the path.

using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Reflection;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Forms;
using Microsoft.Win32;

static class Setup
{
    private static readonly string[] LanguageCodes = { "en", "de", "es", "ru" };

    private static readonly string[] LanguageNames = { "English", "Deutsch", "Español", "Русский" };

    // Only these Archicad versions have a matching .apx in the package.
    private static readonly int[] SupportedVersions = { 27, 28, 29, 30 };

    private static string g_stateFolder;
    // Team key from the command line, passed on to the MSI (letters, digits and dashes only).
    private static string g_licenseKey = "";

    private sealed class AcInstall
    {
        public string Version;
        public string Language;
    }

    [STAThread]
    private static int Main(string[] args)
    {
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);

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
            if (arg.StartsWith("LICENSEKEY=", StringComparison.OrdinalIgnoreCase))
            {
                string key = arg.Substring("LICENSEKEY=".Length).Trim().Trim('"');
                bool clean = key.Length > 0 && key.Length <= 40;
                foreach (char c in key)
                {
                    if (!char.IsLetterOrDigit(c) && c != '-') clean = false;
                }
                if (clean) g_licenseKey = key.ToUpperInvariant();
            }
        }

        int language = 0;
        try
        {
            List<AcInstall> found = FindArchicads();
            language = ChooseLanguage(found);

            Log("start " + VersionText() + " args=[" + System.Text.RegularExpressions.Regex.Replace(string.Join(" ", args), "(?i)LICENSEKEY=\\S+", "LICENSEKEY=<set>") + "]");
            Log("detected: " + Describe(found) + "; package: " + LanguageCodes[language] + "; log: " + LogPath());

            if (detectOnly)
            {
                return 0;
            }

            string versions = "";
            if (!quiet)
            {
                using (SetupForm form = new SetupForm(found, language))
                {
                    if (form.ShowDialog() != DialogResult.OK)
                    {
                        Log("cancelled in the launcher window");
                        return 1602;
                    }
                    versions = form.SelectedVersions;
                }
            }
            Log("versions selected: [" + versions + "]");

            return Install(language, quiet, versions);
        }
        catch (Exception ex)
        {
            Log("ERROR " + ex);
            if (!quiet)
            {
                string details = LogPath();
                if (details == null) { details = StateFolderSafe(); }
                MessageBox.Show(
                    L(language,
                      "The installation could not be started.\r\n\r\nDetails: " + details,
                      "Die Installation konnte nicht gestartet werden.\r\n\r\nDetails: " + details,
                      "No se ha podido iniciar la instalación.\r\n\r\nDetalles: " + details,
                      "Не удалось запустить установку.\r\n\r\nПодробности: " + details),
                    "NordLabAI", MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
            return 1;
        }
    }

    // --- installation ---------------------------------------------------------

    private static int Install(int language, bool quiet, string versions)
    {
        string msi = ExtractPackage(LanguageCodes[language]);
        string msiLog = Path.Combine(StateFolder(), "msi-" + LanguageCodes[language] + ".log");
        string arguments = "/i \"" + msi + "\" /l*v \"" + msiLog + "\"" + (quiet ? " /qn /norestart" : "");
        if (!quiet && !string.IsNullOrEmpty(versions))
        {
            arguments += " NORDLABAI_VERSIONS=\"" + versions + "\"";
        }
        Log("msiexec " + arguments + (g_licenseKey.Length > 0 ? " LICENSEKEY=<set>" : ""));
        if (g_licenseKey.Length > 0)
        {
            arguments += " LICENSEKEY=\"" + g_licenseKey + "\"";
        }

        ProcessStartInfo info = new ProcessStartInfo("msiexec.exe", arguments);
        info.UseShellExecute = false;
        Process process = Process.Start(info);
        if (process == null)
        {
            throw new InvalidOperationException("msiexec.exe did not start");
        }
        process.WaitForExit();
        Log("msiexec exit code: " + process.ExitCode + "; log: " + msiLog);

        if (!quiet && (process.ExitCode == 0 || process.ExitCode == 3010))
        {
            RegisterForUser(versions);
        }
        if (!quiet)
        {
            ReportResult(process.ExitCode, language, msiLog);
        }
        return process.ExitCode;
    }

    private static void ReportResult(int code, int language, string msiLog)
    {
        if (code == 0)
        {
            return;
        }
        if (code == 1602)
        {
            MessageBox.Show(
                L(language,
                  "The installation was cancelled. Administrator rights are required.\r\n\r\nRun the setup again and confirm the Windows prompt (UAC).",
                  "Die Installation wurde abgebrochen. Administratorrechte sind erforderlich.\r\n\r\nStarten Sie das Setup erneut und bestätigen Sie die Windows-Abfrage (UAC).",
                  "La instalación se ha cancelado. Se necesitan permisos de administrador.\r\n\r\nVuelva a ejecutar el instalador y confirme el aviso de Windows (UAC).",
                  "Установка отменена. Для установки нужны права администратора.\r\n\r\nЗапустите установщик ещё раз и подтвердите запрос Windows (UAC)."),
                "NordLabAI", MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return;
        }
        if (code == 3010)
        {
            MessageBox.Show(
                L(language,
                  "NordLabAI is installed. Windows needs a restart to finish.",
                  "NordLabAI ist installiert. Windows muss neu gestartet werden.",
                  "NordLabAI se ha instalado. Windows necesita reiniciarse.",
                  "NordLabAI установлен. Для завершения нужна перезагрузка Windows."),
                "NordLabAI", MessageBoxButtons.OK, MessageBoxIcon.Information);
            return;
        }

        string reason;
        if (code == 1925)
        {
            reason = L(language,
                       "Administrator rights are required.",
                       "Administratorrechte sind erforderlich.",
                       "Se necesitan permisos de administrador.",
                       "Нужны права администратора.");
        }
        else if (code == 1619 || code == 1603)
        {
            reason = L(language,
                       "Windows Installer could not open or complete the package.",
                       "Windows Installer konnte das Paket nicht öffnen oder abschließen.",
                       "Windows Installer no ha podido abrir o completar el paquete.",
                       "Windows Installer не смог открыть или завершить пакет.");
        }
        else
        {
            reason = L(language,
                       "Windows Installer returned error " + code + ".",
                       "Windows Installer meldet Fehler " + code + ".",
                       "Windows Installer ha devuelto el error " + code + ".",
                       "Windows Installer вернул ошибку " + code + ".");
        }

        MessageBox.Show(
            reason + "\r\n\r\n" + L(language, "Log: ", "Protokoll: ", "Registro: ", "Журнал: ") + msiLog,
            "NordLabAI", MessageBoxButtons.OK, MessageBoxIcon.Error);
    }

    // The MSI custom action runs in the elevated install context; when UAC used another
    // administrator account that is a different HKCU. The launcher itself still runs as
    // the person who started it, so it registers the add-on for the right user here.
    private static void RegisterForUser(string versions)
    {
        try
        {
            string root = InstalledRoot();
            string script = Path.Combine(root, "scripts", "Register-AddOn.ps1");
            if (!File.Exists(script))
            {
                Log("post-install registration skipped: " + script + " not found");
                return;
            }
            string arguments = "-NoProfile -ExecutionPolicy Bypass -File \"" + script + "\" -Mode install";
            if (!string.IsNullOrEmpty(versions))
            {
                arguments += " -Versions \"" + versions + "\"";
            }
            Log("post-install registration: " + arguments);

            ProcessStartInfo info = new ProcessStartInfo("powershell.exe", arguments);
            info.UseShellExecute = false;
            info.CreateNoWindow = true;
            Process process = Process.Start(info);
            if (process != null)
            {
                process.WaitForExit();
                Log("post-install registration exit: " + process.ExitCode);
            }
        }
        catch (Exception ex)
        {
            Log("post-install registration ERROR " + ex);
        }
    }

    private static string InstalledRoot()
    {
        try
        {
            using (RegistryKey key = Registry.LocalMachine.OpenSubKey(@"Software\NordLab\NordLabAI"))
            {
                if (key != null)
                {
                    string dir = key.GetValue("InstallDir") as string;
                    if (!string.IsNullOrEmpty(dir))
                    {
                        return dir.TrimEnd('\\');
                    }
                }
            }
        }
        catch
        {
        }
        return @"C:\Program Files\NordLabAI";
    }

    // --- detection ------------------------------------------------------------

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
                    string version = match.Groups[1].Value;
                    // An uninstalled Archicad often leaves its HKCU key behind. Only a key
                    // whose executable still exists counts as an installation.
                    using (RegistryKey sub = baseKey.OpenSubKey(name))
                    {
                        string exe = sub == null ? null : sub.GetValue(null) as string;
                        if (string.IsNullOrEmpty(exe))
                        {
                            exe = DefaultExecutable(version);
                        }
                        if (!File.Exists(exe))
                        {
                            continue;
                        }
                    }

                    AcInstall install = new AcInstall();
                    install.Version = version;
                    install.Language = match.Groups[4].Value.ToUpperInvariant();
                    result.Add(install);
                }
            }
        }
        AddNeverStartedArchicads(result);
        result.Sort(delegate(AcInstall a, AcInstall b) { return Number(b.Version) - Number(a.Version); });
        return result;
    }

    // Archicad creates its HKCU key on the first start, so an Archicad that was installed
    // but never started is only in the uninstall list ("Archicad 28 R1 INT"). Offer it
    // too; Register-AddOn.ps1 creates the key with the same name Archicad would use.
    private static void AddNeverStartedArchicads(List<AcInstall> result)
    {
        try
        {
            using (RegistryKey machine = RegistryKey.OpenBaseKey(RegistryHive.LocalMachine, RegistryView.Registry64))
            using (RegistryKey uninstall = machine.OpenSubKey(@"SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall"))
            {
                if (uninstall == null)
                {
                    return;
                }
                foreach (string name in uninstall.GetSubKeyNames())
                {
                    using (RegistryKey entry = uninstall.OpenSubKey(name))
                    {
                        string display = entry == null ? null : entry.GetValue("DisplayName") as string;
                        if (string.IsNullOrEmpty(display))
                        {
                            continue;
                        }
                        Match match = Regex.Match(display, @"^Archicad\s+(\d+)\b.*\b([A-Za-z]{3})\s*$");
                        if (!match.Success)
                        {
                            continue;
                        }
                        string version = match.Groups[1].Value;
                        bool known = false;
                        foreach (AcInstall install in result)
                        {
                            if (install.Version == version) { known = true; break; }
                        }
                        if (known)
                        {
                            continue;
                        }
                        string location = entry.GetValue("InstallLocation") as string;
                        string exe = string.IsNullOrEmpty(location) ? DefaultExecutable(version) : Path.Combine(location, "Archicad.exe");
                        if (!File.Exists(exe))
                        {
                            continue;
                        }
                        AcInstall found = new AcInstall();
                        found.Version = version;
                        found.Language = match.Groups[2].Value.ToUpperInvariant();
                        result.Add(found);
                    }
                }
            }
        }
        catch (Exception ex)
        {
            Log("uninstall-list detection skipped: " + ex.Message);
        }
    }

    private static int Number(string version)
    {
        int value;
        return int.TryParse(version, out value) ? value : 0;
    }

    private static string DefaultExecutable(string version)
    {
        string programFiles = Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles);
        return Path.Combine(programFiles, "Graphisoft", "Archicad " + version, "Archicad.exe");
    }

    // Versions 27-30 that are present, ascending, with the languages seen for each.
    private static List<int> SupportedFound(List<AcInstall> found)
    {
        List<int> versions = new List<int>();
        foreach (int supported in SupportedVersions)
        {
            foreach (AcInstall install in found)
            {
                if (Number(install.Version) == supported)
                {
                    versions.Add(supported);
                    break;
                }
            }
        }
        return versions;
    }

    private static string LanguagesOf(List<AcInstall> found, int version)
    {
        List<string> codes = new List<string>();
        foreach (AcInstall install in found)
        {
            if (Number(install.Version) == version && !codes.Contains(install.Language))
            {
                codes.Add(install.Language);
            }
        }
        return string.Join(", ", codes.ToArray());
    }

    // Newest installed Archicad decides: RUS -> ru, DEU/GER -> de, ESN/ESP/SPA -> es,
    // INT/ENU/ENG -> en. Anything else (or no Archicad) falls back to English.
    private static int ChooseLanguage(List<AcInstall> found)
    {
        foreach (AcInstall install in found)
        {
            string code = install.Language;
            if (code == "RUS" || code == "RU")
            {
                return 3;
            }
            if (code == "DEU" || code == "GER")
            {
                return 1;
            }
            if (code == "ESN" || code == "ESP" || code == "SPA")
            {
                return 2;
            }
            if (code == "INT" || code == "ENU" || code == "ENG")
            {
                return 0;
            }
        }
        return 0;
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

    // --- files and logging ----------------------------------------------------

    private static string VersionText()
    {
        Version version = Assembly.GetExecutingAssembly().GetName().Version;
        return version == null ? "1.0.0" : version.ToString(3);
    }

    private static string ExtractPackage(string code)
    {
        string resource = "NordLabAI-" + code + ".msi";
        string path = Path.Combine(StateFolder(), resource);
        using (Stream stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(resource))
        {
            if (stream == null)
            {
                throw new InvalidOperationException("Resource not found: " + resource);
            }
            using (FileStream file = File.Create(path))
            {
                stream.CopyTo(file);
            }
        }
        return path;
    }

    private static string StateFolder()
    {
        if (g_stateFolder != null)
        {
            return g_stateFolder;
        }
        string[] candidates = new string[]
        {
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "NordLabAI", "Setup"),
            Path.Combine(Path.GetTempPath(), "NordLabAI"),
            Path.Combine(Path.GetDirectoryName(Application.ExecutablePath), "NordLabAI-setup")
        };
        foreach (string candidate in candidates)
        {
            try
            {
                Directory.CreateDirectory(candidate);
                string probe = Path.Combine(candidate, "write-test.tmp");
                File.WriteAllText(probe, "ok");
                File.Delete(probe);
                g_stateFolder = candidate;
                return candidate;
            }
            catch
            {
            }
        }
        throw new IOException("no writable folder for the setup files");
    }

    private static string StateFolderSafe()
    {
        try
        {
            return StateFolder();
        }
        catch
        {
            return "(no writable folder)";
        }
    }

    private static string LogPath()
    {
        string overridden = Environment.GetEnvironmentVariable("NORDLAB_SETUP_LOG");
        if (!string.IsNullOrEmpty(overridden))
        {
            return overridden;
        }
        try
        {
            return Path.Combine(StateFolder(), "setup.log");
        }
        catch
        {
            return null;
        }
    }

    private static void Log(string message)
    {
        try
        {
            string path = LogPath();
            if (string.IsNullOrEmpty(path))
            {
                return;
            }
            File.AppendAllText(path,
                DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss") + "  " + message + Environment.NewLine,
                Encoding.UTF8);
        }
        catch
        {
        }
    }

    // --- localization ---------------------------------------------------------

    // Order: English, German, Spanish, Russian.
    private static string L(int language, string en, string de, string es, string ru)
    {
        switch (language)
        {
            case 1: return de;
            case 2: return es;
            case 3: return ru;
            default: return en;
        }
    }

    // --- launcher window ------------------------------------------------------

    private sealed class SetupForm : Form
    {
        private readonly List<CheckBox> boxes = new List<CheckBox>();
        private readonly List<int> versions;
        private readonly Button installButton;

        public SetupForm(List<AcInstall> found, int language)
        {
            versions = SupportedFound(found);

            SuspendLayout();
            Text = L(language, "NordLabAI Setup", "NordLabAI – Installation", "Instalación de NordLabAI", "NordLabAI — установка");
            ClientSize = new Size(540, 430);
            StartPosition = FormStartPosition.CenterScreen;
            FormBorderStyle = FormBorderStyle.FixedDialog;
            MaximizeBox = false;
            MinimizeBox = false;
            ShowIcon = true;
            BackColor = Color.White;
            Font = new Font("Segoe UI", 9F);
            try { Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); }
            catch { }

            Label heading = new Label();
            heading.Text = "NordLabAI";
            heading.Font = new Font("Segoe UI Semibold", 20F, FontStyle.Bold);
            heading.ForeColor = Color.FromArgb(47, 47, 47);
            heading.AutoSize = true;
            heading.Location = new Point(28, 18);

            Label versionLabel = new Label();
            versionLabel.Text = "Archicad 27–30  ·  " + VersionText();
            versionLabel.ForeColor = Color.FromArgb(138, 134, 128);
            versionLabel.AutoSize = true;
            versionLabel.Location = new Point(31, 60);

            Panel rule = new Panel();
            rule.BackColor = Color.FromArgb(0, 160, 209);
            rule.Location = new Point(28, 90);
            rule.Size = new Size(484, 2);

            Label choose = new Label();
            choose.AutoSize = true;
            choose.Location = new Point(28, 104);
            choose.Text = L(language,
                "Install the add-on for:",
                "Add-in installieren für:",
                "Instalar el complemento para:",
                "Установить плагин для:");

            int y = 132;
            if (versions.Count == 0)
            {
                Label none = new Label();
                none.AutoSize = false;
                none.Location = new Point(28, 132);
                none.Size = new Size(484, 40);
                none.Text = L(language,
                    "Archicad 27-30 was not found on this computer. The files will be installed, but the add-on will not be registered anywhere.",
                    "Archicad 27-30 wurde auf diesem Computer nicht gefunden. Die Dateien werden installiert, das Add-in aber nirgends registriert.",
                    "No se ha encontrado Archicad 27-30 en este equipo. Los archivos se instalarán, pero el complemento no se registrará.",
                    "Archicad 27–30 на этом компьютере не найден. Файлы установятся, но плагин нигде не зарегистрируется.");
                Controls.Add(none);
                y = 176;
            }

            // Every supported version is listed, but only the installed ones can be
            // selected; a stale HKCU key must not offer an Archicad that is gone.
            foreach (int version in SupportedVersions)
            {
                bool installed = versions.Contains(version);
                CheckBox box = new CheckBox();
                box.AutoSize = true;
                box.Location = new Point(31, y);
                box.Enabled = installed;
                box.Checked = installed;
                box.Text = "Archicad " + version + "  (" +
                    (installed ? LanguagesOf(found, version) : L(language, "not installed", "nicht installiert", "no instalado", "не установлен")) +
                    ")";
                box.CheckedChanged += delegate { UpdateInstallState(); };
                boxes.Add(box);
                Controls.Add(box);
                y += 28;
            }

            Label languageLabel = new Label();
            languageLabel.AutoSize = false;
            languageLabel.Location = new Point(28, y + 12);
            languageLabel.Size = new Size(484, 20);
            languageLabel.Text = L(language, "Installation language: ", "Installationssprache: ", "Idioma de instalación: ", "Язык установки: ")
                + LanguageNames[language];

            Label admin = new Label();
            admin.AutoSize = false;
            admin.Location = new Point(28, y + 36);
            admin.Size = new Size(484, 20);
            admin.ForeColor = Color.FromArgb(119, 119, 119);
            admin.Text = L(language,
                "Administrator rights are required.",
                "Administratorrechte sind erforderlich.",
                "Se necesitan permisos de administrador.",
                "Понадобятся права администратора.");

            installButton = new Button();
            installButton.Text = L(language, "Install", "Installieren", "Instalar", "Установить");
            installButton.DialogResult = DialogResult.OK;
            installButton.Size = new Size(130, 32);
            installButton.Location = new Point(382, 384);

            Button cancel = new Button();
            cancel.Text = L(language, "Cancel", "Abbrechen", "Cancelar", "Отмена");
            cancel.DialogResult = DialogResult.Cancel;
            cancel.Size = new Size(130, 32);
            cancel.Location = new Point(242, 384);

            AcceptButton = installButton;
            CancelButton = cancel;

            Controls.Add(heading);
            Controls.Add(versionLabel);
            Controls.Add(rule);
            Controls.Add(choose);
            Controls.Add(languageLabel);
            Controls.Add(admin);
            Controls.Add(installButton);
            Controls.Add(cancel);
            UpdateInstallState();
            ResumeLayout(false);
        }

        public string SelectedVersions
        {
            get
            {
                List<string> selected = new List<string>();
                foreach (CheckBox box in boxes)
                {
                    if (box.Checked)
                    {
                        selected.Add(NumberText(box.Text));
                    }
                }
                return string.Join(",", selected.ToArray());
            }
        }

        private static string NumberText(string text)
        {
            Match match = Regex.Match(text, @"Archicad\s+(\d+)");
            return match.Success ? match.Groups[1].Value : "";
        }

        private void UpdateInstallState()
        {
            // With no installed Archicad there is nothing to tick, but the files can
            // still be installed for later (the registration step simply skips).
            bool any = versions.Count == 0;
            foreach (CheckBox box in boxes)
            {
                if (box.Checked) { any = true; }
            }
            installButton.Enabled = any;
        }
    }
}
