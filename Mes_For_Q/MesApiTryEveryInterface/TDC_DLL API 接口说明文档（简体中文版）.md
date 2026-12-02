# TDC_DLL API 接口说明文档

**版本**: 4.0.0.0  
**作者**: IT MES Team  
**日期**: 2020.9.14

---

## 目录

1. [引言](#引言)
2. [快速开始](#快速开始)
3. [开发测试指南](#开发测试指南)
4. [基础接口](#基础接口)
5. [核心功能接口](#核心功能接口)
6. [查询接口](#查询接口)
7. [关联与链接接口](#关联与链接接口)
8. [测试数据格式说明](#测试数据格式说明)
9. [常见问题](#常见问题)

---

## 引言

### 背景

台达产品厂内有很多测试设备，对产品的功能或性能做测试。测试的同时可记录相关的测试数据，但由于是单机存储，不利于数据的保存及长期追溯。现台达MES开发出一个接口 TDC_DLL.dll，可用于收集和存储测试程式产生的测试结果记录及测试项目明细数据，供后继追踪及分析。

### 接口类型

TDC_DLL API 提供两种调用方式：
1. **RESTful API** - 通过 HTTP 请求调用
2. **DLL 接口** - 通过动态链接库调用

本文档主要介绍 RESTful API 的使用方法。

---

## 快速开始

### 基本调用格式

所有接口调用都需要进行 MD5 加密验证，请参考 "MES Restful 接口验证方式说明书"。

**基础 URL**: `http://your-mes-server/TDC/`

**请求格式**:
```json
POST /TDC/DELTA_DEAL_TEST_DATA_I
Content-Type: application/json

{
  "factory": "WJ3",
  "testType": "ROUTING_UPDATE",
  "routingData": "SN}MO}Model}Line}Section}Group}Station}...",
  "testData": []
}
```

**响应格式**:
```json
{
  "result": "OK",
  "description": "成功信息"
}
```

或

```json
{
  "result": "FAIL",
  "description": "失败原因"
}
```

---

## 开发测试指南

### 概述

在开发环境中，通常没有实际的生产数据，但我们可以通过以下方法来验证 API 调用的正确性：

1. **格式验证** - 确保请求格式正确
2. **参数验证** - 检查参数是否符合要求
3. **响应分析** - 分析返回的错误信息
4. **模拟数据** - 使用测试数据验证接口

### 开发测试策略

#### 1. 接口格式验证（无需真实数据）

**目标**: 验证请求格式、JSON 结构、字段类型是否正确

**方法**:
- 使用格式错误的请求，检查系统是否返回明确的格式错误提示
- 验证 JSON 格式是否正确
- 检查必填字段是否都提供了

**示例 - 格式验证测试**:
```json
// 测试1: 缺少必填字段
{
  "factory": "WJ3",
  "testType": "ROUTING_UPDATE"
  // 缺少 routingData 和 testData
}
// 预期: 返回 FAIL，提示缺少必填字段

// 测试2: 字段类型错误
{
  "factory": "WJ3",
  "testType": 123,  // 应该是字符串
  "routingData": "...",
  "testData": []
}
// 预期: 返回 FAIL，提示字段类型错误

// 测试3: JSON 格式错误
{
  "factory": "WJ3",
  "testType": "ROUTING_UPDATE",
  "routingData": "SN}MO}...",
  "testData": [
    ["Load Setup", "2014-02-12 18:00:00", "I", ...]  // 缺少逗号
    ["Output", ...]
  ]
}
// 预期: 返回 JSON 解析错误
```

#### 2. routingData 格式验证

**目标**: 验证 routingData 字符串格式是否正确

**验证点**:
- 分隔符 `}` 的数量是否正确
- 字段顺序是否正确
- 空字段处理是否正确

**测试方法**:
```javascript
// 验证 routingData 字段数量
function validateRoutingData(routingData, expectedFields) {
  const fields = routingData.split('}');
  const actualCount = fields.length;
  
  if (actualCount !== expectedFields) {
    console.error(`字段数量错误: 期望 ${expectedFields} 个，实际 ${actualCount} 个`);
    return false;
  }
  return true;
}

// 示例：ROUTING_UPDATE 应该有 19 个字段
const routingData = "SN}MO}Model}Line}Section}Group}Station}Error Code}Result}Emp}Machine_No}Test_Program}Error Desc}Sub Test Program}Sub Test Program Version}JIG1}JIG2}JIG3}Error Mark}";
validateRoutingData(routingData, 19);
```

#### 3. 测试数据格式验证

**目标**: 验证 testData 数组格式是否正确

**验证点**:
- 数组结构是否正确
- 每个测试项的字段数量是否正确
- 数据类型是否正确（字符串、数字）

**测试方法**:
```javascript
// 验证测试数据格式
function validateTestData(testData) {
  if (!Array.isArray(testData)) {
    return { valid: false, error: "testData 必须是数组" };
  }
  
  for (let i = 0; i < testData.length; i++) {
    const item = testData[i];
    if (!Array.isArray(item)) {
      return { valid: false, error: `第 ${i+1} 项测试数据必须是数组` };
    }
    
    // 最小字段数检查（至少12个字段）
    if (item.length < 12) {
      return { valid: false, error: `第 ${i+1} 项测试数据字段不足，至少需要12个字段` };
    }
    
    // 检查时间格式
    const timePattern = /^\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}$/;
    if (item[1] && !timePattern.test(item[1])) {
      return { valid: false, error: `第 ${i+1} 项测试开始时间格式错误` };
    }
    
    // 检查参数类型
    if (item[2] && !['I', 'O'].includes(item[2])) {
      return { valid: false, error: `第 ${i+1} 项参数类型必须是 'I' 或 'O'` };
    }
    
    // 检查判定结果
    if (item[7] !== undefined && ![0, 1].includes(item[7])) {
      return { valid: false, error: `第 ${i+1} 项判定结果必须是 0 或 1` };
    }
  }
  
  return { valid: true };
}

// 使用示例
const testData = [
  ["Load Setup", "2014-02-12 18:00:00", "I", "Load_M", "V", "30", "10", 0, "12.5", "", "2014-02-12 18:04:00", 0]
];
const result = validateTestData(testData);
console.log(result);
```

#### 4. 模拟测试数据

**目标**: 使用模拟数据测试接口逻辑

**建议的测试数据**:

```json
{
  "factory": "WJ3",
  "testType": "NO_ROUTE",
  "routingData": "TEST_SN_001}TEST_MO_001}TEST_MODEL_001}L01}SECTION_001}GROUP_001}STATION_001}}PASS}TEST_EMP_001}1}}MACHINE_001}}}}}}",
  "testData": [
    ["Test Item 1", "2024-01-01 10:00:00", "I", "Parameter1", "V", "100", "0", 0, "50", "", "2024-01-01 10:01:00", 0],
    ["Test Item 2", "2024-01-01 10:01:00", "O", "Parameter2", "A", "5", "1", 0, "3.5", "", "2024-01-01 10:02:00", 0]
  ]
}
```

**注意事项**:
- 使用明显的测试前缀（如 `TEST_`）避免与生产数据混淆
- 即使数据不存在，也能验证接口格式和逻辑是否正确
- 关注返回的错误信息，了解系统期望的数据格式

#### 5. 错误响应分析

**目标**: 通过错误响应了解系统要求和数据格式

**常见错误类型及含义**:

| 错误信息 | 含义 | 解决方法 |
|---------|------|---------|
| `"result": "FAIL", "description": "工单不存在"` | 工单号在系统中不存在 | 使用查询接口先获取有效工单，或使用测试工单 |
| `"result": "FAIL", "description": "机种不存在"` | 机种代码不存在 | 确认机种代码是否正确 |
| `"result": "FAIL", "description": "线别不存在"` | 线别代码不存在 | 使用 `/QueryData/LineInfo` 查询有效线别 |
| `"result": "FAIL", "description": "不良代码不存在"` | 不良代码不在系统中 | 使用空字符串或查询有效的不良代码 |
| `"result": "FAIL", "description": "途程检查失败"` | 途程配置不正确 | 先调用 `ROUTING_CHECK` 检查途程 |
| `"result": "FAIL", "description": "字段数量错误"` | routingData 字段数量不对 | 检查分隔符 `}` 的数量 |

**分析策略**:
1. **格式错误**: 通常返回 JSON 解析错误或字段缺失错误
2. **数据不存在**: 返回具体的业务错误，如"工单不存在"
3. **逻辑错误**: 返回业务规则错误，如"途程检查失败"

#### 6. 分步骤验证

**推荐的验证顺序**:

```
步骤1: 验证基础查询接口（无需真实数据）
  ↓
  调用 /QueryData/MOList
  → 验证：能否正常连接服务器
  → 验证：返回格式是否正确
  → 验证：参数传递是否正确

步骤2: 验证查询接口（使用查询到的数据）
  ↓
  调用 /QueryData/LineInfo
  → 获取有效的线别、段别、组别、站别信息
  → 用于后续测试

步骤3: 验证途程检查接口
  ↓
  调用 ROUTING_CHECK
  → 验证：routingData 格式是否正确
  → 验证：返回的错误信息是否清晰

步骤4: 验证数据上传接口（使用模拟数据）
  ↓
  调用 NO_ROUTE 或 ROUTING_UPDATE
  → 验证：请求格式是否正确
  → 验证：testData 格式是否正确
  → 分析错误响应（即使数据不存在）

步骤5: 验证查询接口
  ↓
  调用 GET_SN_INFO 等查询接口
  → 验证：查询参数格式是否正确
  → 验证：返回数据格式是否正确
```

#### 7. 开发环境数据准备建议

**如果可能，建议准备以下测试数据**:

1. **测试工单**: 在 MES 系统中创建一个测试工单
   - 工单号: `TEST_MO_001`
   - 机种: `TEST_MODEL_001`
   - 线别: `TEST_LINE_001`

2. **测试线别配置**: 配置测试线别的段、组、站信息
   - 段别: `TEST_SECTION_001`
   - 组别: `TEST_GROUP_001`
   - 站别: `TEST_STATION_001`

3. **测试人员**: 使用测试人员工号
   - 工号: `TEST_EMP_001`

4. **测试不良代码**: 在系统中维护测试用的不良代码
   - 代码: `TEST_ERR_001`

#### 8. 单元测试示例

**使用 Postman 或类似工具进行测试**:

```javascript
// Postman Pre-request Script
// 生成测试用的 routingData
const sn = "TEST_" + Date.now();
const mo = "TEST_MO_001";
const model = "TEST_MODEL_001";
const routingData = `${sn}}${mo}}${model}}L01}SECTION_001}GROUP_001}STATION_001}}PASS}TEST_EMP_001}1}}MACHINE_001}}}}}}`;

pm.environment.set("testRoutingData", routingData);
pm.environment.set("testSN", sn);
```

```javascript
// Postman Tests
// 验证响应格式
pm.test("响应格式正确", function () {
    const jsonData = pm.response.json();
    pm.expect(jsonData).to.have.property('result');
    pm.expect(['OK', 'FAIL']).to.include(jsonData.result);
});

// 验证错误信息
pm.test("错误信息清晰", function () {
    const jsonData = pm.response.json();
    if (jsonData.result === "FAIL") {
        pm.expect(jsonData.description).to.be.a('string');
        pm.expect(jsonData.description.length).to.be.above(0);
        console.log("错误信息:", jsonData.description);
    }
});
```

#### 9. 成功标准判断

**即使没有真实数据，以下情况也说明调用格式正确**:

✅ **格式验证成功**:
- 返回 JSON 格式正确
- `result` 字段存在且为 `OK` 或 `FAIL`
- 没有 JSON 解析错误

✅ **参数验证成功**:
- 返回具体的业务错误（如"工单不存在"），而不是格式错误
- 说明参数格式正确，只是数据不存在

✅ **逻辑验证成功**:
- 返回符合预期的错误信息
- 错误信息能够指导下一步操作

**示例 - 成功的"失败"响应**:
```json
{
  "result": "FAIL",
  "description": "工单 TEST_MO_001 不存在"
}
```
这个响应说明：
- ✅ 接口调用成功（格式正确）
- ✅ 参数格式正确（系统能识别工单字段）
- ✅ 只是数据不存在（这是预期的）

#### 10. 开发检查清单

在开发过程中，使用以下清单确保接口调用正确：

- [ ] JSON 格式正确，可以正常解析
- [ ] 所有必填字段都已提供
- [ ] 字段类型正确（字符串、数字、数组）
- [ ] routingData 字段数量正确
- [ ] routingData 分隔符 `}` 使用正确
- [ ] testData 是二维数组
- [ ] testData 中每个测试项字段数量足够（至少12个）
- [ ] 时间格式正确：`YYYY-MM-DD HH:MM:SS`
- [ ] 参数类型是 `I` 或 `O`
- [ ] 判定结果是 `0` 或 `1`
- [ ] 空字段使用空字符串 `""` 而不是 `null`
- [ ] HTTP 状态码是 200（不是 400、500 等）
- [ ] 响应包含 `result` 字段
- [ ] 如果失败，`description` 字段包含有用的错误信息

### 总结

在开发环境中，**不需要真实的生产数据也能验证接口调用的正确性**：

1. **格式验证** - 确保请求格式符合规范
2. **错误分析** - 通过错误响应了解系统要求
3. **模拟数据** - 使用测试数据验证逻辑
4. **分步验证** - 从简单到复杂逐步验证

**关键点**: 如果系统返回具体的业务错误（如"工单不存在"），而不是格式错误，说明你的调用格式是正确的！

---

## 基础接口

### 接口1: 获取 MES 工单列表

**用途**: 查询当前可用的生产工单列表

**接口地址**: `/QueryData/MOList`

**请求方法**: `GET`

**请求参数**:
| 参数名 | 类型 | 必填 | 说明 |
|--------|------|------|------|
| FACTORY | string | 是 | 当前厂区代码（如：WJ3） |
| GETDATA_TYPE | int | 是 | 查询类型：0-根据工单创建时间（范围180天内），1-根据工单计划开始生产时间（范围从7天前到未来） |
| MO_TYPE | int | 是 | 工单类型：0-主线工单，1-AI/SMT工单 |
| EMP_NO | string | 是 | 当前作业人员工号，只显示人员权限范围内的工单 |
| LINE_NAME | string | 否 | 线别名称，可为空，只在 GETDATA_TYPE=1 时起作用 |

**请求示例**:
```
GET /QueryData/MOList?FACTORY=WJ3&GETDATA_TYPE=0&MO_TYPE=1&EMP_NO=48109428&LINE_NAME=L01
```

**成功响应示例**:
```json
{
  "Result": "OK",
  "Message": [
    {
      "MO_NUMBER": "3133144",
      "MODEL_NAME": "DPS-NF130",
      "LINE_NAME": "A01"
    },
    {
      "MO_NUMBER": "3133145",
      "MODEL_NAME": "DPS-NF130",
      "LINE_NAME": "A01"
    }
  ]
}
```

**失败响应示例**:
```json
{
  "result": "FAIL",
  "description": "未找到符合条件的工单"
}
```

---

### 接口2: 查询线段组站信息

**用途**: 查询指定线别的段、组、站信息

**接口地址**: `/QueryData/LineInfo`

**请求方法**: `GET`

**请求参数**:
| 参数名 | 类型 | 必填 | 说明 |
|--------|------|------|------|
| FACTORY | string | 是 | 当前厂区代码 |
| LINE_NAME | string | 是 | 线别名称，为 "ALL" 时可查全部线别 |
| EMP_NO | string | 是 | 人员工号 |

**请求示例**:
```
GET /QueryData/LineInfo?FACTORY=WJ3&LINE_NAME=CN1&EMP_NO=123456
```

**成功响应示例**:
```json
{
  "Result": "OK",
  "Message": [
    {
      "LINE_NAME": "CN1",
      "SECTION_NAME": "ROTOR",
      "GROUP_NAME": "R2-DB-CN1",
      "STATION_NAME": "R2-DB-CN1-1"
    }
  ]
}
```

---

### 接口3: TDC_DLL 转 RESTful 接口

**用途**: 主要的测试数据上传接口，格式与 TDC_DLL.dll 接口一致

**接口地址**: `/TDC/DELTA_DEAL_TEST_DATA_I`

**请求方法**: `POST`

**请求体结构**:
```json
{
  "factory": "WJ6",
  "testType": "ROUTING_UPDATE",
  "routingData": "参数字符串，用}分隔",
  "testData": [
    ["测试项目名称", "测试开始时间", "参数类型", ...]
  ]
}
```

**参数说明**:
- `factory`: 当前厂区
- `testType`: 实现的功能简称，值等同于 TDC_DLL.dll 接口中的 pTest_Type
- `routingData`: 基本传入参数，值等同于 TDC_DLL.dll 接口中的 pTest_Data
- `testData`: 测试数据，必须是格式化的测试数据数组

**完整请求示例**:
```json
{
  "factory": "WJ6",
  "testType": "ROUTING_UPDATE",
  "routingData": "20210331TEST-03}LI20160330S}M01_NOROUTE}L01}BEFORE_B/I}ICT}ICT}}PASS}EMP}",
  "testData": [
    ["TestDataSave", "2014-05-20 16:59:49", "O", "Series No: 1", "", "", "", 1, 0, ""],
    ["TestDataSave", "2014-05-20 16:59:49", "O", "BUS+METER(CONTROL)", "", "", "", 1, 0.0000, ""]
  ]
}
```

---

## 核心功能接口

### 3.1 NO_ROUTE - 无途程产品上传测试结果

**用途**: 无途程产品上传测试结果记录、测试项数据及不良品登记

**testType**: `NO_ROUTE`

**routingData 格式**（共19个字段，用`}`分隔）:
```
SN}MO Number}Model Name}Line Name}Section Name}Group Name}Station Name}Error Code}Result}Emp}Qty}预留1}Machine_No}测试子程式}测试子程式版本}载具}机台治具}机台耗材}不良代码对应位置}
```

**字段说明**:
| 字段 | 说明 | 示例 |
|------|------|------|
| SN | 内部序号/CASE序号，若没有请写 DEFAULT | `20210331TEST-03` 或 `DEFAULT` |
| MO Number | 工单号 | `LI20160330S` |
| Model Name | 机种名称 | `M01_NOROUTE` |
| Line Name | 线别 | `L01` |
| Section Name | 段别 | `BEFORE_B/I` |
| Group Name | 组别 | `ICT` |
| Station Name | 站别 | `ICT` |
| Error Code | 不良代码，多个用`;`隔开，不超过200字符 | `ERR001;ERR002` |
| Result | 测试总体结果，只能是 `PASS` 或 `FAIL` | `PASS` |
| Emp | 测试人员工号 | `48109428` |
| Qty | 批量更新数量 | `10` |
| Machine_No | 测试机器编号 | `MACHINE001` |
| 测试子程式 | 测试子程序名称（可为空） | `TEST_PROG_V1` |
| 测试子程式版本 | 测试子程序版本（可为空） | `1.0` |
| 载具 | 载具编号，多个用`;`隔开 | `JIG1;JIG2` |
| 机台治具 | 机台治具，多个用`;`隔开 | `FIXTURE1` |
| 机台耗材 | 机台耗材，多个用`;`隔开 | `CONSUMABLE1` |
| 不良代码对应位置 | 不良代码对应位置，格式：`R01,R02;U04,U09` | `R01,R02;U04` |

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "NO_ROUTE",
  "routingData": "20210331TEST-03}LI20160330S}M01_NOROUTE}L01}BEFORE_B/I}ICT}ICT}ERR001}PASS}48109428}1}}MACHINE001}TEST_PROG_V1}1.0}JIG1}FIXTURE1}CONSUMABLE1}R01,R02}",
  "testData": [
    ["Load Setup", "2014-02-12 18:00:00", "I", "Load_M", "V", "30", "10", 0, "12.5", "", "2014-02-12 18:04:00", 0]
  ]
}
```

**注意事项**:
- 如果 SN 为 `DEFAULT`，系统自动生成序号，格式：`mo+yyyymmddhhmmsszzz`
- 建议有测试数据时，PASS 的数量可以批量上传，FAIL 的建议单台上传，因为不良代码可能不一样
- 从测试结果向后的字段，如果未产生对应值，直接传入空字符串，必须保留右大括号`}`

---

### 3.2 ROUTING_INPUT - 产品首站投入并上传测试结果

**用途**: 产品上传测试结果记录、测试项数据及途程的首站投入

**testType**: `ROUTING_INPUT`

**routingData 格式**（共19个字段）:
```
SN}MO Number}Model Name}Line Name}Section Name}Group Name}Station Name}Error Code}Result}Emp}Barcode Prefix}Barcode Length}Machine_No}测试子程式}测试子程式版本}载具}机台治具}机台耗材}不良代码对应位置}
```

**字段说明**:
- `Barcode Prefix`: 条码前几码
- `Barcode Length`: 条码总长度
- 其他字段同 NO_ROUTE

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "ROUTING_INPUT",
  "routingData": "20210331TEST-03}LI20160330S}M01_NOROUTE}L01}BEFORE_B/I}ICT}ICT}ERR001}PASS}48109428}ABC}12}MACHINE001}TEST_PROG_V1}1.0}JIG1}FIXTURE1}CONSUMABLE1}R01,R02}",
  "testData": []
}
```

---

### 3.3 INPUT_UPDATE - 产品途程的首站投入

**用途**: 仅进行产品途程的首站投入，不上传测试结果

**testType**: `INPUT_UPDATE`

**routingData 格式**（共10个字段）:
```
SN}MO Number}Model Name}Line Name}Section Name}Group Name}Station Name}Emp}Barcode Prefix}Barcode Length}
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "INPUT_UPDATE",
  "routingData": "20210331TEST-03}LI20160330S}M01_NOROUTE}L01}BEFORE_B/I}ICT}ICT}48109428}ABC}12}",
  "testData": []
}
```

---

### 3.4 ROUTING_CHECK - 产品途程正确性检查

**用途**: 检查产品途程是否正确，并可自动下载扩展程式

**testType**: `ROUTING_CHECK`

**routingData 格式**（共9个字段）:
```
SN}MO Number}Model Name}Line Name}Section Name}Group Name}Station Name}测试子程式}测试子程式版本}
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "ROUTING_CHECK",
  "routingData": "20210331TEST-03}LI20160330S}M01_NOROUTE}L01}BEFORE_B/I}ICT}ICT}TEST_PROG_V1}1.0}",
  "testData": []
}
```

**返回说明**:
- 如果途程正确，返回 `OK`
- 如果途程错误，返回 `FAIL` 及错误描述

---

### 3.5 ROUTING_UPDATE - 产品过站并上传测试结果

**用途**: 产品上传测试结果记录、测试项数据、途程更新、过站数的统计以及不良品登记

**testType**: `ROUTING_UPDATE`

**routingData 格式**（共19个字段）:
```
SN}MO Number}Model Name}Line Name}Section Name}Group Name}Station Name}Error Code}Result}Emp}Machine_No}Test_Program}Error Desc}Sub Test Program}Sub Test Program Version}JIG1}JIG2}JIG3}Error Mark}
```

**字段详细说明**:
| 字段 | 说明 | 限制 |
|------|------|------|
| Error Code | 不良现象代码，多个用`;`隔开 | 单个不超过25字符，总长度不超过200字符，必须存在于MES系统中 |
| Result | 测试总体结果 | 只能是 `PASS` 或 `FAIL` |
| Test_Program | 测试程式的测试平台名称 | - |
| Error Desc | 不良现象描述 | 当不良现象代码为空时，会用此描述自动产生一个不良现象代码 |
| Error Mark | 不良现象的补充说明，一般放具体的不良零件位置、不良测试项目等 | 格式：`R01,R02;U04,U09,U01;` |

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "ROUTING_UPDATE",
  "routingData": "20210331TEST-03}LI20160330S}M01_NOROUTE}L01}BEFORE_B/I}ICT}ICT}ERR001}PASS}48109428}MACHINE001}TEST_PLATFORM}Error Description}TEST_PROG_V1}1.0}JIG1}FIXTURE1}CONSUMABLE1}R01,R02}",
  "testData": [
    ["Load Setup", "2014-02-12 18:00:00", "I", "Load_M", "V", "30", "10", 0, "12.5", "", "2014-02-12 18:04:00", 0],
    ["Output", "2014-02-12 18:04:00", "O", "Vload_O", "V", "100", "50", 0, "88.1", "", "2014-02-12 18:08:03", 0]
  ]
}
```

**注意事项**:
- 从测试人员之前的9个内容必须存在
- Error Code 必须存在于 MES 系统中

---

### 3.6 LINK_CASE - 产品内部序号关联 CASE 序号

**用途**: 将产品内部序号与 CASE 序号进行关联

**testType**: `LINK_CASE`

**routingData 格式**（共12个字段）:
```
SN}MO Number}Model Name}Line Name}Section Name}Group Name}Station Name}Error Code}Result}Emp}Machine_No}Case_SN}
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "LINK_CASE",
  "routingData": "20210331TEST-03}LI20160330S}M01_NOROUTE}L01}BEFORE_B/I}ICT}ICT}ERR001}PASS}48109428}MACHINE001}CASE001}",
  "testData": []
}
```

---

### 3.7 GROUP_SN - 多个产品序号进行群组

**用途**: 将多个已投入过的产品序号进行群组（用于连板等场景）

**testType**: `GROUP_SN`

**routingData 格式**（右大括号个数与连板的数量一致）:
```
SN1}SN2}SN3}...SNn}
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "GROUP_SN",
  "routingData": "SN001}SN002}SN003}SN004}",
  "testData": []
}
```

---

## 查询接口

### 4.1 PANEL_SUBSN_QUERY - 查询基板序号及所有连片子板的序号

**用途**: 根据基板序号或子板序号，查询所有关联的连片子板序号

**testType**: `PANEL_SUBSN_QUERY`

**routingData 格式**:
```
产品序号（PANEL序号或子板序号）
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "PANEL_SUBSN_QUERY",
  "routingData": "PANEL001",
  "testData": []
}
```

**返回示例**:
```
PANEL}连片1;连片2;…连片N;}
```
（按子板序号 LINK 时间升序排序）

---

### 4.2 TEST_VALUE_QUERY - 查询测试值

**用途**: 根据已经分解的测试数据的项目名称和测试参数名查询测试值

**testType**: `TEST_VALUE_QUERY`

**routingData 格式**:
```
内部序号}测试组别}测试项目}测试参数}
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "TEST_VALUE_QUERY",
  "routingData": "20210331TEST-03}ICT}Load Setup}Load_M}",
  "testData": []
}
```

**返回示例**:
```
测试参数值}测试参数上限}测试参数下限}
```

---

### 4.3 QUERY_SN_BY_CASE - 根据 CASE 查询内部序号

**用途**: 根据 CASE 序号查询对应的内部序号

**testType**: `QUERY_SN_BY_CASE`

**routingData 格式**:
```
case序号}
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "QUERY_SN_BY_CASE",
  "routingData": "CASE001}",
  "testData": []
}
```

**返回示例**:
```
内部序号
```

---

### 4.4 QUERY_CUST_BY_SN - 根据 SN 查询客户

**用途**: 根据内部序号查询对应的客户信息

**testType**: `QUERY_CUST_BY_SN`

**routingData 格式**:
```
内部序号}
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "QUERY_CUST_BY_SN",
  "routingData": "20210331TEST-03}",
  "testData": []
}
```

**返回示例**:
```
客户名称}
```

---

### 4.5 GET_LOTNO_FROM_SN - 根据 SN 和料号查询材料批号

**用途**: 查询与序号关联的材料的批号信息

**testType**: `GET_LOTNO_FROM_SN`

**routingData 格式**:
```
SN TYPE(0-内部序号；1-case序号)}SN}ITEMCODE}
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "GET_LOTNO_FROM_SN",
  "routingData": "0}20210331TEST-03}ITEM001}",
  "testData": []
}
```

**返回示例**:
```
LOT NO1;LOT NO2;…}
```

---

### 4.6 GET_MO_INFO - 根据工单查询目标数量等信息

**用途**: 查询工单的目标数量、客户代码、客户料号等信息

**testType**: `GET_MO_INFO`

**routingData 格式**:
```
mo type (0-主线工单；1-SMT工单)}MO}
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "GET_MO_INFO",
  "routingData": "0}LI20160330S}",
  "testData": []
}
```

**返回示例**:
```json
{
  "Target Qty": "123",
  "Cust Code": ["code1", "code2", ...],
  "Cust PartNo": ["part1", "part2", ...],
  "Model": "95452233",
  "MoVer": "03"
}
```

---

### 4.7 GET_CARTON_INFO - 根据 carton 号查询包装信息

**用途**: 查询包装箱内的产品序号列表

**testType**: `GET_CARTON_INFO`

**routingData 格式**:
```
Carton_No
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "GET_CARTON_INFO",
  "routingData": "CARTON001",
  "testData": []
}
```

**返回示例**:
```json
{
  "CARTON_NO": "CARTON001",
  "QTY": "10",
  "SNLIST": ["SN001", "SN002", "SN003", ...]
}
```

---

### 4.8 GET_SN_ROUTE_INFO - 获取序号已过途程信息

**用途**: 查询序号已经经过的途程信息

**testType**: `GET_SN_ROUTE_INFO`

**routingData 格式**:
```
内部序号}
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "GET_SN_ROUTE_INFO",
  "routingData": "20210331TEST-03}",
  "testData": []
}
```

**返回示例**:
```
组别1;过站时间1;}组别2;过站时间2;}…
```

---

### 4.9 GET_STATION_QTY - 获取站点数量信息

**用途**: 获取指定站点的工单数量、PASS数量、FAIL数量

**testType**: `GET_STATION_QTY`

**routingData 格式**:
```
工单}机种}线}段}组}站}
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "GET_STATION_QTY",
  "routingData": "LI20160330S}M01_NOROUTE}L01}BEFORE_B/I}ICT}ICT}",
  "testData": []
}
```

**返回示例**:
```
工单}机种}线}段}组}站}工单数量}该站pass数量}该站fail数量}
```

---

### 4.10 GET_SN_INFO - 查询序号信息

**用途**: 查询序号的详细信息，包括工单、机种、途程信息等

**testType**: `GET_SN_INFO`

**routingData 格式**:
```
序号（可以是SN,MAC,CASE,SHIPPING）}
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "GET_SN_INFO",
  "routingData": "20210331TEST-03}",
  "testData": []
}
```

**成功返回示例**:
```json
{
  "SN": "20210331TEST-03",
  "MO": "LI20160330S",
  "Model": "M01_NOROUTE",
  "Wip Line": "L01",
  "Wip Section": "BEFORE_B/I",
  "Wip Group": "ICT",
  "Wip Station": "ICT",
  "Next Group": ["G1"],
  "CaseSN": "CASE001",
  "SSN": "CUSTOMER001",
  "MACSN": "MAC001",
  "CustomerCode": "CUST001",
  "CustomerName": "客户名称",
  "MOVer": "03"
}
```

---

### 4.11 GET_MO_PROCESS_INFO - 查询工单生产信息

**用途**: 查询工单各站（或指定组别）的 PASS & FAIL 情况

**testType**: `GET_MO_PROCESS_INFO`

**routingData 格式**:
```
mo}model}opcodeFlag}group（可以为空，只对非0的opcodeFlag有效）}
```

**字段说明**:
- `opcodeFlag`: 以 OPCODE 或工艺卡管控制程的工单，opcodeFlag = 0；其他模式 opcodeFlag 为空（后面的`}`也不能少）
- `group`: 组别

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "GET_MO_PROCESS_INFO",
  "routingData": "LI20160330S}M01_NOROUTE}0}ICT}",
  "testData": []
}
```

**opcodeFlag = 0 返回示例**:
```json
{
  "mo": "3901857762",
  "model": "3316474700",
  "mo_qty": 65,
  "process_info": [{
    "seq": 1,
    "group": "NCT",
    "first_time": "2018-10-18 14:07:28",
    "last_time": "2018-10-18 14:21:24",
    "count_process": "",
    "station_info": [{
      "station": "ZKJ",
      "emp_no": "30499940",
      "fail_qty": 0,
      "pass_qty": 65
    }]
  }]
}
```

**opcodeFlag <> 0 返回示例**:
```json
{
  "mo": "LI20160330S",
  "model": "M01_NOROUTE",
  "mo_qty": 10,
  "process_info": [
    {
      "seq": 1,
      "group": "ICT",
      "first_time": "2021-03-31 10:00:00",
      "last_time": "2021-03-31 10:30:00",
      "pass_qty": 8,
      "fail_qty": 2,
      "total_pass": 8,
      "not_repaired": 2
    }
  ]
}
```

**字段说明**:
- `seq`: 途程或工艺顺序
- `first_time`: 首次过站时间
- `last_time`: 最后过站时间
- `mo_qty`: 工单目标数量
- `total_pass`: 首次 pass + 维修之后且已过本站的序号数量
- `not_repaired`: 当站未维修的序号数量

---

### 4.12 GET_MO_SN - 获取已经生成的内部或客户序号

**用途**: 获取已经生成的内部序号或客户序号

**testType**: `GET_MO_SN`

**routingData 格式**:
```
工单}机种}返回序号类型（0--内部序号, 1--客户序号）}返回序号个数（必须>=1）}
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "GET_MO_SN",
  "routingData": "LI20160330S}M01_NOROUTE}0}10}",
  "testData": []
}
```

**返回示例**:
```
序号1;序号2;序号3;…
```

---

### 4.13 GET_PRINT_TEST_ITEM - 查询需要单独上传（打印）的测试项目

**用途**: 查询需要单独上传（打印）的测试项目列表

**testType**: `GET_PRINT_TEST_ITEM`

**routingData 格式**:
```
Model}group}
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "GET_PRINT_TEST_ITEM",
  "routingData": "M01_NOROUTE}ICT}",
  "testData": []
}
```

**成功返回示例**:
```json
[
  {
    "TEST_ITEM": "测试项1",
    "PARA_NAME": "参数1"
  },
  {
    "TEST_ITEM": "测试项2",
    "PARA_NAME": "参数2"
  }
]
```

---

## 关联与链接接口

### 5.1 MAC_LINK - MAC 关联

**用途**: 将 MAC 地址或 IMEI 与产品序号进行关联

**testType**: `MAC_LINK`

**routingData 格式**:
```
SN}LINE}SECTION}GROUP}STATION}EMP}MAC}TYPE}
```

**字段说明**:
- `SN`: 可以是 SN, MAC, CASE_SN, SHIPPING
- `MAC`: 可以多组，之间用英文分号隔开，例如：`MAC1;MAC2;`
- `TYPE`: 1 或者 2，1 是 MAC，2 是 IMEI

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "MAC_LINK",
  "routingData": "20210331TEST-03}L01}BEFORE_B/I}ICT}ICT}48109428}MAC001;MAC002}1}",
  "testData": []
}
```

---

### 5.2 SSN_LINK - SHIPPING SN 关联

**用途**: 将客户序号（Shipping SN）与产品序号进行关联

**testType**: `SSN_LINK`

**routingData 格式**:
```
SN（可以是SN,MAC,CASE,SHIPPING）}LINE}SECTION}GROUP}STATION}EMP}SSN(客户序号)}
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "SSN_LINK",
  "routingData": "20210331TEST-03}L01}BEFORE_B/I}ICT}ICT}48109428}CUSTOMER001}",
  "testData": []
}
```

---

### 5.3 SN_LINK_COVER - 关联产品和盖板信息

**用途**: 将产品序号与盖板序号进行关联

**testType**: `SN_LINK_COVER`

**routingData 格式**:
```
COVER SN 盖板序号}SN1]SN2]…]SNn] 产品 SN，多台产品的情况用]分割}Line Name}Section Name}Group Name}Station Name}
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "SN_LINK_COVER",
  "routingData": "COVER001}SN001]SN002]SN003}L01}BEFORE_B/I}ICT}ICT}",
  "testData": []
}
```

---

### 5.4 SN_LINK_MATERIAL - 序号 link 材料信息

**用途**: 将产品序号与材料信息进行关联

**testType**: `SN_LINK_MATERIAL`

**routingData 格式**:
```
材料所属范围（0-主线;1-SMT）}SN}材料条码}面别（A/B）}材料规格itemsize}材料位置location}
```

**说明**: 面别、规格、位置等可以为空

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "SN_LINK_MATERIAL",
  "routingData": "0}20210331TEST-03}MATERIAL001}A}SPEC001}LOC001}",
  "testData": []
}
```

---

### 5.5 FLEXIBLE_LINK - 灵活 link

**用途**: 灵活 link（model+group 只允许有一个有效的灵活 link name）

**testType**: `FLEXIBLE_LINK`

**routingData 格式**:
```
过站标记（0：仅link，1：根据link规则设定过站或投入）}主序号;子序号1;子序号2;...}主工单}主机种}line}section}group}station}emp}
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "FLEXIBLE_LINK",
  "routingData": "1}SN001;SN002;SN003}LI20160330S}M01_NOROUTE}L01}BEFORE_B/I}ICT}ICT}48109428}",
  "testData": []
}
```

---

### 5.6 QUERY_FLEXIBLE_LINK - 查询灵活 link 信息

**用途**: 查询灵活 link 的关联信息

**testType**: `QUERY_FLEXIBLE_LINK`

**routingData 格式**:
```
SN(内部序号/MAC/CASE)}group(可以为空)}
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "QUERY_FLEXIBLE_LINK",
  "routingData": "20210331TEST-03}ICT}",
  "testData": []
}
```

**返回示例**:
```json
{
  "FlexSNinfo": [
    {
      "SN": "JIT0002",
      "Model": "10000-1",
      "LinkGroup": "ICT",
      "ShippingSN": ""
    },
    {
      "SN": "S2014090401A01",
      "Model": "M01_NOROUTE",
      "LinkGroup": "ICT",
      "ShippingSN": ""
    }
  ]
}
```

---

### 5.7 CONTAINER_LINK - 台车 SN link

**用途**: 台车 SN link（制程间配送使用，只负责 link 台车号和序号，台车容量由调用方管控）

**testType**: `CONTAINER_LINK`

**routingData 格式**:
```
hasLabel(Y/N)}needAgv(Y/N)}mixLink:0/1/2}model}mo}line}side}SN（no label 时为空）}container_NO 容器条码}linkQty（no label 时传入数量）}
```

**字段说明**:
- `hasLabel`: Y-有 label，N-无 label
- `needAgv`: Y-需要 AGV 配送，N-不需要 AGV 配送（同一个线别+工单+机种+面别的标志，以最后一次提供的为准）
- `mixLink`: 0-不允许混工单；1-不允许混机种；2-不管控

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "CONTAINER_LINK",
  "routingData": "Y}Y}0}M01_NOROUTE}LI20160330S}L01}A}20210331TEST-03}CONTAINER001}1}",
  "testData": []
}
```

---

### 5.8 CONTAINER_RESET - 台车重置

**用途**: 台车重置（制程间配送使用，台车重复使用前先重置，否则台车容量会累加，换工单机种的情况 LINK 也会异常）

**testType**: `CONTAINER_RESET`

**routingData 格式**:
```
container_NO 容器条码
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "CONTAINER_RESET",
  "routingData": "CONTAINER001",
  "testData": []
}
```

**说明**: 将台车 LINK 状态重置清零，未使用制程间配送实现自动入库出库后清零的台车需手动重置才能重新 LINK

---

## 其他功能接口

### 6.1 GET_SERVER_FILEPATH - 获取扩展测试程式文件路径

**用途**: 获取下载方式1上传的扩展测试程式的文件路径

**testType**: `GET_SERVER_FILEPATH`

**routingData 格式**:
```
工单}机种}线}段}组}站}
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "GET_SERVER_FILEPATH",
  "routingData": "LI20160330S}M01_NOROUTE}L01}BEFORE_B/I}ICT}ICT}",
  "testData": []
}
```

**返回示例**:
```json
{
  "filepath": "/path/to/file",
  "fileVer": "1.0"
}
```

**注意事项**:
- 上传程式时，下载方式必须选择 "1"
- 若上传的是单个文件，返回 filepath 为：文件在 server 上的全路径
- 若上传的是压缩文件（zip 上传之后会被解压），返回 filepath 为：解压之后的文件夹路径

---

### 6.2 UPLOAD_MO_PROCESS_INFO - 上传工单生产信息

**用途**: 上传工单生产信息（支持批量上传多个站的 pass & fail 数据）

**testType**: `UPLOAD_MO_PROCESS_INFO`

**routingData 格式**（JSON格式）:
```json
{
  "mo": "",
  "model": "",
  "line": "",
  "emp_no": ["", ""],
  "opcodeFlag": "",
  "pass_info": [
    {
      "section": "",
      "group": "",
      "station": "",
      "pass_qty": 1
    }
  ],
  "fail_info": [
    {
      "section": "",
      "group": "",
      "station": "",
      "error_code": "",
      "fail_qty": 1
    }
  ]
}
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "UPLOAD_MO_PROCESS_INFO",
  "routingData": "{\"mo\":\"LI20160330S\",\"model\":\"M01_NOROUTE\",\"line\":\"L01\",\"emp_no\":[\"48109428\"],\"opcodeFlag\":\"0\",\"pass_info\":[{\"section\":\"BEFORE_B/I\",\"group\":\"ICT\",\"station\":\"ICT\",\"pass_qty\":10}],\"fail_info\":[{\"section\":\"BEFORE_B/I\",\"group\":\"ICT\",\"station\":\"ICT\",\"error_code\":\"ERR001\",\"fail_qty\":2}]}",
  "testData": []
}
```

**JSON 格式说明**:
1. Json 对象，支持同个工单同时上传多个站的 pass&fail 数据，仅有 pass 或仅有 fail 的情况，可仅传 pass_info 或 fail_info，json 对象中其他的所有 key 不能缺少
2. mo/model/line/section/group/station 都不能为空，且需在 MES 系统存在；工艺卡管控制程模式，group 为工艺，station 为设备
3. 以 OPCODE 或工艺卡管控制程的工单，opcodeFlag = 0，工艺卡模式需先上传工艺流程数据；其他模式 opcodeFlag 可为空，非 OPCODE 或工艺卡制程的工单需有途程
4. 登记不良时，对应的不良代码需在 MES 存在
5. pass_qty 和 fail_qty 都需大于 0
6. emp_no 需为 MES 系统存在的员工工号；工艺卡管控模式，操作员工 emp_no 最多可以传入 4 个，多于 4 的情况只记录前 4 个
7. 工艺卡管控模式，group=工艺制程，station=设备代码，对应的工艺制程和设备代码需事先在 MES 有维护对应关系

---

### 6.3 UPDATE_TEST_CODE - 更新序号的 test code

**用途**: 更新序号的不良代码

**testType**: `UPDATE_TEST_CODE`

**routingData 格式**:
```
内部序号}LINE}SECTION}GROUP}STATION}TESTCODE1;TESTCODE2;}
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "UPDATE_TEST_CODE",
  "routingData": "20210331TEST-03}L01}BEFORE_B/I}ICT}ICT}ERR001;ERR002;}",
  "testData": []
}
```

**注意事项**:
1. 内部序号必须在该组别有未维修的记录
2. 未维修的记录数量及 test code 以接口中的为准

---

### 6.4 GET_RECIPE_FILEPATH - 查询或下载配方

**用途**: 查询或下载配方文件路径

**testType**: `GET_RECIPE_FILEPATH`

**routingData 格式**（JSON格式）:
```json
{
  "EquipCode": "IABGASMA01001",
  "Line": "A01",
  "Station": "WindingMachine",
  "Model": "10000-1",
  "Group": "",
  "DownloadType": "1",
  "FeaturesList": [{
    "FeaturesCode": "FEA01",
    "FeaturesValue": "info1"
  }]
}
```

**字段说明**:
- `Group`: 值可以为空
- `DownloadType`: 只能为 1：返回 URL

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "GET_RECIPE_FILEPATH",
  "routingData": "{\"EquipCode\":\"IABGASMA01001\",\"Line\":\"A01\",\"Station\":\"WindingMachine\",\"Model\":\"10000-1\",\"Group\":\"\",\"DownloadType\":\"1\",\"FeaturesList\":[{\"FeaturesCode\":\"FEA01\",\"FeaturesValue\":\"info1\"}]}",
  "testData": []
}
```

---

### 6.5 AUTOMATIC_CHECK_LIST - 自动检查清单

**用途**: 使用接口上传点检值并判断点检结果 PASS/FAIL

**testType**: `AUTOMATIC_CHECK_LIST`

**routingData 格式**（JSON格式）:
```json
{
  "CheckType": "6",
  "SN": "20211109TEST-007",
  "MO": "20211109TEST",
  "Model": "M01_NOROUTE",
  "Line": "L01",
  "Section": "ASSEMBLY",
  "Group": "ICT",
  "Station": "ICT",
  "CHECKVALUE": {
    "1": "S21AST1493",
    "2": ["TEST0001", "TEST0002"]
  }
}
```

**清单类别**:
- `3`: By Mo First Article Inspection - 工单首件检查
- `4`: By Station MO Inspection - 站点工单检查
- `5`: FQC Inspection - 成品品质检查
- `6`: By Station SN Inspection - 站点产品检查
- `7`: Before Production Inspection - 开线前生产检查
- `8`: SN Accessory Inspection - 产品配件检查
- `11`: Sub SN Link Check - 子序号关联核对

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "AUTOMATIC_CHECK_LIST",
  "routingData": "{\"CheckType\":\"6\",\"SN\":\"20211109TEST-007\",\"MO\":\"20211109TEST\",\"Model\":\"M01_NOROUTE\",\"Line\":\"L01\",\"Section\":\"ASSEMBLY\",\"Group\":\"ICT\",\"Station\":\"ICT\",\"CHECKVALUE\":{\"1\":\"S21AST1493\",\"2\":[\"TEST0001\",\"TEST0002\"]}}",
  "testData": []
}
```

---

### 6.6 UPLOAD_TEST_ITEM - 单独上传测试数据

**用途**: 单独上传后续需要使用的测试数据（减少分解数据时差造成的影响）

**testType**: `UPLOAD_TEST_ITEM`

**routingData 格式**（JSON格式）:
```json
{
  "SN": "20211109TEST01",
  "MO": "20211109TEST",
  "Model": "M01_NOROUTE",
  "Line": "L02",
  "Section": "ASSEMBLY",
  "Group": "ICT",
  "Station": "ICT",
  "TESTITEM": ["测试项目名称", "测试项测试开始时间", "测试参数类型", "测试参数的名称", "单位", "测试参数的上限值", "测试参数的下限值", "测试参数的判定结果", "测试参数的值", "备注", "测试项测试结束时间", "测试项判定结果"]
}
```

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "UPLOAD_TEST_ITEM",
  "routingData": "{\"SN\":\"20211109TEST01\",\"MO\":\"20211109TEST\",\"Model\":\"M01_NOROUTE\",\"Line\":\"L02\",\"Section\":\"ASSEMBLY\",\"Group\":\"ICT\",\"Station\":\"ICT\",\"TESTITEM\":[\"Load Setup\",\"2014-02-12 18:00:00\",\"I\",\"Load_M\",\"V\",\"30\",\"10\",0,\"12.5\",\"\",\"2014-02-12 18:04:00\",0]}",
  "testData": []
}
```

---

### 6.7 QUERY_PARAM - 配置 SQL 返回查询结果

**用途**: 配置 SQL 返回查询结果。此 type 需要配置后台 SQL 配置，由 MES 提供使用格式，此处解释仅供 MES 内部使用

**testType**: `QUERY_PARAM`

**routingData 格式**（JSON格式）:
```json
{
  "QueryType": "查询内容简称",
  "查询输入参数1": "查询输入参数值1",
  "查询输入参数2": "查询输入参数值2"
}
```

**字段说明**:
- `QueryType`: 固定 key
- 查询内容简称：SFCS.C_TDC_DLL_SQL_T.QUERY_TYPE
- 查询输入参数：SFCS.C_TDC_DLL_SQL_T.SQL 中@@包括的字符串
- 查询输入参数值：查询参数对应的值

**完整示例**:
```json
{
  "factory": "WJ3",
  "testType": "QUERY_PARAM",
  "routingData": "{\"QueryType\":\"QUERY_ALERT\",\"MODEL_NAME\":\"0723\"}",
  "testData": []
}
```

**返回示例**:
```json
{
  "FlexSNinfo": [
    {
      "查询列1": "查询列1值",
      "查询列2": "查询列2值"
    },
    {
      "查询列1": "查询列1值",
      "查询列2": "查询列2值"
    }
  ]
}
```

---

## 测试数据格式说明

### 测试数据格式

测试数据 `testData` 是一个二维数组，每个测试项用一个数组表示。

**基本格式**:
```json
[
  ["测试项目名称1", "测试项测试开始时间", "测试参数类型", "测试参数的名称1", "单位", "测试参数的上限值", "测试参数的下限值", "测试参数的判定结果", "测试参数的值", "备注", "测试项测试结束时间", "测试项判定结果", "Test channel", "Test condition1", "预留1", "预留2", ..., "预留15", "OTHER", "产品测试开始时间", "产品测试结束时间"],
  ["测试项目名称2", ...],
  ...
]
```

### 字段详细说明

| 字段序号 | 字段名称 | 长度限制 | 说明 | 示例 |
|---------|---------|---------|------|------|
| 1 | 测试项目名称 | 不超过100位 | 测试项目的名称 | `"Load Setup"` |
| 2 | 测试项测试开始时间 | 不超过19位 | 格式：`YYYY-MM-DD HH:MM:SS` | `"2014-02-12 18:00:00"` |
| 3 | 测试参数类型 | 1位 | `I`-输入参数，`O`-输出参数 | `"I"` 或 `"O"` |
| 4 | 测试参数的名称 | 不超过50位 | 测试参数的名称 | `"Load_M"` |
| 5 | 单位 | 不超过10位 | 测试参数的单位 | `"V"` |
| 6 | 测试参数的上限值 | 不超过10位 | 测试参数的上限值 | `"30"` |
| 7 | 测试参数的下限值 | 不超过10位 | 测试参数的下限值 | `"10"` |
| 8 | 测试参数的判定结果 | 1位 | `0`-PASS，`1`-FAIL | `0` 或 `1` |
| 9 | 测试参数的值 | 不超过10位 | 测试参数的实际值 | `"12.5"` |
| 10 | 备注 | 不超过300位 | 一般存放测试项 FAIL 机台的提示信息 | `"error message"` |
| 11 | 测试项测试结束时间 | 不超过19位 | 格式：`YYYY-MM-DD HH:MM:SS` | `"2014-02-12 18:04:00"` |
| 12 | 测试项判定结果 | 1位 | `0`-PASS，`1`-FAIL | `0` 或 `1` |
| 13 | Test channel | 不超过4位 | 测试通道 | `"CH1"` |
| 14 | Test condition1 | 不超过50位 | 测试条件1 | `"COND1"` |
| 15-29 | 预留1-15 | - | 15个预留字段 | - |
| 30 | OTHER | 不超过50位 | Test condition 的备用字段 | - |
| 31 | 产品测试开始时间 | 不超过19位 | 格式：`YYYY-MM-DD HH:MM:SS` | `"2014-02-12 18:00:00"` |
| 32 | 产品测试结束时间 | 不超过19位 | 格式：`YYYY-MM-DD HH:MM:SS` | `"2014-02-12 18:08:03"` |

### 格式要求

1. 所有信息用英文状态下的一组中括号（`[ ]`）括起来
2. 每一项测试数据用英文状态下的一组中括号（`[ ]`）括起来
3. 项与项之间用英文状态下的逗号（`,`）隔开
4. 单项测试数据的元素内容用英文状态下的双引号（如：`"7.5"`）括起来，元素的内容里不能含有逗号、左方括号、右方括号，元素之间用英文状态下的逗号（`,`）隔开
5. 如果对应字段无值的情况下，请传入空字符串 `""`

### 完整示例

```json
[
  ["Load Setup", "2014-02-12 18:00:00", "I", "Load_M", "V", "30", "10", 0, "12.5", "", "2014-02-12 18:04:00", 0],
  ["Load Setup", "2014-02-12 18:00:00", "O", "Iload_R", "V", "80", "50", 1, "49.6", "error message", "2014-02-12 18:04:00", 1],
  ["Output", "2014-02-12 18:04:00", "O", "Vload_O", "V", "100", "50", 0, "88.1", "", "2014-02-12 18:08:03", 0]
]
```

---

## 常见问题

### Q1: 如何判断接口调用是否成功？

**A**: 检查返回的 JSON 中的 `result` 字段：
- `"result": "OK"` 表示成功
- `"result": "FAIL"` 表示失败，具体原因在 `description` 字段中

### Q2: routingData 中的字段分隔符是什么？

**A**: 使用右大括号 `}` 作为分隔符。例如：`SN}MO}Model}...`

### Q3: 如果某个字段没有值怎么办？

**A**: 传入空字符串 `""`，但必须保留分隔符 `}`。例如：`SN}MO}}Model}` 表示第二个字段为空。

### Q4: 如何批量上传测试结果？

**A**: 使用 `NO_ROUTE` 接口，在 `Qty` 字段中传入批量数量。建议 PASS 的可以批量上传，FAIL 的建议单台上传。

### Q5: 不良代码有多个怎么办？

**A**: 多个不良代码用英文分号 `;` 隔开。例如：`ERR001;ERR002;ERR003`

### Q6: 测试数据格式错误怎么办？

**A**: 请检查：
1. 是否使用英文逗号和括号
2. 字符串是否用双引号括起来
3. 时间格式是否正确（`YYYY-MM-DD HH:MM:SS`）
4. 字段数量是否正确

### Q7: 如何查询产品的途程信息？

**A**: 使用 `GET_SN_ROUTE_INFO` 接口，传入内部序号即可。

### Q8: 如何关联 MAC 地址？

**A**: 使用 `MAC_LINK` 接口，`TYPE` 字段：1 表示 MAC，2 表示 IMEI。

### Q9: 接口调用需要认证吗？

**A**: 是的，该 API 调用需要 MD5 加密的方式验证权限，请参考 "MES Restful 接口验证方式说明书"。

### Q10: 如何获取工单列表？

**A**: 使用 `/QueryData/MOList` 接口，传入厂区、查询类型、工单类型、人员工号等参数。

---

## 途程控制参考流程图

```
1. 调用 /QueryData/MOList 获取工单列表
   ↓
2. 调用 /QueryData/LineInfo 获取线段组站信息
   ↓
3. 调用 /TDC/DELTA_DEAL_TEST_DATA_I (testType="ROUTING_CHECK") 进行途程检查
   ↓
4. 测试产品
   ↓
5. 调用 /TDC/DELTA_DEAL_TEST_DATA_I (testType="ROUTING_UPDATE") 上传测试结果
```

---

## 附录

### 常用 testType 列表

| testType | 功能说明 |
|----------|---------|
| NO_ROUTE | 无途程产品上传测试结果 |
| ROUTING_INPUT | 产品首站投入并上传测试结果 |
| INPUT_UPDATE | 产品途程的首站投入 |
| ROUTING_CHECK | 产品途程正确性检查 |
| ROUTING_UPDATE | 产品过站并上传测试结果 |
| LINK_CASE | 产品内部序号关联 CASE 序号 |
| GROUP_SN | 多个产品序号进行群组 |
| GET_SN_INFO | 查询序号信息 |
| GET_MO_INFO | 根据工单查询目标数量等信息 |
| MAC_LINK | MAC 关联 |
| SSN_LINK | SHIPPING SN 关联 |

### 联系方式

如有问题，请联系 IT MES Team。

---

**文档版本**: 4.0.0.0  
**最后更新**: 2020.9.14


