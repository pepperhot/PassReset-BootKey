using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

namespace PassResetUI
{
    /// <summary>
    /// Lecteur/éditeur minimal de ruche de registre Windows (format "regf").
    /// Suffisant pour naviguer dans SAM et lire/écrire les valeurs V et F.
    /// On modifie uniquement des octets DANS une valeur existante (taille inchangée) :
    /// pas de réallocation de cellule, et l'en-tête (checksum/séquence) n'est pas touché.
    /// </summary>
    public class RegHive
    {
        private readonly byte[] _d;
        private const int BASE = 0x1000; // les offsets de cellules sont relatifs à 0x1000

        public RegHive(string path) { _d = File.ReadAllBytes(path); }
        public void Save(string path) { File.WriteAllBytes(path, _d); }

        private ushort U16(int p) => BitConverter.ToUInt16(_d, p);
        private int U32(int p) => BitConverter.ToInt32(_d, p);

        // Début de l'enregistrement d'une cellule référencée par 'off' (relatif 0x1000).
        private int Rec(int off) => BASE + off + 4; // +4 : saute le champ taille de cellule

        public int RootKey => Rec(U32(0x24)); // offset de la clé racine dans l'en-tête

        // ---- clés (nk) -------------------------------------------------------
        private string NkName(int nk)
        {
            int len = U16(nk + 0x48);
            ushort flags = U16(nk + 0x02);
            // bit 0x20 : nom en ASCII compressé (cas des clés SAM)
            if ((flags & 0x20) != 0) return Encoding.ASCII.GetString(_d, nk + 0x4C, len);
            return Encoding.Unicode.GetString(_d, nk + 0x4C, len);
        }

        public IEnumerable<KeyValuePair<string, int>> SubKeys(int nk)
        {
            int n = U32(nk + 0x14);
            int listOff = U32(nk + 0x1C);
            if (n == 0 || listOff == -1) yield break;
            foreach (var o in WalkList(Rec(listOff)))
                yield return new KeyValuePair<string, int>(NkName(o), o);
        }

        // Parcourt lf/lh/li/ri et renvoie les offsets d'enregistrement nk.
        private IEnumerable<int> WalkList(int list)
        {
            string id = Encoding.ASCII.GetString(_d, list, 2);
            int count = U16(list + 2);
            if (id == "lf" || id == "lh")
            {
                for (int i = 0; i < count; i++)
                    yield return Rec(U32(list + 4 + i * 8)); // {offset, hash}
            }
            else if (id == "li")
            {
                for (int i = 0; i < count; i++)
                    yield return Rec(U32(list + 4 + i * 4));
            }
            else if (id == "ri")
            {
                for (int i = 0; i < count; i++)
                    foreach (var o in WalkList(Rec(U32(list + 4 + i * 4))))
                        yield return o;
            }
        }

        public int FindSubKey(int nk, string name)
        {
            foreach (var kv in SubKeys(nk))
                if (string.Equals(kv.Key, name, StringComparison.OrdinalIgnoreCase)) return kv.Value;
            return -1;
        }

        public int FindPath(params string[] path)
        {
            int cur = RootKey;
            foreach (var p in path) { cur = FindSubKey(cur, p); if (cur < 0) return -1; }
            return cur;
        }

        // ---- valeurs (vk) ----------------------------------------------------
        /// <summary>Position ABSOLUE (dans le fichier) et longueur des données d'une valeur.</summary>
        public bool GetValue(int nk, string valName, out int dataPos, out int dataLen)
        {
            dataPos = 0; dataLen = 0;
            int n = U32(nk + 0x24);
            int vlistOff = U32(nk + 0x28);
            if (n == 0 || vlistOff == -1) return false;
            int vlist = Rec(vlistOff);
            for (int i = 0; i < n; i++)
            {
                int vk = Rec(U32(vlist + i * 4));
                int nameLen = U16(vk + 0x02);
                ushort flags = U16(vk + 0x10);
                string name = (flags & 1) != 0
                    ? Encoding.ASCII.GetString(_d, vk + 0x14, nameLen)
                    : Encoding.Unicode.GetString(_d, vk + 0x14, nameLen);
                if (!string.Equals(name, valName, StringComparison.OrdinalIgnoreCase)) continue;

                int rawLen = U32(vk + 0x04);
                int dataOff = U32(vk + 0x08);
                int len = rawLen & 0x7FFFFFFF;
                if ((uint)rawLen >= 0x80000000) // données inline (<=4 octets) — pas le cas de V/F
                { dataPos = vk + 0x08; dataLen = len; return true; }
                dataPos = Rec(dataOff); dataLen = len;
                return true;
            }
            return false;
        }

        // ---- accès octets ----------------------------------------------------
        public byte[] Read(int pos, int len) { var b = new byte[len]; Array.Copy(_d, pos, b, 0, len); return b; }
        public int ReadU32(int pos) => BitConverter.ToInt32(_d, pos);
        public ushort ReadU16(int pos) => BitConverter.ToUInt16(_d, pos);
        public void WriteU32(int pos, uint v) { Buffer.BlockCopy(BitConverter.GetBytes(v), 0, _d, pos, 4); }
        public void WriteU16(int pos, ushort v) { Buffer.BlockCopy(BitConverter.GetBytes(v), 0, _d, pos, 2); }
    }
}
