using System;
using System.Windows;
using System.Windows.Controls;

namespace MesApiTryEveryInterface.Views
{
    /// <summary>
    /// 对应 MesApi.GetSnRouteInfo（testType=GET_SN_ROUTE_INFO），用于查询序号已过的途程信息，入参仅需内部序号。
    /// </summary>
    public partial class GetSnRouteInfoPage : UserControl
    {
        private readonly ImesFunction _mes;

        public GetSnRouteInfoPage()
        {
            InitializeComponent();
            _mes = new MESWebController();
        }

        private async void BtnGetSnRouteInfo_Click(object sender, RoutedEventArgs e)
        {
            var sn = TbSn?.Text?.Trim();
            if (string.IsNullOrEmpty(sn))
            {
                MessageBox.Show("请输入 SN（内部序号）。", "提示", MessageBoxButton.OK, MessageBoxImage.Information);
                return;
            }
            BtnGetSnRouteInfo.IsEnabled = false;
            try
            {
                var result = await _mes.GetSnRouteInfo(sn);
                ResultViewer.SetResult(result);
            }
            catch (Exception ex)
            {
                ResultViewer.SetResult(new API_Result { Result = false, FailDescription = ex.Message });
            }
            finally
            {
                BtnGetSnRouteInfo.IsEnabled = true;
            }
        }
    }
}
