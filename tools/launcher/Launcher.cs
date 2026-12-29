// Launcher for the Mario Super Sluggers recompilation: control bindings and game options, then Play.
// Windows Forms, C# 5 (built with the C# compiler that ships with Windows: see build-windows.ps1).
//
// Controls are kept in %APPDATA%\mss-recomp\controls.ini (the game reads it), options in
// %APPDATA%\mss-recomp\launcher.ini (passed to the game as RT_* environment variables). The list of
// actions and their defaults comes from the game itself (mss.exe --list-actions); controller inputs are
// captured by the game too (mss.exe --capture-pad), so the launcher sees exactly the devices it sees.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Windows.Forms;

class ActionInfo {
    public string Id, Group, Label;
    public List<string> Defaults = new List<string>();
    public List<string> Auto = new List<string>();   // the automatic controller layout (input.c, AUTO_PAD)
}

// one player's controls: mode, device, and their bindings (by action id)
class PlayerCfg {
    public string Mode = "off", Device = "none";
    public bool Nunchuk = false;
    public Dictionary<string, List<string>> Binds = new Dictionary<string, List<string>>(StringComparer.OrdinalIgnoreCase);
}

static class Names {
    static readonly Dictionary<string, string> Pad = new Dictionary<string, string> {
        {"a", "A / Cross"}, {"b", "B / Circle"}, {"x", "X / Square"}, {"y", "Y / Triangle"},
        {"back", "Back / Share"}, {"guide", "Guide / PS"}, {"start", "Start / Options"},
        {"ls", "Left stick click"}, {"rs", "Right stick click"}, {"lb", "LB / L1"}, {"rb", "RB / R1"},
        {"up", "D-pad up"}, {"down", "D-pad down"}, {"left", "D-pad left"}, {"right", "D-pad right"},
        {"lx-", "Left stick left"}, {"lx+", "Left stick right"}, {"ly-", "Left stick up"}, {"ly+", "Left stick down"},
        {"rx-", "Right stick left"}, {"rx+", "Right stick right"}, {"ry-", "Right stick up"}, {"ry+", "Right stick down"},
        {"lt", "LT / L2"}, {"rt", "RT / R2"}};

    // a binding as people read it
    public static string Pretty(string b) {
        if (b.StartsWith("pad:")) { string n; return "Controller " + (Pad.TryGetValue(b.Substring(4), out n) ? n : b.Substring(4)); }
        if (b.StartsWith("key:")) return b.Substring(4) + " key";
        if (b.StartsWith("mouse:")) return "Mouse " + b.Substring(6);
        if (b.StartsWith("joy:b")) return "Controller button " + b.Substring(5);
        if (b.StartsWith("joy:a")) return "Controller axis " + b.Substring(5);
        if (b.StartsWith("joy:h")) return "Controller hat " + b.Substring(5);
        return b;
    }

    // short, for the list
    static readonly Dictionary<string, string> Tiny = new Dictionary<string, string> {
        {"back", "Back"}, {"guide", "Guide"}, {"start", "Start"}, {"ls", "L stick click"}, {"rs", "R stick click"},
        {"up", "D-pad up"}, {"down", "D-pad down"}, {"left", "D-pad left"}, {"right", "D-pad right"},
        {"lx-", "L stick left"}, {"lx+", "L stick right"}, {"ly-", "L stick up"}, {"ly+", "L stick down"},
        {"rx-", "R stick left"}, {"rx+", "R stick right"}, {"ry-", "R stick up"}, {"ry+", "R stick down"}};
    public static string Short(string b) {
        if (b.StartsWith("pad:")) { string n, k = b.Substring(4); return Tiny.TryGetValue(k, out n) ? n : k.ToUpperInvariant(); }
        if (b.StartsWith("key:")) return "Key " + b.Substring(4);
        return Pretty(b);
    }

    // Windows Forms key -> SDL key name (what the game's bindings use); null if not bindable
    public static string SdlKey(Keys k) {
        if (k >= Keys.A && k <= Keys.Z) return k.ToString();
        if (k >= Keys.D0 && k <= Keys.D9) return ((int)(k - Keys.D0)).ToString();
        if (k >= Keys.F1 && k <= Keys.F12) return k.ToString();
        if (k >= Keys.NumPad0 && k <= Keys.NumPad9) return "Keypad " + (int)(k - Keys.NumPad0);
        switch (k) {
        case Keys.Space: return "Space";
        case Keys.Return: return "Return";
        case Keys.Back: return "Backspace";
        case Keys.Tab: return "Tab";
        case Keys.Up: return "Up";
        case Keys.Down: return "Down";
        case Keys.Left: return "Left";
        case Keys.Right: return "Right";
        case Keys.ShiftKey: case Keys.LShiftKey: return "Left Shift";
        case Keys.RShiftKey: return "Right Shift";
        case Keys.ControlKey: case Keys.LControlKey: return "Left Ctrl";
        case Keys.RControlKey: return "Right Ctrl";
        case Keys.Menu: case Keys.LMenu: return "Left Alt";
        case Keys.RMenu: return "Right Alt";
        case Keys.Insert: return "Insert";
        case Keys.Delete: return "Delete";
        case Keys.Home: return "Home";
        case Keys.End: return "End";
        case Keys.PageUp: return "PageUp";
        case Keys.PageDown: return "PageDown";
        case Keys.CapsLock: return "CapsLock";
        case Keys.OemMinus: return "-";
        case Keys.Oemplus: return "=";
        case Keys.OemOpenBrackets: return "[";
        case Keys.OemCloseBrackets: return "]";
        case Keys.OemSemicolon: return ";";
        case Keys.OemQuotes: return "'";
        case Keys.Oemcomma: return ",";
        case Keys.OemPeriod: return ".";
        case Keys.OemQuestion: return "/";
        case Keys.OemPipe: return "\\";
        case Keys.Oemtilde: return "`";
        case Keys.Add: return "Keypad +";
        case Keys.Subtract: return "Keypad -";
        case Keys.Multiply: return "Keypad *";
        case Keys.Divide: return "Keypad /";
        case Keys.Decimal: return "Keypad .";
        }
        return null;
    }
}

// "Press a key, mouse button or controller input": keys and mouse here, controllers via mss.exe --capture-pad
class CaptureDialog : Form {
    public string Result;
    Process pad;

    public CaptureDialog(string label, string game) {
        Text = "Set input";
        FormBorderStyle = FormBorderStyle.FixedDialog;
        StartPosition = FormStartPosition.CenterParent;
        MaximizeBox = MinimizeBox = false;
        ClientSize = new Size(Ui.S(440), Ui.S(170));
        BackColor = Ui.Card;
        KeyPreview = true;
        var l = new Label {
            Text = label + "\r\n\r\nPress a controller button, move a stick, press a key, or click a mouse button here.\r\n\r\nEsc cancels.",
            Dock = DockStyle.Fill, TextAlign = ContentAlignment.MiddleCenter, Font = new Font("Segoe UI", 10)
        };
        l.MouseDown += OnMouse;
        Controls.Add(l);
        MouseDown += OnMouse;
        try {
            var psi = new ProcessStartInfo(game, "--capture-pad") {
                UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true
            };
            pad = Process.Start(psi);
            var t = new Thread(() => {
                string s = pad.StandardOutput.ReadLine();
                if (!string.IsNullOrEmpty(s)) BeginInvoke(new Action(() => Done(s.Trim())));
            }) { IsBackground = true };
            t.Start();
        } catch (Exception) { pad = null; }
    }

    void Done(string b) { if (Result == null) { Result = b; DialogResult = DialogResult.OK; Close(); } }

    void OnMouse(object s, MouseEventArgs e) {
        switch (e.Button) {
        case MouseButtons.Left: Done("mouse:left"); break;
        case MouseButtons.Right: Done("mouse:right"); break;
        case MouseButtons.Middle: Done("mouse:middle"); break;
        case MouseButtons.XButton1: Done("mouse:x1"); break;
        case MouseButtons.XButton2: Done("mouse:x2"); break;
        }
    }

    protected override bool ProcessCmdKey(ref Message msg, Keys keyData) {
        Keys k = keyData & Keys.KeyCode;
        if (k == Keys.Escape) { DialogResult = DialogResult.Cancel; Close(); return true; }
        string n = Names.SdlKey(k);
        if (n != null) { Done("key:" + n); return true; }
        return base.ProcessCmdKey(ref msg, keyData);
    }

    protected override void OnFormClosed(FormClosedEventArgs e) {
        try { if (pad != null && !pad.HasExited) pad.Kill(); } catch (Exception) { }
        base.OnFormClosed(e);
    }
}

// A save file's picture (the drawing shown next to it on the file select screen): oekaki_0-2 in the
// save's data folder, one per file. 0x60-byte header, the drawing palette (16 x RGB565) at 0x40, a 256 x 256
// 4-bit image in the GameCube / Wii C4 layout (8 x 8 tiles, two pixels a byte) at 0x60, then the sum of
// every big-endian 32-bit word before it, then zeros to 0x8080.
static class Picture {
    public const int W = 256, H = 256, SIZE = 0x8080;
    static readonly ushort[] PAL = { 0x0020, 0x8C71, 0xEDF1, 0x6960, 0xB020, 0xDB21, 0xE700, 0x1CA0,
                                     0x12E0, 0x35B1, 0x051B, 0x0234, 0x286E, 0x894F, 0xE435, 0xEF7E };
    public static Color Pal(int i) {
        int v = PAL[i];
        return Color.FromArgb((v >> 11 & 31) * 255 / 31, (v >> 5 & 63) * 255 / 63, (v & 31) * 255 / 31);
    }

    // the image scaled to fill 256 x 256 (centred, the overflow cropped), in the 16 drawing colours;
    // idx: palette index per pixel
    public static Bitmap Convert(Image src, bool dither, out byte[] idx) {
        var bmp = new Bitmap(W, H);
        using (var g = Graphics.FromImage(bmp)) {
            g.Clear(Color.White);   // transparent parts: white (the blank drawing)
            g.InterpolationMode = System.Drawing.Drawing2D.InterpolationMode.HighQualityBicubic;
            float s = Math.Max((float)W / src.Width, (float)H / src.Height);
            float w = src.Width * s, h = src.Height * s;
            g.DrawImage(src, (W - w) / 2, (H - h) / 2, w, h);
        }
        var err = new float[W * H * 3];
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                Color c = bmp.GetPixel(x, y);
                err[(y * W + x) * 3] = c.R; err[(y * W + x) * 3 + 1] = c.G; err[(y * W + x) * 3 + 2] = c.B;
            }
        idx = new byte[W * H];
        var outb = new Bitmap(W, H);
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                int o = (y * W + x) * 3;
                float r = err[o], gg = err[o + 1], b = err[o + 2];
                int best = 0;
                float bd = float.MaxValue;
                for (int i = 0; i < 16; i++) {
                    Color p = Pal(i);
                    float dr = r - p.R, dg = gg - p.G, db = b - p.B;
                    float d = dr * dr * 0.3f + dg * dg * 0.59f + db * db * 0.11f;
                    if (d < bd) { bd = d; best = i; }
                }
                idx[y * W + x] = (byte)best;
                Color q = Pal(best);
                outb.SetPixel(x, y, q);
                if (!dither) continue;
                float[] e = { r - q.R, gg - q.G, b - q.B };   // Floyd-Steinberg
                for (int k = 0; k < 3; k++) {
                    if (x + 1 < W) err[o + 3 + k] += e[k] * 7 / 16;
                    if (y + 1 < H) {
                        int dn = o + W * 3;
                        if (x > 0) err[dn - 3 + k] += e[k] * 3 / 16;
                        err[dn + k] += e[k] * 5 / 16;
                        if (x + 1 < W) err[dn + 3 + k] += e[k] * 1 / 16;
                    }
                }
            }
        bmp.Dispose();
        return outb;
    }

    public static byte[] Encode(byte[] idx) {
        var d = new byte[SIZE];
        byte[] head = { 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x60, 0x00, 0x00, 0x00, 0x40, 0x01, 0x00, 0x01, 0x00,
                        0x01, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0x00, 0x10, 0x01, 0x00 };
        Array.Copy(head, d, head.Length);
        for (int i = 0; i < 16; i++) { d[0x40 + 2 * i] = (byte)(PAL[i] >> 8); d[0x41 + 2 * i] = (byte)PAL[i]; }
        int p = 0x60;
        for (int by = 0; by < H; by += 8)
            for (int bx = 0; bx < W; bx += 8)
                for (int y = 0; y < 8; y++)
                    for (int x = 0; x < 8; x += 2)
                        d[p++] = (byte)(idx[(by + y) * W + bx + x] << 4 | idx[(by + y) * W + bx + x + 1]);
        uint sum = 0;
        for (int i = 0; i < 0x8060; i += 4) sum += (uint)(d[i] << 24 | d[i + 1] << 16 | d[i + 2] << 8 | d[i + 3]);
        d[0x8060] = (byte)(sum >> 24); d[0x8061] = (byte)(sum >> 16); d[0x8062] = (byte)(sum >> 8); d[0x8063] = (byte)sum;
        return d;
    }

    // what a picture file holds now (null if it isn't one)
    public static Bitmap Decode(byte[] d) {
        if (d.Length < 0x8060 || d[7] != 0x60) return null;
        var pal = new Color[16];
        for (int i = 0; i < 16; i++) {
            int v = d[0x40 + 2 * i] << 8 | d[0x41 + 2 * i];
            pal[i] = Color.FromArgb((v >> 11 & 31) * 255 / 31, (v >> 5 & 63) * 255 / 63, (v & 31) * 255 / 31);
        }
        var bmp = new Bitmap(W, H);
        int p = 0x60;
        for (int by = 0; by < H; by += 8)
            for (int bx = 0; bx < W; bx += 8)
                for (int y = 0; y < 8; y++)
                    for (int x = 0; x < 8; x += 2) {
                        byte b = d[p++];
                        bmp.SetPixel(bx + x, by + y, pal[b >> 4]);
                        bmp.SetPixel(bx + x + 1, by + y, pal[b & 15]);
                    }
        return bmp;
    }
}

// "Save file picture...": pick one of your save's files, choose an image (the "Unlock everything" save has
// its own built-in picture: runtime/unlock_picture.h)
class PictureDialog : Form {
    readonly string data;
    ComboBox slotBox;
    CheckBox dither;
    PictureBox now, next;
    Label status;
    Image source;
    byte[] idx;

    public PictureDialog(string data) {
        this.data = data;
        Text = "Save file picture";
        FormBorderStyle = FormBorderStyle.FixedDialog;
        StartPosition = FormStartPosition.CenterParent;
        MaximizeBox = MinimizeBox = false;
        AutoSize = true;
        AutoSizeMode = AutoSizeMode.GrowAndShrink;
        Font = Ui.F(9.5f, false);
        BackColor = Ui.Card;
        var t = new TableLayoutPanel { AutoSize = true, ColumnCount = 2, Padding = new Padding(10) };
        slotBox = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList, Width = 256 };
        slotBox.Items.AddRange(new object[] { "File 1", "File 2", "File 3" });
        dither = new CheckBox { Text = "Dither (smoother for photos)", AutoSize = true };
        now = new PictureBox { Width = 256, Height = 256, BorderStyle = BorderStyle.FixedSingle };
        next = new PictureBox { Width = 256, Height = 256, BorderStyle = BorderStyle.FixedSingle };
        var choose = new FlatBtn("Choose image...");
        var apply = new FlatBtn("Use this picture", true);
        var close = new FlatBtn("Close") { DialogResult = DialogResult.Cancel };
        status = new Label { AutoSize = true, MaximumSize = new Size(530, 0) };
        t.Controls.Add(slotBox, 0, 0);
        t.Controls.Add(new Label { Text = "Now", AutoSize = true }, 0, 1);
        t.Controls.Add(new Label { Text = "New (the game's 16 drawing colours)", AutoSize = true }, 1, 1);
        t.Controls.Add(now, 0, 2);
        t.Controls.Add(next, 1, 2);
        var row = new FlowLayoutPanel { AutoSize = true };
        row.Controls.AddRange(new Control[] { choose, dither, apply, close });
        t.Controls.Add(row, 0, 3);
        t.SetColumnSpan(row, 2);
        t.Controls.Add(status, 0, 4);
        t.SetColumnSpan(status, 2);
        Controls.Add(t);
        CancelButton = close;
        slotBox.SelectedIndex = 0;
        slotBox.SelectedIndexChanged += (s, e) => ShowNow();
        dither.CheckedChanged += (s, e) => Preview();
        choose.Click += (s, e) => {
            using (var o = new OpenFileDialog { Filter = "Images (*.png;*.jpg;*.jpeg;*.bmp;*.gif)|*.png;*.jpg;*.jpeg;*.bmp;*.gif|All files (*.*)|*.*" }) {
                if (o.ShowDialog(this) != DialogResult.OK) return;
                try { source = Image.FromFile(o.FileName); } catch (Exception ex) { status.Text = "Couldn't open that image: " + ex.Message; return; }
                Preview();
            }
        };
        apply.Click += (s, e) => Apply();
        ShowNow();
    }

    string FilePath() {
        return Path.Combine(data, "nand", "title", "00010000", "524d4245", "data",
                            "oekaki_" + slotBox.SelectedIndex);
    }

    void ShowNow() {
        string f = FilePath();
        now.Image = null;
        if (!File.Exists(f)) { status.Text = "This file has no picture yet (make the save file in the game first)."; return; }
        try { now.Image = Picture.Decode(File.ReadAllBytes(f)); status.Text = ""; } catch (Exception ex) { status.Text = ex.Message; }
    }

    void Preview() {
        if (source == null) return;
        next.Image = Picture.Convert(source, dither.Checked, out idx);
    }

    void Apply() {
        if (idx == null) { status.Text = "Choose an image first."; return; }
        string f = FilePath();
        if (!File.Exists(f)) { ShowNow(); return; }
        try {
            // the picture before, outside the save folder (the game and netplay see everything in there)
            string bak = Path.Combine(data, "picture-backups");
            Directory.CreateDirectory(bak);
            bak = Path.Combine(bak, "file" + (slotBox.SelectedIndex + 1) + "-" +
                                    DateTime.Now.ToString("yyyyMMdd-HHmmss") + ".oekaki");
            File.Copy(f, bak, true);
            File.WriteAllBytes(f, Picture.Encode(idx));
            ShowNow();
            status.Text = "Done. The old picture is saved in " + bak + " (copy it back over " + Path.GetFileName(f) + " to undo).";
        } catch (Exception ex) { status.Text = "Couldn't write the picture: " + ex.Message; }
    }
}

class Launcher : Form {
    [DllImport("user32.dll")] static extern bool SetProcessDPIAware();

    readonly string dir = AppDomain.CurrentDomain.BaseDirectory;
    readonly string data = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "mss-recomp");
    string Game { get { return Path.Combine(dir, "mss.exe"); } }
    // the codes build: the game with the instructions of Gecko codes compiled in (made by the build when a
    // code needs it); the normal game (mss.exe) stays as it is
    string GeckoGame { get { return Path.Combine(dir, "mss-gecko.exe"); } }
    string ControlsFile { get { return Path.Combine(data, "controls.ini"); } }
    string OptionsFile { get { return Path.Combine(data, "launcher.ini"); } }

    readonly List<ActionInfo> actions = new List<ActionInfo>();
    readonly Dictionary<string, string> options = new Dictionary<string, string>();
    readonly PlayerCfg[] players = new PlayerCfg[4];
    int cur;   // the player shown in the Controls tab
    readonly List<PageView> pages = new List<PageView>();
    readonly List<NavItem> nav = new List<NavItem>();
    Panel content;
    readonly PlayerCard[] cards = new PlayerCard[4];
    BindList list;
    ComboBox modeBox, deviceBox;
    Toggle nunchukBox;
    Txt modeHelp, listTitle;
    FlatBtn autoBtn;
    bool filling;
    readonly SortedDictionary<int, string> pads = new SortedDictionary<int, string>();   // connected controllers by slot (WatchPads)
    static readonly string[] MODES = { "off", "pad", "wiimote", "real" };
    static readonly string[] MODE_LABELS = { "Not playing", "Controller buttons", "Emulated Wii Remote", "Real Wii Remote" };
    static bool Plays(PlayerCfg pc) { return pc.Mode == "pad" || pc.Mode == "wiimote"; }   // with inputs from the list
    static bool InMode(ActionInfo a, PlayerCfg pc) { return (a.Id.StartsWith("wm_") || a.Id.StartsWith("nc_")) == (pc.Mode == "wiimote"); }
    Toggle fullscreen, aspect43, interp, levels56, showLog, rumble, motion, texPacks, texDump, unlockAll;
    ComboBox scale, glyphs;
    static readonly string[] GLYPHS = { "auto", "xbox", "ps", "nintendo", "off" };   // RT_GLYPHS: the buttons shown in the game

    Launcher() {
        Text = "Mario Super Sluggers";
        try { Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch (Exception) { }   // the baseball (launcher.ico, built into the .exe)
        using (var g = CreateGraphics()) Ui.Scale = g.DpiX / 96f;
        float us;   // testing: MSS_UI_SCALE=1.5
        if (float.TryParse(Environment.GetEnvironmentVariable("MSS_UI_SCALE"), System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture, out us) && us > 0) Ui.Scale = us;
        AutoScaleMode = AutoScaleMode.None;   // (the controls scale themselves: Ui.S)
        Font = Ui.F(9.5f, false);
        BackColor = Ui.Page;
        var area = Screen.PrimaryScreen.WorkingArea;
        ClientSize = new Size(Math.Min(Ui.S(1040), area.Width - Ui.S(40)), Math.Min(Ui.S(720), area.Height - Ui.S(60)));
        MinimumSize = new Size(Ui.S(820), Ui.S(560));
        StartPosition = FormStartPosition.CenterScreen;
        Directory.CreateDirectory(data);
        LoadActions();
        LoadControls();
        LoadOptions();

        content = new Panel { Dock = DockStyle.Fill, BackColor = Ui.Page };
        var side = new Panel { Dock = DockStyle.Left, Width = Ui.S(212), BackColor = Ui.Side };
        AddPage(ControlsPage(), "Controllers");
        AddPage(GamePage(), "Game");
        AddPage(NetplayPage(), "Netplay");
        AddPage(ExtrasPage(), "Extras");
        AddPage(CheatsPage(), "Cheats");
        AddPage(CreditsPage(), "Credits");
        for (int i = nav.Count - 1; i >= 0; i--) { nav[i].TabIndex = i; side.Controls.Add(nav[i]); }   // (docked: the last one added is on top)
        var name = new Panel { Dock = DockStyle.Top, Height = Ui.S(84), BackColor = Ui.Side };
        name.Paint += (s, e) => {
            using (var f = Ui.F(14, true)) TextRenderer.DrawText(e.Graphics, "Super Sluggers", f, new Rectangle(Ui.S(22), Ui.S(18), name.Width - Ui.S(24), Ui.S(30)), Color.White, Ui.One);
            using (var f = Ui.F(9, false)) TextRenderer.DrawText(e.Graphics, "PC port", f, new Rectangle(Ui.S(23), Ui.S(46), name.Width - Ui.S(24), Ui.S(20)), Ui.SideText, Ui.One);
        };
        side.Controls.Add(name);
        var play = new FlatBtn("Play", true) { Font = Ui.F(13, true), Height = Ui.S(48), Dock = DockStyle.Bottom };
        play.Click += (s, e) => Play(null);
        var foot = new Panel { Dock = DockStyle.Bottom, Height = Ui.S(80), Padding = new Padding(Ui.S(16)), BackColor = Ui.Side };
        foot.Controls.Add(play);
        side.Controls.Add(foot);
        Controls.Add(content);
        if (NeedsRebuild()) Controls.Add(RebuildBar());
        Controls.Add(side);
        AcceptButton = play;
        Go(0);
        FormClosed += (s, e) => StopWatch();
        Shown += (s, e) => StartWatch();
    }

    void AddPage(PageView page, string label) {
        int i = pages.Count;
        page.Visible = false;
        content.Controls.Add(page);
        pages.Add(page);
        var n = new NavItem(label);
        n.Click += (s, e) => Go(i);
        nav.Add(n);
    }

    void Go(int i) {
        for (int k = 0; k < pages.Count; k++) { nav[k].On = k == i; if (k != i) pages[k].Visible = false; }
        pages[i].Visible = true;
        pages[i].BringToFront();
    }

    // is mss.exe older than the source it's built from? (updated files, but not built yet)
    bool NeedsRebuild() {
        if (Builder == null || !File.Exists(Game)) return false;
        if (actions.Count == 0) return false;
        bool auto = false;
        foreach (var a in actions) auto |= a.Auto.Count > 0;
        if (!auto) return true;   // a build from before the automatic layout
        try {
            var built = File.GetLastWriteTimeUtc(Game);
            foreach (string f in Directory.GetFiles(Path.Combine(Path.GetDirectoryName(Builder), "runtime"))) if (File.GetLastWriteTimeUtc(f) > built) return true;
        } catch (Exception) { }
        return false;
    }

    Panel RebuildBar() {
        var bar = new Panel { Dock = DockStyle.Top, Height = Ui.S(58), BackColor = Ui.Warn };
        var b = new FlatBtn("Rebuild now", true) { Margin = new Padding(0) };
        b.Click += (s, e) => Rebuild();
        var t = new Txt("The game's files were updated, but this copy hasn't been rebuilt yet. New features only work after a rebuild (a few minutes).", 9.5f, false, Ui.WarnInk);
        bar.Controls.AddRange(new Control[] { t, b });
        bar.Resize += (s, e) => {
            b.Location = new Point(bar.Width - b.Width - Ui.S(28), (bar.Height - b.Height) / 2);
            int w = b.Left - Ui.S(48), h = t.Fit(w);
            t.SetBounds(Ui.S(28), (bar.Height - h) / 2, w, h);
        };
        return bar;
    }

    // ---------------------------------------------------------------- controllers, live (mss.exe --watch-pads)

    Process watch;
    void StartWatch() {
        if (watch != null || actions.Count == 0 || actions[0].Auto.Count == 0) return;   // (an older mss.exe doesn't know it)
        try {
            var psi = new ProcessStartInfo(Game, "--watch-pads") { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true };
            var pr = watch = Process.Start(psi);
            pr.OutputDataReceived += (s, e) => {
                if (e.Data == null || e.Data.Length < 2) return;
                string[] f = e.Data.TrimEnd('\r').Split('\t');
                try { BeginInvoke(new Action(() => { if (watch == pr) OnPad(f); })); } catch (InvalidOperationException) { }
            };
            pr.ErrorDataReceived += (s, e) => { };
            pr.BeginOutputReadLine();
            pr.BeginErrorReadLine();
        } catch (Exception) { watch = null; }
    }
    void StopWatch() {
        var pr = watch;
        watch = null;
        if (pr != null) try { if (!pr.HasExited) pr.Kill(); } catch (Exception) { }
        foreach (string b in new List<string>(list.Pressed)) list.Lit(b, false);
    }
    void OnPad(string[] f) {
        int slot;
        if (f.Length < 2 || !int.TryParse(f[1], out slot)) return;
        if (f[0] == "pad" && f.Length > 2) { pads[slot] = f[2]; ShowPlayer(); }
        else if (f[0] == "gone") { pads.Remove(slot); ShowPlayer(); }
        else if (f.Length > 2) {
            string d = players[cur].Device;   // the shown player's controllers light up the list
            if (f[0] == "up" || d == "auto" || d == "any" || d == "controller" + slot) list.Lit(f[2], f[0] == "down");
        }
    }

    // ---------------------------------------------------------------- actions and bindings

    void LoadActions() {
        string output = "";
        try {
            var psi = new ProcessStartInfo(Game, "--list-actions") { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true };
            using (var p = Process.Start(psi)) { output = p.StandardOutput.ReadToEnd(); p.WaitForExit(); }
        } catch (Exception ex) {
            MessageBox.Show("Couldn't run mss.exe next to the launcher:\r\n" + ex.Message, Text, MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
        foreach (string line in output.Split('\n')) {
            string[] f = line.TrimEnd('\r').Split('\t');
            if (f.Length < 4) continue;
            var a = new ActionInfo { Id = f[0], Group = f[1], Label = f[2] };
            a.Defaults = SplitBindings(f[3]);
            if (f.Length > 4) a.Auto = SplitBindings(f[4]);
            actions.Add(a);
        }
    }

    static List<string> SplitBindings(string s) {
        var r = new List<string>();
        foreach (string b in s.Split(',')) if (b.Trim().Length > 0) r.Add(b.Trim());
        return r;
    }

    PlayerCfg NewPlayer(int i) {
        var pc = new PlayerCfg { Mode = "pad", Device = "auto" };
        foreach (var a in actions) pc.Binds[a.Id] = new List<string>(a.Defaults);
        return pc;
    }

    static bool IsPad(string b) { return b.StartsWith("pad:") || b.StartsWith("joy:"); }

    // before the first change to the automatic layout: write it out as this player's own bindings, so the rest stays as it is
    void OwnLayout(PlayerCfg pc) {
        if (!IsAuto(pc)) return;
        foreach (var a in actions) {
            if (!InMode(a, pc)) continue;
            List<string> l;
            if (!pc.Binds.TryGetValue(a.Id, out l)) pc.Binds[a.Id] = l = new List<string>();
            foreach (string b in a.Auto) if (!l.Contains(b)) l.Add(b);
        }
        if (pc.Mode == "wiimote") pc.Nunchuk = true;
    }

    List<string> Binds(ActionInfo a) {
        List<string> l;
        if (!players[cur].Binds.TryGetValue(a.Id, out l)) { l = new List<string>(a.Defaults); players[cur].Binds[a.Id] = l; }
        return l;
    }

    // no controller input bound: the game gives this player the automatic controller layout (as input.c decides it)
    bool IsAuto(PlayerCfg pc) {
        if (!Plays(pc)) return false;
        foreach (var a in actions) {
            List<string> l;
            if (!InMode(a, pc) || !pc.Binds.TryGetValue(a.Id, out l)) continue;
            foreach (string b in l) if (IsPad(b)) return false;
        }
        return true;
    }

    void LoadControls() {
        for (int i = 0; i < 4; i++) players[i] = NewPlayer(i);
        if (!File.Exists(ControlsFile)) return;
        int pl = 0, version = 1;   // lines before any [Player n] section (older files) are player 1's
        foreach (string raw in File.ReadAllLines(ControlsFile)) {
            string line = raw.Trim();
            if (line.StartsWith("#") || line.Length == 0) continue;
            if (line.StartsWith("[")) {
                int n;
                if (line.StartsWith("[Player ") && int.TryParse(line.Substring(8).TrimEnd(']'), out n) && n >= 1 && n <= 4) pl = n - 1;
                continue;
            }
            int eq = line.IndexOf('=');
            if (eq < 0) continue;
            string id = line.Substring(0, eq).Trim(), v = line.Substring(eq + 1).Trim();
            if (id == "version") { int.TryParse(v, out version); continue; }
            if (id == "mode") { players[pl].Mode = v == "off" || v == "real" || v == "pad" ? v : "wiimote"; continue; }   // (the removed "context" / "gamepad": an emulated remote)
            if (id == "device") { players[pl].Device = v; continue; }
            if (id == "nunchuk") { players[pl].Nunchuk = v != "0"; continue; }
            foreach (var a in actions) if (string.Equals(a.Id, id, StringComparison.OrdinalIgnoreCase)) players[pl].Binds[a.Id] = SplitBindings(v);
        }
        if (version >= 3) return;
        // a file from before controllers were set up automatically: players nobody had set up become automatic
        for (int i = 0; i < 4 && version < 2; i++) {
            bool bound = false;
            foreach (var l in players[i].Binds.Values) bound |= l.Count > 0;
            if (!bound && (i == 0 ? players[i].Mode == "wiimote" && players[i].Device == "any" : players[i].Mode == "off")) players[i] = NewPlayer(i);
        }
        // ... and from before the button controls: everybody gets those (their Wii Remote inputs stay, under "Emulated Wii Remote")
        foreach (var p in players) if (p.Mode == "wiimote") p.Mode = "pad";
        if (actions.Count > 0) SaveControls();
    }

    void SaveControls() {
        var sb = new StringBuilder();
        sb.AppendLine("# Mario Super Sluggers controls (written by the launcher): action = bindings, separated by commas.");
        sb.AppendLine("# key:<SDL key name>, mouse:left/right/middle/x1/x2, pad:<a b x y back guide start ls rs lb rb up down left right");
        sb.AppendLine("#   lx+ lx- ly+ ly- rx+ rx- ry+ ry- lt rt>, joy:b<n> joy:a<n>+/- joy:h<n>up/down/left/right. Delete the file to start over.");
        sb.AppendLine("# Each player: mode = off / pad (button controls) / wiimote (emulated) / real, device = auto / any / keyboard / controller1-4 / wiimote1-4.");
        sb.AppendLine("version = 3");
        for (int i = 0; i < 4; i++) {
            var pc = players[i];
            sb.AppendLine();
            sb.AppendLine("[Player " + (i + 1) + "]");
            sb.AppendLine("mode = " + pc.Mode);
            sb.AppendLine("device = " + pc.Device);
            sb.AppendLine("nunchuk = " + (pc.Nunchuk ? "1" : "0"));
            string group = null;
            foreach (var a in actions) {
                if (a.Group != group) { group = a.Group; sb.AppendLine(); sb.AppendLine("# " + group); }
                List<string> l;
                if (!pc.Binds.TryGetValue(a.Id, out l)) l = a.Defaults;
                sb.AppendLine(a.Id + " = " + string.Join(", ", l));
            }
        }
        File.WriteAllText(ControlsFile, sb.ToString());
    }

    // the device choices for a mode: (value in controls.ini, label)
    List<KeyValuePair<string, string>> Devices(string mode) {
        var l = new List<KeyValuePair<string, string>>();
        if (mode == "real") {
            for (int i = 1; i <= 4; i++) l.Add(new KeyValuePair<string, string>("wiimote" + i, "Wii Remote " + i + " (paired in Windows)"));
            return l;
        }
        l.Add(new KeyValuePair<string, string>("auto", "Automatic (recommended)"));
        l.Add(new KeyValuePair<string, string>("any", "Everything (keyboard, mouse, all controllers)"));
        l.Add(new KeyValuePair<string, string>("keyboard", "Keyboard and mouse"));
        for (int i = 1; i <= 4; i++)
            l.Add(new KeyValuePair<string, string>("controller" + i, "Controller " + i + (pads.ContainsKey(i) ? ": " + pads[i] : " (not connected)")));
        return l;
    }

    // is a controller there for player i? The automatic players get the ones nobody picked, in order
    string PadFor(int i, out bool here) {
        here = false;
        var pc = players[i];
        string name;
        int slot;
        if (pc.Mode == "off") return "Not playing";
        if (pc.Mode == "real") { here = true; return "Real Wii Remote"; }
        if (pc.Device == "keyboard") { here = true; return "Keyboard and mouse"; }
        if (pc.Device == "any") { here = true; return "Keyboard, mouse and every controller"; }
        if (pc.Device.StartsWith("controller") && int.TryParse(pc.Device.Substring(10), out slot)) {
            here = pads.TryGetValue(slot, out name);
            return here ? name : "Controller " + slot + " isn't connected";
        }
        int nth = 0;
        for (int k = 0; k < i; k++) if (Plays(players[k]) && players[k].Device == "auto") nth++;
        foreach (var kv in pads) {
            bool taken = false;
            foreach (var o in players) taken |= Plays(o) && (o.Device == "any" || o.Device == "controller" + kv.Key);
            if (!taken && nth-- == 0) { here = true; return kv.Value; }
        }
        return i == 0 ? "Connect a controller to play" : "Joins when a controller connects";
    }

    void ShowPlayer() {
        filling = true;
        var pc = players[cur];
        for (int i = 0; i < 4; i++) {
            bool here;
            cards[i].Status = PadFor(i, out here);
            cards[i].Live = here;
            cards[i].On = i == cur;
            cards[i].Invalidate();
        }
        int m = Array.IndexOf(MODES, pc.Mode);
        modeBox.SelectedIndex = m < 0 ? 1 : m;
        var devs = Devices(pc.Mode);
        deviceBox.Items.Clear();
        int sel = -1;
        for (int i = 0; i < devs.Count; i++) { deviceBox.Items.Add(devs[i].Value); if (devs[i].Key == pc.Device) sel = i; }
        if (sel < 0) { sel = pc.Mode == "real" ? cur : 0; pc.Device = devs[sel].Key; }
        deviceBox.SelectedIndex = sel;
        deviceBox.Enabled = pc.Mode != "off";
        bool auto = IsAuto(pc) && pc.Device != "keyboard";
        nunchukBox.Checked = pc.Nunchuk || auto;
        nunchukBox.Parent.Visible = motion.Parent.Visible = pc.Mode == "wiimote";
        glyphs.Parent.Visible = pc.Mode == "pad";
        nunchukBox.Enabled = pc.Mode == "wiimote" && !auto;
        listTitle.Text = "Player " + (cur + 1) + (!Plays(pc) ? "" : auto ? ": automatic layout" : ": your own layout");
        modeHelp.Text =
            Plays(pc) ? (auto ? "Ready to play. Change any input you like: the rest stays as it is." :
                                           "\"Use automatic layout\" puts the controller back to the standard setup.") :
            pc.Mode == "real" ? "Pair the Wii Remote in Windows first: Settings > Bluetooth & devices > Add device > Bluetooth, then press the red sync button " +
                                "under the battery cover (or 1 and 2) and pick Nintendo RVL-CNT-01. A sensor bar is needed for pointing." :
            "This player isn't playing.";
        autoBtn.Enabled = !(auto && pc.Device == "auto");
        filling = false;
        FillList();
        if (pages.Count > 0) pages[0].Arrange();
    }

    // the Controllers page: the players and settings on top, the list takes the rest
    class ControlsView : PageView {
        public Control[] Cards;
        public Control Options, Head, Help, List, Buttons;
        public ControlsView() : base("Controllers", "Connect a controller and it's ready. In the game, players join in the order they first use their controller.") { AutoScroll = false; }
        public override void Arrange() {
            if (!IsHandleCreated || Buttons == null) return;
            int m = Ui.S(28), w = ClientSize.Width - 2 * m, y = Ui.S(22), gap = Ui.S(10);
            if (w < Ui.S(100)) return;
            Body.SetBounds(m, y, w, Body.Fit(w));
            y = Body.Bottom + Ui.S(14);
            int cw = (w - 3 * gap) / 4;
            for (int i = 0; i < 4; i++) Cards[i].SetBounds(m + i * (cw + gap), y, cw, Ui.S(80));
            y += Ui.S(80) + Ui.S(14);
            y += Ui.Place(Options, m, y, w) + Ui.S(10);
            y += Ui.Place(Head, m, y, w);
            y += Ui.Place(Help, m, y, w) + Ui.S(8);
            int bh = Buttons.GetPreferredSize(new Size(w, 0)).Height;
            Buttons.SetBounds(m, ClientSize.Height - bh - Ui.S(14), w, bh);
            List.SetBounds(m, y, w, Math.Max(Ui.S(40), Buttons.Top - Ui.S(10) - y));
        }
    }

    static ComboBox Drop(int width) { return new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList, Width = Ui.S(width), DropDownWidth = Ui.S(Math.Max(width, 300)), FlatStyle = FlatStyle.System, Font = Ui.F(9.5f, false) }; }
    static FlowLayoutPanel Row(params Control[] cs) {
        var f = new FlowLayoutPanel { BackColor = Color.Transparent, Margin = new Padding(0), WrapContents = true };
        f.Controls.AddRange(cs);
        return f;
    }
    static Label Lbl(string text) { return new Label { Text = text, AutoSize = true, ForeColor = Ui.Muted, BackColor = Color.Transparent, Margin = new Padding(0, Ui.S(6), Ui.S(8), 0) }; }

    // a label that stays with its control when the line wraps
    static Control Pair(string text, Control c) {
        var f = Row(Lbl(text), c);
        f.AutoSize = true; f.AutoSizeMode = AutoSizeMode.GrowAndShrink; f.WrapContents = false;
        return f;
    }

    PageView ControlsPage() {
        var page = new ControlsView();
        for (int i = 0; i < 4; i++) {
            int n = i;
            cards[i] = new PlayerCard(i + 1);
            cards[i].Click += (s, e) => { cards[n].Focus(); cur = n; ShowPlayer(); };
            page.Controls.Add(cards[i]);
        }
        modeBox = Drop(175);
        modeBox.Items.AddRange(MODE_LABELS);
        deviceBox = Drop(200);
        nunchukBox = new Toggle(false) { AccessibleName = "Nunchuk" };
        // input.c: DualShock 4 / DualSense / Switch Pro / Joy-Con motion as the Wii Remote's (swings, gyro pointer)
        motion = new Toggle(Opt("motion", "0") == "1") { AccessibleName = "Motion controls" };
        glyphs = Drop(110);
        glyphs.Items.AddRange(new object[] { "Automatic", "Xbox", "PlayStation", "Nintendo", "Wii Remote" });
        glyphs.SelectedIndex = Math.Max(0, Array.IndexOf(GLYPHS, Opt("glyphs", "auto")));
        glyphs.SelectedIndexChanged += (s, e) => { if (!filling) SaveOptions(); };
        glyphs.Margin = new Padding(0, Ui.S(2), 0, Ui.S(4));
        var tip = new ToolTip();
        tip.SetToolTip(glyphs, "The button names the game shows on the screen. Pick Nintendo if A and B are the other way round on your controller");
        tip.SetToolTip(motion, "Swing and point by moving a DualShock 4, DualSense, Pro Controller or Joy-Con");
        tip.SetToolTip(nunchukBox, "Play as a Wii Remote with a Nunchuk (always on with the automatic layout)");
        foreach (Control c in new Control[] { modeBox, deviceBox }) c.Margin = new Padding(0, Ui.S(2), Ui.S(18), Ui.S(4));
        foreach (Control c in new Control[] { nunchukBox, motion }) c.Margin = new Padding(0, Ui.S(3), Ui.S(18), Ui.S(4));
        var opts = Row(Pair("Plays with", modeBox), Pair("Device", deviceBox), Pair("Nunchuk", nunchukBox), Pair("Motion", motion), Pair("Buttons shown", glyphs));
        listTitle = new Txt("", 11, true, Ui.Ink);
        modeHelp = new Txt("", 9.5f, false, Ui.Muted);
        modeBox.SelectedIndexChanged += (s, e) => { if (filling) return; players[cur].Mode = MODES[modeBox.SelectedIndex]; if (Plays(players[cur])) players[cur].Device = "auto"; ShowPlayer(); SaveControls(); };
        deviceBox.SelectedIndexChanged += (s, e) => { if (filling || deviceBox.SelectedIndex < 0) return; players[cur].Device = Devices(players[cur].Mode)[deviceBox.SelectedIndex].Key; ShowPlayer(); SaveControls(); };
        nunchukBox.CheckedChanged += (s, e) => { if (filling) return; players[cur].Nunchuk = nunchukBox.Checked; SaveControls(); };
        list = new BindList { AccessibleName = "Inputs" };
        list.DoubleClick += (s, e) => SetInput(true);
        list.MouseUp += (s, e) => {
            if (e.Button != MouseButtons.Right) return;
            int i = list.IndexFromPoint(e.Location);
            if (i >= 0) list.SelectedIndex = i;
            if (Selected != null) ActionMenu().Show(list, e.Location);
        };
        list.KeyDown += (s, e) => { if (e.KeyCode == Keys.Delete) ClearSelected(); };
        var change = new FlatBtn("Change...", true);
        change.Click += (s, e) => SetInput(true);
        var add = new FlatBtn("Add another...");
        add.Click += (s, e) => SetInput(false);
        var clear = new FlatBtn("Remove");
        clear.Click += (s, e) => ClearSelected();
        autoBtn = new FlatBtn("Use automatic layout");
        autoBtn.Click += (s, e) => {
            if (!IsAuto(players[cur]) && MessageBox.Show(this, "Put Player " + (cur + 1) + "'s controller back to the automatic layout? Keyboard and mouse inputs stay.", Text, MessageBoxButtons.YesNo) != DialogResult.Yes) return;
            var pc = players[cur];
            if (!Plays(pc)) pc.Mode = "pad";
            pc.Device = "auto"; pc.Nunchuk = false;
            foreach (var a in actions) { List<string> l; if (InMode(a, pc) && pc.Binds.TryGetValue(a.Id, out l)) l.RemoveAll(IsPad); }
            ShowPlayer();
            SaveControls();
        };
        var buttons = Row(change, add, clear, autoBtn);
        page.Controls.AddRange(new Control[] { opts, listTitle, modeHelp, list, buttons });
        page.Cards = cards; page.Options = opts; page.Head = listTitle; page.Help = modeHelp; page.List = list; page.Buttons = buttons;
        ShowPlayer();
        return page;
    }

    // what the Wii's inputs do, in the words of somebody playing
    static readonly Dictionary<string, string[]> PLAIN = new Dictionary<string, string[]> {
        {"wm_a", new[] { "A", "OK in menus" }}, {"wm_b", new[] { "B", "back in menus" }}, {"wm_plus", new[] { "Pause", "Plus" }},
        {"wm_minus", new[] { "Minus", null }}, {"wm_rotate", new[] { "Turn the D-pad sideways", null }},
        {"wm_charge", new[] { "Pitch or swing", "hold to charge, let go" }}, {"wm_throw", new[] { "Quick swing, throw", "Pitch Down" }},
        {"wm_shake", new[] { "Dash", "Shake" }}, {"wm_swing", new[] { "Side swing", "Swing motion" }}, {"wm_pitch_up", new[] { "Wind up only", "Pitch Up" }},
        {"nc_up", new[] { "Move up", "Nunchuk stick" }}, {"nc_down", new[] { "Move down", "Nunchuk stick" }},
        {"nc_left", new[] { "Move left", "Nunchuk stick" }}, {"nc_right", new[] { "Move right", "Nunchuk stick" }}};
    static readonly string[][] GROUPS = { new[] { "Motion", "Swing, pitch and motion" }, new[] { "Nunchuk", "Movement (Nunchuk)" },
                                          new[] { "Wiimote Buttons", "Buttons" }, new[] { "Pointer", "Pointer" } };
    static readonly string[] PAD_GROUPS = { "Batting", "Pitching", "Fielding", "Running", "Moving and aiming", "Pointer", "Menus", "Minigames and close plays" };

    void FillList() {
        int sel = list.SelectedIndex, top = list.TopIndex;
        list.BeginUpdate();
        list.Items.Clear();
        bool auto = IsAuto(players[cur]) && players[cur].Device != "keyboard";
        if (players[cur].Mode == "pad")
            foreach (string g in PAD_GROUPS) {
                list.Items.Add(new BindRow { Heading = g });
                foreach (var a in actions) {
                    if (a.Group != g || !InMode(a, players[cur])) continue;
                    int p = a.Label.IndexOf(" (");   // "Swing (hold to charge)": the name, a note
                    var row = new BindRow { Name = p > 0 ? a.Label.Substring(0, p) : a.Label, Note = p > 0 ? a.Label.Substring(p + 2).TrimEnd(')') : null, Action = a };
                    if (auto) row.Keys.AddRange(a.Auto);
                    foreach (string b in Binds(a)) if (!row.Keys.Contains(b)) row.Keys.Add(b);
                    foreach (string b in row.Keys) row.Chips.Add(Names.Short(b));
                    list.Items.Add(row);
                }
            }
        else if (players[cur].Mode == "wiimote")
            foreach (var g in GROUPS) {
                list.Items.Add(new BindRow { Heading = g[1] });
                var unset = new List<BindRow>();   // after the ones that do something
                foreach (string id in new[] { "wm_charge", "wm_throw", "wm_shake", null }) foreach (var a in actions) {
                    if (a.Group != g[0] || !InMode(a, players[cur]) || (id != null ? a.Id != id : a.Id == "wm_charge" || a.Id == "wm_throw" || a.Id == "wm_shake")) continue;
                    string[] plain;
                    if (!PLAIN.TryGetValue(a.Id, out plain)) plain = new[] { a.Label, null };
                    var row = new BindRow { Name = plain[0], Note = plain[1], Action = a };
                    if (auto) row.Keys.AddRange(a.Auto);
                    foreach (string b in Binds(a)) if (!row.Keys.Contains(b)) row.Keys.Add(b);
                    foreach (string b in row.Keys) row.Chips.Add(Names.Short(b));
                    if (row.Keys.Count > 0) list.Items.Add(row); else unset.Add(row);
                }
                list.Items.AddRange(unset.ToArray());
            }
        list.EndUpdate();
        if (sel >= 0 && sel < list.Items.Count) { list.SelectedIndex = sel; list.TopIndex = top; }
    }

    ActionInfo Selected { get { return list.SelectedItem != null ? ((BindRow)list.SelectedItem).Action : null; } }

    // asks for an input for the selected action. replace: instead of what it has of that kind (controller, or keyboard and mouse)
    void SetInput(bool replace) {
        var a = Selected;
        if (a == null) { modeHelp.Text = "Pick an input in the list first."; return; }
        string got = null;
        StopWatch();
        using (var d = new CaptureDialog(((BindRow)list.SelectedItem).Name, Game)) if (d.ShowDialog(this) == DialogResult.OK) got = d.Result;
        StartWatch();
        if (got == null) return;
        if (IsPad(got)) OwnLayout(players[cur]);
        if (replace) Binds(a).RemoveAll(b => IsPad(b) == IsPad(got));
        if (!Binds(a).Contains(got)) Binds(a).Add(got);
        ShowPlayer();
        SaveControls();
    }

    void ClearSelected() {
        var a = Selected;
        if (a == null) return;
        if (a.Auto.Count > 0) OwnLayout(players[cur]);
        Binds(a).Clear();
        ShowPlayer();
        SaveControls();
    }

    ContextMenuStrip ActionMenu() {
        var row = (BindRow)list.SelectedItem;
        var a = row.Action;
        var m = new ContextMenuStrip();
        m.Items.Add("Change...", null, (s, e) => SetInput(true));
        m.Items.Add("Add another...", null, (s, e) => SetInput(false));
        if (row.Keys.Count > 0) m.Items.Add(new ToolStripSeparator());
        foreach (string b in row.Keys) {
            string bb = b;
            m.Items.Add("Remove " + Names.Pretty(b), null, (s, e) => { if (IsPad(bb)) OwnLayout(players[cur]); Binds(a).Remove(bb); ShowPlayer(); SaveControls(); });
        }
        return m;
    }

    // ---------------------------------------------------------------- game options

    void LoadOptions() {
        if (!File.Exists(OptionsFile)) return;
        foreach (string line in File.ReadAllLines(OptionsFile)) {
            int eq = line.IndexOf('=');
            if (eq > 0) options[line.Substring(0, eq).Trim()] = line.Substring(eq + 1).Trim();
        }
    }
    string Opt(string k, string def) { string v; return options.TryGetValue(k, out v) ? v : def; }

    void SaveOptions() {
        options["fullscreen"] = fullscreen.Checked ? "1" : "0";
        options["aspect43"] = aspect43.Checked ? "1" : "0";
        options["levels56"] = levels56.Checked ? "1" : "0";
        options["interp"] = interp.Checked ? "1" : "0";
        options["scale"] = scale.SelectedIndex <= 0 ? "auto" : scale.SelectedIndex.ToString();
        options["showlog"] = showLog.Checked ? "1" : "0";
        options["rumble"] = rumble.Checked ? "1" : "0";
        options["glyphs"] = GLYPHS[Math.Max(0, glyphs.SelectedIndex)];
        options["motion"] = motion.Checked ? "1" : "0";
        options["unlockall"] = unlockAll.Checked ? "1" : "0";
        options["texpacks"] = texPacks.Checked ? "1" : "0";
        options["texdump"] = texDump.Checked ? "1" : "0";
        var sb = new StringBuilder();
        foreach (var kv in options) sb.AppendLine(kv.Key + " = " + kv.Value);
        File.WriteAllText(OptionsFile, sb.ToString());
    }

    PageView GamePage() {
        var page = new PageView("Game", "Picture, feedback and your files.");
        fullscreen = new Toggle(Opt("fullscreen", "0") == "1");
        aspect43 = new Toggle(Opt("aspect43", "0") == "1");
        scale = Drop(240);
        scale.Items.Add("Automatic (matches the window)");
        for (int i = 1; i <= 6; i++) scale.Items.Add(i + "x (" + (528 * i) + " lines)");
        int si;
        scale.SelectedIndex = int.TryParse(Opt("scale", "auto"), out si) && si >= 1 && si <= 6 ? si : 0;
        // frame interpolation (gfx.c): an in-between frame from each pair of the game's 60, for 120 Hz screens
        interp = new Toggle(Opt("interp", "0") == "1");
        rumble = new Toggle(Opt("rumble", "1") == "1");
        showLog = new Toggle(Opt("showlog", "0") == "1");
        var saves = new FlatBtn("Saves");
        saves.Click += (s, e) => OpenFolder(Path.Combine(data, "nand"));
        var mods = new FlatBtn("Mods");
        mods.Click += (s, e) => OpenFolder(Path.Combine(data, "mods"));
        var log = new FlatBtn("Last log");
        log.Click += (s, e) => { string f = Path.Combine(data, "mss.log"); if (File.Exists(f)) Process.Start("notepad.exe", "\"" + f + "\""); };
        var picture = new FlatBtn("Save file picture...");
        picture.Click += (s, e) => { using (var d = new PictureDialog(data)) d.ShowDialog(this); };
        page.Body.Add(
            new CardBox("Picture").Add(
                new Setting("Fullscreen", "Alt+Enter or F11 switches while playing", fullscreen),
                new Setting("4:3 picture", "Instead of widescreen", aspect43),
                new Setting("Internal resolution", "Higher is sharper and needs a faster graphics card", scale),
                new Setting("120 FPS interpolation", "Experimental, for 120 Hz screens. Not used in netplay", interp)),
            new CardBox("Feedback").Add(
                new Setting("Controller rumble", null, rumble),
                new Setting("Show the log window", "For troubleshooting", showLog)),
            new CardBox("Your files").Add(Row(saves, picture, mods, log)));
        return page;
    }

    // ---------------------------------------------------------------- extras

    PageView ExtrasPage() {
        var page = new PageView("Extras", "Unlocks, tougher opponents and texture packs.");
        // CPU levels 5 and 6 from Slugout (tools/setup.py --slugout compiles them in; build\slugout has their game)
        bool have56 = File.Exists(Path.Combine(dir, "slugout", "main.dol"));
        levels56 = new Toggle(have56 && Opt("levels56", "0") == "1") { Enabled = have56 };
        texPacks = new Toggle(Opt("texpacks", "1") == "1");
        texDump = new Toggle(Opt("texdump", "0") == "1");
        unlockAll = new Toggle(Opt("unlockall", "0") == "1");
        var textures = new FlatBtn("Open textures folder");
        textures.Click += (s, e) => OpenFolder(Path.Combine(data, "textures"));
        page.Body.Add(
            new CardBox("Gameplay").Add(
                new Setting("Unlock everything", "All characters, star players, stadiums and night games. Uses its own save: yours stays as it is", unlockAll),
                new Setting("CPU levels 5 and 6", have56 ? "From Slugout" : "From Slugout. Not in this build", levels56)),
            new CardBox("Textures").Add(
                new Setting("Use texture packs", "From the textures folder", texPacks),
                new Setting("Dump the game's textures", "For making packs", texDump),
                Row(textures)));
        return page;
    }

    // ---------------------------------------------------------------- netplay

    TextBox hostPort, joinAddr;
    ComboBox netPlayers, netDelay;
    Txt netStatus;
    FlatBtn netCancel;
    Process waiting;   // a netplay session still being set up
    bool closeHooked;

    PageView NetplayPage() {
        var page = new PageView("Netplay", "Play with friends online or on your network (experimental). Everyone needs this same version and the USA disc.");
        hostPort = new TextBox { Text = Opt("netport", "7700"), Width = Ui.S(70), BorderStyle = BorderStyle.FixedSingle, Font = Ui.F(10.5f, false), Margin = new Padding(0, Ui.S(4), Ui.S(14), 0), AccessibleName = "UDP port" };
        netPlayers = Drop(110);
        netPlayers.Margin = new Padding(0, Ui.S(4), Ui.S(14), 0);
        netPlayers.Items.AddRange(new object[] { "2 players", "3 players", "4 players" });
        int np;
        netPlayers.SelectedIndex = int.TryParse(Opt("netplayers", "2"), out np) && np >= 2 && np <= 4 ? np - 2 : 0;
        var host = new FlatBtn("Host", true);
        host.Click += (s, e) => StartNet(true);
        joinAddr = new TextBox { Text = Opt("netjoin", ""), Width = Ui.S(240), BorderStyle = BorderStyle.FixedSingle, Font = Ui.F(10.5f, false), Margin = new Padding(0, Ui.S(4), Ui.S(14), 0), AccessibleName = "Host address and port" };
        var join = new FlatBtn("Join", true);
        join.Click += (s, e) => StartNet(false);
        netDelay = Drop(240);
        netDelay.Items.Add("Automatic (from the connection)");
        for (int i = 1; i <= 8; i++) netDelay.Items.Add(i + " frame" + (i > 1 ? "s" : "") + " (" + Math.Round(i * 16.683) + " ms)");
        int nd;
        netDelay.SelectedIndex = int.TryParse(Opt("netdelay", "0"), out nd) && nd >= 0 && nd <= 8 ? nd : 0;
        netStatus = new Txt("", 10, true, Ui.Ink);
        netCancel = new FlatBtn("Cancel");
        netCancel.Click += (s, e) => { try { if (waiting != null && !waiting.HasExited) waiting.Kill(); } catch (Exception) { } };
        Ui.Show(netCancel, false);
        // frame interpolation can't smooth netplay (the game runs in its deterministic mode there) and would
        // only cost time on the game's thread, so it is left off for netplay games
        var interpWarn = new Txt("120 FPS interpolation is on (Game). It doesn't work in netplay, so netplay games run without it.", 9.5f, false, Ui.WarnInk);
        Ui.Show(interpWarn, interp.Checked);
        interp.CheckedChanged += (s, e) => Ui.Show(interpWarn, interp.Checked);
        page.Body.Add(
            netStatus, netCancel, interpWarn,
            new CardBox("Host a game").Add(
                Row(Lbl("UDP port"), hostPort, netPlayers, host),
                new Txt("Tell the others your address and the port: " + LocalAddresses() + " on your network. Over the internet they need " +
                        "your public address (search \"what is my IP\") and your router must forward the UDP port to this PC, or use a " +
                        "virtual LAN such as Tailscale or ZeroTier.")),
            new CardBox("Join a game").Add(Row(Lbl("Host address:port"), joinAddr, join)),
            new CardBox("Session").Add(
                new Setting("Input delay", "The host's setting is used", netDelay),
                new Txt("Everyone plays with their own Player 1 controls. The host's save is used for the session (unlocked characters and stadiums); nobody's own save changes.")));
        return page;
    }

    static string LocalAddresses() {
        var l = new List<string>();
        try {
            foreach (var a in System.Net.Dns.GetHostAddresses(System.Net.Dns.GetHostName()))
                if (a.AddressFamily == System.Net.Sockets.AddressFamily.InterNetwork && !System.Net.IPAddress.IsLoopback(a)) l.Add(a.ToString());
        } catch (Exception) { }
        return l.Count > 0 ? string.Join(" or ", l.ToArray()) : "(unknown)";
    }

    // games from this folder still running without a window: netplay sessions waiting in the background
    // (e.g. the launcher that started one was closed)
    List<Process> BackgroundSessions() {
        var l = new List<Process>();
        foreach (var pr in Process.GetProcessesByName(Path.GetFileNameWithoutExtension(Game))) {
            try {
                if (pr.MainWindowHandle == IntPtr.Zero && string.Equals(Path.GetFullPath(pr.MainModule.FileName), Path.GetFullPath(Game), StringComparison.OrdinalIgnoreCase))
                    l.Add(pr);
            } catch (Exception) { }
        }
        return l;
    }

    void StartNet(bool hosting) {
        if (waiting != null && !waiting.HasExited) { netStatus.Text = "A session is already being set up: Cancel it first."; return; }
        if (!CheckBinds(0)) return;   /* in netplay only Player 1 plays on this PC */
        var old = BackgroundSessions();
        if (old.Count > 0) {
            if (MessageBox.Show(this, "A netplay session from before is still waiting in the background (it keeps the port in use). End it and start a new one?",
                                Text, MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return;
            foreach (var pr in old) { try { pr.Kill(); pr.WaitForExit(3000); } catch (Exception) { } }
        }
        var env = new Dictionary<string, string>();
        if (hosting) {
            int port;
            if (!int.TryParse(hostPort.Text.Trim(), out port) || port < 1 || port > 65535) { netStatus.Text = "The port must be a number from 1 to 65535."; return; }
            env["RT_NET_HOST"] = port.ToString();
            env["RT_NET_PLAYERS"] = (netPlayers.SelectedIndex + 2).ToString();
            if (netDelay.SelectedIndex > 0) env["RT_NET_DELAY"] = netDelay.SelectedIndex.ToString();
        } else {
            string a = joinAddr.Text.Trim();
            if (a.IndexOf(':') < 0) { netStatus.Text = "Enter the host's address and port, like 203.0.113.5:7700."; return; }
            env["RT_NET_JOIN"] = a;
        }
        options["netport"] = hostPort.Text.Trim();
        options["netplayers"] = (netPlayers.SelectedIndex + 2).ToString();
        options["netjoin"] = joinAddr.Text.Trim();
        options["netdelay"] = netDelay.SelectedIndex.ToString();
        netStatus.Text = hosting ? "Waiting for players to join..." : "Connecting...";
        Play(env);
    }

    static void OpenFolder(string f) { Directory.CreateDirectory(f); Process.Start("explorer.exe", "\"" + f + "\""); }

    // ---------------------------------------------------------------- cheats (Gecko codes)

    class Cheat { public string Name; public List<string> Lines = new List<string>(); public bool On; public override string ToString() { return Name; } }
    readonly List<Cheat> cheats = new List<Cheat>();
    CheckedListBox cheatList;
    Txt noCheats;
    string GeckoFile { get { return Path.Combine(data, "gecko.ini"); } }

    void LoadCheats() {
        cheats.Clear();
        if (!File.Exists(GeckoFile)) return;
        var enabled = new HashSet<string>();
        string section = "";
        Cheat cur = null;
        foreach (string raw in File.ReadAllLines(GeckoFile)) {
            string line = raw.TrimEnd();
            if (line.StartsWith("[")) { section = line; cur = null; continue; }
            if (section == "[Gecko_Enabled]" && line.StartsWith("$")) enabled.Add(line.Substring(1));
            if (section != "[Gecko]") continue;
            if (line.StartsWith("$")) { cur = new Cheat { Name = line.Substring(1) }; cheats.Add(cur); }
            else if (cur != null && line.Length > 0) cur.Lines.Add(line);
        }
        foreach (var c in cheats) c.On = enabled.Contains(c.Name);
    }

    void SaveCheats() {
        if (cheatList == null) return;
        for (int i = 0; i < cheats.Count; i++) cheats[i].On = cheatList.GetItemChecked(i);
        var sb = new StringBuilder("[Gecko]\r\n");
        foreach (var c in cheats) { sb.Append("$" + c.Name + "\r\n"); foreach (var l in c.Lines) sb.Append(l + "\r\n"); }
        sb.Append("[Gecko_Enabled]\r\n");
        foreach (var c in cheats) if (c.On) sb.Append("$" + c.Name + "\r\n");
        File.WriteAllText(GeckoFile, sb.ToString());
    }

    // what each code in gecko.ini needs, from the game itself (mss.exe --check-codes): "data" (works),
    // "patch" (changes instructions, compiled into this build: works), "rebuild" (changes instructions this
    // build doesn't have yet), "asm" (runs its own PowerPC code: can't work)
    Dictionary<string, string> CheckCodes() {
        var r = new Dictionary<string, string>();
        try {
            var psi = new ProcessStartInfo(File.Exists(GeckoGame) ? GeckoGame : Game, "--check-codes") { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true };
            using (var pr = Process.Start(psi)) {
                foreach (string line in pr.StandardOutput.ReadToEnd().Split('\n')) {
                    string[] f = line.TrimEnd('\r').Split('\t');
                    if (f.Length == 2) r[f[0]] = f[1];
                }
                pr.WaitForExit();
            }
        } catch (Exception) { }
        return r;
    }

    // the folder build-windows.bat is in (the build folder's parent), null if the build folder was moved
    string Builder { get { string b = Path.Combine(Path.GetDirectoryName(dir.TrimEnd('\\', '/')), "build-windows.bat"); return File.Exists(b) ? b : null; } }

    const string WHY_REBUILD =
        "changes the game's instructions, not only its data (or inserts instructions of its own, C2 lines). This port runs " +
        "the game recompiled ahead of time, so new instructions in memory don't change what runs by themselves: the build " +
        "compiles them into a separate copy of the game, which \"Play with codes\" on this page starts. Your normal game " +
        "(the Play button) stays as it is. It does that for every code in your list (only the parts that change are " +
        "recompiled, a few minutes), and after that the code switches on and off here like any other.";

    // after adding a code: say what it needs. false: don't go on (a rebuild was started)
    bool ExplainCode(string name) {
        SaveCheats();
        string kind;
        if (!CheckCodes().TryGetValue(name, out kind)) return true;
        if (kind == "asm") {
            MessageBox.Show(this, "\"" + name + "\" runs its own PowerPC code in a way that can't be compiled in (C0 / C4 / F2 / F4 lines). This port runs the game " +
                            "recompiled to native code, so there's no PowerPC to run it: this code can't work here.", Text,
                            MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return true;
        }
        if (kind != "rebuild") return true;
        return OfferRebuild("\"" + name + "\" " + WHY_REBUILD);
    }

    bool OfferRebuild(string why) {
        if (Builder == null) {
            MessageBox.Show(this, why + "\r\n\r\nRun build-windows.bat in the folder you built the game from, then start the launcher again.",
                            Text, MessageBoxButtons.OK, MessageBoxIcon.Information);
            return true;
        }
        if (!AskRebuild(why + "\r\n\r\nRebuild now? The launcher closes while it builds; start it again when the build is done. " +
                        "Later: \"Rebuild with codes\" on this page does it whenever you like.")) return true;
        return Rebuild();
    }

    // "Rebuild now" / "Later" (a message box can't name its buttons)
    bool AskRebuild(string text) {
        using (var f = new Form { Text = Text, FormBorderStyle = FormBorderStyle.FixedDialog, StartPosition = FormStartPosition.CenterParent,
                                  MaximizeBox = false, MinimizeBox = false, ShowInTaskbar = false, Font = Font, AutoSize = true,
                                  AutoSizeMode = AutoSizeMode.GrowAndShrink, BackColor = Ui.Card, Padding = new Padding(Ui.S(14)) }) {
            var t = new TableLayoutPanel { AutoSize = true, ColumnCount = 1, Dock = DockStyle.Fill };
            t.Controls.Add(new Label { Text = text, AutoSize = true, MaximumSize = new Size(Ui.S(460), 0), Margin = new Padding(3, 3, 3, 12) });
            var row = new FlowLayoutPanel { AutoSize = true, FlowDirection = FlowDirection.RightToLeft, Dock = DockStyle.Fill };
            var later = new FlatBtn("Later") { DialogResult = DialogResult.Cancel };
            var now = new FlatBtn("Rebuild now", true) { DialogResult = DialogResult.OK };
            row.Controls.AddRange(new Control[] { later, now });
            t.Controls.Add(row);
            f.Controls.Add(t);
            f.AcceptButton = now;
            f.CancelButton = later;
            return f.ShowDialog(this) == DialogResult.OK;
        }
    }

    // runs build-windows.bat (the codes build too) and closes the launcher, which the build may replace
    bool Rebuild() {
        SaveCheats();   // the build reads gecko.ini
        string b = Builder;
        if (b == null) {
            MessageBox.Show(this, "Run build-windows.bat in the folder you built the game from, then start the launcher again.", Text);
            return true;
        }
        try {
            Process.Start(new ProcessStartInfo(b) { UseShellExecute = true, WorkingDirectory = Path.GetDirectoryName(b) });
        } catch (Exception ex) { MessageBox.Show(this, "Couldn't start the build:\r\n" + ex.Message, Text); return true; }
        Close();
        return false;
    }

    void RefreshCheats() {
        cheatList.Items.Clear();
        foreach (var c in cheats) cheatList.Items.Add(c, c.On);
        noCheats.Visible = cheats.Count == 0;
    }

    // ---------------------------------------------------------------- credits

    PageView CreditsPage() {
        var page = new PageView("Credits", null);
        Action<string, string, string> credit = (who, what, url) => {
            var card = new CardBox(who);
            card.Gap = Ui.S(6);
            card.Add(new Txt(what));
            if (url != null) {
                var link = new LinkLabel { Text = url, AutoSize = false, Size = new Size(Ui.S(560), Ui.S(22)), LinkColor = Ui.Accent, BackColor = Color.Transparent };
                link.LinkClicked += (s, e) => { try { Process.Start(url); } catch (Exception) { } };
                card.Add(link);
            }
            page.Body.Add(card);
        };
        credit("PotatoCannon11", "The original recompilation (for Linux) that this port is built on.",
               "https://github.com/PotatoCannon11/mss-recomp");
        credit("Cobalt246", "The Windows port: the launcher, controls, netplay, codes and texture packs this version is forked from.",
               "https://github.com/Cobalt246/mss-recomp-windows");
        credit("Rakki and the Slugout team", "The CPU level 5 and 6 code (Superstar and Legend levels), from Slugout, used with permission.", null);
        credit("quatric (Super-Sluggers-Patch)", "The emulated Wii Remote's motions (swing, shake, pitch up and down) are their recordings of a real Wii Remote (MIT License).",
               "https://github.com/Wii-Patches/Super-Sluggers-Patch");
        return page;
    }

    // the Cheats page: its list takes the height that's left
    class CheatsView : PageView {
        public Control List, Buttons;
        public CheatsView() : base("Cheats", "Gecko codes, as for Dolphin or a Wii. Tick the ones to use. Codes that change the game's instructions work after \"Rebuild with codes\" " +
                                             "(you're asked when you add one). C0, C4 and F2 codes can't work.") { AutoScroll = false; }
        public override void Arrange() {
            if (!IsHandleCreated || Buttons == null) return;
            int m = Ui.S(28), w = ClientSize.Width - 2 * m;
            if (w < Ui.S(100)) return;
            Body.SetBounds(m, Ui.S(22), w, Body.Fit(w));
            int bh = Buttons.GetPreferredSize(new Size(w, 0)).Height, y = Body.Bottom + Ui.S(14);
            Buttons.SetBounds(m, ClientSize.Height - bh - Ui.S(14), w, bh);
            List.SetBounds(m, y, w, Math.Max(Ui.S(40), Buttons.Top - Ui.S(10) - y));
        }
    }

    PageView CheatsPage() {
        LoadCheats();
        var page = new CheatsView();
        cheatList = new CheckedListBox { CheckOnClick = true, IntegralHeight = false, BorderStyle = BorderStyle.None, BackColor = Ui.Card, Font = Ui.F(10, false), AccessibleName = "Codes" };
        noCheats = new Txt("No codes yet. \"Add code...\" adds one.") { BackColor = Ui.Card, Location = new Point(Ui.S(16), Ui.S(14)), Size = new Size(Ui.S(400), Ui.S(24)) };
        cheatList.Controls.Add(noCheats);
        RefreshCheats();
        var add = new FlatBtn("Add code...");
        add.Click += (s, e) => {
            var c = CheatDialog(null);
            if (c != null) { SaveCheats(); cheats.Add(c); c.On = true; RefreshCheats(); SaveCheats(); ExplainCode(c.Name); }
        };
        var edit = new FlatBtn("Edit...");
        edit.Click += (s, e) => {
            int i = cheatList.SelectedIndex;
            if (i < 0) return;
            SaveCheats();
            var c = CheatDialog(cheats[i]);
            if (c != null) { c.On = cheats[i].On; cheats[i] = c; RefreshCheats(); SaveCheats(); }
        };
        var remove = new FlatBtn("Remove");
        remove.Click += (s, e) => {
            int i = cheatList.SelectedIndex;
            if (i < 0) return;
            SaveCheats();
            cheats.RemoveAt(i);
            RefreshCheats();
            SaveCheats();
        };
        cheatList.DoubleClick += (s, e) => edit.PerformClick();
        var playCodes = new FlatBtn("Play with codes", true);
        playCodes.Click += (s, e) => PlayWithCodes();
        new ToolTip().SetToolTip(playCodes, "Starts the game with your codes, including the ones that change its instructions " +
                                            "(the separate codes build). The Play button on the left starts your normal game.");
        var rebuild = new FlatBtn("Rebuild with codes");
        rebuild.Click += (s, e) => Rebuild();
        new ToolTip().SetToolTip(rebuild, "Compiles the codes in your list that change the game's instructions (or insert their own) " +
                                          "into the codes build. The launcher closes while it builds; start it again when it's done.");
        var buttons = Row(add, edit, remove, playCodes, rebuild);
        page.Controls.AddRange(new Control[] { cheatList, buttons });
        page.List = cheatList; page.Buttons = buttons;
        return page;
    }

    // a code's name and lines; null if cancelled or not a code
    Cheat CheatDialog(Cheat old) {
        var f = new Form { Text = old == null ? "Add Gecko code" : "Edit Gecko code", ClientSize = new Size(Ui.S(460), Ui.S(380)), StartPosition = FormStartPosition.CenterParent,
                           FormBorderStyle = FormBorderStyle.FixedDialog, MaximizeBox = false, MinimizeBox = false, Font = Font, BackColor = Ui.Card };
        var nl = new Label { Text = "Name", Location = new Point(Ui.S(10), Ui.S(12)), AutoSize = true };
        var name = new TextBox { Location = new Point(Ui.S(10), Ui.S(32)), Width = Ui.S(440), Text = old != null ? old.Name : "" };
        var cl = new Label { Text = "Code (lines of two 8-digit hex numbers, like 04123456 00000001)", Location = new Point(Ui.S(10), Ui.S(64)), AutoSize = true };
        var code = new TextBox { Location = new Point(Ui.S(10), Ui.S(84)), Width = Ui.S(440), Height = Ui.S(240), Multiline = true, ScrollBars = ScrollBars.Vertical,
                                 Font = new Font("Consolas", 10), Text = old != null ? string.Join("\r\n", old.Lines.ToArray()) : "" };
        var ok = new FlatBtn("OK", true) { Location = new Point(Ui.S(286), Ui.S(336)), Width = Ui.S(80), DialogResult = DialogResult.OK };
        var cancel = new FlatBtn("Cancel") { Location = new Point(Ui.S(370), Ui.S(336)), Width = Ui.S(80), DialogResult = DialogResult.Cancel };
        f.Controls.AddRange(new Control[] { nl, name, cl, code, ok, cancel });
        f.AcceptButton = ok;
        f.CancelButton = cancel;
        while (f.ShowDialog(this) == DialogResult.OK) {
            var c = new Cheat { Name = name.Text.Trim() };
            // accept the words however they were pasted: pairs of 8-digit hex numbers, one pair per line
            var words = new List<string>();
            foreach (string tok in code.Text.Split(new[] { ' ', '\t', '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries)) {
                if (tok.StartsWith("*") || tok.StartsWith("#")) continue;
                uint dummy;
                if (tok.Length == 8 && uint.TryParse(tok, System.Globalization.NumberStyles.HexNumber, null, out dummy)) words.Add(tok.ToUpperInvariant());
            }
            for (int i = 0; i + 1 < words.Count; i += 2) c.Lines.Add(words[i] + " " + words[i + 1]);
            if (c.Name.Length == 0) { MessageBox.Show(f, "Give the code a name.", Text); continue; }
            if (c.Lines.Count == 0 || words.Count % 2 != 0) { MessageBox.Show(f, "That doesn't look like a Gecko code (pairs of 8-digit hex numbers).", Text); continue; }
            return c;
        }
        return null;
    }

    // ---------------------------------------------------------------- play

    // players on an emulated Wii Remote without a single binding can't do anything in the game: say so
    // before starting it. false: the player chose to bind them first (the Controls tab is shown).
    bool CheckBinds(int only = -1) {
        var unbound = new List<int>();
        for (int i = 0; i < 4; i++) {
            if (only >= 0 && i != only) continue;
            if (!Plays(players[i])) continue;
            bool any = false;
            foreach (var a in actions) { List<string> l; if (InMode(a, players[i]) && players[i].Binds.TryGetValue(a.Id, out l) && l.Count > 0) any = true; }
            bool here;   // the automatic layout needs no binds, only a controller
            PadFor(i, out here);
            if (!any && IsAuto(players[i]) && (here && players[i].Device != "keyboard" && (players[i].Device != "any" || pads.Count > 0) || players[i].Device == "auto" && i > 0)) continue;
            if (!any) unbound.Add(i);
        }
        if (unbound.Count == 0) return true;
        var who = new List<string>();
        foreach (int i in unbound) who.Add("Player " + (i + 1));
        string msg = "No controller is connected for " + string.Join(" and ", who) + ", and no keyboard inputs are set.\r\n\r\n" +
                     "You can connect a controller while the game is running. Play anyway?";
        if (MessageBox.Show(msg, Text, MessageBoxButtons.YesNo, MessageBoxIcon.Warning, MessageBoxDefaultButton.Button2) == DialogResult.Yes) return true;
        cur = unbound[0];
        ShowPlayer();
        Go(0);
        return false;
    }

    // an enabled Gecko code that needs a rebuild: say so before playing. false: a rebuild was started
    bool CheckEnabledCodes() {
        SaveCheats();
        var need = new List<string>();
        var kinds = CheckCodes();
        foreach (var c in cheats) { string k; if (c.On && kinds.TryGetValue(c.Name, out k) && k == "rebuild") need.Add("\"" + c.Name + "\""); }
        if (need.Count == 0) return true;
        return OfferRebuild(string.Join(", ", need.ToArray()) + (need.Count > 1 ? " change" : " changes") + WHY_REBUILD.Substring("changes".Length) +
                            "\r\n\r\n(Later: play now, without " + (need.Count > 1 ? "them" : "it") + " working.)");
    }

    void PlayWithCodes() {
        if (!CheckEnabledCodes()) return;
        Play(null, File.Exists(GeckoGame) ? GeckoGame : Game);
    }

    void Play(Dictionary<string, string> net, string exe = null) {
        if (!File.Exists(Path.Combine(dir, "disc", "sys", "main.dol"))) {
            MessageBox.Show("The game files aren't there yet (build\\disc). Run build-windows.bat with your disc image first.", Text, MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return;
        }
        if (NeedsRebuild() && Path.GetFullPath(exe ?? Game) == Path.GetFullPath(Game)) {   // (friends must have the same build in netplay)
            var a = MessageBox.Show(this, "The game's files were updated, but this copy hasn't been rebuilt yet, so the changes aren't in it.\r\n\r\nRebuild now? (No: play the old copy.)",
                                    Text, MessageBoxButtons.YesNoCancel, MessageBoxIcon.Information);
            if (a == DialogResult.Yes) { Rebuild(); return; }
            if (a == DialogResult.Cancel) return;
        }
        if (net == null && !CheckBinds()) return;   /* (netplay checks in StartNet) */
        StopWatch();   // the game has the controllers now
        SaveControls();
        SaveOptions();
        SaveCheats();
        var psi = new ProcessStartInfo(exe ?? Game) { UseShellExecute = false, WorkingDirectory = dir };
        if (fullscreen.Checked) psi.EnvironmentVariables["RT_FULLSCREEN"] = "1";
        if (aspect43.Checked) psi.EnvironmentVariables["RT_43"] = "1";
        if (levels56.Checked) psi.EnvironmentVariables["RT_LEVELS56"] = "1";
        if (interp.Checked && net == null) psi.EnvironmentVariables["RT_INTERP"] = "1";   // netplay: off (see the Netplay tab)
        if (scale.SelectedIndex > 0) psi.EnvironmentVariables["RT_SCALE"] = scale.SelectedIndex.ToString();
        if (!rumble.Checked) psi.EnvironmentVariables["RT_RUMBLE"] = "0";
        if (glyphs.SelectedIndex > 0) psi.EnvironmentVariables["RT_GLYPHS"] = GLYPHS[glyphs.SelectedIndex];
        if (motion.Checked) psi.EnvironmentVariables["RT_MOTION"] = "1";
        if (unlockAll.Checked) psi.EnvironmentVariables["RT_UNLOCK_ALL"] = "1";
        if (!texPacks.Checked) psi.EnvironmentVariables["RT_TEXPACKS"] = "0";
        if (texDump.Checked) psi.EnvironmentVariables["RT_TEXDUMP"] = "1";
        if (net != null) foreach (var kv in net) psi.EnvironmentVariables[kv.Key] = kv.Value;
        bool capture = !showLog.Checked || net != null;   // netplay: the launcher shows the session's progress
        if (capture) {
            psi.CreateNoWindow = true;
            psi.RedirectStandardError = true;
        }
        Process game;
        try { game = Process.Start(psi); } catch (Exception ex) { MessageBox.Show("Couldn't start the game:\r\n" + ex.Message, Text); StartWatch(); return; }
        if (net != null) { waiting = game; Ui.Show(netCancel, true); }
        if (net != null && !closeHooked) {
            closeHooked = true;
            FormClosing += (s, e) => { try { if (waiting != null && !waiting.HasExited) waiting.Kill(); } catch (Exception) { } };
        }
        bool started = net == null;
        if (capture) {
            // the log goes to %APPDATA%\mss-recomp\mss.log
            StreamWriter w = null;
            for (int i = 0; w == null && i < 5; i++) {
                try {
                    var fs = new FileStream(Path.Combine(data, i == 0 ? "mss.log" : "mss-" + (i + 1) + ".log"), FileMode.Create, FileAccess.Write, FileShare.ReadWrite);
                    w = new StreamWriter(fs) { AutoFlush = true };
                } catch (IOException) { }
            }
            if (w == null) w = new StreamWriter(Stream.Null);
            game.ErrorDataReceived += (s, e) => {
                if (e.Data == null) return;
                lock (w) w.WriteLine(e.Data);
                if (net != null && e.Data.StartsWith("netplay: ")) {
                    string m = e.Data.Substring(9);
                    BeginInvoke(new Action(() => {
                        netStatus.Text = char.ToUpper(m[0]) + m.Substring(1);
                        if (!started && m.StartsWith("starting")) { started = true; Ui.Show(netCancel, false); Hide(); }
                    }));
                }
            };
            game.BeginErrorReadLine();
            game.EnableRaisingEvents = true;
            game.Exited += (s, e) => { lock (w) w.Close(); };
        }
        if (started) Hide();
        game.EnableRaisingEvents = true;
        game.Exited += (s, e) => BeginInvoke(new Action(() => {
            if (net != null && !started) netStatus.Text = "The session didn't start (cancelled, or see the game's message, or Last log on the Game page).";
            if (net != null) { Ui.Show(netCancel, false); waiting = null; }
            Show(); Activate();
            pads.Clear();
            StartWatch();
        }));
    }

    [STAThread]
    static void Main(string[] args) {
        try { Run(args); } catch (Exception ex) {   // say why it didn't start (and keep it: launcher-error.log next to the launcher)
            string log = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "launcher-error.log");
            try { File.WriteAllText(log, DateTime.Now + "\r\n" + ex); } catch (Exception) { }
            MessageBox.Show("The launcher couldn't start:\r\n\r\n" + ex.Message + "\r\n\r\nDetails are in " + log, "Super Sluggers", MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
    }

    static void Run(string[] args) {
        try { SetProcessDPIAware(); } catch (Exception) { }
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        if (args.Length >= 3 && args[0] == "--picture") {   // for testing: --picture image.png oekaki_out [dither]
            byte[] idx;
            using (var img = Image.FromFile(args[1])) Picture.Convert(img, args.Length > 3, out idx).Save(args[2] + ".png");
            File.WriteAllBytes(args[2], Picture.Encode(idx));
            return;
        }
        var f = new Launcher();
        if (args.Length == 2 && args[0] == "--screenshot") {   // for checking the layout: render each page to a PNG
            f.Show();
            var end = DateTime.Now.AddSeconds(4);   // time for the controllers to show up
            while (DateTime.Now < end) { Application.DoEvents(); Thread.Sleep(20); }
            for (int i = 0; i < f.pages.Count; i++) {
                f.Go(i);
                Application.DoEvents();
                end = DateTime.Now.AddSeconds(0.5);
                while (DateTime.Now < end) { Application.DoEvents(); Thread.Sleep(20); }
                using (var bmp = new Bitmap(f.Width, f.Height)) {
                    using (var g = Graphics.FromImage(bmp)) g.CopyFromScreen(f.Location, Point.Empty, f.Size);
                    bmp.Save(args[1] + i + ".png");
                }
            }
            f.Close();
            return;
        }
        Application.Run(f);
    }
}
