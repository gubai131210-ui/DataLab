# 批量跨站查询 — 实施计划

## 目标

新增 MES 工具页 **「批量跨站查询」**：操作与现有 **「跨站别查询」** 一致（任务清单、方案 `.mesxq`、从测试项库添加、导出 Excel），唯一差异为 SN 输入改为 **多行粘贴**（与「批量查询导出」相同解析规则）。

## 禁止偷懒清单

- **禁止** 在 `CrossStationPage` 上堆控件冒充新页；必须独立 `BatchCrossStationPage`。
- **禁止** 复制粘贴整份 `CrossStationRunner` 逻辑；须用包装器复用单 SN Runner，保证查询路径一致。
- **禁止** 省略停止、导出、方案加载、任务去重等与跨站别页已有能力。
- **禁止** 跳过单元测试（Runner 索引映射 + SN 行解析）。
- **禁止** 修改 DataLab 侧代码（功能全在 `Mes_For_Q` / `mes_core`）。

## 架构

```mermaid
flowchart TB
    subgraph ui [BatchCrossStationPage]
        SNPaste[QTextEdit 多行 SN]
        Tasks[任务清单 同 CrossStationPage]
        Results[12 列结果表]
    end
    subgraph runner [BatchCrossStationRunner]
        Queue[SN 队列]
        Inner[CrossStationRunner 复用]
    end
    SNPaste --> Queue
    Tasks --> Inner
    Inner --> Results
```

### 查询编排（BatchCrossStationRunner）

1. 解析 `QStringList input_sns`（去空、取每行首列 tab 前内容）。
2. 总结果行数 = `sns.size() × tasks.size()`，扁平索引 `flat = sn_index × task_count + task_index`。
3. **按 SN 顺序** 调用现有 `CrossStationRunner::start`（单 SN 内仍直连→灵活关联→兜底，并发与重试配置透传）。
4. `rowUpdated(flat, row)` / `progressChanged` 总进度按全量扁平任务计数。
5. `request_stop` 转发至内层 Runner 并清空剩余 SN 队列。

### UI（BatchCrossStationPage）

| 区域 | 说明 |
|------|------|
| 标题 | 「批量跨站查询」 |
| SN 区 | `QTextEdit` + 提示「每行一个 SN，支持从 Excel 粘贴（取首列）」 |
| 工具栏 | 开始 / 停止 / 导出 Excel（同跨站别） |
| 任务区 | 与 `CrossStationPage` 相同（导入对话框、方案按钮、任务表） |
| 结果区 | 同 12 列 `cross_station_result_headers()` |

方案文件仍使用 `.mesxq`（仅任务列表，不含 SN 列表）。

### 导航（MesShellWidget）

- 侧栏顺序：批量查询导出 → 测试项库 → 跨站别查询 → **批量跨站查询**
- `english_name`: `BatchCrossStationQuery`
- `is_batch_cross_station_page = true` → 全页模式（隐藏单 API 调用区）
- 样式：粗体 + 蓝色（与跨站别区分可用 `#0D47A1` 或 `#1565C0`）

## 文件清单

| 操作 | 路径 |
|------|------|
| 新增 | `mes/batch_cross_station_runner.h/.cpp` |
| 新增 | `ui/batch_cross_station_page.h/.cpp` |
| 修改 | `mes/cross_station_types.h` — `BatchCrossStationJobConfig` |
| 修改 | `ui/mes_shell_widget.h/.cpp` |
| 修改 | `Mes_For_Q/CMakeLists.txt` |
| 新增 | `tests/test_batch_cross_station.cpp` |

## 测试

1. `parse_sn_lines` / 页面 `batch_sn_values`：多行、tab 首列、空行跳过。
2. `BatchCrossStationRunner`：2 SN × 2 task → `rowUpdated` 索引 0..3 映射正确；空 SN 跳过。
3. （可选）mock service 验证顺序启动 SN 队列。

## 验收（本地 dist）

1. MES 工具 → 批量跨站查询出现在侧栏。
2. 粘贴多行 SN + 添加任务 → 查询结果每 SN 每任务一行。
3. 导出 Excel 列与跨站别一致。
4. 打开/保存 `.mesxq` 仅影响任务清单。
