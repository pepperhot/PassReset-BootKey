using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;
using System.Text.RegularExpressions;

namespace PassResetUI
{
    public class SamUser
    {
        public string Rid { get; set; }      // décimal, lisible
        public string Name { get; set; }
        public string Admin { get; set; }
        public string State { get; set; }
        public string KeyName { get; set; }   // nom de clé SAM (8 hex), usage interne
    }

    /// <summary>
    /// Logique de réinitialisation, 100% native (reconstruite depuis le reverse de RecoverySuiteDll) :
    ///  - "mettre à blanc" = longueurs de hash LM/NT à 0 dans la valeur V (pas de crypto AES nécessaire)
    ///  - "déverrouiller/activer" = effacer ACB_DISABLED + ACB_AUTOLOCK dans la valeur F
    /// </summary>
    public static class SamEditor
    {
        // Offsets dans l'en-tête de la valeur V (table de 17 entrées de 12 octets, 0x00..0xCC)
        private const int V_NAME_OFF = 0x0C, V_NAME_LEN = 0x10;   // entrée 1 : nom d'utilisateur
        private const int V_LM_LEN   = 0xA0;                      // entrée 13 : longueur hash LM
        private const int V_NT_LEN   = 0xAC;                      // entrée 14 : longueur hash NT
        private const int V_HDR      = 0xCC;                      // données relatives à +0xCC

        // Valeur F : bits de contrôle du compte (ACB) à l'offset 0x38
        private const int F_ACB      = 0x38;
        private const ushort ACB_DISABLED = 0x0001;
        private const ushort ACB_AUTOLOCK = 0x0400;

        private static readonly Regex RidRx = new Regex("^[0-9A-Fa-f]{8}$");

        public static List<SamUser> ListUsers(string samPath)
        {
            var list = new List<SamUser>();
            var h = new RegHive(samPath);
            int users = h.FindPath("SAM", "Domains", "Account", "Users");
            if (users < 0) throw new Exception("Clé SAM\\Domains\\Account\\Users introuvable (fichier SAM valide ?).");

            foreach (var kv in h.SubKeys(users))
            {
                if (!RidRx.IsMatch(kv.Key) || kv.Key.Equals("Names", StringComparison.OrdinalIgnoreCase)) continue;
                int nk = kv.Value;
                int rid = int.Parse(kv.Key, NumberStyles.HexNumber);

                string name = "(inconnu)";
                string state = "actif";
                if (h.GetValue(nk, "V", out int vPos, out _))
                {
                    int off = h.ReadU32(vPos + V_NAME_OFF);
                    int len = h.ReadU32(vPos + V_NAME_LEN);
                    if (len > 0 && len < 512) name = Encoding.Unicode.GetString(h.Read(vPos + V_HDR + off, len));
                }
                if (h.GetValue(nk, "F", out int fPos, out _))
                {
                    ushort acb = h.ReadU16(fPos + F_ACB);
                    if ((acb & ACB_DISABLED) != 0 && (acb & ACB_AUTOLOCK) != 0) state = "désactivé+verrouillé";
                    else if ((acb & ACB_DISABLED) != 0) state = "désactivé";
                    else if ((acb & ACB_AUTOLOCK) != 0) state = "verrouillé";
                }

                list.Add(new SamUser
                {
                    Rid = rid.ToString(),
                    KeyName = kv.Key,
                    Name = name,
                    Admin = rid == 500 ? "oui (RID 500)" : "",
                    State = state
                });
            }
            return list;
        }

        public static string BlankPassword(string samPath, string ridKey)
        {
            var h = new RegHive(samPath);
            int nk = UserKey(h, ridKey);
            if (!h.GetValue(nk, "V", out int vPos, out _)) throw new Exception("Valeur V introuvable.");
            h.WriteU32(vPos + V_LM_LEN, 0); // longueur hash LM -> 0
            h.WriteU32(vPos + V_NT_LEN, 0); // longueur hash NT -> 0  => mot de passe vide
            h.Save(samPath);
            return "Mot de passe mis à blanc (longueurs LM/NT = 0).";
        }

        public static string UnlockEnable(string samPath, string ridKey)
        {
            var h = new RegHive(samPath);
            int nk = UserKey(h, ridKey);
            if (!h.GetValue(nk, "F", out int fPos, out _)) throw new Exception("Valeur F introuvable.");
            ushort acb = h.ReadU16(fPos + F_ACB);
            ushort before = acb;
            acb &= unchecked((ushort)~(ACB_DISABLED | ACB_AUTOLOCK));
            h.WriteU16(fPos + F_ACB, acb);
            h.Save(samPath);
            return $"Flags ACB : 0x{before:X4} -> 0x{acb:X4} (désactivé/verrouillé effacés).";
        }

        private static int UserKey(RegHive h, string ridKey)
        {
            int users = h.FindPath("SAM", "Domains", "Account", "Users");
            int nk = users < 0 ? -1 : h.FindSubKey(users, ridKey);
            if (nk < 0) throw new Exception("Compte introuvable : " + ridKey);
            return nk;
        }
    }
}
