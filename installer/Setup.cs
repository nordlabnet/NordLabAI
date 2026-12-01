// NordLabAI setup launcher.
//
// The plugin ships as four MSI packages (Russian, English, German, Spanish). This
// launcher reads the Archicad installations of the current user
// (HKCU\Software\Graphisoft\Archicad), shows which versions and languages it found,
// picks the package for the newest supported language and runs msiexec with it.
// No recognised language - English, as agreed.
//
// Built by tools\build-installer.ps1 with csc; the packages are embedded as resources
// (NordLabAI-<lang>.msi) and unpacked to %LOCALAPPDATA%\NordLabAI\Setup so that the
// elevated msiexec can always read them.
//
// Switches:
//   /detect   find Archicad, write the log, do not install
//   /quiet    run msiexec with /qn, no windows
//
// Log: %LOCALAPPDATA%\NordLabAI\Setup\setup.log (fallback: %TEMP%\NordLabAI\setup.log);
// NORDLAB_SETUP_LOG overrides the path.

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

    private static string g_stateFolder;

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
        }

        int language = 0;
        try
        {
            List<AcInstall> found = FindArchicads();
            language = ChooseLanguage(found);

            Log("start " + VersionText() + " args=[" + string.Join(" ", args) + "]");
            Log("detected: " + Describe(found) + "; package: " + LanguageCodes[language] + "; log: " + LogPath());

            if (detectOnly)
            {
                return 0;
            }

            if (!quiet)
            {
                using (SetupForm form = new SetupForm(found, language))
                {
                    if (form.ShowDialog() != DialogResult.OK)
                    {
                        Log("cancelled in the launcher window");
                        return 1602;
                    }
                }
            }

            return Install(language, quiet);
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

    private static int Install(int language, bool quiet)
    {
        string msi = ExtractPackage(LanguageCodes[language]);
        string msiLog = Path.Combine(StateFolder(), "msi-" + LanguageCodes[language] + ".log");
        string arguments = "/i \"" + msi + "\" /l*v \"" + msiLog + "\"" + (quiet ? " /qn /norestart" : "");
        Log("msiexec " + arguments);

        ProcessStartInfo info = new ProcessStartInfo("msiexec.exe", arguments);
        info.UseShellExecute = false;
        Process process = Process.Start(info);
        if (process == null)
        {
            throw new InvalidOperationException("msiexec.exe did not start");
        }
        process.WaitForExit();
        Log("msiexec exit code: " + process.ExitCode + "; log: " + msiLog);

        if (!quiet)
        {
            ReportResult(process.ExitCode, language, msiLog);
        }
        return process.ExitCode;
    }

    private static void ReportResult(int code, int language, string msiLog)
    {
        if (code == 0 || code == 1602)
        {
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
                    AcInstall install = new AcInstall();
                    install.Version = match.Groups[1].Value;
                    install.Language = match.Groups[4].Value.ToUpperInvariant();
                    result.Add(install);
                }
            }
        }
        result.Sort(delegate(AcInstall a, AcInstall b) { return Number(b.Version) - Number(a.Version); });
        return result;
    }

    private static int Number(string version)
    {
        int value;
        return int.TryParse(version, out value) ? value : 0;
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

    private static string DetectionText(List<AcInstall> found, int language)
    {
        if (found.Count == 0)
        {
            return L(language,
                "Archicad was not found on this computer. The files will still be installed.",
                "Archicad wurde auf diesem Computer nicht gefunden. Die Dateien werden trotzdem installiert.",
                "No se ha encontrado Archicad en este equipo. Los archivos se instalarán igualmente.",
                "Archicad на этом компьютере не найден. Файлы всё равно будут установлены.");
        }
        StringBuilder text = new StringBuilder(L(language,
            "Found: ", "Gefunden: ", "Encontrado: ", "Найдены: "));
        for (int i = 0; i < found.Count; i++)
        {
            if (i > 0)
            {
                text.Append(", ");
            }
            text.Append("Archicad ").Append(found[i].Version).Append(" (").Append(found[i].Language).Append(")");
        }
        return text.ToString();
    }

    // --- launcher window ------------------------------------------------------

    private sealed class SetupForm : Form
    {
        public SetupForm(List<AcInstall> found, int language)
        {
            SuspendLayout();
            Text = L(language, "NordLabAI Setup", "NordLabAI – Installation", "Instalación de NordLabAI", "NordLabAI — установка");
            ClientSize = new Size(540, 340);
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
            heading.Location = new Point(28, 20);

            Label versionLabel = new Label();
            versionLabel.Text = "Archicad 27–30  ·  " + VersionText();
            versionLabel.ForeColor = Color.FromArgb(138, 134, 128);
            versionLabel.AutoSize = true;
            versionLabel.Location = new Point(31, 62);

            Panel rule = new Panel();
            rule.BackColor = Color.FromArgb(0, 160, 209);
            rule.Location = new Point(28, 92);
            rule.Size = new Size(484, 2);

            Label detected = new Label();
            detected.AutoSize = false;
            detected.TextAlign = ContentAlignment.TopLeft;
            detected.Location = new Point(28, 108);
            detected.Size = new Size(484, 92);
            detected.Text = DetectionText(found, language);

            Label languageLabel = new Label();
            languageLabel.AutoSize = false;
            languageLabel.Location = new Point(28, 210);
            languageLabel.Size = new Size(484, 20);
            languageLabel.Text = L(language, "Installation language: ", "Installationssprache: ", "Idioma de instalación: ", "Язык установки: ")
                + LanguageNames[language];

            Label admin = new Label();
            admin.AutoSize = false;
            admin.Location = new Point(28, 234);
            admin.Size = new Size(484, 20);
            admin.ForeColor = Color.FromArgb(119, 119, 119);
            admin.Text = L(language,
                "Administrator rights are required.",
                "Administratorrechte sind erforderlich.",
                "Se necesitan permisos de administrador.",
                "Понадобятся права администратора.");

            Button install = new Button();
            install.Text = L(language, "Install", "Installieren", "Instalar", "Установить");
            install.DialogResult = DialogResult.OK;
            install.Size = new Size(130, 32);
            install.Location = new Point(382, 290);

            Button cancel = new Button();
            cancel.Text = L(language, "Cancel", "Abbrechen", "Cancelar", "Отмена");
            cancel.DialogResult = DialogResult.Cancel;
            cancel.Size = new Size(130, 32);
            cancel.Location = new Point(242, 290);

            AcceptButton = install;
            CancelButton = cancel;

            Controls.Add(heading);
            Controls.Add(versionLabel);
            Controls.Add(rule);
            Controls.Add(detected);
            Controls.Add(languageLabel);
            Controls.Add(admin);
            Controls.Add(install);
            Controls.Add(cancel);
            ResumeLayout(false);
        }
    }
}
