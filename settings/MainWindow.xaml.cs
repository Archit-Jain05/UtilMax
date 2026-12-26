using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Shapes;
using System.Windows.Threading;
using Microsoft.Win32;
using IOPath = System.IO.Path;

namespace UtilMaxSettings;

/// <summary>One utility as UtilMax.exe --status reports it.</summary>
sealed record Util(string Id, string Name, bool Installed, bool Running, bool On, string Version, string Path);

public partial class MainWindow : Window
{
    const string Key = @"Software\UtilMax", DockKey = @"Software\DockIt", PickKey = @"Software\ColourPicker", TbKey = @"Software\TaskbarAutohide", ZoneKey = @"Software\Zones", RunKey = @"Software\Microsoft\Windows\CurrentVersion\Run";

    // what each one is, in a line; and what its switch does when that isn't obvious
    static readonly Dictionary<string, (string What, string Note)> About = new()
    {
        ["dockit"] = ("A dock for your apps on every screen. Drop an app on it to pin it.", ""),
        ["picker"] = ("Press Win+Shift+C and click any pixel to copy its colour.", ""),
        ["taskbar"] = ("Slides the taskbar out of view, at any edge, and gives its space to your windows.", "Double-click empty taskbar space to pin it, again to unpin."),
        ["zones"] = ("Your own snap layouts: Ctrl+Alt+1..9 or Win+arrows puts the window into a zone.", "While on, Win+arrows use your zones instead of Windows' snapping."),
        ["livewall"] = ("Live wallpaper for the desktop and the lock screen.", "Off gives Windows' own wallpaper and lock screen back."),
        ["audiosplit"] = ("Plays sound on more than one pair of earphones at once.", "On opens its window; it doesn't start with Windows."),
        ["pocketdesk"] = ("The server your phone's deck connects to.", "Windows asks for permission when you switch it off or back on."),
        ["projecto"] = ("Reports each project's git status to your dashboard.", ""),
    };

    readonly string host;
    readonly DispatcherTimer timer = new() { Interval = TimeSpan.FromSeconds(2) };
    readonly Dictionary<string, (ToggleButton Switch, TextBlock State, Button? Open)> rows = [];
    readonly Dictionary<string, (bool Want, DateTime Until)> pending = [];
    List<Util> utils = [];
    bool filling;

    public MainWindow()
    {
        InitializeComponent();
        var beside = IOPath.GetFullPath(IOPath.Combine(AppContext.BaseDirectory, "..", "UtilMax.exe"));
        host = File.Exists(beside) ? beside : Str(Key, "ExePath", beside);
        Ver.Text = "Version " + typeof(MainWindow).Assembly.GetName().Version?.ToString(3);
        foreach (var (name, glyph) in new[] { ("Utilities", "\uE74C"), ("DockIt", "\uE90E"), ("Colour picker", "\uEF3C"), ("Taskbar", "\uE90E"), ("Zones", "\uE8A0") })
        {
            var p = new StackPanel { Orientation = Orientation.Horizontal };
            p.Children.Add(new TextBlock { Text = glyph, FontFamily = new FontFamily("Segoe Fluent Icons, Segoe MDL2 Assets"), FontSize = 15, Width = 28, VerticalAlignment = VerticalAlignment.Center });
            p.Children.Add(new TextBlock { Text = name, VerticalAlignment = VerticalAlignment.Center });
            var item = new ListBoxItem { Content = p }; AutomationProperties.SetName(item, name); Nav.Items.Add(item);
        }
        Boot.IsChecked = Str(RunKey, "UtilMax", "") != "";
        var args = Environment.GetCommandLineArgs(); int shot = Array.IndexOf(args, "--shot"), page = Array.IndexOf(args, "--page");
        utils = Status();
        if (shot > 0) { ShowOffScreen(args[shot + 1], page > 0 ? int.Parse(args[page + 1]) : 0); return; }
        if (!HostRunning()) StartHost();
        Nav.SelectedIndex = page > 0 ? int.Parse(args[page + 1]) : 0;
        timer.Tick += async (_, _) => await Poll(); timer.Start();
        Activated += async (_, _) => await Poll();
    }

    // ---------------------------------------------------------------- the host program
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr FindWindow(string cls, string? title);
    [DllImport("user32.dll")] static extern bool ShowWindow(IntPtr h, int cmd);
    [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr h);
    static bool HostRunning() => FindWindow("UtilMaxHost", null) != IntPtr.Zero;
    void StartHost() { try { Process.Start(new ProcessStartInfo(host, "--tray") { UseShellExecute = false })?.Dispose(); } catch (Exception e) { MessageBox.Show(this, "UtilMax.exe could not be started.\n" + e.Message, "UtilMax"); } }

    List<Util> Status()
    {
        try
        {
            using var p = Process.Start(new ProcessStartInfo(host, "--status") { RedirectStandardOutput = true, UseShellExecute = false, CreateNoWindow = true, StandardOutputEncoding = Encoding.UTF8 })!;
            var text = p.StandardOutput.ReadToEnd(); p.WaitForExit(3000);
            return [.. text.Split('\n').Select(l => l.TrimEnd('\r').Split('|')).Where(f => f.Length == 7).Select(f => new Util(f[0], f[1], f[2] == "1", f[3] == "1", f[4] == "1", f[5], f[6]))];
        }
        catch { return utils; }
    }

    async Task Poll()
    {
        if (rows.Count == 0 && pending.Count == 0 || WindowState == WindowState.Minimized) return;
        utils = await Task.Run(Status); Refresh();
    }

    void Refresh()
    {
        filling = true;
        foreach (var u in utils)
        {
            if (!rows.TryGetValue(u.Id, out var r)) continue;
            if (pending.TryGetValue(u.Id, out var w) && (u.Running == w.Want || DateTime.Now > w.Until || u.On != w.Want)) { pending.Remove(u.Id); w = default; }
            bool busy = pending.ContainsKey(u.Id);
            r.Switch.IsChecked = busy ? w.Want : u.Running; r.Switch.IsEnabled = u.Installed && !busy;
            r.State.Text = !u.Installed ? "Not installed on this PC" : busy ? (w.Want ? "Starting..." : "Stopping...") : u.Running ? "On" : "Off";
            if (r.Open != null) r.Open.IsEnabled = u.Installed;
        }
        filling = false;
        timer.Interval = TimeSpan.FromSeconds(pending.Count > 0 ? .5 : 2);
    }

    async void Flip(string id, bool on)
    {
        if (filling) return;
        pending[id] = (on, DateTime.Now.AddSeconds(35)); Refresh();
        if (!HostRunning()) { StartHost(); for (int i = 0; i < 30 && !HostRunning(); i++) await Task.Delay(100); await Task.Delay(300); }
        // the switch may already say this (the app was closed some other way): change it twice so UtilMax notices
        if (Dw(Key, id, on ? 0 : 1) == (on ? 1 : 0)) { Set(Key, id, on ? 0 : 1); await Task.Delay(250); }
        Set(Key, id, on ? 1 : 0); timer.Interval = TimeSpan.FromSeconds(.5);
    }

    // ---------------------------------------------------------------- registry
    static string Str(string key, string name, string def) => Registry.CurrentUser.OpenSubKey(key)?.GetValue(name) as string ?? def;
    static int Dw(string key, string name, int def) => Registry.CurrentUser.OpenSubKey(key)?.GetValue(name) is int v ? v : def;
    static void Set(string key, string name, object v) { using var k = Registry.CurrentUser.CreateSubKey(key); k.SetValue(name, v); }
    void BootClick(object s, RoutedEventArgs e)
    {
        using var k = Registry.CurrentUser.CreateSubKey(RunKey);
        if (Boot.IsChecked == true) k.SetValue("UtilMax", $"\"{host}\" --tray"); else k.DeleteValue("UtilMax", false);
    }

    // ---------------------------------------------------------------- building blocks
    static TextBlock Dim(string t) => new() { Text = t, Style = (Style)Application.Current.Resources["Dim"] };
    void Title(string t, string sub) { Body.Children.Add(new TextBlock { Text = t, FontSize = 26, FontWeight = FontWeights.SemiBold }); var d = Dim(sub); d.Margin = new Thickness(0, 2, 0, 16); Body.Children.Add(d); }
    void Section(string t) => Body.Children.Add(new TextBlock { Text = t, FontWeight = FontWeights.SemiBold, Margin = new Thickness(2, 14, 0, 7) });
    Grid Row(string name, string sub, FrameworkElement right, FrameworkElement? left = null)
    {
        var g = new Grid(); g.ColumnDefinitions.Add(new() { Width = GridLength.Auto }); g.ColumnDefinitions.Add(new()); g.ColumnDefinitions.Add(new() { Width = GridLength.Auto });
        if (left != null) { left.Margin = new Thickness(0, 0, 14, 0); g.Children.Add(left); }
        var t = new StackPanel { VerticalAlignment = VerticalAlignment.Center }; t.Children.Add(new TextBlock { Text = name, FontSize = 14 }); if (sub != "") t.Children.Add(Dim(sub));
        Grid.SetColumn(t, 1); g.Children.Add(t); right.VerticalAlignment = VerticalAlignment.Center; right.Margin = new Thickness(14, 0, 0, 0); Grid.SetColumn(right, 2); g.Children.Add(right);
        Body.Children.Add(new Border { Style = (Style)Application.Current.Resources["Card"], Child = g }); return g;
    }
    static ToggleButton Switch(string name, bool on, Action<bool> set)
    {
        var s = new ToggleButton { Style = (Style)Application.Current.Resources["Switch"], IsChecked = on }; AutomationProperties.SetName(s, name); s.Click += (_, _) => set(s.IsChecked == true); return s;
    }
    void Toggle(string key, string value, int def, string name, string sub = "") => Row(name, sub, Switch(name, Dw(key, value, def) != 0, v => Set(key, value, v ? 1 : 0)));
    void Choose(string key, string value, int def, string name, string sub, params string[] options)
    {
        var c = new ComboBox { MinWidth = 210, ItemsSource = options, SelectedIndex = Math.Clamp(Dw(key, value, def), 0, options.Length - 1) }; AutomationProperties.SetName(c, name);
        c.SelectionChanged += (_, _) => Set(key, value, c.SelectedIndex); Row(name, sub, c);
    }
    void Slide(string key, string value, int def, int lo, int hi, int step, string unit, string name, string sub = "")
    {
        int now = Math.Clamp(Dw(key, value, def), lo, hi); var p = new StackPanel { Orientation = Orientation.Horizontal };
        var s = new Slider { Minimum = lo, Maximum = hi, Value = now, Width = 190, TickFrequency = step, IsSnapToTickEnabled = true, SmallChange = step, LargeChange = step * 4, VerticalAlignment = VerticalAlignment.Center };
        var t = new TextBlock { Text = now + unit, Width = 54, TextAlignment = TextAlignment.Right, VerticalAlignment = VerticalAlignment.Center }; AutomationProperties.SetName(s, name);
        s.ValueChanged += (_, _) => { t.Text = (int)s.Value + unit; Set(key, value, (int)s.Value); }; p.Children.Add(s); p.Children.Add(t); Row(name, sub, p);
    }
    static Button Btn(string text, Action go, bool accent = false)
    {
        var b = new Button { Content = text, Padding = new Thickness(14, 5, 14, 6) }; if (accent) b.SetResourceReference(StyleProperty, "AccentButtonStyle"); b.Click += (_, _) => go(); return b;
    }
    static void Run(string file, string args = "") { try { Process.Start(new ProcessStartInfo(file, args) { UseShellExecute = true })?.Dispose(); } catch { } }

    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern uint PrivateExtractIconsW(string f, int i, int cx, int cy, out IntPtr h, out uint id, uint n, uint flags);
    [DllImport("user32.dll")] static extern bool DestroyIcon(IntPtr h);
    static FrameworkElement Icon(string exe)
    {
        var im = new Image { Width = 38, Height = 38, VerticalAlignment = VerticalAlignment.Center }; RenderOptions.SetBitmapScalingMode(im, BitmapScalingMode.HighQuality);
        if (exe != "" && PrivateExtractIconsW(exe, 0, 96, 96, out var h, out _, 1, 0) == 1 && h != IntPtr.Zero) { im.Source = Imaging.CreateBitmapSourceFromHIcon(h, Int32Rect.Empty, BitmapSizeOptions.FromEmptyOptions()); DestroyIcon(h); }
        return im;
    }

    // ---------------------------------------------------------------- pages
    void NavChanged(object s, SelectionChangedEventArgs e)
    {
        Body.Children.Clear(); rows.Clear(); Scroll.ScrollToTop();
        if (Nav.SelectedIndex == 1) DockPage(); else if (Nav.SelectedIndex == 2) PickPage(); else if (Nav.SelectedIndex == 3) TaskbarPage(); else if (Nav.SelectedIndex == 4) ZonesPage(); else UtilPage();
    }

    void UtilPage()
    {
        Title("Utilities", "Switch on only what you use. Each one is its own small program, and one that is off uses nothing.");
        foreach (var u in utils)
        {
            var (what, note) = About.GetValueOrDefault(u.Id, ("", "")); var right = new StackPanel { Orientation = Orientation.Horizontal };
            var state = Dim(""); state.Width = 78; state.TextAlignment = TextAlignment.Right; state.VerticalAlignment = VerticalAlignment.Center; state.Margin = new Thickness(0, 0, 8, 0); if (!u.Installed) state.Width = 150;
            Button? open = u.Id switch
            {
                "dockit" => Btn("Settings", () => Nav.SelectedIndex = 1),
                "picker" => Btn("Settings", () => Nav.SelectedIndex = 2),
                "taskbar" => Btn("Settings", () => Nav.SelectedIndex = 3),
                "zones" => Btn("Settings", () => Nav.SelectedIndex = 4),
                "livewall" => Btn("Open", () => Run(IOPath.Combine(IOPath.GetDirectoryName(u.Path) ?? "", "app", "LiveWallSettings.exe"))),
                "projecto" => Btn("Open", ShowTracker),
                _ => null
            };
            if (open != null) right.Children.Add(open);
            right.Children.Add(state); var sw = Switch(u.Name, u.Running, v => Flip(u.Id, v)); right.Children.Add(sw);
            Row(u.Name, what + (note != "" ? "\n" + note : ""), right, Icon(u.Path)); rows[u.Id] = (sw, state, open);
        }
        var d = Dim("LiveWall, AudioSplit, PocketDesk and the project tracker also work, install and update without UtilMax. So do DockIt.exe and ColourPicker.exe."); d.Margin = new Thickness(2, 10, 0, 0); Body.Children.Add(d);
        Refresh();
    }
    void ShowTracker()   // it lives in the tray with its window hidden
    {
        var h = FindWindow("FLUTTER_RUNNER_WIN32_WINDOW", "Projects Tracker"); if (h != IntPtr.Zero) { ShowWindow(h, 5); SetForegroundWindow(h); } else Flip("projecto", true);
    }

    void DockPage()
    {
        Title("DockIt", "Drop an app, file, folder or link on the dock to pin it. Drag an icon off to unpin it. Right-click for more. Changes show at once.");
        Section("Where it is");
        Choose(DockKey, "Edge", 0, "Position", "", "Bottom", "Top", "Left", "Right");
        Choose(DockKey, "Align", 1, "Along that edge", "", "Start", "Centre", "End");
        Choose(DockKey, "Screens", 0, "Show on", "The same pins everywhere; icons shrink to fit a smaller screen", "Every screen", "Main screen only");
        Slide(DockKey, "Offset", 8, 0, 64, 2, " px", "Distance from the edge");
        Section("When it hides");
        Choose(DockKey, "Hide", 0, "Hide", "It never shows over a full-screen game or video", "When an app fills the screen", "Always: push the edge to show it", "Never", "Never, and windows stop above it");
        Toggle(DockKey, "EdgePush", 1, "Push the edge to show it", "Move the mouse against the screen edge");
        Toggle(DockKey, "Hotkey", 1, "Ctrl+Alt+Space shows it");
        Toggle(DockKey, "Tray", 1, "Icon in the system tray", "Click it for these settings");
        Toggle(DockKey, "Snap", 1, "Drag an app to a screen edge to open it there", "A half at the sides, a quarter in the corners, more layouts at the top");
        Section("Look");
        Choose(DockKey, "Theme", 0, "Theme", "Pulse matches your desktop widgets", "Night", "Light", "Clear", "Pulse", "Accent colour");
        Slide(DockKey, "IconSize", 36, 20, 96, 2, " px", "Icon size", "Smaller when they wouldn't all fit");
        Slide(DockKey, "Gap", 8, 0, 32, 1, " px", "Space between icons");
        Toggle(DockKey, "Stretch", 1, "Fill the width", "The bar runs from side to side, icons evenly spread");
        Slide(DockKey, "Margin", 19, 0, 400, 1, " px", "Space at the sides");
        Slide(DockKey, "Reflection", 0, 0, 100, 5, "%", "Reflection");
        Slide(DockKey, "Opacity", 90, 5, 100, 1, "%", "How solid the bar is");
        Toggle(DockKey, "Labels", 1, "Show names", "Above the app you point at");
        Toggle(DockKey, "Dots", 1, "Dot under open apps");
        Toggle(DockKey, "Shadows", 1, "Icon shadows");
        Section("Animations");
        Choose(DockKey, "Hover", 1, "When you point at an app", "", "Nothing", "Magnify", "Bounce", "Glow");
        Slide(DockKey, "Magnify", 160, 110, 250, 5, "%", "Magnified size");
        Choose(DockKey, "Launch", 1, "When you open an app", "", "Nothing", "Bounce", "Ripple");
        Toggle(DockKey, "RemovePuff", 1, "Puff when you remove a pin");
        Section("Pins");
        Toggle(DockKey, "Locked", 0, "Lock the pins", "Nothing can be moved, added or removed by accident");
        Row("All apps", "Opens Windows' list of apps, to drag them from", Btn("Open", () => Run("explorer.exe", "shell:AppsFolder")));
    }

    void TaskbarPage()
    {
        Title("Taskbar auto-hide", "The taskbar slides away when you aren't using it and comes back when you touch its screen edge. Works at the top and the sides too. Changes show within a second.");
        Toggle(TbKey, "Pinned", 0, "Keep it showing", "The same as double-clicking empty taskbar space: the bar stays, windows keep their normal space");
        Toggle(TbKey, "DoubleClickPin", 1, "Double-click empty taskbar space pins it");
        Toggle(TbKey, "Desktop", 1, "Keep it showing on the desktop", "It stays out while no window is open on the screen, or all are minimized");
        Slide(TbKey, "Back", 40, 0, 100, 5, "%", "Black tint", "While it auto-hides, not while pinned or on the desktop. 40% looks like a dark glass Start menu, 0 leaves the taskbar as it is");
        Section("Timing");
        Slide(TbKey, "HideDelay", 500, 0, 3000, 100, " ms", "Wait before hiding");
        Slide(TbKey, "RevealDelay", 0, 0, 1000, 50, " ms", "Wait before showing");
        Slide(TbKey, "SlideMs", 220, 50, 800, 10, " ms", "Slide time");
        Slide(TbKey, "PeekPx", 2, 1, 10, 1, " px", "Strip left at the edge", "Where you touch to bring it back");
        Section("Windows");
        Toggle(TbKey, "Reclaim", 1, "Windows use the space it leaves", "Maximized windows and snaps fill the screen while it is hidden");
        Toggle(TbKey, "FixSnap", 1, "Fix snapped windows", "Windows snapped with Win+arrows or the edges are moved to fill the freed space. Moved windows may drop out of Windows' snap group.");
    }

    void ZonesPage()
    {
        Title("Zones", "Win+arrows move the window between your zones, and Ctrl+Alt+1, 2, 3... go straight to one. Windows that touch are grouped by themselves, zones or not: point at the border between two for a bar to resize both (or swap them, with the button on its grip), click one and the other comes along. Zones are numbered left to right, then top to bottom.");
        Choose(ZoneKey, "Layout", 0, "Layout", "", "Halves", "Thirds", "Wide centre (25 / 50 / 25)", "Sidebar (30 / 70)", "Four corners", "My own");
        var box = new TextBox { MinWidth = 300, Text = Str(ZoneKey, "Custom", "0,0,50,100;50,0,100,50;50,50,100,100"), ToolTip = "left,top,right,bottom in percent; zones separated by ;" }; AutomationProperties.SetName(box, "My own layout");
        box.LostFocus += (_, _) => Set(ZoneKey, "Custom", box.Text);
        Row("My own layout", "left,top,right,bottom in percent, one zone after another separated by ;  (up to 9)", box);
        Slide(ZoneKey, "Gap", 0, 0, 40, 2, " px", "Space between windows");
        Toggle(ZoneKey, "Fill", 1, "Fill the space that is left", "A window put next to one you resized takes the rest of the screen, not just its zone");
    }

    void PickPage()
    {
        Title("Colour picker", "Press Win+Shift+C, point, click. The wheel zooms, arrow keys move one pixel, Esc cancels. If another app uses that shortcut, it's Ctrl+Alt+C.");
        var exe = utils.FirstOrDefault(u => u.Id == "picker")?.Path ?? "";
        Row("Pick a colour now", "", Btn("Pick", () => { if (exe != "") Run(exe, "--pick"); }, true));
        Choose(PickKey, "Format", 0, "Copy as", "", "HEX   #0A84FF", "RGB   rgb(10, 132, 255)", "HSL   hsl(210, 100%, 52%)");
        Section("Last colours"); var wrap = new WrapPanel(); var none = Dim("Colours you pick show here. Click one to copy its HEX code again."); Body.Children.Add(none);
        foreach (var c in Str(PickKey, "History", "").Split(',').Where(c => c.Length == 6 && c.All(Uri.IsHexDigit)))
        {
            var b = new Button { Width = 96, Height = 64, Margin = new Thickness(0, 8, 8, 0), Padding = new Thickness(0), HorizontalContentAlignment = HorizontalAlignment.Stretch, VerticalContentAlignment = VerticalAlignment.Stretch, Cursor = Cursors.Hand, ToolTip = "Copy #" + c };
            var p = new DockPanel(); var t = new TextBlock { Text = "#" + c, FontSize = 12, HorizontalAlignment = HorizontalAlignment.Center, Margin = new Thickness(0, 4, 0, 5) }; DockPanel.SetDock(t, Dock.Bottom); p.Children.Add(t);
            p.Children.Add(new Border { Background = new SolidColorBrush((Color)ColorConverter.ConvertFromString("#" + c)), CornerRadius = new CornerRadius(3, 3, 0, 0) }); b.Content = p; AutomationProperties.SetName(b, "Copy #" + c);
            b.Click += (_, _) => { try { Clipboard.SetText("#" + c); t.Text = "Copied"; } catch (ExternalException) { t.Text = "Try again"; } }; wrap.Children.Add(b);
        }
        Body.Children.Add(wrap);
        if (wrap.Children.Count > 0) { none.Text = "Click one to copy its HEX code again."; }
    }

    // --shot out.png [--page n]: a picture of a page, drawn beyond the edge of the screen (for checking the look)
    void ShowOffScreen(string file, int page)
    {
        WindowStartupLocation = WindowStartupLocation.Manual; Left = -20000; Top = 0; ShowInTaskbar = false; ShowActivated = false; Nav.SelectedIndex = page;
        ContentRendered += async (_, _) =>
        {
            await Task.Delay(400); Body.Measure(new Size(700, double.PositiveInfinity)); Height = Math.Min(2600, Body.ActualHeight + 90); await Task.Delay(300);
            Root.Background = (Brush)(TryFindResource("ApplicationBackgroundBrush") ?? new SolidColorBrush(Color.FromRgb(32, 32, 32)));
            var b = new RenderTargetBitmap((int)Root.ActualWidth, (int)Root.ActualHeight, 96, 96, PixelFormats.Pbgra32); b.Render(Root); var enc = new PngBitmapEncoder(); enc.Frames.Add(BitmapFrame.Create(b));
            using (var s = File.Create(file)) enc.Save(s); Close();
        };
    }
}
