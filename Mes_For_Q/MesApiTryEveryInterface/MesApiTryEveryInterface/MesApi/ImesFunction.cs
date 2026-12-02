using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace MesApiTryEveryInterface
{
    public interface ImesFunction
    {
        Task<API_Result> QueryMOList(MESWebController.QueryLineBody FactoryInfo, string GetDataType = "0", string MoType = "0");
        Task<API_Result> QueryLineInfo(MESWebController.QueryLineBody FactoryInfo);
        Task<API_Result> JigUseTimes(MESWebController.QueryLineBody FactoryInfo, string coverSN);
        // ----- 查询：SN / 测试值 / 工单维度 -----
        Task<API_Result> GetSnInfo(string SN);
        Task<API_Result> GetSnRouteInfo(string SN);
        Task<API_Result> PanelSubsnQuery(string panelOrSubsn);
        Task<API_Result> AutoGenerateSsn(string SN, SN_Info snInfo, int EncryptType);
        Task<API_Result> SSN_LINK(SN_Info snInfo, string SSN);
        Task<API_Result> TestValueQuery(SN_Info SnInfo, string TestItem, string TestSpec);
        Task<API_Result> GetTestItemValue(string model, string group);
        Task<API_Result> GetMoSn(SN_Info snInfo, int SnType, int ReturnValue);
        Task<API_Result> GetStationQty(SN_Info snInfo);
        Task<API_Result> GetMoInfo(string moType, string mo);
        Task<API_Result> GetMoProcessInfo(SN_Info snInfo, int opCodeFlag = 0);
        Task<API_Result> RoutingCheck(SN_Info snInfo);
        Task<API_Result> AutomaticCheckList(Dictionary<string, object> checkValue, SN_Info snInfo, int fixInfo = 1);
        // ----- 过站/上传/关联 -----
        Task<API_Result> RoutingUpdate(SN_Info snInfo, SN_TestResult TestResult);
        Task<API_Result> FlexibleLink(int LinkType, List<string> SnList, SN_Info snInfo);
        Task<API_Result> QueryFlexibleLink(SN_Info snInfo, string group = null);
        Task<API_Result> SnLinkCover(string CoverSn, List<string> SnList, SN_Info snInfo);
        Task<API_Result> UpLoadTestItem(SN_Info snInfo, string[] TestResult);
        Task<API_Result> KeyPartLink(SN_Info snInfo, int Flag = 0);
        // ----- 按盖板/Case 查询 -----
        Task<API_Result> CoverSnQuery(string coverSN);
        Task<API_Result> QuerrySnByCase(string caseSN);

    }
}
