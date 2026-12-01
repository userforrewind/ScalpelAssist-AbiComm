using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Text;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using System.Windows.Forms;
using Microsoft.Web.WebView2.Core;
using Microsoft.Web.WebView2.WinForms;

internal sealed class ControlMenu : Form
{
    private const string MenuOrigin = "https://scalpel-menu.local";
    private const string MenuUrl = MenuOrigin + "/index.html";
    private const int LogLimit = 64000;
    private readonly Queue<string> journal = new Queue<string>();
    private readonly JavaScriptSerializer serializer = new JavaScriptSerializer();
    private readonly WebView2 browser = new WebView2();
    private readonly string root;
    private readonly string executable;
    private readonly string espPath;
    private int journalLength;
    private string status = "Ready";
    private string tone = "okay";
    private string capture = "";
    private Process child;
    private bool pageReady;
    private bool startOnReady = Array.IndexOf(Environment.GetCommandLineArgs(), "--start-assist") >= 0;
    private bool childIsAssist;
    private bool busy;
    private bool sqfBusy;
    private bool stopping;
    private bool closing;
    private readonly System.Windows.Forms.Timer microTimer = new System.Windows.Forms.Timer();
    private int microPid;
    private long microFrames;
    private long microImpulses;
    private bool microRunning;
    private bool microStatusMissingLogged;

    [DllImport("user32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool PostThreadMessage(uint threadId, uint message, UIntPtr wParam, IntPtr lParam);

    [STAThread]
    private static void Main()
    {
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        SynchronizationContext.SetSynchronizationContext(new WindowsFormsSynchronizationContext());
        Application.Run(new ControlMenu());
    }

    private ControlMenu()
    {
        root = Path.GetDirectoryName(typeof(ControlMenu).Assembly.Location);
        espPath = Path.Combine(root, "esp.ini");
        string adjacent = Path.Combine(root, "ScalpelAssist.exe");
        executable = File.Exists(adjacent) ? adjacent : Path.Combine(root, @"bin\x64\speed1000\ScalpelAssist.exe");
        Text = "ScalpelAssist";
        AutoScaleMode = AutoScaleMode.Dpi;
        StartPosition = FormStartPosition.CenterScreen;
        ClientSize = new Size(1040, 700);
        MinimumSize = new Size(680, 580);
        BackColor = Color.FromArgb(9, 10, 11);
        browser.DefaultBackgroundColor = BackColor;
        browser.Dock = DockStyle.Fill;
        Controls.Add(browser);
        microTimer.Interval = 3000;
        microTimer.Tick += delegate { ReadMicroStatus(); };
        FormClosed += delegate { microTimer.Stop(); microTimer.Dispose(); };

        FormClosing += async delegate(object sender, FormClosingEventArgs args)
        {
            if (!busy) return;
            args.Cancel = true;
            closing = true;
            await StopAsync();
        };
        Shown += async delegate { await InitializeMenuAsync(); };

        if (!File.Exists(executable))
        {
            SetState("Client missing", "error");
            Append("Client not found: " + executable);
        }
    }

    private async Task InitializeMenuAsync()
    {
        try
        {
            string profile = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                "ScalpelAssist", "WebView2");
            CoreWebView2Environment environment = await CoreWebView2Environment.CreateAsync(null, profile);
            if (IsDisposed) return;
            await browser.EnsureCoreWebView2Async(environment);
            if (IsDisposed) return;
            CoreWebView2 view = browser.CoreWebView2;
            view.Settings.AreDefaultContextMenusEnabled = false;
            view.Settings.AreDevToolsEnabled = false;
            view.Settings.AreHostObjectsAllowed = false;
            view.Settings.IsStatusBarEnabled = false;
            view.NavigationStarting += delegate(object sender, CoreWebView2NavigationStartingEventArgs args)
            {
                args.Cancel = !String.Equals(args.Uri, MenuUrl, StringComparison.Ordinal);
                if (!args.Cancel) pageReady = false;
            };
            view.NewWindowRequested += delegate(object sender, CoreWebView2NewWindowRequestedEventArgs args)
            {
                args.Handled = true;
            };
            view.AddWebResourceRequestedFilter("*", CoreWebView2WebResourceContext.All,
                CoreWebView2WebResourceRequestSourceKinds.All);
            view.WebResourceRequested += ServeMenuResource;
            view.WebMessageReceived += HandleMenuMessage;
            view.Navigate(MenuUrl);
        }
        catch (Exception error)
        {
            if (IsDisposed) return;
            MessageBox.Show(this, "The HTML menu could not start. Check that the Microsoft Edge WebView2 Runtime is installed.\n\n"
                + error.Message, Text, MessageBoxButtons.OK, MessageBoxIcon.Error);
            Close();
        }
    }

    private void ServeMenuResource(object sender, CoreWebView2WebResourceRequestedEventArgs args)
    {
        string uri = args.Request.Uri;
        string resource;
        string contentType;
        switch (uri)
        {
            case MenuUrl:
                resource = "index.html";
                contentType = "text/html";
                break;
            case MenuOrigin + "/menu.css":
                resource = "menu.css";
                contentType = "text/css";
                break;
            case MenuOrigin + "/menu.js":
                resource = "menu.js";
                contentType = "text/javascript";
                break;
            default:
                args.Response = browser.CoreWebView2.Environment.CreateWebResourceResponse(null, 404, "Not Found", "");
                return;
        }
        Stream body = typeof(ControlMenu).Assembly.GetManifestResourceStream("menu." + resource);
        args.Response = browser.CoreWebView2.Environment.CreateWebResourceResponse(body, 200, "OK",
            "Content-Type: " + contentType + "; charset=utf-8\r\nX-Content-Type-Options: nosniff");
    }

    private async void HandleMenuMessage(object sender, CoreWebView2WebMessageReceivedEventArgs args)
    {
        if (!String.Equals(args.Source, MenuUrl, StringComparison.Ordinal)) return;
        string command;
        try { command = args.TryGetWebMessageAsString(); }
        catch (ArgumentException) { return; }
        if (command == null) return;

        if (command == "ready")
        {
            pageReady = true;
            SendState();
            Publish(new { kind = "journal", lines = journal.ToArray() });
            LoadEspSettings();
            if (startOnReady)
            {
                startOnReady = false;
                await RunAsync(true, 0);
            }
        }
        else if (pageReady)
        {
            int seconds;
            if (command == "stop") await StopAsync();
            else if (command == "diagnostic") await RunAsync(false, 0);
            else if (command == "tank-shell") await RunAsync(false, 3600, "--tank-shell");
            else if (command == "infinite-ammo") await RunRabbitAsync("spawn_infinite_ammo.sqf", "Infinite ammo");
            else if (command == "sqf") await RunRabbitAsync(null, "Rabbit_F");
            else if (command == "native-hen") await RunNativeHensAsync("1");
            else if (command.StartsWith("native-hen:", StringComparison.Ordinal))
                await RunNativeHensAsync(command.Substring(11));
            else if (command.StartsWith("micro-oscillation-start:", StringComparison.Ordinal))
                await RunMicroOscillationAsync("start", command.Substring("micro-oscillation-start:".Length));
            else if (command.StartsWith("micro-oscillation-load:", StringComparison.Ordinal))
                await RunMicroOscillationAsync("set-load", command.Substring("micro-oscillation-load:".Length));
            else if (command == "micro-oscillation-stop") await RunMicroOscillationAsync("stop");
            else if (command == "probe-marker") await RunRabbitAsync("probe_marker.sqf", "Маркер probe");
            else if (command.StartsWith("custom-sqf:", StringComparison.Ordinal)) await RunCustomSqfAsync(command.Substring(11));
            else if (command.StartsWith("hint-all:", StringComparison.Ordinal)) await RunHintAllAsync(command.Substring(9));
            else if (command == "code4-price-probe") await RunRabbitAsync("code4_price_probe.sqf", "Code4: тест цены $1");
            else if (command == "ru2-server-probe") await RunRabbitAsync("armasu_server_exec_probe.sqf", "RU2: тест Hunter на сервере");
            else if (command == "shikra") await RunRabbitAsync("spawn_shikra.sqf", "Shikra");
            else if (command == "xian") await RunRabbitAsync("spawn_xian.sqf", "Xian");
            else if (command == "gryphon") await RunRabbitAsync("spawn_gryphon.sqf", "Gryphon");
            else if (command == "hunter") await RunRabbitAsync("spawn_hunter.sqf", "Hunter");
            else if (command == "offroad") await RunRabbitAsync("spawn_offroad.sqf", "Offroad");
            else if (command == "quadbike") await RunRabbitAsync("spawn_quadbike.sqf", "Quadbike");
            else if (command == "goat") await RunRabbitAsync("spawn_goat.sqf", "Коза");
            else if (command == "toilet") await RunRabbitAsync("spawn_toilet.sqf", "Туалетная кабина");
            else if (command.StartsWith("spawn-count:", StringComparison.Ordinal)) await RunCustomSpawnAsync(command.Substring(12));
            else if (command == "mass_shikra") await RunRabbitAsync("spawn_mass_shikra.sqf", "Shikra: непрерывный спавн");
            else if (command == "mass_gryphon") await RunRabbitAsync("spawn_mass_gryphon.sqf", "Gryphon: непрерывный спавн");
            else if (command == "mass_hunter") await RunRabbitAsync("spawn_mass_hunter.sqf", "Hunter: непрерывный спавн");
            else if (command == "mass_stop") await RunRabbitAsync("spawn_mass_stop.sqf", "Остановка спавна");
            else if (command == "mass_goat") await RunRabbitAsync("spawn_mass_goat.sqf", "Козы: непрерывный спавн");
            else if (command == "mass_toilet") await RunRabbitAsync("spawn_mass_toilet.sqf", "Кабины: непрерывный спавн");

            else if (command == "slammer") await RunRabbitAsync("spawn_slammer.sqf", "Slammer");
            else if (command == "kuma") await RunRabbitAsync("spawn_kuma.sqf", "Kuma");
            else if (command == "varsuk") await RunRabbitAsync("spawn_varsuk.sqf", "Varsuk");
            else if (command == "rhino") await RunRabbitAsync("spawn_rhino.sqf", "Rhino");
            else if (command == "t100") await RunRabbitAsync("spawn_t100.sqf", "T-100");
            else if (command == "hangar2") await RunRabbitAsync("spawn_hangar2.sqf", "Hangar 2");
            else if (command == "tenthangar") await RunRabbitAsync("spawn_tenthangar.sqf", "Tent Hangar");
            else if (command == "hangarf") await RunRabbitAsync("spawn_hangarf.sqf", "Hangar F");
            else if (command == "airport_hangar") await RunRabbitAsync("spawn_airport_hangar.sqf", "Airport Hangar");

            else if (command == "scorcher") await RunRabbitAsync("spawn_scorcher.sqf", "Scorcher");
            else if (command == "sandstorm") await RunRabbitAsync("spawn_sandstorm.sqf", "Sandstorm");
            else if (command == "zamakmrl") await RunRabbitAsync("spawn_zamakmrl.sqf", "Zamak MRL");
            else if (command == "mortar") await RunRabbitAsync("spawn_mortar.sqf", "M4 Mortar");

            else if (command == "wipeout") await RunRabbitAsync("spawn_wipeout.sqf", "Wipeout");
            else if (command == "neophron") await RunRabbitAsync("spawn_neophron.sqf", "Neophron");
            else if (command == "kajman") await RunRabbitAsync("spawn_kajman.sqf", "Kajman");
            else if (command == "taru") await RunRabbitAsync("spawn_taru.sqf", "Taru");
            else if (command == "ghosthawk") await RunRabbitAsync("spawn_ghosthawk.sqf", "Ghost Hawk");
            else if (command == "orca") await RunRabbitAsync("spawn_orca.sqf", "Orca");
            else if (command == "ifrit") await RunRabbitAsync("spawn_ifrit.sqf", "Ifrit");
            else if (command == "kamaz") await RunRabbitAsync("spawn_kamaz.sqf", "Kamaz");
            else if (command == "speedboat") await RunRabbitAsync("spawn_speedboat.sqf", "Speedboat");
            else if (command == "assaultboat") await RunRabbitAsync("spawn_assaultboat.sqf", "Assault boat");
            else if (command == "sdv") await RunRabbitAsync("spawn_sdv.sqf", "SDV");

            else if (command.StartsWith("esp:", StringComparison.Ordinal)) SaveEspSettings(command);
            else if (command.StartsWith("start:", StringComparison.Ordinal) &&
                Int32.TryParse(command.Substring(6), NumberStyles.None, CultureInfo.InvariantCulture, out seconds) &&
                seconds == 0)
                await RunAsync(true, seconds);
        }
    }

    private void LoadEspSettings()
    {
        try { Publish(new { kind = "esp", settings = EspSettings.Load(espPath), error = false, message = "" }); }
        catch (IOException error) { PublishEspError(error); }
        catch (UnauthorizedAccessException error) { PublishEspError(error); }
    }

    private void SaveEspSettings(string command)
    {
        try
        {
            EspSettings settings = serializer.Deserialize<EspSettings>(command.Substring(4));
            if (settings == null || !settings.IsValid()) throw new ArgumentException("Enter a valid range and marker color.");
            settings.Save(espPath);
            Publish(new { kind = "esp", settings, error = false, message = "Saved to esp.ini" });
        }
        catch (ArgumentException error) { PublishEspError(error); }
        catch (InvalidOperationException error) { PublishEspError(error); }
        catch (IOException error) { PublishEspError(error); }
        catch (UnauthorizedAccessException error) { PublishEspError(error); }
    }

    private void PublishEspError(Exception error)
    {
        Publish(new { kind = "esp", error = true, message = error.Message });
    }

    private void Publish(object value)
    {
        if (!pageReady || IsDisposed) return;
        try { browser.CoreWebView2.PostWebMessageAsJson(serializer.Serialize(value)); }
        catch (InvalidOperationException) { pageReady = false; }
        catch (COMException) { pageReady = false; }
    }

    private void SetState(string status, string tone)
    {
        this.status = status;
        this.tone = tone;
        SendState();
    }

    private void SendState()
    {
        Publish(new { kind = "state", status, tone, capture, busy, sqfBusy, microRunning,
            canStop = child != null && !stopping });
    }

    private void Append(string line)
    {
        if (line.Length >= LogLimit) line = line.Substring(line.Length - LogLimit + 1);
        while (journalLength + line.Length + 1 > LogLimit)
            journalLength -= journal.Dequeue().Length + 1;
        journal.Enqueue(line);
        journalLength += line.Length + 1;
        Publish(new { kind = "line", line });
    }

    private async Task StopAsync()
    {
        Process process = child;
        if (process == null || stopping) return;
        stopping = true;
        SetState("Stopping", "pending");

        if (childIsAssist)
        {
            var deadline = Stopwatch.StartNew();
            while (child == process && !process.HasExited && deadline.ElapsedMilliseconds < 5000)
            {
                try
                {
                    process.Refresh();
                    foreach (ProcessThread thread in process.Threads)
                    {
                        using (thread)
                            PostThreadMessage((uint)thread.Id, 0x0312, new UIntPtr(2), new IntPtr(0x007B0003));
                    }
                }
                catch (InvalidOperationException) { break; }
                catch (System.ComponentModel.Win32Exception error)
                {
                    Append("Could not send stop request: " + error.Message);
                    break;
                }
                await Task.Delay(150);
            }
            if (child != process || process.HasExited) return;
            Append("Graceful stop timed out. Terminating the client.");
        }
        if (!TerminateChild())
        {
            stopping = closing = false;
            SetState("Stop failed", "error");

        }
    }

    private bool TerminateChild()
    {
        try
        {
            if (child != null && !child.HasExited)
            {
                child.Kill();
            }
            return true;
        }
        catch (InvalidOperationException)
        {
            if (child != null && child.HasExited) return true;
            Append("The client could not be stopped.");
        }
        catch (System.ComponentModel.Win32Exception error)
        {
            if (child != null && child.HasExited) return true;
            Append("Stop failed: " + error.Message);
        }
        return false;
    }

    private async Task PumpLinesAsync(StreamReader reader, StreamWriter log, bool reportReadiness)
    {
        string line;
        while ((line = await reader.ReadLineAsync()) != null)
        {
            log.WriteLine(line);
            Append(line);
            if (reportReadiness && !stopping && line.StartsWith("ASSIST_READY ", StringComparison.Ordinal))
                SetState("Assist ready", "okay");
        }
    }

    private async Task WatchOutputAsync(Task pump, Task exited)
    {
        if (await Task.WhenAny(pump, exited) == pump && pump.IsFaulted)
            await StopAsync();
        await pump;
    }

    private async Task RunAsync(bool assist, int seconds, string mode = null)
    {
        if (busy) return;
        busy = true;
        stopping = false;

        journal.Clear();
        journalLength = 0;
        capture = "";
        Publish(new { kind = "journal", lines = new string[0] });
        SetState("Starting", "pending");
        bool ownsGate = false;
        try
        {
            if (!File.Exists(executable)) throw new FileNotFoundException("Client not found: " + executable);
            using (var gate = new Mutex(false, @"Global\ScalpelAssist.Runner"))
            {
                try
                {
                    try { ownsGate = gate.WaitOne(0); }
                    catch (AbandonedMutexException) { ownsGate = true; }
                    if (!ownsGate) throw new InvalidOperationException("Another ScalpelAssist launcher is active.");
                    Process[] activeClients = Process.GetProcessesByName("ScalpelAssist");
                    foreach (Process active in activeClients) active.Dispose();
                    if (activeClients.Length != 0) throw new InvalidOperationException("ScalpelAssist is already running.");
                    await LaunchAsync(assist, seconds, mode);
                }
                finally
                {
                    if (ownsGate)
                    {
                        if (InvokeRequired) Invoke(new Action(gate.ReleaseMutex));
                        else gate.ReleaseMutex();
                    }
                }
            }
        }
        catch (Exception error)
        {
            SetState("Error", "error");
            Append(error.Message);
        }
        finally
        {
            child = null;
            busy = false;
            SendState();
            if (closing) Close();
        }
    }

    private async Task RunHintAllAsync(string message)
    {
        if (sqfBusy) return;
        if (String.IsNullOrWhiteSpace(message) || message.Length > 200 || message.Trim() != message)
        {
            SetState("Текст хинта: от 1 до 200 символов", "error");
            return;
        }
        foreach (char letter in message)
        {
            if (Char.IsControl(letter) || Char.IsSurrogate(letter))
            {
                SetState("Текст хинта содержит недопустимый символ", "error");
                return;
            }
        }
        var codes = new StringBuilder();
        foreach (char letter in message)
        {
            if (codes.Length != 0) codes.Append(',');
            codes.Append(((int)letter).ToString(CultureInfo.InvariantCulture));
        }
        string payload = "if(hasInterface)then{" +
            "if(missionNamespace getVariable [\"TUL_HINT_PENDING\",false])exitWith{};" +
            "missionNamespace setVariable [\"TUL_HINT_PENDING\",true];" +
            "[] spawn {" +
            "waitUntil{sleep 0.1;!isNull(uiNamespace getVariable [\"KingOfHill_Perks\",displayNull])};" +
            "if(isNil \"kgxpye\")exitWith{missionNamespace setVariable [\"TUL_HINT_PENDING\",false];diag_log \"[TulipeniHint] mission_gui_missing\"};" +
            "private _msg=toString[" + codes + "];" +
            "_msg call kgxpye;" +
            "kgbkdj=_msg;publicVariable \"kgbkdj\";" +
            "missionNamespace setVariable [\"TUL_HINT_PENDING\",false];" +
            "diag_log \"[TulipeniHint] public_variable_sent\";" +
            "};};";
        if (Encoding.ASCII.GetByteCount(payload) + 1 > 0x7e0)
        {
            SetState("Текст хинта слишком длинный для SQF payload", "error");
            return;
        }
        string path = Path.Combine(root, "rabbit", "hint_all_generated.sqf");
        File.WriteAllText(path, payload, Encoding.ASCII);
        await RunRabbitAsync("hint_all_generated.sqf", "Хинт всем: открой перки");
    }

    private async Task RunCustomSpawnAsync(string request)
    {
        string[] parts = request.Split(':');
        if (parts.Length != 2) return;
        int count;
        if (!Int32.TryParse(parts[1], NumberStyles.None, CultureInfo.InvariantCulture, out count) || count < 1 || count > 100)
        {
            SetState("Количество должно быть от 1 до 100", "error");
            return;
        }
        string className, label, constructor;
        if (parts[0] == "goat") { className = "Goat_random_F"; label = "Козы"; constructor = "createAgent"; }
        else if (parts[0] == "toilet") { className = "Land_ToiletBox_F"; label = "Туалетные кабины"; constructor = "createVehicle"; }
        else return;
        string path = Path.Combine(root, "rabbit", "spawn_custom.sqf");
        string source = "if (hasInterface && {!isNull player}) then { [] spawn { for \"_i\" from 1 to " + count.ToString(CultureInfo.InvariantCulture) +
            " do { private _a=random 360; private _r=8+random 25; private _p=player modelToWorld [sin _a*_r,cos _a*_r,0]; " +
            constructor + " [\"" + className + "\",_p,[],0,\"NONE\"]; uiSleep 0.05; }; " +
            "diag_log format [\"[TulipeniFunny] created=%1\", " + count.ToString(CultureInfo.InvariantCulture) + "]; }; };";
        File.WriteAllText(path, source, System.Text.Encoding.ASCII);
        await RunRabbitAsync("spawn_custom.sqf", label);
    }

    private async Task RunCustomSqfAsync(string source)
    {
        if (sqfBusy) return;
        if (String.IsNullOrWhiteSpace(source) || Encoding.UTF8.GetByteCount(source) + 1 > 0x7e0 || source.IndexOf('\0') >= 0)
        {
            SetState("SQF пустой или превышает 2015 байт", "error");
            return;
        }
        string path = Path.Combine(root, "rabbit", "custom_menu.sqf");
        File.WriteAllText(path, source, new UTF8Encoding(false));
        await RunRabbitAsync("custom_menu.sqf", "Пользовательский SQF");
    }

    private async Task RunNativeHensAsync(string request)
    {
        string[] values = request.Split(':');
        long count;
        long perTick;
        if (values.Length < 1 || values.Length > 2 ||
            !Int64.TryParse(values[0], NumberStyles.None, CultureInfo.InvariantCulture, out count) ||
            count < 1)
        {
            SetState("Количество кур должно быть положительным целым числом", "error");
            return;
        }
        if (!Int64.TryParse(values.Length == 2 ? values[1] : "1", NumberStyles.None,
                            CultureInfo.InvariantCulture, out perTick) || perTick < 1 || perTick > count)
        {
            SetState("Количество кур за тик должно быть от 1 до общего количества", "error");
            return;
        }
        await RunRabbitAsync(null, "Курицы", true, count, perTick);
    }

    private async Task RunMicroOscillationAsync(string action, string loadText = "100")
    {
        if (sqfBusy) return;
        int load;
        if (!Int32.TryParse(loadText, NumberStyles.None, CultureInfo.InvariantCulture, out load) || load < 1 || load > 100)
        {
            SetState("Нагрузка должна быть от 1 до 100%", "error");
            return;
        }
        sqfBusy = true;
        SetState(action == "start" ? "Запуск микроосцилляции…" : action == "stop" ? "Остановка микроосцилляции…" : "Изменение нагрузки…", "pending");
        try
        {
            string runner = Path.Combine(root, "rabbit", "run_native_micro_oscillation.py");
            if (!File.Exists(runner)) throw new FileNotFoundException("Native micro-oscillation runner not found: " + runner);
            using (var process = new Process())
            {
                process.StartInfo = new ProcessStartInfo("python.exe", "-u \"" + runner + "\" " + action + " --load " + load.ToString(CultureInfo.InvariantCulture))
                {
                    WorkingDirectory = root,
                    UseShellExecute = false,
                    CreateNoWindow = true,
                    RedirectStandardOutput = true,
                    RedirectStandardError = true
                };
                process.Start();
                Task<string> output = process.StandardOutput.ReadToEndAsync();
                Task<string> error = process.StandardError.ReadToEndAsync();
                await Task.Run(() => process.WaitForExit());
                string stdout = await output;
                string stderr = await error;
                if (!String.IsNullOrWhiteSpace(stdout)) Append(stdout.TrimEnd());
                if (!String.IsNullOrWhiteSpace(stderr)) Append(stderr.TrimEnd());
                if (process.ExitCode != 0)
                {
                    SetState("Ошибка микроосцилляции", "error");
                    return;
                }
            }
            if (action == "start")
            {
                Process[] games = Process.GetProcessesByName("arma3_x64");
                try { microPid = games.Length == 1 ? games[0].Id : 0; }
                finally { foreach (Process game in games) game.Dispose(); }
                microFrames = 0;
                microImpulses = 0;
                microStatusMissingLogged = false;
                microRunning = true;
                microTimer.Start();
                Append("Микроосцилляция запущена. Журнал покажет кадры, число объектов и импульсов каждые 3 секунды.");
                Publish(new { kind = "micro-telemetry", text = "Ожидание первого отчёта от нативного хука…" });
            }
            else if (action == "stop")
            {
                microRunning = false;
                microTimer.Stop();
                Append("Микроосцилляция остановлена.");
                Publish(new { kind = "micro-telemetry", text = "Остановлена" });
            }
            SetState(action == "start" ? "Микроосцилляция включена" : action == "stop" ? "Микроосцилляция остановлена" : "Нагрузка " + load + "%", "okay");
        }
        catch (Exception error) { Append("MicroOscillation error: " + error.Message); SetState("Ошибка микроосцилляции", "error"); }
        finally { sqfBusy = false; SendState(); }
    }

    private void ReadMicroStatus()
    {
        if (!microRunning || microPid == 0) return;
        string path = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
            "ScalpelAssist", "micro-" + microPid.ToString(CultureInfo.InvariantCulture) + ".status");
        try
        {
            if (!File.Exists(path) || DateTime.UtcNow - File.GetLastWriteTimeUtc(path) > TimeSpan.FromSeconds(6))
            {
                if (!microStatusMissingLogged) Append("Микроосцилляция: свежий отчёт от хука пока не получен.");
                microStatusMissingLogged = true;
                Publish(new { kind = "micro-telemetry", text = "Нет свежего отчёта от нативного хука" });
                return;
            }
            var values = new Dictionary<string, long>(StringComparer.Ordinal);
            foreach (string line in File.ReadAllLines(path))
            {
                int separator = line.IndexOf('=');
                long number;
                if (separator > 0 && Int64.TryParse(line.Substring(separator + 1), NumberStyles.Integer,
                    CultureInfo.InvariantCulture, out number)) values[line.Substring(0, separator)] = number;
            }
            long pid, enabled, frames, affected, impulses, movement, load;
            if (!values.TryGetValue("pid", out pid) || pid != microPid ||
                !values.TryGetValue("enabled", out enabled) || !values.TryGetValue("frames", out frames) ||
                !values.TryGetValue("affected", out affected) || !values.TryGetValue("impulses", out impulses) ||
                !values.TryGetValue("movement_mm", out movement)) return;
            microStatusMissingLogged = false;
            long frameDelta = Math.Max(0, frames - microFrames);
            long impulseDelta = Math.Max(0, impulses - microImpulses);
            microFrames = frames;
            microImpulses = impulses;
            string report = enabled == 0 ? "Хук остановлен" :
                "Нагрузка " + (values.TryGetValue("load_percent", out load) ? load.ToString(CultureInfo.InvariantCulture) + "% · " : "") +
                "кадров +" + frameDelta + ", объектов в последнем кадре " + affected +
                ", импульсов +" + impulseDelta + ", перемещение образца " + movement + " мм/кадр";
            Publish(new { kind = "micro-telemetry", text = report });
            Append("Микроосцилляция: " + report);
        }
        catch (IOException error) { Append("Микроосцилляция: чтение отчёта — " + error.Message); }
        catch (UnauthorizedAccessException error) { Append("Микроосцилляция: доступ к отчёту — " + error.Message); }
    }

    private async Task RunRabbitAsync(string payloadFile, string label, bool nativeHen = false, long count = 1, long perTick = 1)
    {
        if (sqfBusy) return;
        sqfBusy = true;
        SetState("Запуск " + label + "…", "pending");
        try
        {
            if (!nativeHen && !File.Exists(executable)) throw new FileNotFoundException("Client not found: " + executable);
            string runner = Path.Combine(root, "rabbit", "run_rabbit.py");
            if (nativeHen && !File.Exists(runner)) throw new FileNotFoundException("Native hen runner not found: " + runner);
            string argument = nativeHen ? "-u \"" + runner + "\" --native-hen" : "--rabbit";
            string operation = nativeHen ? "NativeHen" : "RabbitAbiComm";
            if (payloadFile != null)
            {
                string path = Path.Combine(root, "rabbit", payloadFile);
                if (!File.Exists(path)) throw new FileNotFoundException("SQF script not found: " + path);
                argument += " \"" + payloadFile + "\"";
                Append("SQF: " + path);
            }
            for (long completed = 0; completed < count;)
            {
                if (nativeHen && completed > 0)
                    await Task.Delay(10);
                long batch = nativeHen ? Math.Min(10000L, Math.Min(perTick, count - completed)) : 1;
                if (nativeHen) SetState("Создание кур " + (completed + 1) + "–" + (completed + batch) + " из " + count, "pending");
                using (var process = new Process())
                {
                    process.StartInfo = new ProcessStartInfo(nativeHen ? "python.exe" : executable,
                        nativeHen ? argument + " --hen-batch " + batch.ToString(CultureInfo.InvariantCulture) : argument)
                    {
                        WorkingDirectory = root,
                        UseShellExecute = false,
                        CreateNoWindow = true,
                        RedirectStandardOutput = true,
                        RedirectStandardError = true
                    };
                    process.Start();
                    Task<string> output = process.StandardOutput.ReadToEndAsync();
                    Task<string> error = process.StandardError.ReadToEndAsync();
                    await Task.Run(() => process.WaitForExit());
                    string stdout = await output;
                    string stderr = await error;
                    if (!String.IsNullOrWhiteSpace(stdout)) Append(stdout.TrimEnd());
                    if (!String.IsNullOrWhiteSpace(stderr)) Append(stderr.TrimEnd());
                    Append(operation + " " + (completed + batch) + "/" + count + " exit code " + process.ExitCode);
                    if (process.ExitCode != 0)
                    {
                        SetState(nativeHen ? "Ошибка группы после " + completed + " кур" : "Ошибка " + label, "error");
                        return;
                    }
                }
                completed += batch;
            }
            SetState(nativeHen ? "Создано кур " + count : label + " отправлен", "okay");
        }
        catch (Exception error) { Append((nativeHen ? "NativeHen" : "RabbitAbiComm") + " error: " + error.Message); SetState("Ошибка " + label, "error"); }
        finally { sqfBusy = false; SendState(); }
    }
    private async Task LaunchAsync(bool assist, int seconds, string mode = null)
    {
        string directory = Path.Combine(root, "captures");
        Directory.CreateDirectory(directory);
        string prefix = Path.Combine(directory, DateTime.Now.ToString("yyyyMMdd-HHmmss-fff") + "-" + Process.GetCurrentProcess().Id);
        string logPath = prefix + ".log";
        string csvPath = assist ? prefix + ".csv" : null;
        capture = "Saved to captures: " + Path.GetFileName(logPath) + (assist ? " + CSV" : "");
        using (var log = new StreamWriter(new FileStream(logPath, FileMode.CreateNew, FileAccess.Write, FileShare.Read)))
        using (var csv = assist ? new FileStream(csvPath, FileMode.CreateNew, FileAccess.Write, FileShare.Read, 16384, true) : null)
        using (var process = new Process())
        {
            // Both diagnostic pipes append on the UI thread.
            log.AutoFlush = true;
            process.StartInfo = new ProcessStartInfo(executable, mode != null ? mode + " " + (seconds == 0 ? "3600" : seconds.ToString(CultureInfo.InvariantCulture)) : (assist ? "--assist " + seconds.ToString(CultureInfo.InvariantCulture) : "--memory-check"))
            {
                WorkingDirectory = root,
                UseShellExecute = false,
                CreateNoWindow = true,
                RedirectStandardOutput = true,
                RedirectStandardError = true
            };
            var exited = new TaskCompletionSource<bool>();
            process.Exited += delegate { exited.TrySetResult(true); };
            process.EnableRaisingEvents = true;
            process.Start();
            child = process;
            childIsAssist = assist;
            SetState(assist ? "Waiting for assist" : "Checking connection", "pending");
            Task errorOutput = WatchOutputAsync(PumpLinesAsync(process.StandardError, log, assist), exited.Task);
            Task output = assist
                ? WatchOutputAsync(process.StandardOutput.BaseStream.CopyToAsync(csv), exited.Task)
                : WatchOutputAsync(PumpLinesAsync(process.StandardOutput, log, false), exited.Task);
            await Task.WhenAll(exited.Task, output, errorOutput);
            int code = process.ExitCode;
            child = null;
            string result = stopping ? "Stopped" : code == 0 ? "Finished" : "Client failed";
            SetState(result, code == 0 || stopping ? "okay" : "error");
            string summary = result + " · exit code " + code;
            log.WriteLine(summary);
            Append(summary);
        }
    }
}

internal sealed class EspSettings
{
    public bool enabled { get; set; }
    public bool missiles { get; set; }
    public bool auto_scalpel { get; set; }
    public bool shells { get; set; }
    public bool bullets { get; set; }
    public bool guide_enabled { get; set; }
    public bool boxes { get; set; }
    public bool labels { get; set; }
    public bool show_players { get; set; }
    public bool show_planes { get; set; }
    public bool show_helicopters { get; set; }
    public bool show_tanks { get; set; }
    public bool show_armor { get; set; }
    public bool show_cars { get; set; }
    public bool show_motorcycles { get; set; }
    public bool show_boats { get; set; }
    public bool show_submarines { get; set; }
    public bool show_parachutes { get; set; }
    public bool show_other_vehicles { get; set; }
    public bool show_vehicles { get; set; }
    public bool show_weapons { get; set; }
    public bool show_teammates { get; set; }
    public bool show_civilians { get; set; }
    public bool show_unknown { get; set; }
    public bool distances { get; set; }
    public int range { get; set; }
    public int aim_module { get; set; }
    public int shell_accuracy { get; set; }
    public int bullet_accuracy { get; set; }
    public string color { get; set; }

    public EspSettings()
    {
        boxes = labels = distances = missiles = auto_scalpel = shells = guide_enabled = true;
        show_players = true;
        show_planes = true;
        show_helicopters = true;
        show_tanks = true;
        show_armor = true;
        show_cars = true;
        show_motorcycles = true;
        show_boats = true;
        show_submarines = true;
        show_parachutes = true;
        show_other_vehicles = true;
        show_vehicles = true;
        show_weapons = false;
        show_teammates = true;
        show_civilians = true;
        show_unknown = false;
        aim_module = 4;
        range = 5000;
        shell_accuracy = bullet_accuracy = 100;
        color = "#B9E681";
    }

    private static bool ValidColor(string value)
    {
        int rgb;
        return value != null && value.Length == 7 && value[0] == '#' &&
            Int32.TryParse(value.Substring(1), NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out rgb);
    }

    public bool IsValid()
    {
        return aim_module >= 0 && aim_module <= 4 && range >= 0 && range <= 100000 && ValidColor(color) &&
            shell_accuracy >= 0 && shell_accuracy <= 100 && bullet_accuracy >= 0 && bullet_accuracy <= 100;
    }

    public static EspSettings Load(string path)
    {
        var settings = new EspSettings();
        if (!File.Exists(path)) return settings;
        bool inEspSection = false;
        foreach (string raw in File.ReadLines(path))
        {
            string line = raw.Trim();
            if (line.StartsWith("[", StringComparison.Ordinal))
            {
                inEspSection = String.Equals(line, "[esp]", StringComparison.OrdinalIgnoreCase);
                continue;
            }
            int separator = line.IndexOf('=');
            if (!inEspSection || separator < 1) continue;
            string value = line.Substring(separator + 1).Trim();
            bool isToggle = value == "0" || value == "1";
            switch (line.Substring(0, separator).Trim().ToLowerInvariant())
            {
                case "missiles": if (isToggle) settings.missiles = value == "1"; break;
                case "auto_scalpel": if (isToggle) settings.auto_scalpel = value == "1"; break;
                case "bullets": if (isToggle) settings.bullets = value == "1"; break;
                case "shells": if (isToggle) settings.shells = value == "1"; break;
                case "guide_enabled": if (isToggle) settings.guide_enabled = value == "1"; break;
                case "enabled": if (isToggle) settings.enabled = value == "1"; break;
                case "boxes": if (isToggle) settings.boxes = value == "1"; break;
                case "labels": if (isToggle) settings.labels = value == "1"; break;
                case "show_players": if (isToggle) settings.show_players = value == "1"; break;
                case "show_planes": if(isToggle) settings.show_planes = value == "1"; break;
                case "show_helicopters": if(isToggle) settings.show_helicopters = value == "1"; break;
                case "show_tanks": if(isToggle) settings.show_tanks = value == "1"; break;
                case "show_armor": if(isToggle) settings.show_armor = value == "1"; break;
                case "show_cars": if(isToggle) settings.show_cars = value == "1"; break;
                case "show_motorcycles": if(isToggle) settings.show_motorcycles = value == "1"; break;
                case "show_boats": if(isToggle) settings.show_boats = value == "1"; break;
                case "show_submarines": if(isToggle) settings.show_submarines = value == "1"; break;
                case "show_parachutes": if(isToggle) settings.show_parachutes = value == "1"; break;
                case "show_other_vehicles": if(isToggle) settings.show_other_vehicles = value == "1"; break;
                case "show_vehicles": if (isToggle) settings.show_vehicles = value == "1"; break;
                case "show_weapons": if (isToggle) settings.show_weapons = value == "1"; break;
                case "show_teammates": if (isToggle) settings.show_teammates = value == "1"; break;
                case "show_civilians": if (isToggle) settings.show_civilians = value == "1"; break;
                case "show_unknown": if (isToggle) settings.show_unknown = value == "1"; break;
                case "distances": if (isToggle) settings.distances = value == "1"; break;
                case "aim_module": int module; if (Int32.TryParse(value, out module) && module >= 0 && module <= 4) settings.aim_module = module; break;
                case "shell_accuracy":
                    int shellPercent;
                    if (Int32.TryParse(value, out shellPercent) && shellPercent >= 0 && shellPercent <= 100) settings.shell_accuracy = shellPercent;
                    break;
                case "bullet_accuracy":
                    int bulletPercent;
                    if (Int32.TryParse(value, out bulletPercent) && bulletPercent >= 0 && bulletPercent <= 100) settings.bullet_accuracy = bulletPercent;
                    break;
                case "range":
                    int range;
                    if (Int32.TryParse(value, NumberStyles.None, CultureInfo.InvariantCulture, out range) && range <= 100000)
                        settings.range = range;
                    break;
                case "color": if (ValidColor(value)) settings.color = value; break;
            }
        }
        return settings;
    }

    public void Save(string path)
    {
        string temporaryPath = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
        try
        {
            File.WriteAllLines(temporaryPath, new[] {
                "[esp]", "aim_module=" + aim_module.ToString(CultureInfo.InvariantCulture), "shell_accuracy=" + shell_accuracy.ToString(CultureInfo.InvariantCulture),
                "bullet_accuracy=" + bullet_accuracy.ToString(CultureInfo.InvariantCulture), "bullets=" + (bullets ? "1" : "0"), "missiles=" + (missiles ? "1" : "0"),
                "auto_scalpel=" + (auto_scalpel ? "1" : "0"), "shells=" + (shells ? "1" : "0"),
                "guide_enabled=" + (guide_enabled ? "1" : "0"), "enabled=" + (enabled ? "1" : "0"), "boxes=" + (boxes ? "1" : "0"),
                "labels=" + (labels ? "1" : "0"), "distances=" + (distances ? "1" : "0"),
                "show_players=" + (show_players ? "1" : "0"),
                "show_planes=" + (show_planes ? "1" : "0"),
                "show_helicopters=" + (show_helicopters ? "1" : "0"),
                "show_tanks=" + (show_tanks ? "1" : "0"),
                "show_armor=" + (show_armor ? "1" : "0"),
                "show_cars=" + (show_cars ? "1" : "0"),
                "show_motorcycles=" + (show_motorcycles ? "1" : "0"),
                "show_boats=" + (show_boats ? "1" : "0"),
                "show_submarines=" + (show_submarines ? "1" : "0"),
                "show_parachutes=" + (show_parachutes ? "1" : "0"),
                "show_other_vehicles=" + (show_other_vehicles ? "1" : "0"),
                "show_vehicles=" + (show_vehicles ? "1" : "0"),
                "show_weapons=" + (show_weapons ? "1" : "0"),
                "show_teammates=" + (show_teammates ? "1" : "0"),
                "show_civilians=" + (show_civilians ? "1" : "0"),
                "show_unknown=" + (show_unknown ? "1" : "0"),
                "range=" + range.ToString(CultureInfo.InvariantCulture), "color=" + color.ToUpperInvariant()
            });
            if (File.Exists(path)) File.Replace(temporaryPath, path, null);
            else File.Move(temporaryPath, path);
        }
        finally { File.Delete(temporaryPath); }
    }
}
