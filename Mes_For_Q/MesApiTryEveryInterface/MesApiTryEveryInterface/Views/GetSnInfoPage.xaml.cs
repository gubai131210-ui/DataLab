using System;
using System.Windows;
using System.Windows.Controls;

namespace MesApiTryEveryInterface.Views
{
    /// <summary>
    /// 对应 MesApi.GetSnInfo，用于根据 SN 查询序号详细信息；本页不依赖其他接口。
    /// </summary>
    public partial class GetSnInfoPage : UserControl
    {
        private readonly ImesFunction _mes;

        public GetSnInfoPage()
        {
            InitializeComponent();
            _mes = new MESWebController();
        }

        private async void BtnGetSnInfo_Click(object sender, RoutedEventArgs e)
        {
            var sn = TbSn?.Text?.Trim();
            if (string.IsNullOrEmpty(sn))
            {
                MessageBox.Show("请输入 SN。", "提示", MessageBoxButton.OK, MessageBoxImage.Information);
                return;
            }
            BtnGetSnInfo.IsEnabled = false;
            try
            {
                var result = await _mes.GetSnInfo(sn);
                ResultViewer.SetResult(result);
                TbSnHint.Visibility = result.Result ? Visibility.Visible : Visibility.Collapsed;
            }
            catch (Exception ex)
            {
                ResultViewer.SetResult(new API_Result { Result = false, FailDescription = ex.Message });
            }
            finally
            {
                BtnGetSnInfo.IsEnabled = true;
            }
        }
    }
}
