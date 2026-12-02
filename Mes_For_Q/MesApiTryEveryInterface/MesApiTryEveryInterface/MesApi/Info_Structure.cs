using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;
using Newtonsoft.Json.Linq;

namespace MesApiTryEveryInterface
{
    /// <summary>
    /// MES_API接口返回的统一结构
    /// </summary>
    public class API_Result
    {
        //业务是否成功
        public bool Result { get; set; }
        //失败的错误说明
        public string FailDescription { get; set; }
        //原始响应的JSON
        public JObject JreturnInfo { get; set; }
        //解析后的业务对象
        public object obj { get; set; }
        /// <summary>成功但无有效数据时的说明（如 description 为空对象时）</summary>
        public string Hint { get; set; }
    }
    /// <summary>
    /// GET_SN_INFO返回的description中的信息
    /// </summary>
    public class SN_Info
    {
        public string SN { get; set; }
        public string MO { get; set; }
        public string Model { get; set; }
        public string WipLine { get; set; }
        public string WipSection { get; set; }
        public string WipGroup { get; set; }
        public string WipStation { get; set; }
        public string EmpNo { get; set; }
        public string CaseSN { get; set; }
        public string SSN { get; set; }
        public string MACSN { get; set; }
        public string CustomerCode { get; set; }
        public string CustomerName { get; set; }
        public string MOVer { get; set; }
    }
    /// <summary>
    /// 过站的测试结果
    /// </summary>
    public class SN_TestResult
    {
        public string ErrorCode { get; set; }
        public string Result { get; set; }
        public string Employee { get; set; }
        public string MachineNo { get; set; }
        public string TestProgram { get; set; }
        public string TestDesc { get; set; }
        public string SubTestProgram { get; set; }
        public string SubTestProgramVersion { get; set; }
        public string JIG1 { get; set; }
        public string JIG2 { get; set; }
        public string JIG3 { get; set; }
        public string ErrorMark { get; set; }
        /// <summary>测试数据，二维数组，每行12列（ItemName, StartTime, I/O, DataName, Unit, UpLimit, DownLimit, isPass, TestValue, Remark, EndTime, FinalResult）</summary>
        public string[][] TestData { get; set; }
    }
    /// <summary>工单生产信息，对应 GET_MO_PROCESS_INFO 返回的 description 结构。</summary>
    public class Mo_Info
    {
        public Base_Info Base_Info { get; set; }
        public Process_Info Process_Info { get; set; }
        public Station_info Station_Info { get; set; }
    }
    /// <summary>工单基础信息（mo/model/mo_qty），与 MES 返回键名一致</summary>
    public class Base_Info
    {
        public string mo { get; set; }
        public string model { get; set; }
        public int mo_qty { get; set; }
    }
    /// <summary>制程信息（seq/group/过站时间/pass_qty 等）</summary>
    public class Process_Info
    {
        public int seq { get; set; }
        public string group { get; set; }
        public string first_time { get; set; }
        public string last_time { get; set; }
        public int pass_qty { get; set; }
        public int fail_qty { get; set; }
        public int total_pass { get; set; }
        public int not_repaired { get; set; }
    }
    /// <summary>站别信息（station/emp_no/pass_qty/fail_qty）</summary>
    public class Station_info
    {
        public string station { get; set; }
        public string emp_no { get; set; }
        public int pass_qty { get; set; }
        public int fail_qty { get; set; }
    }
}
