# 用公司标识制作 DataLab 中英文质量报告

2026 年 12 月 26 日 · Windows 独立分析版

一份过程能力报告经常要给三类人看。客户关心结论和限制，工程师需要表格、参数和图，审计人员需要追溯证据。**先选择报告内容，再套用同一份公司样式**，就能复用标识、页眉和保密提示，保留各自需要的信息。

[中文工程师报告](../examples/pdf-reports/DataLab-shaft-zh-CN.pdf) · [英文工程师报告](../examples/pdf-reports/DataLab-shaft-en-US.pdf) · [中文客户报告](../examples/pdf-reports/DataLab-customer-zh-CN.pdf)

## 三步做出第一份报告

1. 运行分析，选择 **文件 → 导出 PDF**。先选客户版、工程师版或审计版，再选报告语言。**报告内容** 页可以核对结论、表格和证据。
2. 在 **PDF 版式** 页点击图片按钮，或将本地图片拖到对应按钮。页眉推荐横向透明 LOGO，页脚推荐方形图标。可切换 LOGO 左右位置，选择两处图片仅出现在首页。填写单位、标题、编号和页脚，选择强调色。标题或页脚留空时使用报告语言的默认文案。用户填写的文字保持原样。
3. 翻页、放大检查，再点 **确认导出**。取消选择文件会回到原有预览。若要跨电脑复用，点击 **保存样式**，在另一台安装了新版 DataLab 的电脑上 **载入样式**。下载 GitHub 上的样式时使用原始文件下载按钮。

| 从示例开始 | 载入后会看到什么 |
| --- | --- |
| [通用样式](../examples/pdf-reports/DataLab-teal.dlstyle) | 每页左上角有 DataLab 示意标识，左下角有趋势图标。四个文字字段均为空，适合换成自己的标识并另存。 |
| [首图样式](../examples/pdf-reports/DataLab-first-page.dlstyle) | 首页右侧 LOGO 和页脚图标，后续页保留文字。示例单位和编号已填入，实际使用前请替换。 |

![PDF 版式编辑页的中文界面](../images/pdf-reports/editor-zh.png)

[查看相同报告的英文界面](../images/pdf-reports/editor-en.png)

**分享前请检查**　样式文件内含两张标识图片和填写的文字，不含数据表和原图路径。报告仍可能展示数据源路径、筛选条件和批次信息。审计 JSON 与清单属于配套文件，应单独核对披露范围。复用别人的样式时请检查单位、编号和保密说明。

## 参考软件与本项目的取舍

| 参考 | 值得借鉴的做法 | DataLab 的实现 |
| --- | --- | --- |
| [Power BI 分页报表的页眉和页脚](https://learn.microsoft.com/en-us/power-bi/paginated-reports/report-design/page-headers-footers-report-builder-service) | 每个物理页可以包含固定标识以及随页变化的信息 | 固定页眉、页脚和正文边界。标识可只在首页显示，页码、报告编号、模板、语言和分析指纹逐页保留。 |
| [Power BI 图片建议](https://learn.microsoft.com/en-us/power-bi/guidance/report-paginated-image)及[嵌入图片的取舍](https://learn.microsoft.com/en-us/power-bi/paginated-reports/report-design/embed-image-report-report-builder-service) | 嵌入能提高可携带性，也会增加体积和集中更新成本 | 考虑车间离线电脑，把缩小后的像素直接装入 `.dlstyle`。更换公司标识后需重新发送样式文件。 |
| [Quarto 品牌设置](https://quarto.org/docs/authoring/brand.html)及[Typst 输出设置](https://quarto.org/docs/advanced/typst/brand-yaml.html) | 多份文档可以共用颜色和标识 | 样式独立于统计分析和报告模板，强调色只作用于页眉，报警红线和图表数据配色保持各自含义。 |
| [Tableau 打印布局](https://help.tableau.com/current/pro/desktop/en-gb/printing.htm) | 跨页重复表头，避免从单元格中间切开 | 短表优先放在同一页，长表按整行分页，每页重画列名。最后一行和脚注在空间允许时放在一起。 |

对照依据为公开产品文档。下列实测数据均来自 DataLab。没有对上述产品进行速度或精度排名。

## 同一批轴径数据的前后对照

测试使用 [100 个模拟直径读数](../../tests/pdf_branding_sample.h)，规格下限 19.965 mm，规格上限 20.035 mm，按原顺序计算移动极差。两张截图都直接从中文工程师报告渲染，分别对应改版前第 8 页和新版第 **5** 页。点击图片可查看原图。

| 改版前 | 加入样式并修正坐标后 |
| --- | --- |
| ![旧的过程能力直方图，右侧规格线在页面边缘](../images/pdf-reports/histogram-before.png) | ![新版过程能力直方图，曲线、横坐标与两条规格线均可见](../images/pdf-reports/histogram-after.png) |

- **过程能力直方图**　横坐标标出实际尺寸。靠近数据范围的规格线一同纳入自动范围，距离较远时在图例标明方向和数值。正态曲线按样本数与原始分箱宽度缩放。自动纵轴同时容纳柱高和可见曲线峰值，用户指定的坐标边界优先。
- **单值控制图**　[查看单值控制图](../images/pdf-reports/individuals.png)。横轴按观测序号或真实子组坐标取刻度。子组坐标重复时只保留一个刻度，阶段名称保留在点和分组信息中。规格限来自产品要求，控制限由过程数据得到，二者用途不同。
- **报告可读性**　客户版优先呈现统计结论，发现分析错误时按原始顺序展示。解释段逐字引用的同级警告和错误，在诊断区省去重复提示。保留不同内容、限制和审计记录。生成时间使用原始 UTC，缺失时显示“未记录”。英文报告保留简短的语言提示。

### 页数与文件体积

旧版基线使用修改前的本地分析版，对照组使用本次提交的源码构建的独立分析版。输入、语言、统计配置和生成时刻一致。体积采用 KiB，1 KiB 等于 1,024 字节。

| 报告 | 旧版页数 | 新版默认页数 | 新版带标识页数 | 新版默认 KiB | 新版带标识 KiB |
| --- | ---: | ---: | ---: | ---: | ---: |
| 客户版 · 中文 | 5 | 3 | 3 | 66.5 | 122.0 |
| 客户版 · 英文 | 5 | 3 | 3 | 37.7 | 92.0 |
| 工程师版 · 中文 | 9 | 6 | 6 | 91.9 | 148.0 |
| 工程师版 · 英文 | 10 | 7 | 7 | 60.3 | 115.4 |
| 审计版 · 中文 | 10 | 7 | 7 | 100.9 | 157.1 |
| 审计版 · 英文 | 11 | 7 | 7 | 61.8 | 116.9 |

六份报告合计由 **50 页变为 33 页**。这个变化来自分页、间距和重复文字处理。加入示例图片后每份约增加 54.3～56.2 KiB，实际大小随图片变化。相同模板和语言下，默认版与带标识版的分页保持一致。

### 计算与证据核对

用 Python 标准库重新生成读数并计算均值、样本标准差和相邻差绝对值的平均值。组内估计沿用程序采用的表值 d₂(2) = 1.128。工程师版和审计版表格按六位有效数字核对，客户版按其摘要口径核对。

| 项目 | Python 结果 | 工程师版、审计版读回 |
| --- | ---: | ---: |
| 均值 | 19.9989 | 19.9989 |
| 组内标准差 | 0.00660864 | 0.00660864 |
| 总体标准差 | 0.00732735 | 0.00732735 |
| Cp / Cpk | 1.76537 / 1.70837 | 1.76537 / 1.70837 |
| Pp / Ppk | 1.59221 / 1.5408 | 1.59221 / 1.5408 |

改版前、默认版和带标识版的示例分析指纹均为 `ae9c6253f1a885b9`。独立程序比较新版默认与带标识 PDF，每个物理页正文区的去空白文字、1.25 倍渲染像素均一致。对旧版核对分析指纹和关键数字。**这批模拟数据未完成稳定性与分布前提验收，能力指数仅作计算核对，不能据此放行产品。**

## 测试范围与复现

Windows 11、Qt 6.11.1、MinGW 13.1、Ninja，开启 `DATALAB_ANALYTICS_ONLY=ON`，使用 Debug 构建和 offscreen 平台。公开源码与保留已有工作区改动的本地源码各自独立构建应用和 15 组专项测试，两套各 **15/15 通过**。Qt Test 分别计 371 和 377 条通过记录，包含初始化和清理项，均无失败或跳过。本地已有的测试比公开版本多 6 条。两套结果分别计数。覆盖报告契约、模板、语言、导出、PDF 版式、图表绘制与交互、过程能力、T²、正则化回归、季节预测及公式参考值。

- 另用[正则化回归与控制图 OC 曲线用例](../../tests/report_export_phase2_test.cpp)读回 6 份中英文报告，共 50 页。检查页面非空、连续页码、同一分析指纹、折外 RMSE 和曲线标签。工程师版与审计版折外 RMSE 为 0.840598429。这是附加场景，未计入上面的轴径页数对比。

- 六种组合各生成默认与带标识两份 PDF。核对中英文、A4 横向、页码、图片位置与比例、报告编号、分析指纹和审计 JSON。英文样稿检查了中文残留和开发记录。对本轮样例的检查不能覆盖所有分析文案。
- 289 行长表导出为 15 页。逐行检查顺序、每页表头和末页脚注。9,000 个连续字符的来源字段跨页保留，超高表格行会明确报错。25 个观测点的 5 个子组分别核对横轴位置。手动缩放直方图频数轴后，逐个核对 100000 到 100004 五个不同刻度。
- 覆盖中文路径、透明 PNG、JPEG、ICO、静态 SVG、损坏与超限图片、无效样式、删除原图后复用、拖放、翻页、缩放、恢复默认、取消另存、混合大小写扩展名、仅存在同名配套文件、Windows 文件占用和回滚。
- [Qt 用例](../../tests/pdf_branding_test.cpp)检查界面与文件输出。[PDFium 读回脚本](../../tools/verify_pdf_branding.py)检查真实 PDF。用 Poppler 另行渲染样稿并查看版面。独立复核需要 Python、Pillow 和 pypdfium2。桌面程序运行时无需这些依赖。实测 Python 3.13.11、Pillow 12.3.0、pypdfium2 5.16.0。

在仓库根目录运行以下命令。示例沿用 [README 的构建准备](../../README.md#技术框架)，在临时目录创建独立构建，避免混用已有构建缓存。若编译器容易受中文路径影响，可将 `$root` 指向空间充足的新英文目录。以下命令建议在新的 PowerShell 窗口执行，以免样稿输出目录影响后续测试。

```powershell
$root = Join-Path ([IO.Path]::GetTempPath()) ("datalab-pdf-" + [guid]::NewGuid().ToString("N"))
$build = Join-Path $root 'build'
$env:DATALAB_PDF_BRANDING_CAPTURE_DIR = Join-Path $root 'capture'
New-Item -ItemType Directory -Path $env:DATALAB_PDF_BRANDING_CAPTURE_DIR | Out-Null
cmake -S . -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release -DDATALAB_ANALYTICS_ONLY=ON
if ($LASTEXITCODE) { throw 'Configure failed' }
cmake --build $build --target pdf_branding_test --parallel 2
if ($LASTEXITCODE) { throw 'Build failed' }
ctest --test-dir $build -R '^pdf_branding_test$' --output-on-failure
if ($LASTEXITCODE) { throw 'Qt test failed' }
python tools/verify_pdf_branding.py $env:DATALAB_PDF_BRANDING_CAPTURE_DIR
```

需要复核回归和 OC 报告时，将环境变量 `DATALAB_PDF_CAPTURE` 指向另一个新建的空文件夹，构建并运行 `report_export_phase2_test`，再给核对脚本加上 `--models $env:DATALAB_PDF_CAPTURE`。

独立核对脚本可选 `--before` 参数，指向含六份旧版 `before-<template>-<locale>.pdf` 的目录。脚本中的像素与坐标检查以本次 Windows 字体和 Qt 排版为基准。更换字体或渲染环境后如有差异，应查看实际页面。

## 设计说明与边界

- [版式编辑器](../../src/ui/pdf_style_editor.cpp)和[PDF 写入器](../../src/infrastructure/pdf_report_writer.cpp)共用[页眉页脚](../../src/infrastructure/pdf_page_frame.cpp)和正文排版逻辑。预览保存最多 8 页正文，调整样式时只对当前预览页复制并重画页眉页脚。按 1,263 × 893、每像素 4 字节计算，缓存上限约 34.4 MiB，另有当前页面和 Qt 绘制开销。实际导出逐页绘制所有内容，正文和图形保留可搜索文字与绘图指令。
- 表格按列测宽、按行测高，时间随单元格数和文字长度增长，另存行高与列宽的空间为 O(行数 + 列数)。单行连同表头超出一页时会阻止导出并提示。预览页数上限只约束预览位图，不限制原始数据、统计模型或最终导出页数。
- [图片与样式](../../src/infrastructure/pdf_report_style.cpp)由 [Qt 图片读取器](https://doc.qt.io/qt-6/qimagereader.html)与 [Qt SVG 渲染器](https://doc.qt.io/qt-6/qsvgrenderer.html)在本地处理。仅接受 8 MiB 内文件。位图单边不超过 8,192 像素，总像素不超过 16,777,216。简单静态 SVG 上限 512 KiB，复杂图形建议另存为透明 PNG。标识按比例缩放到 864 × 320 和 256 × 256 以内。样式文件保存内嵌 PNG，支持本地导入，未提供编辑外部 PDF 的功能。
- [导出文件管理](../../src/infrastructure/report_export_writer.cpp)在同目录准备 PDF、`.audit.json` 与 `.manifest.json`，完成后再替换目标。提交步骤在同一进程内串行，替换失败尝试恢复旧文件，恢复不完整时提示备份位置。跨进程同时写入和突然断电没有事务保证。导出不代表 PDF/A 认证，当前绘制方式不支持 PDF/UA。
