using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace MesApiTryEveryInterface
{
    public static class MD5
    {
        //对拼接的字符进行MD5加密，大写两位十六进制
            public static string GetMd5(string input)
            {
                if (string.IsNullOrEmpty(input))
                {
                    return string.Empty;
                }
                byte[] bytes = Encoding.UTF8.GetBytes(input);
                byte[] hash;
                using (var md5 = System.Security.Cryptography.MD5.Create())
                {
                    hash=md5.ComputeHash(bytes);
                }
                var sb=new StringBuilder(32);
                foreach (byte b in hash)
                {
                    sb.Append(b.ToString("X2"));
                }
                return sb.ToString();
            }
        
    }
}
