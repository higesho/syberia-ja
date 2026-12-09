// 試験用（S3JP_TEST のときだけ入る）: ゲームのフォルダの s3jp_cmd.txt の命令を実行し、結果を s3jp_out.txt に書く
//   fonts         読み込まれた TMP のフォント資産の数値
//   texts         表示中の TMP の文字と画面の位置
//   key K / ...   （入力は Input.cs）
#if S3JP_TEST
using System;
using System.IO;
using System.Text;
using UnityEngine;
using TMPro;

namespace S3JP
{
    public static class Test
    {
        const string CMD = "s3jp_cmd.txt", OUT = "s3jp_out.txt";

        public static void Tick()
        {
            Fake.Tick();
            if (!File.Exists(CMD)) return;
            string[] lines;
            try { lines = File.ReadAllLines(CMD); File.Delete(CMD); } catch { return; }
            var sb = new StringBuilder();
            foreach (var line in lines)
            {
                try { Run(line.Trim(), sb); } catch (Exception e) { sb.AppendLine("ERR " + line + ": " + e); }
            }
            sb.AppendLine("#done");
            File.WriteAllText(OUT, sb.ToString(), Encoding.UTF8);
        }

        static string Path(Transform t)
        {
            var s = t.name;
            for (var p = t.parent; p != null; p = p.parent) s = p.name + "/" + s;
            return s;
        }

        static void Run(string line, StringBuilder sb)
        {
            if (line.Length == 0) return;
            var a = line.Split(new[] { ' ' }, 2);
            switch (a[0])
            {
                case "fonts":
                    foreach (var f in Resources.FindObjectsOfTypeAll<TMP_FontAsset>())
                    {
                        var fi = f.fontInfo;
                        sb.AppendLine(string.Format("{0}\tpt {1} scale {2} lh {3} base {4} asc {5} desc {6} pad {7} atlas {8}x{9} glyphs {10} tex {11} {12} mat {13} shader {14} grad {15}",
                            f.name, fi.PointSize, fi.Scale, fi.LineHeight, fi.Baseline, fi.Ascender, fi.Descender, fi.Padding, fi.AtlasWidth, fi.AtlasHeight,
                            f.characterDictionary != null ? f.characterDictionary.Count : -1,
                            f.atlas ? f.atlas.width + "x" + f.atlas.height : "-", f.atlas ? f.atlas.format.ToString() : "-",
                            f.material ? f.material.name : "-", f.material ? f.material.shader.name : "-",
                            f.material && f.material.HasProperty("_GradientScale") ? f.material.GetFloat("_GradientScale").ToString() : "-"));
                    }
                    foreach (var m in Resources.FindObjectsOfTypeAll<Material>())
                        if (m.shader && m.shader.name.StartsWith("TextMeshPro"))
                            sb.AppendLine("MAT\t" + m.name + "\t" + m.shader.name + "\t" + (m.mainTexture ? m.mainTexture.name : "-"));
                    break;
                case "texts":
                    sb.AppendLine("screen " + Screen.width + "x" + Screen.height);
                    foreach (var t in UnityEngine.Object.FindObjectsOfType<TMP_Text>())
                    {
                        if (!t.gameObject.activeInHierarchy || string.IsNullOrEmpty(t.text)) continue;
                        var cam = Camera.main;
                        Vector3 p = t.transform.position;
                        var canvas = t.canvas;
                        if (canvas == null || canvas.renderMode != RenderMode.ScreenSpaceOverlay) p = cam ? cam.WorldToScreenPoint(p) : p;
                        sb.AppendLine(string.Format("{0},{1}\t{2}\t{3}\t{4}", (int)p.x, (int)(Screen.height - p.y), a.Length > 1 ? Path(t.transform) : t.name, t.font ? t.font.name : "-", t.text.Replace("\n", "\\n")));
                    }
                    break;
                case "shot":   // shot PATH: 画面をそのまま PNG に
                    Application.CaptureScreenshot(a[1]);
                    sb.AppendLine("shot " + a[1]);
                    break;
                case "ngui":
                    foreach (var f in Resources.FindObjectsOfTypeAll<UIFont>())
                        sb.AppendLine("UIFont	" + f.name + "	dyn " + (f.dynamicFont ? f.dynamicFont.name : "-") + "	size " + f.defaultSize + "	atlas " + (f.atlas ? f.atlas.name : "-") + "	replacement " + (f.replacement ? f.replacement.name : "-"));
                    foreach (var f in Resources.FindObjectsOfTypeAll<Font>())
                        sb.AppendLine("Font	" + f.name + "	dynamic " + f.dynamic + "	" + string.Join(",", f.fontNames ?? new string[0]));
                    foreach (var l in Resources.FindObjectsOfTypeAll<UILabel>())
                    {
                        if (l == null || string.IsNullOrEmpty(l.text)) continue;
                        sb.AppendLine("UILabel	" + (l.gameObject.activeInHierarchy ? "on" : "off") + "	" + l.name + "	" + (l.bitmapFont ? "bmp:" + l.bitmapFont.name : "") + (l.trueTypeFont ? "ttf:" + l.trueTypeFont.name : "") + "	" + l.fontSize + "	" + l.text.Replace("\n", "\\n"));
                    }
                    break;
                case "other":
                    foreach (var t in UnityEngine.Object.FindObjectsOfType<UnityEngine.UI.Text>())
                        sb.AppendLine("UI.Text\t" + t.name + "\t" + t.text);
                    foreach (var t in UnityEngine.Object.FindObjectsOfType<TextMesh>())
                        sb.AppendLine("TextMesh\t" + t.name + "\t" + t.text);
                    break;
                case "buttons":   // 押せるボタンの名前
                    foreach (var b in UnityEngine.Object.FindObjectsOfType<UnityEngine.UI.Selectable>())
                        if (b.gameObject.activeInHierarchy)
                            sb.AppendLine(b.GetType().Name + "\t" + Path(b.transform) + "\t" + (b.interactable ? "on" : "off"));
                    foreach (var b in UnityEngine.Object.FindObjectsOfType<UIButton>())
                        if (b.gameObject.activeInHierarchy) sb.AppendLine("UIButton\t" + Path(b.transform));
                    break;
                case "click":   // click NAME（名前か、パスの末尾）: ボタンを押す
                    {
                        int n = 0;
                        foreach (var t in UnityEngine.Object.FindObjectsOfType<Transform>())
                        {
                            if (!t.gameObject.activeInHierarchy) continue;
                            if (t.name != a[1] && !Path(t).EndsWith("/" + a[1])) continue;
                            var go = t.gameObject;
                            var btn = go.GetComponent<UnityEngine.UI.Button>();
                            if (btn != null) btn.onClick.Invoke();
                            else
                            {
                                var es = UnityEngine.EventSystems.EventSystem.current;
                                var pd = new UnityEngine.EventSystems.PointerEventData(es);
                                if (!UnityEngine.EventSystems.ExecuteEvents.Execute(go, pd, UnityEngine.EventSystems.ExecuteEvents.pointerClickHandler))
                                    go.SendMessage("OnClick", SendMessageOptions.DontRequireReceiver);
                            }
                            sb.AppendLine("clicked " + Path(t)); n++;
                            break;
                        }
                        if (n == 0) sb.AppendLine("not found " + a[1]);
                    }
                    break;
                case "comp":   // comp NAME: その物の部品と文字列の値（隠れている物も）
                    foreach (var t in Resources.FindObjectsOfTypeAll<Transform>())
                    {
                        if (t.name != a[1] && !Path(t).EndsWith("/" + a[1])) continue;
                        sb.AppendLine("== " + Path(t));
                        foreach (var c in t.GetComponents<Component>())
                        {
                            if (c == null) continue;
                            sb.AppendLine("  " + c.GetType().Name);
                            foreach (var f in c.GetType().GetFields(System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Instance))
                                if (f.FieldType == typeof(string)) sb.AppendLine("    " + f.Name + " = " + f.GetValue(c));
                        }
                    }
                    break;
                case "call":   // call TYPE METHOD: シングルトンなどの public メソッドを引数なしで呼ぶ
                    {
                        var b = a[1].Split(' ');
                        var ty = typeof(LocalizationManager).Assembly.GetType(b[0]);
                        var obj = UnityEngine.Object.FindObjectOfType(ty);
                        var mi = ty.GetMethod(b[1], System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.Static, null, Type.EmptyTypes, null);
                        mi.Invoke(mi.IsStatic ? null : obj, null);
                        sb.AppendLine("called " + b[0] + "." + b[1]);
                    }
                    break;
                default:
                    Fake.Run(a, sb);
                    break;
            }
        }
    }
}
#endif
