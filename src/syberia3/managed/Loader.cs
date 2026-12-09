// Syberia 3 日本語化: ゲームの文章の表（LocalizationManager.m_Texts と m_InventoryObjects）を日本語に差し替え、
// TextMesh Pro のフォント資産の中身を日本語の字の入ったものに入れ替える。
// 訳文はゲームのフォルダの Syberia3_JP\text.txt（UTF-8、キー<TAB>訳）。消せば英語に戻る。
using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Text;
using UnityEngine;

namespace S3JP
{
    public static class Loader
    {
        public static string Dir;
        public static int Frame;

        public static void Log(string s)
        {
#if S3JP_TEST
            try { File.AppendAllText(Path.Combine(Dir ?? ".", "s3jp_cs.txt"), "[" + Frame + "] " + s + "\n"); } catch { }
#endif
        }

        public static void Init()
        {
            Dir = Path.Combine(Path.GetDirectoryName(Application.dataPath), "Syberia3_JP");
            Log("init " + Dir);
            try { Texts.Load(); } catch (Exception e) { Log("text load: " + e); }
            var go = new GameObject("S3JP");
            UnityEngine.Object.DontDestroyOnLoad(go);
            go.hideFlags = HideFlags.HideAndDontSave;
            go.AddComponent<Runner>();
#if S3JP_TEST
            Application.runInBackground = true;
#endif
        }
    }

    public class Runner : MonoBehaviour
    {
        void Update()
        {
            Loader.Frame++;
            try { Texts.Tick(); } catch (Exception e) { Loader.Log("Texts.Tick: " + e); }
            try { Fonts.Tick(); } catch (Exception e) { Loader.Log("Fonts.Tick: " + e); }
#if S3JP_TEST
            try { Test.Tick(); } catch (Exception e) { Loader.Log("Test.Tick: " + e); }
#endif
        }
    }

    public static class Texts
    {
        public static Dictionary<string, string> Ja = new Dictionary<string, string>();
        public static Dictionary<string, string> ObjNames = new Dictionary<string, string>();
        const string MARK = "__S3JP_MARK";
        static readonly BindingFlags SF = BindingFlags.Static | BindingFlags.NonPublic | BindingFlags.Public;
        static readonly BindingFlags IF = BindingFlags.Instance | BindingFlags.NonPublic | BindingFlags.Public;
        static FieldInfo fTexts, fObjs, fLoaded;
        static MethodInfo mReset;

        public static string Unesc(string s)
        {
            if (s.IndexOf('\\') < 0) return s;
            var b = new StringBuilder();
            for (int i = 0; i < s.Length; i++)
            {
                char c = s[i];
                if (c == '\\' && i + 1 < s.Length)
                {
                    char n = s[++i];
                    if (n == 'n') b.Append('\n');
                    else if (n == 't') b.Append('\t');
                    else b.Append(n);
                }
                else b.Append(c);
            }
            return b.ToString();
        }

        public static void Load()
        {
            string p = Path.Combine(Loader.Dir, "text.txt");
            if (!File.Exists(p)) { Loader.Log("no " + p); return; }
            foreach (var line in File.ReadAllLines(p, Encoding.UTF8))
            {
                if (line.Length == 0 || line[0] == '#') continue;
                int t = line.IndexOf('\t');
                if (t <= 0) continue;
                string k = line.Substring(0, t), v = Unesc(line.Substring(t + 1));
                if (k.StartsWith("@obj:")) ObjNames[k.Substring(5)] = v;
                else Ja[k] = v;
            }
            Loader.Log("text " + Ja.Count + " obj " + ObjNames.Count);
        }

        // キーの絵（KUIRewiredKeyCode）はキーボードのキーの名前なので英語のまま（UI_Back の "Back" は BackSpace キー）
        public static readonly Dictionary<string, string> En = new Dictionary<string, string>();
        static int keyFrame;

        static void KeyCaps()
        {
            if (++keyFrame % 10 != 0 || En.Count == 0) return;
            foreach (var kc in UnityEngine.Object.FindObjectsOfType<KUIRewiredKeyCode>())
            {
                var tp = kc.GetComponent<KUITextPanel>();
                string en;
                if (tp == null || tp.m_Text == null || string.IsNullOrEmpty(tp.m_TextId) || !En.TryGetValue(tp.m_TextId, out en)) continue;
                if (tp.m_Text.text != en) tp.m_Text.text = en;
            }
        }

        public static void Tick()
        {
            try { KeyCaps(); } catch (Exception e) { if (keyFrame < 100) Loader.Log("keycaps: " + e.Message); }
            if (fTexts == null)
            {
                var t = typeof(LocalizationManager);
                fTexts = t.GetField("m_Texts", SF);
                fObjs = t.GetField("m_InventoryObjects", SF);
                fLoaded = t.GetField("m_LanguageLoaded", SF);
                mReset = t.GetMethod("ResetKUITextLabels", IF);
            }
            if (!(bool)fLoaded.GetValue(null)) return;
            var texts = (Dictionary<string, string>)fTexts.GetValue(null);
            if (texts.Count == 0 || texts.ContainsKey(MARK)) return;
            int n = 0;
            var keys = new List<string>(texts.Keys);
            foreach (var k in keys)
            {
                string v;
                if (Ja.TryGetValue(k, out v)) { En[k] = texts[k]; texts[k] = v; n++; }
            }
            var objs = (System.Collections.IDictionary)fObjs.GetValue(null);
            int m = 0;
            foreach (System.Collections.DictionaryEntry e in objs)
            {
                string v;
                if (ObjNames.TryGetValue((string)e.Key, out v))
                {
                    var f = (LocalizationManager.InventoryObjectFields)e.Value;
                    f.m_Name = v;
                    m++;
                }
            }
            texts[MARK] = "1";
            Loader.Log("patched texts " + n + "/" + keys.Count + " objs " + m + "/" + objs.Count + " lang " + LocalizationManager.m_CurrentLanguage);
            var lm = UnityEngine.Object.FindObjectOfType<LocalizationManager>();
            if (lm != null && mReset != null) mReset.Invoke(lm, null);
        }
    }
}
