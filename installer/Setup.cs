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

            string versions = "";
            string aiMode = "";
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
                    aiMode = form.SelectedAiMode;
                }
            }
            Log("versions selected: [" + versions + "]; ai: " + aiMode);

            int code = Install(language, quiet, versions);
            if (!quiet && (code == 0 || code == 3010))
            {
                AfterInstall(language, aiMode);
            }
            return code;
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
    // the person who started it, so it registers the add-in for the right user here.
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
        result.Sort(delegate(AcInstall a, AcInstall b) { return Number(b.Version) - Number(a.Version); });
        return result;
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

    // --- where the AI works -----------------------------------------------------

    // The same choice as Settings -> "Where the AI works" (settings.aiMode), so the
    // palette opens with it already made. Only the aiMode key is touched.
    private static void SaveAiMode(string mode)
    {
        try
        {
            string dir = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "NordLabAI");
            Directory.CreateDirectory(dir);
            string file = Path.Combine(dir, "settings.json");
            string json = File.Exists(file) ? File.ReadAllText(file, Encoding.UTF8).Trim() : "";
            string pair = "\"aiMode\":\"" + mode + "\"";
            Regex existing = new Regex("\"aiMode\"\\s*:\\s*\"[^\"]*\"");
            if (existing.IsMatch(json))
            {
                json = existing.Replace(json, pair, 1);
            }
            else if (json.StartsWith("{") && json.Length > 2 && json.TrimEnd().EndsWith("}") && json.Substring(1).Trim() != "}")
            {
                json = "{" + pair + "," + json.Substring(1);
            }
            else
            {
                json = "{" + pair + "}";
            }
            File.WriteAllText(file, json, new UTF8Encoding(false));
            Log("settings: aiMode=" + mode);
        }
        catch (Exception ex)
        {
            Log("settings: aiMode not saved: " + ex.Message);
        }
    }

    private static void AfterInstall(int language, string aiMode)
    {
        if (string.IsNullOrEmpty(aiMode))
        {
            return;
        }
        SaveAiMode(aiMode);
        string root = InstalledRoot();
        if (aiMode == "claude")
        {
            OpenClaudeExtension(language, root);
        }
        else if (aiMode == "other")
        {
            using (OtherAppsForm form = new OtherAppsForm(language, root))
            {
                form.ShowDialog();
            }
        }
        else
        {
            MessageBox.Show(
                L(language,
                  "NordLabAI is installed. Start Archicad and open NordLab → NordLabAI. The API key is entered in NordLab → Settings.",
                  "NordLabAI ist installiert. Starten Sie Archicad und öffnen Sie NordLab → NordLabAI. Den API-Schlüssel tragen Sie unter NordLab → Settings ein.",
                  "NordLabAI se ha instalado. Inicie Archicad y abra NordLab → NordLabAI. La clave API se introduce en NordLab → Settings.",
                  "NordLabAI установлен. Запустите Archicad и откройте NordLab → NordLabAI. Ключ API вводится в NordLab → Settings."),
                "NordLabAI", MessageBoxButtons.OK, MessageBoxIcon.Information);
        }
    }

    // Opening the .mcpb hands it to Claude Desktop, which asks to install the extension.
    private static void OpenClaudeExtension(int language, string root)
    {
        string bundle = Path.Combine(Path.Combine(root, "apx"), "NordLabAI.mcpb");
        if (!File.Exists(bundle))
        {
            Log("claude: " + bundle + " not found");
            return;
        }
        bool opened = false;
        try
        {
            ProcessStartInfo info = new ProcessStartInfo(bundle);
            info.UseShellExecute = true;
            Process.Start(info);
            opened = true;
        }
        catch (Exception ex)
        {
            Log("claude: open failed: " + ex.Message);
        }
        Log("claude: opened=" + opened);

        if (opened)
        {
            MessageBox.Show(
                L(language,
                  "NordLabAI is installed.\r\n\r\nClaude Desktop now offers to install the NordLab extension: press Install there.\r\nThen start Archicad with a project and, in Claude Desktop, open a NEW chat and write: “Check the Archicad status via NordLab”.",
                  "NordLabAI ist installiert.\r\n\r\nClaude Desktop bietet jetzt an, die Erweiterung NordLab zu installieren: dort auf Installieren klicken.\r\nDann Archicad mit einem Projekt starten und in Claude Desktop einen NEUEN Chat öffnen: „Prüfe den Archicad-Status über NordLab“.",
                  "NordLabAI se ha instalado.\r\n\r\nClaude Desktop ofrece ahora instalar la extensión NordLab: pulse Instalar allí.\r\nLuego inicie Archicad con un proyecto y, en Claude Desktop, abra un chat NUEVO: «Comprueba el estado de Archicad con NordLab».",
                  "NordLabAI установлен.\r\n\r\nClaude Desktop сейчас предложит установить расширение NordLab — нажмите там «Установить».\r\nЗатем запустите Archicad с проектом и в Claude Desktop откройте НОВЫЙ чат: «Проверь статус Archicad через NordLab»."),
                "NordLabAI", MessageBoxButtons.OK, MessageBoxIcon.Information);
            return;
        }

        DialogResult answer = MessageBox.Show(
            L(language,
              "NordLabAI is installed, but Claude Desktop was not found.\r\n\r\nOpen the download page now? After installing Claude Desktop, open NordLab → Settings in Archicad and press “Connect to Claude”.",
              "NordLabAI ist installiert, aber Claude Desktop wurde nicht gefunden.\r\n\r\nDownload-Seite jetzt öffnen? Nach der Installation in Archicad NordLab → Settings öffnen und „Mit Claude verbinden“ drücken.",
              "NordLabAI se ha instalado, pero no se ha encontrado Claude Desktop.\r\n\r\n¿Abrir ahora la página de descarga? Después, en Archicad abra NordLab → Settings y pulse «Conectar con Claude».",
              "NordLabAI установлен, но Claude Desktop не найден.\r\n\r\nОткрыть страницу загрузки? После установки Claude Desktop откройте в Archicad NordLab → Settings и нажмите «Подключить к Claude»."),
            "NordLabAI", MessageBoxButtons.YesNo, MessageBoxIcon.Information);
        if (answer == DialogResult.Yes)
        {
            try { Process.Start(new ProcessStartInfo("https://claude.ai/download") { UseShellExecute = true }); }
            catch (Exception ex) { Log("claude: download page: " + ex.Message); }
        }
    }

    // Ready MCP settings for programs other than Claude Desktop (same texts as
    // RFIX/settings.html, "other programs").
    private sealed class OtherAppsForm : Form
    {
        private readonly ComboBox apps = new ComboBox();
        private readonly Label where = new Label();
        private readonly TextBox text = new TextBox();
        private readonly Label status = new Label();
        private readonly int language;
        private readonly string node;
        private readonly string server;

        private static readonly string[] Keys = { "claudecode", "cursor", "vscode", "windsurf", "lmstudio", "generic" };

        public OtherAppsForm(int language, string root)
        {
            this.language = language;
            string mcp = Path.Combine(root, "mcp");
            server = Path.Combine(Path.Combine(mcp, "server"), "index.js");
            string bundled = Path.Combine(mcp, "node.exe");
            node = File.Exists(bundled) ? bundled : "node";

            Text = L(language, "NordLabAI – connect an AI program", "NordLabAI – KI-Programm verbinden", "NordLabAI – conectar un programa de IA", "NordLabAI — подключить программу с ИИ");
            ClientSize = new Size(560, 470);
            StartPosition = FormStartPosition.CenterScreen;
            FormBorderStyle = FormBorderStyle.FixedDialog;
            MaximizeBox = false;
            MinimizeBox = false;
            BackColor = Color.White;
            Font = new Font("Segoe UI", 9F);

            Label pick = new Label();
            pick.AutoSize = true;
            pick.Location = new Point(20, 18);
            pick.Text = L(language, "Your program:", "Ihr Programm:", "Su programa:", "Ваша программа:");

            apps.DropDownStyle = ComboBoxStyle.DropDownList;
            apps.Location = new Point(20, 40);
            apps.Size = new Size(520, 24);
            apps.Items.AddRange(new object[] {
                "Claude Code", "Cursor", "VS Code (Copilot)", "Windsurf",
                L(language, "LM Studio (local models)", "LM Studio (lokale Modelle)", "LM Studio (modelos locales)", "LM Studio (локальные модели)"),
                L(language, "Other (mcpServers format)", "Andere (Format mcpServers)", "Otro (formato mcpServers)", "Другая (формат mcpServers)") });
            apps.SelectedIndexChanged += delegate { Refresh2(); };

            where.Location = new Point(20, 74);
            where.Size = new Size(520, 64);

            text.Multiline = true;
            text.ReadOnly = true;
            text.ScrollBars = ScrollBars.Vertical;
            text.Font = new Font("Consolas", 9F);
            text.Location = new Point(20, 142);
            text.Size = new Size(520, 190);

            Button copy = new Button();
            copy.Text = L(language, "Copy", "Kopieren", "Copiar", "Скопировать");
            copy.Size = new Size(130, 30);
            copy.Location = new Point(20, 340);
            copy.Click += delegate {
                try { Clipboard.SetText(text.Text); status.Text = L(language, "Copied. Paste it (Ctrl+V) where described above.", "Kopiert. Mit Strg+V dort einfügen, wo oben beschrieben.", "Copiado. Péguelo (Ctrl+V) donde se indica arriba.", "Скопировано. Вставьте (Ctrl+V) туда, куда сказано выше."); }
                catch (Exception ex) { status.Text = ex.Message; }
            };

            status.Location = new Point(160, 346);
            status.Size = new Size(380, 20);
            status.ForeColor = Color.FromArgb(46, 158, 91);

            Label after = new Label();
            after.Location = new Point(20, 378);
            after.Size = new Size(520, 44);
            after.ForeColor = Color.FromArgb(119, 119, 119);
            after.Text = L(language,
                "Start Archicad with a project, open a NEW chat in the program and write: “Check the Archicad status via NordLab”. This window can be opened again in NordLab → Settings.",
                "Archicad mit Projekt starten, im Programm einen NEUEN Chat öffnen: „Prüfe den Archicad-Status über NordLab“. Dieses Fenster gibt es auch unter NordLab → Settings.",
                "Inicie Archicad con un proyecto, abra un chat NUEVO en el programa: «Comprueba el estado de Archicad con NordLab». Lo mismo está en NordLab → Settings.",
                "Запустите Archicad с проектом, в программе откройте НОВЫЙ чат и напишите: «Проверь статус Archicad через NordLab». То же самое есть в NordLab → Settings.");

            Button close = new Button();
            close.Text = L(language, "Done", "Fertig", "Listo", "Готово");
            close.DialogResult = DialogResult.OK;
            close.Size = new Size(130, 30);
            close.Location = new Point(410, 428);
            AcceptButton = close;
            CancelButton = close;

            Controls.Add(pick);
            Controls.Add(apps);
            Controls.Add(where);
            Controls.Add(text);
            Controls.Add(copy);
            Controls.Add(status);
            Controls.Add(after);
            Controls.Add(close);
            apps.SelectedIndex = 0;
        }

        private static string J(string value)
        {
            return "\"" + value.Replace("\\", "\\\\").Replace("\"", "\\\"") + "\"";
        }

        private void Refresh2()
        {
            string key = Keys[Math.Max(0, apps.SelectedIndex)];
            string servers = "{\r\n  \"mcpServers\": {\r\n    \"nordlab\": {\r\n      \"command\": " + J(node) +
                ",\r\n      \"args\": [" + J(server) + "]\r\n    }\r\n  }\r\n}";
            string howTo;
            string snippet = servers;
            if (key == "claudecode")
            {
                snippet = "claude mcp add --scope user nordlab -- \"" + node + "\" \"" + server + "\"";
                howTo = L(language, "Open the command prompt (Win+R → cmd), paste this command and press Enter. Then start a new Claude Code session.",
                    "Eingabeaufforderung öffnen (Win+R → cmd), diesen Befehl einfügen, Enter. Dann eine neue Claude-Code-Sitzung starten.",
                    "Abra la línea de comandos (Win+R → cmd), pegue este comando y pulse Intro. Luego inicie una sesión nueva de Claude Code.",
                    "Откройте командную строку (Win+R → cmd), вставьте команду и нажмите Enter. Потом начните новую сессию Claude Code.");
            }
            else if (key == "cursor")
            {
                howTo = L(language, "Cursor: Settings → MCP → Add new global MCP server. Replace the contents of mcp.json with this text (or add the nordlab block to mcpServers) and save.",
                    "Cursor: Settings → MCP → Add new global MCP server. Inhalt von mcp.json durch diesen Text ersetzen (oder den Block nordlab in mcpServers einfügen) und speichern.",
                    "Cursor: Settings → MCP → Add new global MCP server. Sustituya el contenido de mcp.json por este texto (o añada el bloque nordlab a mcpServers) y guarde.",
                    "Cursor: Settings → MCP → Add new global MCP server. Замените содержимое mcp.json этим текстом (или добавьте блок nordlab в mcpServers) и сохраните.");
            }
            else if (key == "vscode")
            {
                snippet = "{\r\n  \"servers\": {\r\n    \"nordlab\": {\r\n      \"type\": \"stdio\",\r\n      \"command\": " + J(node) +
                    ",\r\n      \"args\": [" + J(server) + "]\r\n    }\r\n  }\r\n}";
                howTo = L(language, "VS Code: Ctrl+Shift+P → “MCP: Open User Configuration”. Paste the text (or the nordlab block into servers), save, then use Agent mode in Copilot chat.",
                    "VS Code: Strg+Umschalt+P → „MCP: Open User Configuration“. Text einfügen (oder Block nordlab in servers), speichern, im Copilot-Chat den Agent-Modus wählen.",
                    "VS Code: Ctrl+Mayús+P → «MCP: Open User Configuration». Pegue el texto (o el bloque nordlab en servers), guarde y use el modo Agent en el chat de Copilot.",
                    "VS Code: Ctrl+Shift+P → «MCP: Open User Configuration». Вставьте текст (или блок nordlab в servers), сохраните, в чате Copilot выберите режим Agent.");
            }
            else if (key == "windsurf")
            {
                howTo = L(language, "Windsurf: Settings → Cascade → MCP Servers → View raw config. Paste the text (or the nordlab block into mcpServers), save and press Refresh.",
                    "Windsurf: Settings → Cascade → MCP Servers → View raw config. Text einfügen (oder Block nordlab in mcpServers), speichern, Refresh.",
                    "Windsurf: Settings → Cascade → MCP Servers → View raw config. Pegue el texto (o el bloque nordlab en mcpServers), guarde y pulse Refresh.",
                    "Windsurf: Settings → Cascade → MCP Servers → View raw config. Вставьте текст (или блок nordlab в mcpServers), сохраните и нажмите Refresh.");
            }
            else if (key == "lmstudio")
            {
                howTo = L(language, "LM Studio: Program tab on the right → Install → Edit mcp.json. Paste the text (or the nordlab block into mcpServers) and save. Pick a model with tool use.",
                    "LM Studio: rechts Tab Program → Install → Edit mcp.json. Text einfügen (oder Block nordlab in mcpServers) und speichern. Ein Modell mit Tool-Use wählen.",
                    "LM Studio: pestaña Program a la derecha → Install → Edit mcp.json. Pegue el texto (o el bloque nordlab en mcpServers) y guarde. Elija un modelo con tool use.",
                    "LM Studio: справа вкладка Program → Install → Edit mcp.json. Вставьте текст (или блок nordlab в mcpServers) и сохраните. Модель — с поддержкой инструментов.");
            }
            else
            {
                howTo = L(language, "Most programs understand this format: paste it into their MCP settings file.",
                    "Die meisten Programme verstehen dieses Format: in ihre MCP-Einstellungsdatei einfügen.",
                    "La mayoría de programas entienden este formato: péguelo en su archivo de ajustes MCP.",
                    "Большинство программ понимают этот формат: вставьте его в их файл настроек MCP.");
            }
            if (node == "node")
            {
                howTo += L(language, " Node.js is needed (nodejs.org).", " Node.js wird benötigt (nodejs.org).", " Se necesita Node.js (nodejs.org).", " Нужен Node.js (nodejs.org).");
            }
            where.Text = howTo;
            text.Text = snippet;
            status.Text = "";
        }
    }

    // --- launcher window ------------------------------------------------------

    private sealed class SetupForm : Form
    {
        private readonly List<CheckBox> boxes = new List<CheckBox>();
        private readonly List<int> versions;
        private readonly Button installButton;
        private readonly List<RadioButton> aiButtons = new List<RadioButton>();
        private static readonly string[] AiModes = { "claude", "api", "other", "unsure" };

        public SetupForm(List<AcInstall> found, int language)
        {
            versions = SupportedFound(found);

            SuspendLayout();
            Text = L(language, "NordLabAI Setup", "NordLabAI – Installation", "Instalación de NordLabAI", "NordLabAI — установка");
            ClientSize = new Size(540, 560);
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
                "Install the add-in for:",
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
                    "Archicad 27-30 was not found on this computer. The files will be installed, but the add-in will not be registered anywhere.",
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

            Label aiLabel = new Label();
            aiLabel.AutoSize = true;
            aiLabel.Location = new Point(28, y + 10);
            aiLabel.Text = L(language, "Where will the AI work?", "Wo soll die KI arbeiten?", "¿Dónde trabajará la IA?", "Где будет работать ИИ?");
            Controls.Add(aiLabel);
            y += 34;
            string[] aiTexts = {
                L(language, "Claude subscription (Claude Desktop app)", "Claude-Abo (App Claude Desktop)", "Suscripción de Claude (app Claude Desktop)", "Claude по подписке (приложение Claude Desktop)"),
                L(language, "Own API key (chat in the NordLabAI palette)", "Eigener API-Schlüssel (Chat in der NordLabAI-Palette)", "Clave API propia (chat en la paleta NordLabAI)", "Свой ключ API (чат прямо в палитре NordLabAI)"),
                L(language, "Another AI program (Cursor, VS Code, LM Studio…)", "Anderes KI-Programm (Cursor, VS Code, LM Studio…)", "Otro programa de IA (Cursor, VS Code, LM Studio…)", "Другая программа с ИИ (Cursor, VS Code, LM Studio…)"),
                L(language, "Not sure yet (decide later in Settings)", "Noch unklar (später in den Einstellungen)", "Aún no lo sé (decidir luego en Ajustes)", "Пока не знаю (выберу потом в Настройках)") };
            for (int i = 0; i < aiTexts.Length; i++)
            {
                RadioButton radio = new RadioButton();
                radio.AutoSize = true;
                radio.Location = new Point(31, y);
                radio.Text = aiTexts[i];
                radio.Checked = i == 0;
                aiButtons.Add(radio);
                Controls.Add(radio);
                y += 26;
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
            installButton.Location = new Point(382, 514);

            Button cancel = new Button();
            cancel.Text = L(language, "Cancel", "Abbrechen", "Cancelar", "Отмена");
            cancel.DialogResult = DialogResult.Cancel;
            cancel.Size = new Size(130, 32);
            cancel.Location = new Point(242, 514);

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

        public string SelectedAiMode
        {
            get
            {
                for (int i = 0; i < aiButtons.Count; i++)
                {
                    if (aiButtons[i].Checked) { return AiModes[i]; }
                }
                return "";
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
