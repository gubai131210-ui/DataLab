using System;
using System.Windows;
using System.Windows.Controls;

namespace MesApiTryEveryInterface.Views
{
    /// <summary>
    /// 对应 MesApi.QueryMOList（内部用 MoGet），用于获取 MES 工单列表。
    /// </summary>
    public partial class QueryMOListPage : UserControl
    {
        private readonly MESWebController _mes;

        public QueryMOListPage()
        {
            InitializeComponent();
            _mes = new MESWebController();
        }

        private async void BtnQuery_Click(object sender, RoutedEventArgs e)
        {
            var body = new MESWebController.QueryLineBody
            {
                factory = TbFactory?.Text?.Trim() ?? "WJ7",
                EMP_NO = TbEmpNo?.Text?.Trim(),
                LINE_NAME = TbLineName?.Text?.Trim()
            };
            var getDataType = TbGetDataType?.Text?.Trim() ?? "0";
            var moType = TbMoType?.Text?.Trim() ?? "0";
            BtnQuery.IsEnabled = false;
            try
            {
                var result = await _mes.QueryMOList(body, getDataType, moType);
                ResultViewer.SetResult(result);
            }
            catch (Exception ex)
            {
                ResultViewer.SetResult(new API_Result { Result = false, FailDescription = ex.Message });
            }
            finally
            {
                BtnQuery.IsEnabled = true;
            }
        }
    }
}
