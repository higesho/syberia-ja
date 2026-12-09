// 試験用の入力（あとで中身を書く）
#if S3JP_TEST
using System.Text;

namespace S3JP
{
    public static class Fake
    {
        public static void Tick() { }
        public static void Run(string[] a, StringBuilder sb) { sb.AppendLine("unknown " + a[0]); }
    }
}
#endif
