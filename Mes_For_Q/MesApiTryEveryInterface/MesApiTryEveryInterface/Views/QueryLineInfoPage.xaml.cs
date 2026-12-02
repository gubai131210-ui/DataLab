using System;
using System.Windows;
using System.Windows.Controls;

namespace MesApiTryEveryInterface.Views
{
    /// <summary>
    /// 对应 MesApi.QueryLineInfo（内部用 LineGet），用于查询指定线别的段、组、站信息。
    /// </summary>
    public partial class QueryLineInfoPage : UserControl
    {
        private readonly MESWebController _mes;

        public QueryLineInfoPage()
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
            BtnQuery.IsEnabled = false;
            try
            {
                var result = await _mes.QueryLineInfo(body);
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
