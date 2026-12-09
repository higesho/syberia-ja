// 日本語のフォント: Syberia3_JP\font_gothic.bin / font_hand.bin（SDF アトラスと字の表）を読み、
// 読み込まれた TMP のフォント資産の中身（字の表・アトラス・面の数値）をそっくり入れ替える。
// この版の TextMesh Pro には代わりのフォントの仕組みがないため、資産そのものを書き換える。
using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using UnityEngine;
using TMPro;

namespace S3JP
{
    public class JFont
    {
        public float PointSize, LineHeight, Ascender, Descender;
        public int W, H, Pad;
        public TMP_Glyph[] Glyphs;
        public Texture2D Atlas;

        public static JFont Load(string path)
        {
            if (!File.Exists(path)) return null;
            byte[] data = File.ReadAllBytes(path);
            var r = new BinaryReader(new MemoryStream(data));
            if (new string(r.ReadChars(4)) != "S3JF" || r.ReadUInt32() != 1) return null;
            var f = new JFont();
            f.PointSize = r.ReadSingle(); f.LineHeight = r.ReadSingle(); f.Ascender = r.ReadSingle(); f.Descender = r.ReadSingle();
            f.W = r.ReadInt32(); f.H = r.ReadInt32(); f.Pad = r.ReadInt32();
            int cnt = r.ReadInt32();
            f.Glyphs = new TMP_Glyph[cnt];
            for (int i = 0; i < cnt; i++)
            {
                var g = new TMP_Glyph();
                g.id = r.ReadInt32(); g.x = r.ReadSingle(); g.y = r.ReadSingle(); g.width = r.ReadSingle(); g.height = r.ReadSingle();
                g.xOffset = r.ReadSingle(); g.yOffset = r.ReadSingle(); g.xAdvance = r.ReadSingle();
                f.Glyphs[i] = g;
            }
            var px = r.ReadBytes(f.W * f.H);
            f.Atlas = new Texture2D(f.W, f.H, TextureFormat.Alpha8, false, true);
            f.Atlas.name = "S3JP " + Path.GetFileNameWithoutExtension(path);
            f.Atlas.filterMode = FilterMode.Bilinear;
            f.Atlas.wrapMode = TextureWrapMode.Clamp;
            f.Atlas.LoadRawTextureData(px);
            f.Atlas.Apply(false, true);
            UnityEngine.Object.DontDestroyOnLoad(f.Atlas);
            return f;
        }
    }

    public static class Fonts
    {
        static JFont gothic, hand;
        static bool loaded;
        static readonly HashSet<int> done = new HashSet<int>();
        static readonly BindingFlags IF = BindingFlags.Instance | BindingFlags.NonPublic | BindingFlags.Public;
        static FieldInfo fLineBreak = typeof(TMP_FontAsset).GetField("m_lineBreakingInfo", IF);
        // 行頭に来てはいけない字（この字の前では折り返さない）
        const string FOLLOW = "、。，．・：；？！ー―…‥々ゝゞヽヾぁぃぅぇぉっゃゅょゎァィゥェォッャュョヮヵヶ」』）］｝〕〉》】〟’”｣！？";
        // 行末に来てはいけない字（この字の後では折り返さない）
        const string LEAD = "「『（［｛〔〈《【〝‘“｢";
        // 手書きの書類に使われるフォント
        static readonly string[] HAND = { "DJB MESSY", "FOX IN THE SNOW", "NOTHINGYOUCOULDDO", "OWN WRITTEN", "EASY SPEECH", "HITCH-HIKE" };
        public static float Scale = 1.15f;   // 英語の字と並べたときの日本語の大きさ
        static int tick;
        static readonly Dictionary<int, TMP_FontAsset> pending = new Dictionary<int, TMP_FontAsset>();

        static bool HasJa(string s)
        {
            if (string.IsNullOrEmpty(s)) return false;
            foreach (char c in s) if (c >= 0x3000) return true;
            return false;
        }

        public static void Tick()
        {
            if (!loaded)
            {
                loaded = true;
                try { gothic = JFont.Load(Path.Combine(Loader.Dir, "font_gothic.bin")); } catch (Exception e) { Loader.Log("gothic: " + e); }
                try { hand = JFont.Load(Path.Combine(Loader.Dir, "font_hand.bin")); } catch (Exception e) { Loader.Log("hand: " + e); }
                if (hand == null) hand = gothic;
                Loader.Log("fonts " + (gothic != null ? gothic.Glyphs.Length : -1) + " " + (hand != null ? hand.Glyphs.Length : -1));
            }
            if (gothic == null) return;
            if (++tick % 15 != 1) return;
            bool any = false;
            foreach (var fa in Resources.FindObjectsOfTypeAll<TMP_FontAsset>())
            {
                if (fa == null || done.Contains(fa.GetInstanceID())) continue;
                done.Add(fa.GetInstanceID());
                string n = fa.name.ToUpperInvariant();
                // 名前に RU の語があるもの（cour SDF_RU、Hitch-hike RU SDF など）: 書類の現物に書かれたロシア語だけを描くフォント。
                // 訳は「読む」の画面に出るので、差し替えない（差し替えると崩れる）
                if (n.Contains("YOUKOL") || n.Contains("EMPTY_FONT") || Array.IndexOf(n.Split(' ', '_', '-'), "RU") >= 0) continue;
                // 画面の文（メニュー・字幕など）のフォントはすぐ差し替える。
                // それ以外（書類の現物の英語の手書きなど）は、日本語を描くときまで差し替えない（差し替えると英語の配置が崩れる）
                if (!(n.StartsWith("BULLN") || n.StartsWith("ARIAL") || n.Contains("CUSTOM")))
                {
                    pending[fa.GetInstanceID()] = fa;
                    continue;
                }
                try { Swap(fa, gothic); any = true; }
                catch (Exception e) { Loader.Log("swap " + fa.name + ": " + e); }
            }
            if (pending.Count > 0)
            {
                foreach (var t in UnityEngine.Object.FindObjectsOfType<TMP_Text>())
                {
                    TMP_FontAsset fa = t != null ? t.font : null;
                    if (fa == null || !pending.ContainsKey(fa.GetInstanceID()) || !HasJa(t.text)) continue;
                    pending.Remove(fa.GetInstanceID());
                    string n = fa.name.ToUpperInvariant();
                    bool isHand = false;
                    foreach (var h in HAND) if (n.Contains(h)) isHand = true;
                    Loader.Log("late swap " + fa.name + (isHand ? " (hand)" : ""));
                    try { Swap(fa, isHand ? hand : gothic); any = true; }
                    catch (Exception e) { Loader.Log("swap " + fa.name + ": " + e); }
                }
            }
            // NGUI などの Unity の動的フォント: 足りない字は BIZ UDPGothic などの Windows のフォントから描く
            foreach (var f in Resources.FindObjectsOfTypeAll<Font>())
            {
                if (f == null || !f.dynamic || done.Contains(f.GetInstanceID())) continue;
                done.Add(f.GetInstanceID());
                var names = new List<string>(f.fontNames ?? new string[0]);
                foreach (var n in new[] { "BIZ UDPGothic", "Meiryo", "Yu Gothic", "MS Gothic" }) if (!names.Contains(n)) names.Add(n);
                f.fontNames = names.ToArray();
                Loader.Log("dynamic font " + f.name + ": " + string.Join(",", f.fontNames));
            }
            if (any) Refresh();
        }

        static void Swap(TMP_FontAsset fa, JFont jf)
        {
            var old = fa.atlas;
            float ps = jf.PointSize / Scale;
            var fi = new FaceInfo();
            fi.Name = fa.fontInfo != null ? fa.fontInfo.Name : fa.name;
            fi.PointSize = ps;
            fi.Scale = 1f;
            fi.LineHeight = jf.LineHeight;
            fi.Baseline = 0f;
            fi.Ascender = jf.Ascender;
            fi.Descender = jf.Descender;
            fi.CenterLine = 0f;
            fi.SuperscriptOffset = jf.Ascender;
            fi.SubscriptOffset = jf.Descender * 0.5f;
            fi.SubSize = 0.5f;
            fi.Underline = jf.Descender * 0.5f;
            fi.UnderlineThickness = jf.PointSize * 0.05f;
            fi.Padding = 0f;
            fi.AtlasWidth = jf.W;
            fi.AtlasHeight = jf.H;
            fa.AddFaceInfo(fi);
            fa.AddGlyphInfo(jf.Glyphs);
            fa.AddKerningInfo(new KerningTable());
            fa.atlas = jf.Atlas;
            fa.ReadFontDefinition();
            var lb = new LineBreakingTable();
            foreach (char c in LEAD) if (!lb.leadingCharacters.ContainsKey(c)) lb.leadingCharacters.Add(c, c);
            foreach (char c in FOLLOW) if (!lb.followingCharacters.ContainsKey(c)) lb.followingCharacters.Add(c, c);
            fLineBreak.SetValue(fa, lb);
            int mats = 0;
            foreach (var m in Resources.FindObjectsOfTypeAll<Material>())
            {
                if (m == null || !m.HasProperty("_MainTex")) continue;
                if (m != fa.material && (old == null || m.mainTexture != old)) continue;
                m.SetTexture("_MainTex", jf.Atlas);
                if (m.HasProperty("_TextureWidth")) m.SetFloat("_TextureWidth", jf.W);
                if (m.HasProperty("_TextureHeight")) m.SetFloat("_TextureHeight", jf.H);
                if (m.HasProperty("_GradientScale")) m.SetFloat("_GradientScale", jf.Pad);
                mats++;
            }
            Loader.Log("swapped " + fa.name + " mats " + mats);
        }

        static void Refresh()
        {
            foreach (var t in Resources.FindObjectsOfTypeAll<TMP_Text>())
            {
                if (t == null || !t.gameObject.activeInHierarchy) continue;
                try { t.havePropertiesChanged = true; t.ForceMeshUpdate(); } catch { }
            }
        }
    }
}
