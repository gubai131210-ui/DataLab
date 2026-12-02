using System;
using System.Windows;
using System.Windows.Controls;

namespace MesApiTryEveryInterface.Views
{
    /// <summary>
    /// 对应 MesApi.GetMoSn；需先 GetSnInfo 得到 SN_Info 再调用，ReturnValue 必须大于 0。
    /// </summary>
    public partial class GetMoSnPage : UserControl
    {
        private readonly ImesFunction _mes;
        private SN_Info _cachedSnInfo;

        public GetMoSnPage()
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
            BtnGetMoSn.IsEnabled = false;
            _cachedSnInfo = null;
            try
            {
                var result = await _mes.GetSnInfo(sn);
                ResultViewer.SetResult(result);
                if (result.Result && result.obj is SN_Info info)
                {
                    _cachedSnInfo = info;
                    BtnGetMoSn.IsEnabled = true;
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

        private async void BtnGetMoSn_Click(object sender, RoutedEventArgs e)
        {
            if (_cachedSnInfo == null)
            {
                MessageBox.Show("请先「获取 SN 信息」成功后再调用。", "提示", MessageBoxButton.OK, MessageBoxImage.Information);
                return;
            }
            int snType = 0;
            int returnValue = 0;
            int.TryParse(TbSnType?.Text?.Trim(), out snType);
            int.TryParse(TbReturnValue?.Text?.Trim(), out returnValue);
            if (returnValue <= 0)
            {
                MessageBox.Show("ReturnValue 需大于 0。", "提示", MessageBoxButton.OK, MessageBoxImage.Warning);
                return;
            }
            BtnGetMoSn.IsEnabled = false;
            try
            {
                var result = await _mes.GetMoSn(_cachedSnInfo, snType, returnValue);
                if (!result.Result && result.FailDescription != null
                    && result.FailDescription.IndexOf("REMAIN", StringComparison.OrdinalIgnoreCase) >= 0
                    && result.FailDescription.IndexOf("REQUEST", StringComparison.OrdinalIgnoreCase) >= 0)
                    result.Hint = "说明：该工单剩余可分配序号(REMAIN)为 0，MES 无法再分配序号。与您填写的 ReturnValue 无关，请确认工单是否还有可分配序号或联系 MES 管理员。";
                ResultViewer.SetResult(result);
            }
            catch (Exception ex)
            {
                ResultViewer.SetResult(new API_Result { Result = false, FailDescription = ex.Message });
            }
            finally
            {
                BtnGetMoSn.IsEnabled = true;
            }
        }
    }
}
