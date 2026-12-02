using System;
using System.Windows;
using System.Windows.Controls;

namespace MesApiTryEveryInterface.Views
{
    /// <summary>
    /// 对应 MesApi.GetMoInfo，用于根据工单查询目标数量、客户代码等；mo 可由 GetSnInfo 带出以保持一致性。
    /// </summary>
    public partial class GetMoInfoPage : UserControl
    {
        private readonly ImesFunction _mes;

        public GetMoInfoPage()
        {
            InitializeComponent();
            _mes = new MESWebController();
        }

        private async void BtnLoadFromSn_Click(object sender, RoutedEventArgs e)
        {
            var sn = TbSnForMo?.Text?.Trim();
            if (string.IsNullOrEmpty(sn))
            {
                MessageBox.Show("请输入 SN。", "提示", MessageBoxButton.OK, MessageBoxImage.Information);
                return;
            }
            BtnLoadFromSn.IsEnabled = false;
            try
            {
                var result = await _mes.GetSnInfo(sn);
                if (result.Result && result.obj is SN_Info info)
                {
                    TbMo.Text = info.MO;
                    ResultViewer.SetResult(result);
                }
                else
                {
                    ResultViewer.SetResult(result);
                    if (!result.Result)
                        MessageBox.Show(result.FailDescription ?? "获取 SN 信息失败。", "提示", MessageBoxButton.OK, MessageBoxImage.Warning);
                }
            }
            catch (Exception ex)
            {
                ResultViewer.SetResult(new API_Result { Result = false, FailDescription = ex.Message });
            }
            finally
            {
                BtnLoadFromSn.IsEnabled = true;
            }
        }

        private async void BtnGetMoInfo_Click(object sender, RoutedEventArgs e)
        {
            var moType = TbMoType?.Text?.Trim() ?? "0";
            var mo = TbMo?.Text?.Trim();
            if (string.IsNullOrEmpty(mo))
            {
                MessageBox.Show("请输入工单号 mo。", "提示", MessageBoxButton.OK, MessageBoxImage.Information);
                return;
            }
            BtnGetMoInfo.IsEnabled = false;
            try
            {
                var result = await _mes.GetMoInfo(moType, mo);
                ResultViewer.SetResult(result);
            }
            catch (Exception ex)
            {
                ResultViewer.SetResult(new API_Result { Result = false, FailDescription = ex.Message });
            }
            finally
            {
                BtnGetMoInfo.IsEnabled = true;
            }
        }
    }
}
