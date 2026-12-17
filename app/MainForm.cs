using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Windows.Forms;

namespace PassResetUI
{
    public class MainForm : Form
    {
        // Palette
        static readonly Color Bg      = Color.FromArgb(15, 20, 32);
        static readonly Color Panel   = Color.FromArgb(20, 26, 40);
        static readonly Color Fg      = Color.FromArgb(230, 233, 239);
        static readonly Color Muted   = Color.FromArgb(139, 151, 171);
        static readonly Color Blue    = Color.FromArgb(31, 111, 235);
        static readonly Color Danger  = Color.FromArgb(208, 54, 43);
        static readonly Color Ok      = Color.FromArgb(46, 160, 67);

        class WinInstall
        {
            public string ConfigDir;
            public string SamPath { get { return Path.Combine(ConfigDir, "SAM"); } }
            public string Display;
            public override string ToString() { return Display; }
        }

        ComboBox cbWindows;
        ListView lvUsers;
        TextBox txtLog;
        Label lblStatus;

        public MainForm()
        {
            Text = "Password Reset BootKey";
            BackColor = Bg; ForeColor = Fg;
            Font = new Font("Segoe UI", 10f);
            WindowState = FormWindowState.Maximized;
            StartPosition = FormStartPosition.CenterScreen;
            MinimumSize = new Size(900, 640);

            BuildUi();
            Load += (s, e) => { Log("Moteur SAM natif (C#) + WinForms. Recherche des installations Windows..."); ScanWindows(); };
        }

        Button MakeButton(string text, Color back, int x, int y, int w, EventHandler onClick, AnchorStyles anchor = AnchorStyles.Top | AnchorStyles.Left)
        {
            var b = new Button
            {
                Text = text, Left = x, Top = y, Width = w, Height = 34,
                FlatStyle = FlatStyle.Flat, BackColor = back, ForeColor = Color.White, Anchor = anchor
            };
            b.FlatAppearance.BorderSize = 0;
            b.Click += onClick;
            return b;
        }

        void BuildUi()
        {
            var title = new Label { Text = "🔑  Password Reset BootKey", Left = 20, Top = 14, Width = 600, Height = 30, Font = new Font("Segoe UI", 16f, FontStyle.Bold), ForeColor = Fg };
            var sub = new Label { Text = "Réinitialisation hors-ligne des comptes Windows — moteur natif (SAM)", Left = 22, Top = 46, Width = 700, Height = 20, ForeColor = Muted };
            Controls.Add(title); Controls.Add(sub);

            // 1. Installation Windows
            var l1 = new Label { Text = "1 · Installation Windows", Left = 20, Top = 80, Width = 300, ForeColor = Muted };
            cbWindows = new ComboBox { Left = 20, Top = 102, Width = 460, DropDownStyle = ComboBoxStyle.DropDownList, FlatStyle = FlatStyle.Flat, BackColor = Panel, ForeColor = Fg };
            var bScan = MakeButton("🔍  Rechercher", Blue, 490, 101, 160, (s, e) => ScanWindows());
            Controls.Add(l1); Controls.Add(cbWindows); Controls.Add(bScan);

            // 2. Comptes
            var l2 = new Label { Text = "2 · Comptes utilisateurs", Left = 20, Top = 146, Width = 300, ForeColor = Muted };
            lvUsers = new ListView
            {
                Left = 20, Top = 168, Width = 630, Height = 260, View = View.Details,
                FullRowSelect = true, GridLines = false, HideSelection = false,
                BackColor = Panel, ForeColor = Fg, Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Bottom
            };
            lvUsers.Columns.Add("RID", 90);
            lvUsers.Columns.Add("Utilisateur", 280);
            lvUsers.Columns.Add("Admin", 90);
            lvUsers.Columns.Add("État", 160);
            var bList = MakeButton("👥  Lister les comptes", Blue, 20, 436, 200, (s, e) => ListUsers(), AnchorStyles.Left | AnchorStyles.Bottom);
            Controls.Add(l2); Controls.Add(lvUsers); Controls.Add(bList);

            // 3. Actions
            var l3 = new Label { Text = "3 · Action sur le compte sélectionné", Left = 20, Top = 480, Width = 400, ForeColor = Muted, Anchor = AnchorStyles.Left | AnchorStyles.Bottom };
            var bBlank   = MakeButton("🔓  Mot de passe à blanc", Danger, 20,  502, 210, (s, e) => Do("mot de passe à blanc", true, false),  AnchorStyles.Left | AnchorStyles.Bottom);
            var bUnlock  = MakeButton("🔑  Déverrouiller / activer", Blue,  240, 502, 200, (s, e) => Do("déverrouillage/activation", false, true), AnchorStyles.Left | AnchorStyles.Bottom);
            var bAll     = MakeButton("⚡  Tout (blanc + déverr.)",  Ok,    450, 502, 200, (s, e) => Do("blanc + déverrouillage", true, true),   AnchorStyles.Left | AnchorStyles.Bottom);
            var bPromote = MakeButton("⭐  Promouvoir admin",       Blue,  20,  542, 210, (s, e) => Promote(),                                 AnchorStyles.Left | AnchorStyles.Bottom);
            Controls.Add(l3); Controls.Add(bBlank); Controls.Add(bUnlock); Controls.Add(bAll); Controls.Add(bPromote);

            // Journal (droite)
            var lLog = new Label { Text = "Journal", Left = 670, Top = 80, Width = 200, ForeColor = Muted, Anchor = AnchorStyles.Top | AnchorStyles.Right };
            txtLog = new TextBox
            {
                Left = 670, Top = 102, Width = 340, Height = 480, Multiline = true, ReadOnly = true,
                ScrollBars = ScrollBars.Vertical, BackColor = Color.FromArgb(10, 14, 24), ForeColor = Color.FromArgb(183, 247, 194),
                Font = new Font("Consolas", 9f), BorderStyle = BorderStyle.FixedSingle,
                Anchor = AnchorStyles.Top | AnchorStyles.Right | AnchorStyles.Bottom
            };
            Controls.Add(lLog); Controls.Add(txtLog);

            // Footer
            lblStatus = new Label { Text = "Prêt.", Left = 20, Top = 600, Width = 500, ForeColor = Muted, Anchor = AnchorStyles.Left | AnchorStyles.Bottom };
            var bCmd      = MakeButton("🖥️  Invite", Color.FromArgb(57, 65, 85), 640, 596, 110, (s, e) => Try(() => Process.Start("cmd.exe")), AnchorStyles.Right | AnchorStyles.Bottom);
            var bReboot   = MakeButton("🔄  Redémarrer", Color.FromArgb(57, 65, 85), 756, 596, 130, (s, e) => Pe("reboot"), AnchorStyles.Right | AnchorStyles.Bottom);
            var bShutdown = MakeButton("⏻  Éteindre", Danger, 892, 596, 118, (s, e) => Pe("shutdown"), AnchorStyles.Right | AnchorStyles.Bottom);
            Controls.Add(lblStatus); Controls.Add(bCmd); Controls.Add(bReboot); Controls.Add(bShutdown);
        }

        void Log(string s) { txtLog.AppendText(s + Environment.NewLine); }
        void Status(string s) { lblStatus.Text = s; }

        // ----- 1. Scan -----
        void ScanWindows()
        {
            cbWindows.Items.Clear();
            foreach (var d in DriveInfo.GetDrives())
            {
                try
                {
                    if (!d.IsReady) continue;
                    string cfg = Path.Combine(d.RootDirectory.FullName, @"Windows\System32\config");
                    if (File.Exists(Path.Combine(cfg, "SAM")))
                    {
                        cbWindows.Items.Add(new WinInstall { ConfigDir = cfg, Display = d.RootDirectory.FullName + "  (" + d.DriveFormat + ")" });
                        Log("Installation trouvée : " + cfg);
                    }
                }
                catch (Exception ex) { Log("  (lecteur ignoré : " + ex.Message + ")"); }
            }
            if (cbWindows.Items.Count > 0) { cbWindows.SelectedIndex = 0; ListUsers(); }
            else Log("Aucune installation Windows détectée (ruche SAM introuvable).");
            Status(cbWindows.Items.Count + " installation(s) détectée(s).");
        }

        WinInstall Selected()
        {
            var w = cbWindows.SelectedItem as WinInstall;
            if (w == null) MessageBox.Show("Sélectionne d'abord une installation Windows.");
            return w;
        }

        // ----- 2. Comptes -----
        void ListUsers()
        {
            var w = Selected(); if (w == null) return;
            lvUsers.Items.Clear();
            try
            {
                foreach (var u in SamEditor.ListUsers(w.SamPath))
                {
                    var it = new ListViewItem(new[] { u.Rid, u.Name, u.Admin, u.State }) { Tag = u };
                    lvUsers.Items.Add(it);
                }
                Log(lvUsers.Items.Count + " compte(s) lus dans " + w.SamPath);
                Status(lvUsers.Items.Count + " compte(s). Sélectionne un compte puis une action.");
            }
            catch (Exception ex) { Log("ERREUR lecture SAM : " + ex.Message); Status("Erreur de lecture."); }
        }

        SamUser SelectedUser()
        {
            if (lvUsers.SelectedItems.Count == 0) { MessageBox.Show("Sélectionne un compte dans la liste."); return null; }
            return lvUsers.SelectedItems[0].Tag as SamUser;
        }

        // ----- 3. Actions -----
        void Do(string what, bool blank, bool unlock)
        {
            var w = Selected(); if (w == null) return;
            var u = SelectedUser(); if (u == null) return;
            if (MessageBox.Show("Appliquer : " + what + "\nsur « " + u.Name + " » (RID " + u.Rid + ") ?\n\nModifie la ruche : " + w.SamPath,
                    "Confirmer", MessageBoxButtons.YesNo, MessageBoxIcon.Warning) != DialogResult.Yes) return;
            try
            {
                if (blank) Log("• " + SamEditor.BlankPassword(w.SamPath, u.KeyName));
                if (unlock) Log("• " + SamEditor.UnlockEnable(w.SamPath, u.KeyName));
                Log("=> OK : " + what + " pour « " + u.Name + " ».\n");
                ListUsers();
                Status("Action terminée : " + what + ".");
            }
            catch (Exception ex) { Log("ERREUR : " + ex.Message); Status("Erreur pendant l'action."); }
        }

        void Promote()
        {
            MessageBox.Show("La promotion administrateur (édition de l'appartenance au groupe) n'est pas encore implémentée dans le moteur natif. À ajouter ensuite.",
                "À venir", MessageBoxButtons.OK, MessageBoxIcon.Information);
        }

        // ----- utilitaires PE -----
        void Try(Action a) { try { a(); } catch (Exception ex) { Log(ex.Message); } }
        void Pe(string arg)
        {
            string label = arg == "reboot" ? "Redémarrer" : "Éteindre";
            if (MessageBox.Show(label + " ?", "Confirmer", MessageBoxButtons.YesNo) != DialogResult.Yes) return;
            Try(() => Process.Start(new ProcessStartInfo("wpeutil") { Arguments = arg, UseShellExecute = false }));
        }
    }
}
