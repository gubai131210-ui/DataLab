using System;
using System.Windows;
using System.Windows.Controls;

namespace MesApiTryEveryInterface.Views
{
    /// <summary>
    /// 对应 MesApi.CoverSnQuery（testType=COVER_SN_QUERY），按盖板 SN 查询关联信息，入参为盖板序号。
    /// </summary>
    public partial class CoverSnQueryPage : UserControl
    {
        private readonly ImesFunction _mes;

        public CoverSnQueryPage()
        {
            InitializeComponent();
            _mes = new MESWebController();
        }

        private async void BtnQuery_Click(object sender, RoutedEventArgs e)
        {
            var coverSn = TbCoverSn?.Text?.Trim();
            if (string.IsNullOrEmpty(coverSn))
            {
                MessageBox.Show("请输入盖板 SN。", "提示", MessageBoxButton.OK, MessageBoxImage.Information);
                return;
            }
            BtnQuery.IsEnabled = false;
            try
            {
                var result = await _mes.CoverSnQuery(coverSn);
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
