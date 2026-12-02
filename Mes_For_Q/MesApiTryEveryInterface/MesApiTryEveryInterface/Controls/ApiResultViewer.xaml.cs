using System;
using System.Collections.Generic;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Media;
using Newtonsoft.Json;
using Newtonsoft.Json.Linq;
using MesApiTryEveryInterface;

namespace MesApiTryEveryInterface.Controls
{
    /// <summary>
    /// 统一展示 API 返回：成功/失败状态、原始 JSON、解析后的表格或键值。
    /// 各页面只负责传入 API_Result，避免重复写展示逻辑。
    /// </summary>
    public partial class ApiResultViewer : UserControl
    {
        public ApiResultViewer()
        {
            InitializeComponent();
        }

        /// <summary>
        /// 设置要展示的 API 结果；根据 result.obj 和 JreturnInfo 自动选择键值表或表格展示。
        /// </summary>
        public void SetResult(API_Result result)
        {
            if (result == null)
            {
                StatusText.Text = "—";
                StatusBorder.Background = new SolidColorBrush(Colors.Transparent);
                HintText.Visibility = Visibility.Collapsed;
                RawJsonBox.Text = "";
                ParsedContentPanel.Children.Clear();
                return;
            }

            if (!string.IsNullOrEmpty(result.Hint))
            {
                HintText.Text = result.Hint;
                HintText.Visibility = Visibility.Visible;
            }
            else
                HintText.Visibility = Visibility.Collapsed;

            // 状态与摘要
            if (result.Result)
            {
                StatusText.Text = "OK";
                StatusBorder.Background = new SolidColorBrush(Color.FromRgb(0xdc, 0xf4, 0xdc));
                StatusText.Foreground = new SolidColorBrush(Color.FromRgb(0x1e, 0x7e, 0x34));
            }
            else
            {
                StatusText.Text = "FAIL: " + (result.FailDescription ?? "");
                StatusBorder.Background = new SolidColorBrush(Color.FromRgb(0xf8, 0xd7, 0xda));
                StatusText.Foreground = new SolidColorBrush(Color.FromRgb(0x72, 0x1c, 0x24));
            }

            // 原始 JSON
            RawJsonBox.Text = result.JreturnInfo != null
                ? result.JreturnInfo.ToString(Formatting.Indented)
                : "";

            // 解析后的内容
            ParsedContentPanel.Children.Clear();
            BuildParsedContent(result);
        }

        private void BuildParsedContent(API_Result result)
        {
            if (result.obj != null)
            {
                if (result.obj is SN_Info snInfo)
                {
                    AddKeyValueSection("SN 信息", SnInfoToPairs(snInfo));
                    return;
                }
                if (result.obj is Mo_Info moInfo)
                {
                    if (moInfo.Base_Info != null)
                        AddKeyValueSection("工单基础信息", BaseInfoToPairs(moInfo.Base_Info));
                    if (moInfo.Process_Info != null)
                        AddKeyValueSection("制程信息", ProcessInfoToPairs(moInfo.Process_Info));
                    if (moInfo.Station_Info != null)
                        AddKeyValueSection("站别信息", StationInfoToPairs(moInfo.Station_Info));
                    return;
                }
                if (result.obj is List<Dictionary<string, object>> dictList && dictList.Count > 0)
                {
                    AddDataGridFromDictionaries(dictList);
                    return;
                }
            }

            // 尝试从 JreturnInfo 取 Message 数组（QueryMOList、QueryLineInfo 等）
            var msg = result.JreturnInfo?["Message"];
            if (msg is JArray arr && arr.Count > 0)
            {
                var rows = new List<Dictionary<string, string>>();
                foreach (var item in arr)
                {
                    var row = new Dictionary<string, string>();
                    if (item is JObject jo)
                    {
                        foreach (var p in jo.Properties())
                            row[p.Name] = p.Value?.ToString() ?? "";
                    }
                    rows.Add(row);
                }
                AddDataGridFromStringDict(rows);
                return;
            }

            // description 为字符串（如 GetMoSn 返回 "SN1;SN2;..."）
            var desc = result.JreturnInfo?["description"]?.ToString();
            if (!string.IsNullOrEmpty(desc))
            {
                AddKeyValueSection("返回内容", new[] { new KeyValuePair<string, string>("description", desc) });
                return;
            }

            // description 为对象（如 GetMoInfo）
            var descToken = result.JreturnInfo?["description"];
            if (descToken is JObject descJo)
            {
                var pairs = new List<KeyValuePair<string, string>>();
                foreach (var p in descJo.Properties())
                {
                    string v = p.Value is JArray ja ? string.Join("; ", ja.Select(x => x.ToString())) : p.Value?.ToString() ?? "";
                    pairs.Add(new KeyValuePair<string, string>(p.Name, v));
                }
                AddKeyValueSection("返回内容", pairs);
            }
        }

        private static List<KeyValuePair<string, string>> SnInfoToPairs(SN_Info s)
        {
            return new List<KeyValuePair<string, string>>
            {
                new KeyValuePair<string, string>("SN", s.SN),
                new KeyValuePair<string, string>("MO", s.MO),
                new KeyValuePair<string, string>("Model", s.Model),
                new KeyValuePair<string, string>("WipLine", s.WipLine),
                new KeyValuePair<string, string>("WipSection", s.WipSection),
                new KeyValuePair<string, string>("WipGroup", s.WipGroup),
                new KeyValuePair<string, string>("WipStation", s.WipStation),
                new KeyValuePair<string, string>("EmpNo", s.EmpNo),
                new KeyValuePair<string, string>("CaseSN", s.CaseSN),
                new KeyValuePair<string, string>("SSN", s.SSN),
                new KeyValuePair<string, string>("MACSN", s.MACSN),
                new KeyValuePair<string, string>("CustomerCode", s.CustomerCode),
                new KeyValuePair<string, string>("CustomerName", s.CustomerName),
                new KeyValuePair<string, string>("MOVer", s.MOVer),
            };
        }

        private static List<KeyValuePair<string, string>> BaseInfoToPairs(Base_Info b)
        {
            return new List<KeyValuePair<string, string>>
            {
                new KeyValuePair<string, string>("mo", b.mo),
                new KeyValuePair<string, string>("model", b.model),
                new KeyValuePair<string, string>("mo_qty", b.mo_qty.ToString()),
            };
        }

        private static List<KeyValuePair<string, string>> ProcessInfoToPairs(Process_Info p)
        {
            return new List<KeyValuePair<string, string>>
            {
                new KeyValuePair<string, string>("seq", p.seq.ToString()),
                new KeyValuePair<string, string>("group", p.group),
                new KeyValuePair<string, string>("first_time", p.first_time),
                new KeyValuePair<string, string>("last_time", p.last_time),
                new KeyValuePair<string, string>("pass_qty", p.pass_qty.ToString()),
                new KeyValuePair<string, string>("fail_qty", p.fail_qty.ToString()),
                new KeyValuePair<string, string>("total_pass", p.total_pass.ToString()),
                new KeyValuePair<string, string>("not_repaired", p.not_repaired.ToString()),
            };
        }

        private static List<KeyValuePair<string, string>> StationInfoToPairs(Station_info s)
        {
            return new List<KeyValuePair<string, string>>
            {
                new KeyValuePair<string, string>("station", s.station),
                new KeyValuePair<string, string>("emp_no", s.emp_no),
                new KeyValuePair<string, string>("pass_qty", s.pass_qty.ToString()),
                new KeyValuePair<string, string>("fail_qty", s.fail_qty.ToString()),
            };
        }

        private void AddKeyValueSection(string title, IEnumerable<KeyValuePair<string, string>> pairs)
        {
            var header = new TextBlock { Text = title, FontWeight = FontWeights.SemiBold, Margin = new Thickness(0, 8, 0, 4) };
            ParsedContentPanel.Children.Add(header);

            var grid = new Grid();
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(2, GridUnitType.Star) });
            int row = 0;
            foreach (var kv in pairs)
            {
                grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
                grid.Children.Add(new TextBlock { Text = kv.Key + ":", Margin = new Thickness(0, 2, 8, 2) });
                Grid.SetRow(grid.Children[grid.Children.Count - 1], row);
                Grid.SetColumn(grid.Children[grid.Children.Count - 1], 0);
                grid.Children.Add(new TextBlock { Text = kv.Value ?? "", TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 2, 0, 2) });
                Grid.SetRow(grid.Children[grid.Children.Count - 1], row);
                Grid.SetColumn(grid.Children[grid.Children.Count - 1], 1);
                row++;
            }
            ParsedContentPanel.Children.Add(grid);
        }

        private void AddDataGridFromStringDict(List<Dictionary<string, string>> rows)
        {
            if (rows == null || rows.Count == 0) return;
            var allKeys = rows.SelectMany(r => r.Keys).Distinct().OrderBy(x => x).ToList();
            // 使用像素宽度使表格可横向滚动，避免被遮挡；允许用户拖拽列边界调整列宽
            const double defaultColumnWidth = 120;
            var dg = new DataGrid
            {
                AutoGenerateColumns = false,
                IsReadOnly = true,
                HeadersVisibility = DataGridHeadersVisibility.Column,
                Margin = new Thickness(0, 4, 0, 8),
                MinHeight = 100,
                CanUserResizeColumns = true,
                CanUserReorderColumns = true
            };
            foreach (var key in allKeys)
            {
                var col = new DataGridTextColumn
                {
                    Header = key,
                    Binding = new Binding("[" + key + "]"),
                    Width = new DataGridLength(defaultColumnWidth, DataGridLengthUnitType.Pixel),
                    MinWidth = 60
                };
                dg.Columns.Add(col);
            }
            dg.ItemsSource = rows;
            ParsedContentPanel.Children.Add(dg);
        }

        private void AddDataGridFromDictionaries(List<Dictionary<string, object>> rows)
        {
            if (rows == null || rows.Count == 0) return;
            var allKeys = rows.SelectMany(r => r.Keys).Distinct().OrderBy(x => x).ToList();
            var stringRows = rows.Select(r => allKeys.ToDictionary(k => k, k => r.TryGetValue(k, out var v) && v != null ? v.ToString() : "")).ToList();
            AddDataGridFromStringDict(stringRows);
        }
    }
}
