using System;
using System.Windows;
using System.Windows.Controls;

namespace MesApiTryEveryInterface
{
    /// <summary>
    /// 主窗口：仅负责导航与加载各 API 页面，不写具体接口逻辑。
    /// </summary>
    public partial class MainWindow : Window
    {
        public MainWindow()
        {
            InitializeComponent();
            Loaded += (s, e) =>
            {
                if (ApiListBox.Items.Count > 0)
                    ApiListBox.SelectedIndex = 0;
            };
        }

        private void ApiListBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
        {
            if (ContentArea == null || ApiListBox?.SelectedItem == null) return;
            var item = ApiListBox.SelectedItem as ListBoxItem;
            var tag = item?.Tag as string;
            if (string.IsNullOrEmpty(tag)) return;

            UserControl page = null;
            switch (tag)
            {
                case "GetSnInfo": page = new Views.GetSnInfoPage(); break;
                case "CoverSnQuery": page = new Views.CoverSnQueryPage(); break;
                case "GetSnRouteInfo": page = new Views.GetSnRouteInfoPage(); break;
                case "PanelSubsnQuery": page = new Views.PanelSubsnQueryPage(); break;
                case "GetMoInfo": page = new Views.GetMoInfoPage(); break;
                case "GetMoProcessInfo": page = new Views.GetMoProcessInfoPage(); break;
                case "GetMoSn": page = new Views.GetMoSnPage(); break;
                case "GetStationQty": page = new Views.GetStationQtyPage(); break;
                case "QueryFlexibleLink": page = new Views.QueryFlexibleLinkPage(); break;
                case "QueryLineInfo": page = new Views.QueryLineInfoPage(); break;
                case "QueryMOList": page = new Views.QueryMOListPage(); break;
                case "JigUseTimes": page = new Views.JigUseTimesPage(); break;
            }
            if (page != null)
                ContentArea.Content = page;
        }
    }
}
