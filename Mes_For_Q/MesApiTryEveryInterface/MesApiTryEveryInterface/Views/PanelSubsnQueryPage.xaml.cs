using System;
using System.Windows;
using System.Windows.Controls;

namespace MesApiTryEveryInterface.Views
{
    /// <summary>
    /// 对应 MesApi.PanelSubsnQuery（testType=PANEL_SUBSN_QUERY），根据基板或子板序号查询所有连片子板序号。
    /// </summary>
    public partial class PanelSubsnQueryPage : UserControl
    {
        private readonly ImesFunction _mes;

        public PanelSubsnQueryPage()
        {
            InitializeComponent();
            _mes = new MESWebController();
        }

        private async void BtnQuery_Click(object sender, RoutedEventArgs e)
        {
            var panelOrSubsn = TbPanelOrSubsn?.Text?.Trim();
            if (string.IsNullOrEmpty(panelOrSubsn))
            {
                MessageBox.Show("请输入产品序号（PANEL 序号或子板序号）。", "提示", MessageBoxButton.OK, MessageBoxImage.Information);
                return;
            }
            BtnQuery.IsEnabled = false;
            try
            {
                var result = await _mes.PanelSubsnQuery(panelOrSubsn);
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
