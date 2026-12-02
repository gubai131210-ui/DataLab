using System;
using System.Windows;
using System.Windows.Controls;

namespace MesApiTryEveryInterface.Views
{
    /// <summary>
    /// 对应 MesApi.GetMoProcessInfo；因接口需要 SN_Info，故先调 GetSnInfo 再调用本接口。
    /// </summary>
    public partial class GetMoProcessInfoPage : UserControl
    {
        private readonly ImesFunction _mes;
        private SN_Info _cachedSnInfo;

        public GetMoProcessInfoPage()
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
            BtnGetMoProcessInfo.IsEnabled = false;
            _cachedSnInfo = null;
            try
            {
                var result = await _mes.GetSnInfo(sn);
                ResultViewer.SetResult(result);
                if (result.Result && result.obj is SN_Info info)
                {
                    _cachedSnInfo = info;
                    BtnGetMoProcessInfo.IsEnabled = true;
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

        private async void BtnGetMoProcessInfo_Click(object sender, RoutedEventArgs e)
        {
            if (_cachedSnInfo == null)
            {
                MessageBox.Show("请先「获取 SN 信息」成功后再调用。", "提示", MessageBoxButton.OK, MessageBoxImage.Information);
                return;
            }
            int opCodeFlag = 0;
            int.TryParse(TbOpCodeFlag?.Text?.Trim(), out opCodeFlag);
            BtnGetMoProcessInfo.IsEnabled = false;
            try
            {
                var result = await _mes.GetMoProcessInfo(_cachedSnInfo, opCodeFlag);
                ResultViewer.SetResult(result);
            }
            catch (Exception ex)
            {
                ResultViewer.SetResult(new API_Result { Result = false, FailDescription = ex.Message });
            }
            finally
            {
                BtnGetMoProcessInfo.IsEnabled = true;
            }
        }
    }
}
