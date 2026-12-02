using System;
using System.Windows;
using System.Windows.Controls;

namespace MesApiTryEveryInterface.Views
{
    /// <summary>
    /// 对应 MesApi.GetStationQty；需先 GetSnInfo 得到 SN_Info 再调用，用于获取站点工单数量与 PASS/FAIL 数量。
    /// </summary>
    public partial class GetStationQtyPage : UserControl
    {
        private readonly ImesFunction _mes;
        private SN_Info _cachedSnInfo;

        public GetStationQtyPage()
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
            BtnGetStationQty.IsEnabled = false;
            _cachedSnInfo = null;
            try
            {
                var result = await _mes.GetSnInfo(sn);
                ResultViewer.SetResult(result);
                if (result.Result && result.obj is SN_Info info)
                {
                    _cachedSnInfo = info;
                    BtnGetStationQty.IsEnabled = true;
                }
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

        private async void BtnGetStationQty_Click(object sender, RoutedEventArgs e)
        {
            if (_cachedSnInfo == null)
            {
                MessageBox.Show("请先「获取 SN 信息」成功后再调用。", "提示", MessageBoxButton.OK, MessageBoxImage.Information);
                return;
            }
            BtnGetStationQty.IsEnabled = false;
            try
            {
                var result = await _mes.GetStationQty(_cachedSnInfo);
                ResultViewer.SetResult(result);
            }
            catch (Exception ex)
            {
                ResultViewer.SetResult(new API_Result { Result = false, FailDescription = ex.Message });
            }
            finally
            {
                BtnGetStationQty.IsEnabled = true;
            }
        }
    }
}
