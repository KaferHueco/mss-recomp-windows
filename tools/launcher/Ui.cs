// The launcher's look: colours, and a few owner-drawn Windows Forms controls (C# 5).
// Sizes are in 96-dpi pixels, scaled to the screen with Ui.S. Containers lay their children out top to bottom at the
// width they get (IFit): text wraps, nothing overlaps at any window size or display scale.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Windows.Forms;

interface IFit { int Fit(int width); }   // lay out for this width, return the height it takes

static class Ui {
    public static readonly Color Side = Color.FromArgb(24, 38, 33), SideHover = Color.FromArgb(35, 53, 46), SideOn = Color.FromArgb(45, 68, 59),
        SideText = Color.FromArgb(178, 196, 187), Page = Color.FromArgb(244, 245, 242), Card = Color.White, Line = Color.FromArgb(221, 225, 219),
        Ink = Color.FromArgb(27, 36, 32), Muted = Color.FromArgb(98, 110, 103), Accent = Color.FromArgb(30, 122, 82), AccentHover = Color.FromArgb(24, 102, 68),
        Tint = Color.FromArgb(226, 241, 232), Chip = Color.FromArgb(236, 238, 234), Warn = Color.FromArgb(253, 238, 217), WarnInk = Color.FromArgb(122, 72, 14);
    public static float Scale = 1;
    public static int S(int px) { return (int)Math.Round(px * Scale); }
    public static Font F(float size, bool bold) { return new Font(bold ? "Segoe UI Semibold" : "Segoe UI", size); }
    public static readonly TextFormatFlags Wrap = TextFormatFlags.WordBreak | TextFormatFlags.NoPrefix | TextFormatFlags.Left;
    public static readonly TextFormatFlags One = TextFormatFlags.SingleLine | TextFormatFlags.NoPrefix | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis;

    // one line's width (measured without the ellipsis flag: with it, Windows shortens the text to fit no room at all)
    public static int TextW(string s, Font f) {
        return TextRenderer.MeasureText(s, f, new Size(int.MaxValue, int.MaxValue), TextFormatFlags.SingleLine | TextFormatFlags.NoPrefix).Width;
    }

    public static GraphicsPath Round(Rectangle r, int radius) {
        int d = Math.Max(2, Math.Min(radius * 2, Math.Min(r.Width, r.Height)));
        var p = new GraphicsPath();
        p.AddArc(r.X, r.Y, d, d, 180, 90);
        p.AddArc(r.Right - d, r.Y, d, d, 270, 90);
        p.AddArc(r.Right - d, r.Bottom - d, d, d, 0, 90);
        p.AddArc(r.X, r.Bottom - d, d, d, 90, 90);
        p.CloseFigure();
        return p;
    }
    public static void Box(Graphics g, Rectangle r, int radius, Color fill, Color line, float width) {
        g.SmoothingMode = SmoothingMode.AntiAlias;
        using (var p = Round(new Rectangle(r.X, r.Y, r.Width - 1, r.Height - 1), radius)) {
            using (var b = new SolidBrush(fill)) g.FillPath(b, p);
            if (width > 0) using (var pen = new Pen(line, width)) g.DrawPath(pen, p);
        }
    }

    // the colour a control sits on (a transparent container shows what is behind it)
    public static Color Behind(Control c) {
        for (var p = c.Parent; p != null; p = p.Parent) {
            var card = p as CardBox;
            if (card != null) return card.Fill;
            if (p.BackColor.A == 255) return p.BackColor;
        }
        return Page;
    }

    // shown or not, whatever tab is open (Control.Visible is false for everything on a hidden page)
    static readonly HashSet<Control> hidden = new HashSet<Control>();
    public static bool Shown(Control c) { return !hidden.Contains(c); }
    public static void Show(Control c, bool on) {
        if (on == Shown(c)) return;
        if (on) hidden.Remove(c); else hidden.Add(c);
        c.Visible = on;
        Relayout(c);
    }
    public static void Relayout(Control c) {
        for (var p = c; p != null; p = p.Parent) { var page = p as PageView; if (page != null) { page.Arrange(); return; } }
    }
    // gives a control this width (if it stretches) and its height; returns the height
    public static int Place(Control c, int x, int y, int w) {
        var f = c as IFit;
        int h = c.Height;
        if (f != null) { h = f.Fit(w); c.SetBounds(x, y, w, h); }
        else if (c is FlowLayoutPanel) { h = c.GetPreferredSize(new Size(w, 0)).Height; c.SetBounds(x, y, w, h); }
        else c.Location = new Point(x, y);
        return h;
    }
}

class Txt : Label, IFit {
    public Txt(string text, float size, bool bold, Color color) {
        AutoSize = false; Font = Ui.F(size, bold); ForeColor = color; BackColor = Color.Transparent; UseMnemonic = false; Text = text;
    }
    public Txt(string text) : this(text, 9.5f, false, Ui.Muted) { }
    public int Fit(int w) { return Text.Length == 0 ? 0 : TextRenderer.MeasureText(Text, Font, new Size(w, int.MaxValue), Ui.Wrap).Height + Ui.S(2); }
    protected override void OnPaint(PaintEventArgs e) { TextRenderer.DrawText(e.Graphics, Text, Font, ClientRectangle, ForeColor, Ui.Wrap); }
    protected override void OnTextChanged(EventArgs e) { base.OnTextChanged(e); Ui.Relayout(this); }
}

// children top to bottom
class Stack : Panel, IFit {
    public int Pad, Gap = Ui.S(8);
    public Stack() { DoubleBuffered = true; BackColor = Color.Transparent; }
    public Stack Add(params Control[] cs) { Controls.AddRange(cs); return this; }
    public int Fit(int w) {
        int y = Pad;
        foreach (Control c in Controls) {
            if (!Ui.Shown(c)) continue;
            int top = y > Pad ? y + Gap : y, h = Ui.Place(c, Pad, top, Math.Max(Ui.S(60), w - 2 * Pad));
            if (h > 0) y = top + h;   // (an empty text takes no room)
        }
        return y + Pad;
    }
}

class CardBox : Stack {
    public Color Fill = Ui.Card, Edge = Ui.Line;
    public CardBox() { Pad = Ui.S(18); Gap = Ui.S(12); BackColor = Ui.Card; ResizeRedraw = true; }
    public CardBox(string title) : this() { if (title != null) Controls.Add(new Txt(title, 11, true, Ui.Ink)); }
    protected override void OnPaintBackground(PaintEventArgs e) {
        e.Graphics.Clear(Ui.Page);
        Ui.Box(e.Graphics, ClientRectangle, Ui.S(8), Fill, Edge, 1);
    }
}

// a page: title, one line about it, then its cards (scrolls when the window is short)
class PageView : Panel {
    public readonly Stack Body = new Stack();
    public readonly string Title;
    bool busy;
    public PageView(string title, string about) {
        Title = title;
        Dock = DockStyle.Fill; AutoScroll = true; BackColor = Ui.Page; DoubleBuffered = true;
        Body.Gap = Ui.S(14);
        Body.Add(new Txt(title, 18, true, Ui.Ink));
        if (about != null) Body.Add(new Txt(about, 10, false, Ui.Muted));
        Controls.Add(Body);
    }
    public virtual void Arrange() {
        if (busy || !IsHandleCreated) return;
        busy = true;
        int m = Ui.S(28), w = Math.Min(ClientSize.Width - 2 * m, Ui.S(820));
        if (w > Ui.S(100)) {
            var at = AutoScrollPosition;
            Body.SetBounds(m + at.X, Ui.S(22) + at.Y, w, Body.Fit(w) + Ui.S(22));
        }
        busy = false;
    }
    protected override void OnResize(EventArgs e) { base.OnResize(e); Arrange(); }
    protected override void OnHandleCreated(EventArgs e) { base.OnHandleCreated(e); Arrange(); }
    protected override void OnVisibleChanged(EventArgs e) { base.OnVisibleChanged(e); if (Visible) Arrange(); }
}

class FlatBtn : Button {
    readonly bool primary;
    bool over, down;
    public FlatBtn(string text, bool primary) {
        this.primary = primary;
        Text = text;
        Font = Ui.F(9.5f, true);
        SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
        FlatStyle = FlatStyle.Flat; FlatAppearance.BorderSize = 0; UseVisualStyleBackColor = false; Cursor = Cursors.Hand;
        Margin = new Padding(0, 0, Ui.S(8), Ui.S(4));
        Size = new Size(TextRenderer.MeasureText(text, Font).Width + Ui.S(28), Ui.S(34));
    }
    public FlatBtn(string text) : this(text, false) { }
    protected override void OnMouseEnter(EventArgs e) { over = true; Invalidate(); base.OnMouseEnter(e); }
    protected override void OnMouseLeave(EventArgs e) { over = false; Invalidate(); base.OnMouseLeave(e); }
    protected override void OnMouseDown(MouseEventArgs e) { down = true; Invalidate(); base.OnMouseDown(e); }
    protected override void OnMouseUp(MouseEventArgs e) { down = false; Invalidate(); base.OnMouseUp(e); }
    protected override void OnPaint(PaintEventArgs e) {
        e.Graphics.Clear(Ui.Behind(this));
        Color fill = primary ? (over || down ? Ui.AccentHover : Ui.Accent) : down ? Ui.Line : over ? Ui.Page : Ui.Card;
        if (!Enabled) fill = Ui.Chip;
        Ui.Box(e.Graphics, ClientRectangle, Ui.S(6), fill, primary ? fill : Ui.Line, 1);
        if (Focused && ShowFocusCues) Ui.Box(e.Graphics, Rectangle.Inflate(ClientRectangle, -Ui.S(3), -Ui.S(3)), Ui.S(4), fill, primary ? Color.White : Ui.Accent, 1);
        TextRenderer.DrawText(e.Graphics, Text, Font, ClientRectangle, !Enabled ? Ui.Muted : primary ? Color.White : Ui.Ink, Ui.One | TextFormatFlags.HorizontalCenter);
    }
}

// a check box drawn as a switch
class Toggle : CheckBox {
    public Toggle(bool on) {
        AutoSize = false; Size = new Size(Ui.S(42), Ui.S(24)); Checked = on; Cursor = Cursors.Hand;
        SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer, true);
    }
    protected override void OnPaint(PaintEventArgs e) {
        var g = e.Graphics;
        g.Clear(Ui.Behind(this));
        Color c = !Enabled ? Ui.Line : Checked ? Ui.Accent : Color.FromArgb(176, 184, 178);
        Ui.Box(g, ClientRectangle, Height / 2, c, c, 0);
        int d = Height - Ui.S(6), x = Checked ? Width - d - Ui.S(4) : Ui.S(3);
        using (var b = new SolidBrush(Color.White)) g.FillEllipse(b, x, Ui.S(3), d - 1, d - 1);
        if (Focused && ShowFocusCues) ControlPaint.DrawFocusRectangle(g, ClientRectangle);
    }
}

// a setting: what it is on the left, its control on the right
class Setting : Panel, IFit {
    readonly Txt name, about;
    readonly Control what;
    public Setting(string title, string text, Control c) {
        BackColor = Color.Transparent;
        name = new Txt(title, 10, true, Ui.Ink);
        about = new Txt(text ?? "", 9, false, Ui.Muted);
        what = c;
        c.AccessibleName = title;
        Controls.AddRange(new Control[] { name, about, c });
        if (c is Toggle) foreach (var t in new[] { name, about }) t.Click += (s, e) => { if (c.Enabled) ((Toggle)c).Checked = !((Toggle)c).Checked; };
    }
    public int Fit(int w) {
        int tw = Math.Max(Ui.S(80), w - what.Width - Ui.S(20)), h = name.Fit(tw), a = about.Fit(tw);
        name.SetBounds(0, 0, tw, h);
        about.SetBounds(0, h, tw, a);
        int total = Math.Max(h + a, what.Height);
        what.Location = new Point(w - what.Width, (total - what.Height) / 2);
        return total;
    }
}

// a line of the window's navigation
class NavItem : Control {
    bool on, over;
    public bool On { get { return on; } set { on = value; Invalidate(); } }
    public NavItem(string text) {
        Text = text; Font = Ui.F(10.5f, false); Height = Ui.S(40); Dock = DockStyle.Top; Cursor = Cursors.Hand; TabStop = true;
        SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.Selectable, true);
        AccessibleRole = AccessibleRole.PageTab;
    }
    protected override void OnMouseEnter(EventArgs e) { over = true; Invalidate(); base.OnMouseEnter(e); }
    protected override void OnMouseLeave(EventArgs e) { over = false; Invalidate(); base.OnMouseLeave(e); }
    protected override void OnGotFocus(EventArgs e) { Invalidate(); base.OnGotFocus(e); }
    protected override void OnLostFocus(EventArgs e) { Invalidate(); base.OnLostFocus(e); }
    protected override void OnKeyDown(KeyEventArgs e) { if (e.KeyCode == Keys.Space || e.KeyCode == Keys.Return) OnClick(EventArgs.Empty); base.OnKeyDown(e); }
    protected override void OnPaint(PaintEventArgs e) {
        e.Graphics.Clear(Ui.Side);
        var r = new Rectangle(Ui.S(10), Ui.S(2), Width - Ui.S(20), Height - Ui.S(4));
        if (on || over || Focused) Ui.Box(e.Graphics, r, Ui.S(6), on ? Ui.SideOn : Ui.SideHover, Ui.SideText, Focused && !on ? 1 : 0);
        r.X += Ui.S(14); r.Width -= Ui.S(20);
        TextRenderer.DrawText(e.Graphics, Text, Font, r, on ? Color.White : Ui.SideText, Ui.One);
    }
}

// one player on the Controllers page: who they are and what they play with
class PlayerCard : Control {
    public string Status = "";
    public bool Live, On;
    public PlayerCard(int n) {
        Text = "Player " + n; Cursor = Cursors.Hand; TabStop = true;
        SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw | ControlStyles.Selectable, true);
    }
    protected override void OnKeyDown(KeyEventArgs e) { if (e.KeyCode == Keys.Space || e.KeyCode == Keys.Return) OnClick(EventArgs.Empty); base.OnKeyDown(e); }
    protected override void OnGotFocus(EventArgs e) { Invalidate(); base.OnGotFocus(e); }
    protected override void OnLostFocus(EventArgs e) { Invalidate(); base.OnLostFocus(e); }
    protected override void OnPaint(PaintEventArgs e) {
        var g = e.Graphics;
        g.Clear(Ui.Page);
        Ui.Box(g, new Rectangle(1, 1, Width - 2, Height - 2), Ui.S(8), On ? Ui.Tint : Ui.Card, On || Focused ? Ui.Accent : Ui.Line, On ? Ui.S(2) : 1);
        int p = Ui.S(14), dot = Ui.S(8);
        using (var f = Ui.F(10.5f, true)) {
            TextRenderer.DrawText(g, Text, f, new Rectangle(p, Ui.S(10), Width - 2 * p, Ui.S(24)), Ui.Ink, Ui.One);
            using (var b = new SolidBrush(Live ? Ui.Accent : Ui.Line)) g.FillEllipse(b, Width - p - dot, Ui.S(18), dot, dot);
        }
        using (var f = Ui.F(9, false))
            TextRenderer.DrawText(g, Status, f, new Rectangle(p, Ui.S(34), Width - 2 * p, Height - Ui.S(40)), Ui.Muted, Ui.Wrap | TextFormatFlags.EndEllipsis);
    }
}

// the bindings: group headings and one line per action with its inputs as chips; pressed ones light up
class BindRow { public string Heading, Name, Note; public ActionInfo Action; public List<string> Chips = new List<string>(), Keys = new List<string>(); }
class BindList : ListBox {
    public readonly HashSet<string> Pressed = new HashSet<string>();
    public BindList() {
        DrawMode = DrawMode.OwnerDrawVariable; BorderStyle = BorderStyle.None; IntegralHeight = false; BackColor = Ui.Card; Font = Ui.F(9.5f, false);
        SetStyle(ControlStyles.OptimizedDoubleBuffer | ControlStyles.ResizeRedraw, true);
    }
    protected override void OnMeasureItem(MeasureItemEventArgs e) {
        if (e.Index >= 0 && e.Index < Items.Count) e.ItemHeight = Ui.S(((BindRow)Items[e.Index]).Heading != null ? 38 : 34);
    }
    protected override void OnDrawItem(DrawItemEventArgs e) {
        if (e.Index < 0 || e.Index >= Items.Count || e.Bounds.Width < 10) return;
        var row = (BindRow)Items[e.Index];
        // drawn whole, so a press lights up without flicker (a screen-compatible buffer: text on a Bitmap comes out rough)
        using (var buf = BufferedGraphicsManager.Current.Allocate(e.Graphics, e.Bounds)) {
            Draw(buf.Graphics, row, e.Bounds, (e.State & DrawItemState.Selected) != 0);
            buf.Render(e.Graphics);
        }
    }
    void Draw(Graphics g, BindRow row, Rectangle at, bool sel) {
        g.Clear(Ui.Card);
        int m = Ui.S(16), W = at.Width, H = at.Height, Y = at.Y;   // (a list item starts at x 0)
        if (row.Heading != null) {
            using (var f = Ui.F(9, true)) TextRenderer.DrawText(g, row.Heading, f, new Rectangle(m, Y + Ui.S(8), W - 2 * m, H - Ui.S(8)), Ui.Accent, Ui.One);
            return;
        }
        if (sel) Ui.Box(g, new Rectangle(Ui.S(6), Y + 1, W - Ui.S(12), H - 2), Ui.S(6), Ui.Tint, Ui.Tint, 0);
        else using (var pen = new Pen(Ui.Page)) g.DrawLine(pen, m, Y + H - 1, W - m, Y + H - 1);
        int split = W * 54 / 100, nw = Ui.TextW(row.Name, Font);
        TextRenderer.DrawText(g, row.Name, Font, new Rectangle(m, Y, split - m, H), Ui.Ink, Ui.One);
        if (row.Note != null && m + nw + Ui.S(40) < split)
            using (var f = Ui.F(8.5f, false)) TextRenderer.DrawText(g, row.Note, f, new Rectangle(m + nw + Ui.S(6), Y, split - m - nw - Ui.S(10), H), Ui.Muted, Ui.One);
        int x = split;
        using (var f = Ui.F(9, true)) {
            if (row.Chips.Count == 0) TextRenderer.DrawText(g, "Not set", f, new Rectangle(x, Y, W - x - m, H), Ui.Muted, Ui.One);
            for (int i = 0; i < row.Chips.Count; i++) {
                int w = Ui.TextW(row.Chips[i], f) + Ui.S(12);
                if (x + w > W - m) { TextRenderer.DrawText(g, "...", f, new Rectangle(x, Y, W - x, H), Ui.Muted, Ui.One); break; }
                bool lit = Pressed.Contains(row.Keys[i]);
                var r = new Rectangle(x, Y + Ui.S(5), w, H - Ui.S(10));
                Ui.Box(g, r, Ui.S(5), lit ? Ui.Accent : Ui.Chip, Ui.Line, 0);
                TextRenderer.DrawText(g, row.Chips[i], f, r, lit ? Color.White : Ui.Ink, Ui.One | TextFormatFlags.HorizontalCenter);
                x += w + Ui.S(6);
            }
        }
    }
    public void Lit(string binding, bool on) {
        if (on ? !Pressed.Add(binding) : !Pressed.Remove(binding)) return;
        for (int i = 0; i < Items.Count; i++) if (((BindRow)Items[i]).Keys.Contains(binding)) Invalidate(GetItemRectangle(i));
    }
}
