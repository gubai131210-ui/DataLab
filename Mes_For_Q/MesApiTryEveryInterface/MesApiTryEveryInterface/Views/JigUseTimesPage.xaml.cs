using System;
using System.Windows;
using System.Windows.Controls;

namespace MesApiTryEveryInterface.Views
{
    /// <summary>
    /// 对应 MesApi.JigUseTimes，用于查询治具使用次数。
    /// </summary>
    public partial class JigUseTimesPage : UserControl
    {
        private readonly MESWebController _mes;

        public JigUseTimesPage()
        {
            InitializeComponent();
            _mes = new MESWebController();
        }

        private async void BtnQuery_Click(object sender, RoutedEventArgs e)
        {
            var coverSn = TbCoverSn?.Text?.Trim();
            if (string.IsNullOrEmpty(coverSn))
            {
                MessageBox.Show("请输入治具/盖板 SN（coverSN）。", "提示", MessageBoxButton.OK, MessageBoxImage.Information);
                return;
            }
            var body = new MESWebController.QueryLineBody
            {
                factory = TbFactory?.Text?.Trim() ?? "WJ7",
                EMP_NO = TbEmpNo?.Text?.Trim(),
                LINE_NAME = TbLineName?.Text?.Trim()
            };
            BtnQuery.IsEnabled = false;
            try
            {
                var result = await _mes.JigUseTimes(body, coverSn);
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
