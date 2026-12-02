using Newtonsoft.Json;
using Newtonsoft.Json.Linq;
using System;
using System.Collections.Generic;
using System.Linq;
using System.Net;
using System.Net.Http;
using System.Text;
using System.Threading.Tasks;


namespace MesApiTryEveryInterface
{
    public class MESWebController : ImesFunction
    {
        public class QueryLineBody
        {
            public string EMP_NO { get; set; }
            public string LINE_NAME { get; set; }
            public string factory { get; set; }
        }
        protected class ApiBody
        {
            public string factory { get; set; } = "WJ7";
            public string testType { get; set; }
            public string routingData { get; set; }
            public string ReturnFixInfo { get; set; } = "1";
            /// <summary>测试数据，二维数组，每行12列</summary>
            public string[][] testData { get; set; } = new string[0][];
        }
        protected class ApiBody1
        {
            public string factory { get; set; } = "WJ7";
            public string testType { get; set; }
            public RoutingData routingData { get; set; }
            public string[][] testData { get; set; }
        }
        public class RoutingData
        {
            public string CheckType { get; set; }
            public string SN { get; set; }
            public string MO { get; set; }
            public string Model { get; set; }
            public string Line { get; set; }
            public string Section { get; set; }
            public string Group { get; set; }
            public string Station { get; set; }
            public Dictionary<string, object> CHECKVALUE { get; set; }
            public string ReturnFixInfo { get; set; }
            public string[] TESTITEM { get; set; } = new string[0];
        }
        public static Logger _log = new Logger(Environment.CurrentDirectory + "\\MesApiLog");
        public static AutoArchive archive = new AutoArchive();
        // Real values live in MesLocalConfig.cs, which is not tracked by git.
        private const string DefaultSecretKey = MesLocalConfig.SecretKey;
        private const string DefaultTokenID = MesLocalConfig.TokenID;
        private const string DefaultIP = MesLocalConfig.ServerIP;
        private const string VirtualIP = MesLocalConfig.VirtualIP;

        private string _factory;
        private string _empNO;

        public bool isVirtual { get; set; }

        public MESWebController(string factory = "WJ7", string empNO = MesLocalConfig.EmployeeNo)
        {
            _factory = factory;
            _empNO = empNO;
        }

        private string BaseUrl => "http://" + (isVirtual ? VirtualIP : DefaultIP) + ":10101";
        //自动生成客户序号
        public async Task<API_Result> AutoGenerateSsn(string SN, SN_Info snInfo, int EncryptType)
        {
            var result = new API_Result();
            try
            {
                result = await ResultDeserialize(new ApiBody()
                {
                    testType = "AUTO_GENERATE_SSN",
                    routingData = $"{SN}}}{EncryptType}}}" + snInfo.MO + "}" + snInfo.Model + "}" + snInfo.WipLine + "}" + snInfo.WipSection + "}" + snInfo.WipGroup + "}" + snInfo.WipStation + "}",
                    testData = new string[0][]
                });
            }
            catch (Exception ex)
            {
                result.FailDescription = ex.Message;
            }
            return result;
        }
        /// <summary>
        /// 自动检查清单，上传点检值并判断点检结果
        /// </summary>
        /// <param name="checkValue"></param>
        /// <param name="snInfo"></param>
        /// <param name="fixInfo"></param>
        /// <returns></returns>
        public async Task<API_Result> AutomaticCheckList(Dictionary<string, object> checkValue, SN_Info snInfo, int fixInfo = 1)
        {
            var result= new API_Result();
            try
            {
                var apiBody = new ApiBody1
                {
                    factory = "WJ7",
                    testType = "AUTOMATIC_CHECK_LIST",
                    routingData = new RoutingData()
                    {
                        CheckType = "6",
                        SN = snInfo.SN,
                        MO = snInfo.MO,
                        Model = snInfo.Model,
                        Line = snInfo.WipLine,
                        Section = snInfo.WipSection,
                        Group = snInfo.WipGroup,
                        Station = snInfo.WipStation,
                        CHECKVALUE = checkValue,
                        ReturnFixInfo = fixInfo.ToString()
                    },
                    testData = new string[0][]
                };
                result=await ResultDeserialize(apiBody);
                if (result.Result && result.JreturnInfo?["description"]?["FixtureList"] != null)
                {
                    result.obj = ((JArray)result.JreturnInfo["description"]["FixtureList"]).Select(item => item.ToObject<Dictionary<string, object>>()).ToList();
                }
            }
            catch (Exception ex)
            {
                result.FailDescription= ex.Message;
            }
            return result;
        }
        /// <summary>
        /// 【COVER_SN_QUERY】按盖板 SN 查询。根据盖板序号查询关联信息。routingData: 盖板SN。
        /// </summary>
        /// <param name="coverSN">盖板序号</param>
        /// <returns></returns>
        public async Task<API_Result> CoverSnQuery(string coverSN)
        {
            var result = new API_Result();
            try
            {
                // 与接口约定一致：routingData 为 \"盖板SN\"} 格式（盖板 SN 以转义双引号包裹）
                result = await ResultDeserialize(new ApiBody
                {
                    testType = "COVER_SN_QUERY",
                    routingData = "\"\\\"" + coverSN + "\\\"}\"",
                    testData = new string[0][]
                });
            }
            catch (Exception ex)
            {
                result.FailDescription = ex.Message;
            }
            return result;
        }
        /// <summary>
        /// 灵活Link
        /// </summary>
        /// <param name="LinkType"></param>
        /// <param name="SnList"></param>
        /// <param name="snInfo"></param>
        /// <returns></returns>
        public async Task<API_Result> FlexibleLink(int LinkType, List<string> SnList, SN_Info snInfo)
        {
            var result = new API_Result();
            try
            {
                result = await ResultDeserialize(new ApiBody
                {
                    testType = "FLEXIBLE_LINK",
                    routingData = string.Format("{0}}}{1}}}{2}}}{3}}}{4}}}{5}}}{6}}}{7}}}{8}}}{9}}}", LinkType, string.Join(";", SnList ?? new List<string>()), snInfo.MO, snInfo.Model, snInfo.WipLine, snInfo.WipSection, snInfo.WipGroup, snInfo.WipStation, snInfo.EmpNo, 1),
                    testData = new string[0][]
                });
            }
            catch (Exception ex)
            {
                result.FailDescription = ex.Message;
            }
            return result;
        }
        /// <summary>
        /// 根据工单查询目标数量，客户代码等
        /// </summary>
        /// <param name="moType"></param>
        /// <param name="mo"></param>
        /// <returns></returns>
        public async Task<API_Result> GetMoInfo(string moType, string mo)
        {
            var result = new API_Result();
            try
            {
                result = await ResultDeserialize(new ApiBody
                {
                    testType = "GET_MO_INFO",
                    routingData = moType + "}" + mo + "}",
                    testData = new string[0][]
                });
            }
            catch (Exception ex)
            {
                result.FailDescription = ex.Message;
            }
            return result;
        }
        /// <summary>
        /// 查询工单生产信息。查询工单各站（或指定组别）的 PASS/FAIL 情况。routingData：mo}model}opCodeFlag}group。opCodeFlag=0 表示以 OPCODE/工艺卡管控制程。成功时 result.obj 为 Mo_Info。
        /// </summary>
        /// <param name="snInfo"></param>
        /// <param name="opCodeFlag"></param>
        /// <returns></returns>
        public async Task<API_Result> GetMoProcessInfo(SN_Info snInfo, int opCodeFlag = 0)
        {
            var result=new API_Result();
            try
            {
                // 文档：routingData 格式为 mo}model}opcodeFlag}group}，字段间单 } 分隔
                result = await ResultDeserialize(new ApiBody
                {
                    testType = "GET_MO_PROCESS_INFO",
                    routingData = $"{snInfo.MO}}}{snInfo.Model}}}{opCodeFlag}}}{snInfo.WipGroup ?? ""}}}",
                    testData = new string[0][]
                });
                var moInfo = new Mo_Info();
                var descToken = result.JreturnInfo?["description"];
                if (descToken != null && descToken is JObject descJo)
                {
                    if (descJo.Count == 0)
                    {
                        result.Hint = "服务器返回的 description 为空对象 {}，可能该 SN 无对应工单生产信息或 MES 未返回数据。";
                    }
                    else
                    {
                        moInfo.Base_Info = JsonConvert.DeserializeObject<Base_Info>(descJo.ToString());
                        if (!string.IsNullOrEmpty(moInfo.Base_Info?.mo))
                        {
                            var processToken = descJo["process_info"];
                            if (processToken is JArray processArr && processArr.Count > 0)
                            {
                                var first = processArr[0];
                                if (first is JObject j1)
                                {
                                    moInfo.Process_Info = JsonConvert.DeserializeObject<Process_Info>(j1.ToString());
                                    if (opCodeFlag == 0 && j1["station_info"] is JArray stationArr && stationArr.Count > 0 && stationArr[0] is JObject stJo)
                                        moInfo.Station_Info = JsonConvert.DeserializeObject<Station_info>(stJo.ToString());
                                }
                            }
                        }
                        else if (descJo.Count > 0)
                            result.Hint = "服务器返回的 description 中未包含有效工单号(mo)，可能该 SN 无对应工单生产信息。";
                    }
                }
                else if (result.Result && descToken == null)
                    result.Hint = "服务器未返回 description 字段，无法解析工单生产信息。";
                result.obj = moInfo;
            }
            catch (Exception ex)
            {
                result.FailDescription = ex.Message;
            }
            return result;
        }
        /// <summary>
        /// 获取已生成的内部或客户序号
        /// </summary>
        /// <param name="snInfo"></param>
        /// <param name="SnType"></param>
        /// <param name="ReturnValue"></param>
        /// <returns></returns>
        public async Task<API_Result> GetMoSn(SN_Info snInfo, int SnType, int ReturnValue)
        {
            var result = new API_Result();
            try
            {
                if (ReturnValue > 0)
                {
                    // 文档：routingData 格式为 工单}机种}返回序号类型}返回序号个数}，字段间单 } 分隔
                    result = await ResultDeserialize(new ApiBody()
                    {
                        testType = "GET_MO_SN",
                        routingData = $"{snInfo.MO}}}{snInfo.Model}}}{SnType}}}{ReturnValue}}}",
                        testData = new string[0][]
                    });
                }
                else
                {
                    result.FailDescription = "返回序號個數(ReturnValue) 需大於0!";
                }
            }
            catch (Exception ex)
            {
                result.FailDescription += ex.Message;
            }
            return result;
        }
        /// <summary>
        /// 查询序号信息，根据SN查询详细的信息
        /// </summary>
        /// <param name="SN"></param>
        /// <returns></returns>
        public async Task<API_Result> GetSnInfo(string SN)
        {
            var result = new API_Result();
            try
            {
                result = await ResultDeserialize(new ApiBody
                {
                    testType = "GET_SN_INFO",
                    routingData = SN + "}",
                    testData = new string[0][]
                });
                if (result.Result && result.JreturnInfo?["description"] != null)
                {
                    //从响应的JSON中取到description这一段，转换成字符串并去除空格，，反序列化成SN_Info，赋给obj
                    result.obj = JsonConvert.DeserializeObject<SN_Info>(result.JreturnInfo["description"].ToString().Replace(" ", ""));
                }
            }
            catch (Exception ex)
            {
                result.FailDescription = ex.Message;
            }
            return result;
        }
        /// <summary>
        /// 获取序号已过途程信息：查询序号已经经过的途程信息。返回格式：组别1;过站时间1;}组别2;过站时间2;}…
        /// </summary>
        /// <param name="SN">内部序号</param>
        /// <returns></returns>
        public async Task<API_Result> GetSnRouteInfo(string SN)
        {
            var result = new API_Result();
            try
            {
                result = await ResultDeserialize(new ApiBody
                {
                    testType = "GET_SN_ROUTE_INFO",
                    routingData = SN + "}",
                    testData = new string[0][]
                });
            }
            catch (Exception ex)
            {
                result.FailDescription = ex.Message;
            }
            return result;
        }
        /// <summary>
        /// 【PANEL_SUBSN_QUERY】查询基板序号及所有连片子板的序号。根据基板序号或子板序号，查询所有关联的连片子板序号。routingData: 产品序号（PANEL序号或子板序号）。返回格式：PANEL}连片1;连片2;…连片N;}
        /// </summary>
        /// <param name="panelOrSubsn">产品序号（PANEL 序号或子板序号）</param>
        /// <returns></returns>
        public async Task<API_Result> PanelSubsnQuery(string panelOrSubsn)
        {
            var result = new API_Result();
            try
            {
                result = await ResultDeserialize(new ApiBody
                {
                    testType = "PANEL_SUBSN_QUERY",
                    routingData = panelOrSubsn + "}",
                    testData = new string[0][]
                });
            }
            catch (Exception ex)
            {
                result.FailDescription = ex.Message;
            }
            return result;
        }
        /// <summary>
        /// 获取站点数量信息：获取指定站点的工单数量，PASS数量，FAIL数量
        /// </summary>
        /// <param name="snInfo"></param>
        /// <returns></returns>
        public async Task<API_Result> GetStationQty(SN_Info snInfo)
        {
            var result = new API_Result();
            try
            {
                result = await ResultDeserialize(new ApiBody()
                {
                    testType = "GET_STATION_QTY",
                    routingData = snInfo.MO + "}" + snInfo.Model + "}" + snInfo.WipLine + "}" + snInfo.WipSection + "}" + snInfo.WipGroup + "}" + snInfo.WipStation + "}",
                    testData = new string[0][]
                });
            }
            catch (Exception ex)
            {
                result.FailDescription = ex.Message;
            }
            return result;
        }
        /// <summary>
        /// 查询需要单独上传的测试项目
        /// </summary>
        /// <param name="model"></param>
        /// <param name="group"></param>
        /// <returns></returns>
        public async Task<API_Result> GetTestItemValue(string model, string group)
        {
            var result = new API_Result();
            try
            {
                result = await ResultDeserialize(new ApiBody()
                {
                    testType = "GET_PRINT_TEST_ITEM",
                    routingData = model + "}" + group + "}",
                    testData = new string[0][]
                });
            }
            catch (Exception ex)
            {
                result.FailDescription = ex.Message;
            }
            return result;
        }
        /// <summary>
        /// 查询治具使用次数
        /// </summary>
        /// <param name="FactoryInfo"></param>
        /// <param name="coverSN"></param>
        /// <returns></returns>
        public async Task<API_Result> JigUseTimes(QueryLineBody FactoryInfo, string coverSN)
        {
            var result = new API_Result();
            string apiResult = "";
            try
            {
                apiResult = await FixtureGet(FactoryInfo, coverSN, DefaultTokenID);
                result.JreturnInfo = JsonConvert.DeserializeObject<JObject>(apiResult);
                if (result.JreturnInfo == null)
                {
                    result.Result = false;
                    result.FailDescription = string.IsNullOrEmpty(apiResult) ? "无响应内容" : "响应不是有效 JSON：" + apiResult;
                    return result;
                }
                result.Result = result.JreturnInfo["Result"]?.ToString() == "OK";
                if (!result.Result)
                {
                    result.FailDescription = result.JreturnInfo["Message"]?.ToString();
                }
            }
            catch (Exception ex)
            {
                result.FailDescription = ex.Message;
            }
            return result;
        }
        /// <summary>
        /// 关键件关联
        /// </summary>
        /// <param name="snInfo"></param>
        /// <param name="Flag"></param>
        /// <returns></returns>
        public async Task<API_Result> KeyPartLink(SN_Info snInfo, int Flag = 0)
        {
            var result = new API_Result();
            try
            {
                result = await ResultDeserialize(new ApiBody
                {
                    testType = "KEYPART_LINK",
                    routingData = "{\"SN\":\"" + snInfo.SN + "\",\"moNumber\":\"" + snInfo.MO + "\",\"modelName\":\"" + snInfo.Model + "\",\"lineName\":\"" + snInfo.WipLine + "\",\"sectionName\":\"" + snInfo.WipSection + "\",\"groupName\":\"" + snInfo.WipGroup + "\"," + "\"stationName\":\"" + snInfo.WipStation + "\",\"routingFlag\":\"" + Flag + "\",\"empNo\":\"" + snInfo.EmpNo + "\"}}",
                    testData = new string[0][]
                });
            }
            catch (Exception ex)
            {
                result.FailDescription = ex.Message;
            }
            return result;
        }
        /// <summary>
        /// 根据case查询内部序号
        /// </summary>
        /// <param name="caseSN"></param>
        /// <returns></returns>
        public async Task<API_Result> QuerrySnByCase(string caseSN)
        {
            var result = new API_Result();
            try
            {
                result = await ResultDeserialize(new ApiBody
                {
                    testType = "QUERY_SN_BY_CASE",
                    routingData = "\"" + caseSN + "\"}",
                    testData = new string[0][]
                });
            }
            catch (Exception ex)
            {
                result.FailDescription = ex.Message;
            }
            return result;
        }
        /// <summary>
        /// 灵活查询 Link 信息。文档 routingData：SN(内部序号/MAC/CASE)}group(可以为空)}。
        /// </summary>
        /// <param name="snInfo">先通过 GetSnInfo 得到</param>
        /// <param name="group">组别，可为空</param>
        /// <returns>成功时若返回 FlexSNinfo 数组则解析到 result.obj 便于表格展示</returns>
        public async Task<API_Result> QueryFlexibleLink(SN_Info snInfo, string group = null)
        {
            var result = new API_Result();
            try
            {
                string routingData = string.IsNullOrEmpty(group) ? snInfo.SN + "}" : snInfo.SN + "}" + group + "}";
                result = await ResultDeserialize(new ApiBody
                {
                    testType = "QUERY_FLEXIBLE_LINK",
                    routingData = routingData,
                    testData = new string[0][]
                });
                if (result.Result && result.JreturnInfo?["description"] is JObject descJo && descJo["FlexSNinfo"] is JArray flexArr)
                {
                    result.obj = flexArr.Select(item => item is JObject jo ? jo.Properties().ToDictionary(p => p.Name, p => (object)(p.Value?.ToString() ?? "")) : new Dictionary<string, object>()).ToList();
                }
            }
            catch (Exception ex)
            {
                result.FailDescription = ex.Message;
            }
            return result;
        }
        /// <summary>
        /// 查询指定线别的段，组，站等信息
        /// </summary>
        /// <param name="FactoryInfo"></param>
        /// <returns></returns>
        public async Task<API_Result> QueryLineInfo(QueryLineBody FactoryInfo)
        {
            var result = new API_Result();
            try
            {
                string json = await LineGet(FactoryInfo);
                result.JreturnInfo = JsonConvert.DeserializeObject<JObject>(json);
                if (result.JreturnInfo == null)
                {
                    result.Result = false;
                    result.FailDescription = string.IsNullOrEmpty(json) ? "无响应内容" : "响应不是有效 JSON";
                    return result;
                }
                result.Result = result.JreturnInfo["Result"]?.ToString() == "OK";
                if (!result.Result)
                {
                    result.FailDescription = result.JreturnInfo["Message"]?.ToString();
                }
            }
            catch (Exception ex)
            {
                result.FailDescription = ex.Message;
            }
            return result;
        }
        /// <summary>
        /// 获取MES工单列表
        /// </summary>
        /// <param name="FactoryInfo"></param>
        /// <param name="GetDataType"></param>
        /// <param name="MoType"></param>
        /// <returns></returns>
        public async Task<API_Result> QueryMOList(QueryLineBody FactoryInfo, string GetDataType = "0", string MoType = "0")
        {
            var result = new API_Result();
            try
            {
                string json = await MoGet(FactoryInfo, GetDataType, MoType);
                result.JreturnInfo = JsonConvert.DeserializeObject<JObject>(json);
                if (result.JreturnInfo == null)
                {
                    result.Result = false;
                    result.FailDescription = string.IsNullOrEmpty(json) ? "无响应内容" : "响应不是有效 JSON";
                    return result;
                }
                result.Result = result.JreturnInfo["Result"]?.ToString() == "OK";//判断值是否是OK
                if (!result.Result)
                {
                    result.FailDescription = result.JreturnInfo["Message"]?.ToString();
                }
            }
            catch (Exception ex)
            {
                result.FailDescription = ex.Message;
            }
            return result;

        }
        /// <summary>
        /// 检查途程正确性
        /// </summary>
        /// <param name="snInfo"></param>
        /// <returns></returns>
        public async Task<API_Result> RoutingCheck(SN_Info snInfo)
        {
            var result= new API_Result();
            try
            {
                result = await ResultDeserialize(new ApiBody()
                {
                    testType = "ROUTING_CHECK",
                    routingData = snInfo.SN + "}" + snInfo.MO + "}" + snInfo.Model + "}" + snInfo.WipLine + "}" + snInfo.WipSection + "}" + snInfo.WipGroup + "}" + snInfo.WipStation + "}",
                    testData = new string[0][]
                });
            }
            catch (Exception ex)
            {
                result.FailDescription = ex.Message;
            }
            return result;
        }
        /// <summary>
        /// 途程更新，测试数据在testData里
        /// </summary>
        /// <param name="snInfo"></param>
        /// <param name="TestResult"></param>
        /// <returns></returns>
        public async Task<API_Result> RoutingUpdate(SN_Info snInfo, SN_TestResult TestResult)
        {
            var result=new API_Result();
            try
            {
                var apiBody = new ApiBody
                {
                    testType = "ROUTING_UPDATE",
                    routingData = snInfo.SN + "}" + snInfo.MO + "}" + snInfo.Model + "}" + snInfo.WipLine + "}" + snInfo.WipSection + "}" + snInfo.WipGroup + "}" + snInfo.WipStation + "}"
                        + TestResult.ErrorCode + "}" + TestResult.Result + "}" + TestResult.Employee + "}" + TestResult.MachineNo + "}" + TestResult.TestProgram + "}" + TestResult.TestDesc + "}"
                        + TestResult.SubTestProgram + "}" + TestResult.SubTestProgramVersion + "}" + TestResult.JIG1 + "}" + TestResult.JIG2 + "}" + TestResult.JIG3 + "}" + TestResult.ErrorMark + "}",
                    testData = TestResult.TestData ?? new string[0][]
                };
                result = await ResultDeserialize(apiBody);
            }
            catch (Exception ex)
            {
                result.FailDescription = ex.Message;
            }
            return result;
        }
        /// <summary>
        /// 关联产品和盖板信息，将产品序号和盖板序号关联
        /// </summary>
        /// <param name="CoverSn"></param>
        /// <param name="SnList"></param>
        /// <param name="snInfo"></param>
        /// <returns></returns>
        public async Task<API_Result> SnLinkCover(string CoverSn, List<string> SnList, SN_Info snInfo)
        {
            var result = new API_Result();
            try
            {
                result = await ResultDeserialize(new ApiBody
                {
                    testType = "SN_LINK_COVER",
                    // 文档：产品 SN 多台用 ] 分割，格式 COVER SN}SN1]SN2]…]SNn]}Line}Section}Group}Station}
                    routingData = CoverSn + "}" + (SnList != null && SnList.Count > 0 ? string.Join("]", SnList) + "]}" : "}") + snInfo.WipLine + "}" + snInfo.WipSection + "}" + snInfo.WipGroup + "}" + snInfo.WipStation + "}",
                    testData = new string[0][]
                });
            }
            catch (Exception ex)
            {
                result.FailDescription = ex.Message;
            }
            return result;
        }
        /// <summary>
        /// 将客户序号与产品序号进行关联
        /// </summary>
        /// <param name="snInfo"></param>
        /// <param name="SSN"></param>
        /// <returns></returns>
        public async Task<API_Result> SSN_LINK(SN_Info snInfo, string SSN)
        {
            var result = new API_Result();
            try
            {
                result = await ResultDeserialize(new ApiBody()
                {
                    testType = "SSN_LINK",
                    routingData = snInfo.SN + "}" + snInfo.WipLine + "}" + snInfo.WipSection + "}" + snInfo.WipGroup + "}" + snInfo.WipStation + "}" + _empNO + "}" + SSN + "}",
                    testData = new string[0][]
                });
                if (result.Result && result.JreturnInfo?["description"] != null)
                {
                    result.obj = JsonConvert.DeserializeObject<SN_Info>(result.JreturnInfo["description"].ToString().Replace(" ", ""));
                }
            }
            catch (Exception ex)
            {
                result.FailDescription = ex.Message;
            }
            return result;
        }
        /// <summary>
        /// 查询测试值，根据已分解的测试项目名称和测试参数名查询测试值。根据已分解的测试项目名称和测试参数名查询测试值。routingData：内部序号}测试组别}测试项目}测试参数。返回：测试参数值}上限}下限
        /// </summary>
        /// <param name="SnInfo"></param>
        /// <param name="TestItem"></param>
        /// <param name="TestSpec"></param>
        /// <returns></returns>
        public async Task<API_Result> TestValueQuery(SN_Info SnInfo, string TestItem, string TestSpec)
        {
            var result = new API_Result();
            try
            {
                result = await ResultDeserialize(new ApiBody()
                {
                    testType = "TEST_VALUE_QUERY",
                    routingData = SnInfo.SN + "}" + SnInfo.WipGroup + "}" + TestItem + "}" + TestSpec + "}",
                    testData = new string[0][]
                });
            }
            catch (Exception ex)
            {
                result.FailDescription = ex.Message;
            }
            return result;
        }
        /// <summary>
        /// 单独上传测试数据
        /// </summary>
        /// <param name="snInfo"></param>
        /// <param name="TestResult"></param>
        /// <returns></returns>
        public async Task<API_Result> UpLoadTestItem(SN_Info snInfo, string[] TestResult)
        {
            var result = new API_Result();
            try
            {
                result = await ResultDeserialize(new ApiBody1
                {
                    factory = "WJ7",
                    testType = "UPLOAD_TEST_ITEM",
                    routingData = new RoutingData
                    {
                        SN = snInfo.SN,
                        MO = snInfo.MO,
                        Model = snInfo.Model,
                        Line = snInfo.WipLine,
                        Section = snInfo.WipSection,
                        Group = snInfo.WipGroup,
                        Station = snInfo.WipStation,
                        TESTITEM = TestResult ?? new string[0]
                    },
                    testData = new string[0][]
                });
            }
            catch (Exception ex)
            {
                result.FailDescription = ex.Message;
            }
            return result;
        }
        /// <summary>
        /// 测试数据的基础内容
        /// </summary>
        /// <param name="ItemName"></param>
        /// <param name="StartTime"></param>
        /// <param name="IsInportData"></param>
        /// <param name="DataName"></param>
        /// <param name="Unit"></param>
        /// <param name="UpLimit"></param>
        /// <param name="DownLimit"></param>
        /// <param name="isPass"></param>
        /// <param name="TestValue"></param>
        /// <param name="EndTime"></param>
        /// <param name="FinalResult"></param>
        /// <param name="Remark"></param>
        /// <returns></returns>
        public string TestResults(string ItemName, string StartTime, bool IsInportData, string DataName, string Unit, string UpLimit, string DownLimit, bool isPass, string TestValue, string EndTime, bool FinalResult, string Remark = "")
        {
            try
            {
                string text = IsInportData ? "I" : "O";
                string text2 = isPass ? "0" : "1";
                string text3 = FinalResult ? "0" : "1";
                return "[\"" + ItemName + "\",\"" + StartTime + "\",\"" + text + "\",\"" + DataName + "\",\"" + Unit + "\",\"" + UpLimit + "\",\"" + DownLimit + "\",\"" + text2 + "\",\"" + TestValue + "\",\"" + Remark + "\",\"" + EndTime + "\",\"" + text3 + "\"]";
                //返回的是JSON格式的字符串，想要在C#中使用需要解析成C#格式
                //\"是转义符号
            }
            catch { return null; }
        }
        public string[] TestResult(string ItemName, string StartTime, bool IsInportData, string DataName, string Unit, string UpLimit, string DownLimit, bool isPass, string TestValue, string EndTime, bool FinalResult, string Remark = "")
        {
            try
            {
                string text = IsInportData ? "I" : "O";
                string text2 = isPass ? "0" : "1";
                string text3 = FinalResult ? "0" : "1";
                return new[] { ItemName, StartTime, text, DataName, Unit, UpLimit, DownLimit, text2, TestValue, Remark ?? "", EndTime, text3 };
            }
            catch { return null; }
        }
        /// <summary>
        /// 发送HTTP请求，并接受响应字符串
        /// </summary>
        /// <param name="apiBody"></param>
        /// <returns></returns>
        private async Task<string> ApiPost(ApiBody apiBody)
        {
            try
            {
                string json = JsonConvert.SerializeObject(apiBody, Formatting.None);
                _log.Trace("ApiPost:" + json);
                string sign = MD5.GetMd5(DefaultSecretKey + json);
                ServicePointManager.Expect100Continue = false;
                using (var client = new HttpClient())
                {
                    //发送POST请求
                    var request = new HttpRequestMessage(HttpMethod.Post, BaseUrl + "/TDC/DELTA_DEAL_TEST_DATA_I?sign=" + sign)
                    {
                        //请求体内容
                        Content = new StringContent(json, System.Text.Encoding.UTF8, "application/json")
                    };
                    //请求头
                    request.Headers.Add("TokenID", DefaultTokenID);
                    request.Headers.Add("Cookie", "req_time=" + DateTime.Now.ToString("yyyy-MM-dd") + "+09%3A25%3A24");
                    var response = await client.SendAsync(request);
                    response.EnsureSuccessStatusCode();
                    string responseJson = await response.Content.ReadAsStringAsync();
                    _log.Trace("ApiPost:" + responseJson);
                    return responseJson;
                }
            }
            catch (Exception ex)
            {
                _log.Error("ApiPost", ex.Message);
                return ex.Message;
            }
        }
        private async Task<string> ApiPost(ApiBody1 apiBody, string TokenID = DefaultTokenID)
        {
            try
            {
                string json = JsonConvert.SerializeObject(apiBody, Formatting.None);
                _log.Trace("ApiPost1:" + json);
                string sign = MD5.GetMd5(DefaultSecretKey + json);
                ServicePointManager.Expect100Continue = false;
                using (var client = new HttpClient())
                {
                    //发送POST请求
                    var request = new HttpRequestMessage(HttpMethod.Post, BaseUrl + "/TDC/DELTA_DEAL_TEST_DATA_I?sign=" + sign)
                    {
                        //请求体内容
                        Content = new StringContent(json, System.Text.Encoding.UTF8, "application/json")
                    };
                    //请求头
                    request.Headers.Add("TokenID", TokenID);
                    request.Headers.Add("Cookie", "req_time=" + DateTime.Now.ToString("yyyy-MM-dd") + "+09%3A25%3A24");
                    var response = await client.SendAsync(request);
                    response.EnsureSuccessStatusCode();
                    string responseJson = await response.Content.ReadAsStringAsync();
                    _log.Trace("ApiPost1:" + responseJson);
                    return responseJson;
                }
            }
            catch (Exception ex)
            {
                _log.Error("ApiPost1", ex.Message);
                return ex.Message;
            }
        }
        /// <summary>
        /// 治具使用次数接口：GET /QueryData/JigUseTimes。与文档中 QueryData 系列一致，需 MD5 签名。
        /// 若服务器未实现该路径或返回非 200，仍读取响应体以便上层显示具体错误。
        /// </summary>
        private async Task<string> FixtureGet(QueryLineBody apibody, string coverID, string TokenID = DefaultTokenID)
        {
            string responseJson = "";
            try
            {
                // 签名规则：与 LineGet/MoGet 类似，按参数名字母序拼接后 MD5（具体以 MES Restful 接口验证方式说明书为准）
                string sign = MD5.GetMd5(DefaultSecretKey + "factory" + (apibody.factory ?? "") + "FIXTURE_ID" + (coverID ?? ""));
                ServicePointManager.Expect100Continue = false;
                using (var client = new HttpClient())
                {
                    string url = BaseUrl + "/QueryData/JigUseTimes?factory=" + Uri.EscapeDataString(apibody.factory ?? "") + "&FIXTURE_ID=" + Uri.EscapeDataString(coverID ?? "") + "&sign=" + sign;
                    var request = new HttpRequestMessage(HttpMethod.Get, url);
                    request.Headers.Add("TokenID", TokenID);
                    var response = await client.SendAsync(request);
                    responseJson = await response.Content.ReadAsStringAsync();
                    if (!response.IsSuccessStatusCode && string.IsNullOrWhiteSpace(responseJson))
                        responseJson = "HTTP " + (int)response.StatusCode + " " + response.ReasonPhrase;
                    _log.Trace("FixtureGet:" + responseJson);
                }
            }
            catch (Exception ex)
            {
                responseJson = ex.Message;
                _log.Error("FixtureGet", ex.Message);
            }
            return responseJson;
        }
        private async Task<string> LineGet(QueryLineBody apibody, string TokenID = DefaultTokenID)
        {
            try
            {
                string sign = MD5.GetMd5(DefaultSecretKey + "EMP_NO" + (apibody.EMP_NO ?? "") + "LINE_NAME" + (apibody.LINE_NAME ?? "") + "factory" + (apibody.factory ?? ""));
                ServicePointManager.Expect100Continue = false;
                using (var client = new HttpClient())
                {
                    string url = BaseUrl + "/QueryData/LineInfo?EMP_NO=" + Uri.EscapeDataString(apibody.EMP_NO ?? "") + "&LINE_NAME=" + Uri.EscapeDataString(apibody.LINE_NAME ?? "") + "&factory=" + Uri.EscapeDataString(apibody.factory ?? "") + "&sign=" + sign;
                    var request = new HttpRequestMessage(HttpMethod.Get, url);
                    request.Headers.Add("TokenID", TokenID);
                    var response = await client.SendAsync(request);
                    response.EnsureSuccessStatusCode();
                    string responseJson = await response.Content.ReadAsStringAsync();
                    _log.Trace("LineGet:" + responseJson);
                    return responseJson;
                }
            }
            catch (Exception ex)
            {
                _log.Error("LineGet", ex.Message);
                return ex.Message;
            }
        }
        private async Task<string> MoGet(QueryLineBody apibody, string GetDataType, string MoType, string TokenID = DefaultTokenID)

        {
            try
            {
                string sign = MD5.GetMd5(DefaultSecretKey + "EMP_NO" + (apibody.EMP_NO ?? "") + "FACTORY" + (apibody.factory ?? "") + "GETDATA_TYPE" + GetDataType + "LINE_NAME" + (apibody.LINE_NAME ?? "") + "MO_TYPE" + MoType);
                ServicePointManager.Expect100Continue = false;
                using (var client = new HttpClient())
                {
                    string url = BaseUrl + "/QueryData/MOList?EMP_NO=" + Uri.EscapeDataString(apibody.EMP_NO ?? "") + "&LINE_NAME=" + Uri.EscapeDataString(apibody.LINE_NAME ?? "") + "&FACTORY=" + Uri.EscapeDataString(apibody.factory ?? "") + "&GETDATA_TYPE=" + GetDataType + "&MO_TYPE=" + MoType + "&sign=" + sign;
                    var request = new HttpRequestMessage(HttpMethod.Get, url);
                    request.Headers.Add("TokenID", TokenID);
                    var response = await client.SendAsync(request);
                    response.EnsureSuccessStatusCode();
                    string responseJson = await response.Content.ReadAsStringAsync();
                    _log.Trace("MoGet:" + responseJson);
                    return responseJson;
                }
            }
            catch (Exception ex)
            {
                _log.Error("MoGet", ex.Message);
                return ex.Message;
            }

        }

        #region 解析层：解析响应的字符串
        private async Task<API_Result> ResultDeserialize(ApiBody apiBody)
        {
            var result = new API_Result();
            string responseText = await ApiPost(apiBody);
            result.JreturnInfo = JsonConvert.DeserializeObject<JObject>(responseText);
            if (result.JreturnInfo == null)
            {
                result.Result = false;
                result.FailDescription = responseText;
                return result;
            }
            result.Result = result.JreturnInfo["result"]?.ToString().ToUpper() == "OK";
            string desc = result.JreturnInfo["description"]?.ToString() ?? "";
            string[] arrDesc = desc.Split(':');
            if (!result.Result || (arrDesc.Length > 0 && arrDesc[0].ToUpper() == "FAIL"))
            {
                result.Result = false;
                result.FailDescription = desc;
            }
            return result;
        }
        private async Task<API_Result> ResultDeserialize(ApiBody1 apiBody)
        {
            var result = new API_Result();
            string responseText = await ApiPost(apiBody);
            result.JreturnInfo = JsonConvert.DeserializeObject<JObject>(responseText);
            if (result.JreturnInfo == null)
            {
                result.Result = false;
                result.FailDescription = responseText;
                return result;
            }
            result.Result = result.JreturnInfo["result"]?.ToString().ToUpper() == "OK";
            string desc = result.JreturnInfo["description"]?.ToString() ?? "";
            string[] arrDesc = desc.Split(':');
            if (!result.Result || (arrDesc.Length > 1 && arrDesc[1].ToUpper().Contains("FAIL")))
            {
                result.Result = false;
                result.FailDescription = result.JreturnInfo["description"]?["checkRes"]?.ToString() ?? desc;
            }
            return result;
        }

        #endregion
    }
}
