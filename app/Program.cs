using System;
using System.IO;
using System.Windows.Forms;

namespace PassResetUI
{
    internal static class Program
    {
        [STAThread]
        static void Main()
        {
            AppDomain.CurrentDomain.UnhandledException += (s, e) => Dump(e.ExceptionObject as Exception);
            try
            {
                Application.EnableVisualStyles();
                Application.SetCompatibleTextRenderingDefault(false);
                Application.Run(new MainForm());
            }
            catch (Exception ex)
            {
                Dump(ex);
            }
        }

        // En WinPE, si l'appli plante au demarrage, on ecrit l'erreur sur X:\ et on l'affiche,
        // au lieu de laisser un ecran noir (winpeshl a remplace le shell par cette appli).
        static void Dump(Exception ex)
        {
            string msg = ex != null ? ex.ToString() : "Erreur inconnue";
            try { File.WriteAllText(@"X:\pcrash.txt", DateTime.Now + "\r\n" + msg); } catch { }
            try { MessageBox.Show(msg, "PassReset — erreur de démarrage"); } catch { }
        }
    }
}
