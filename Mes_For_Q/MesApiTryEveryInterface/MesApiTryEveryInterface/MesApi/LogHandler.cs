using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;
using System.IO;
using System.Data;
namespace MesApiTryEveryInterface
{
    public class Logger
    {
        private readonly string _logDir;
        public Logger(string logDir)
        {
            _logDir = logDir ?? Path.Combine(Environment.CurrentDirectory, "MesApiLog");
            try
            {
                if (!Directory.Exists(_logDir))
                {
                    Directory.CreateDirectory(_logDir);
                }
            }
            catch { }

        }
        public void Trace(string message)
        {
            try
            {
                string dateFolder = Path.Combine(_logDir, DateTime.Now.ToString("yyyyMMdd"));
                if (!Directory.Exists(dateFolder))
                {
                    Directory.CreateDirectory(dateFolder);
                }
                string file = Path.Combine(dateFolder, DateTime.Now.ToString("yyyyMMdd") + "_Trace.log");
                File.AppendAllText(file, DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss") + " " + message + Environment.NewLine);
            }
            catch { }
        }
        public void Error(string location, string message)
        {
            try
            {
                string dateFolder = Path.Combine(_logDir, DateTime.Now.ToString("yyyy-MM-dd"));
                if (!Directory.Exists(dateFolder))
                {
                    Directory.CreateDirectory(dateFolder);
                }
                string file = Path.Combine(dateFolder, DateTime.Now.ToString("yyyyMMdd") + "_Error.log");
                File.AppendAllText(file, DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss") + " ["+location +"] " + message + Environment.NewLine);
            }
            catch { }
        }
       
    }
    public class AutoArchive
    {

    }
}
