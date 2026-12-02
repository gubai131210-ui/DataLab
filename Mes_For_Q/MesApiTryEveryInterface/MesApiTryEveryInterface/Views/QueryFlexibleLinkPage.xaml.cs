using System;
using System.Windows;
using System.Windows.Controls;

namespace MesApiTryEveryInterface.Views
{
    /// <summary>
    /// 对应 MesApi.QueryFlexibleLink（testType=QUERY_FLEXIBLE_LINK），灵活查询 Link 关联信息；需先 GetSnInfo 得到 SN_Info。
    /// </summary>
    public partial class QueryFlexibleLinkPage : UserControl
    {
        private readonly ImesFunction _mes;
        private SN_Info _cachedSnInfo;

        public QueryFlexibleLinkPage()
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
            BtnQuery.IsEnabled = false;
            _cachedSnInfo = null;
            try
            {
                var result = await _mes.GetSnInfo(sn);
                ResultViewer.SetResult(result);
                if (result.Result && result.obj is SN_Info info)
                {
                    _cachedSnInfo = info;
                    BtnQuery.IsEnabled = true;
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

        private async void BtnQuery_Click(object sender, RoutedEventArgs e)
        {
            if (_cachedSnInfo == null)
            {
                MessageBox.Show("请先「获取 SN 信息」成功后再调用。", "提示", MessageBoxButton.OK, MessageBoxImage.Information);
                return;
            }
            var group = TbGroup?.Text?.Trim();
            BtnQuery.IsEnabled = false;
            try
            {
                var result = await _mes.QueryFlexibleLink(_cachedSnInfo, string.IsNullOrEmpty(group) ? null : group);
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
