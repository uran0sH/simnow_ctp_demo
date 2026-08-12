# Simnow CTP 双均线策略 实现方案

> 用 CTP API 接入 Simnow 模拟环境，实现 **MA5 / MA10 金叉开仓、死叉平仓** 的期货策略。
> 语言：C++20。重点：**持仓管理**的正确性。

---

## 1. 目标

- 订阅某个合约的实时行情（tick）
- 把 tick 聚合成 1 分钟 K线
- 计算 MA5 / MA10，判断金叉/死叉
- 金叉 → 开多仓；死叉 → 平多仓
- 全程正确管理持仓，**不重复下单、不漏单、不乱仓**

---

## 2. 核心概念速查

| 概念 | 含义 |
|------|------|
| **tick** | CTP 每 ~500ms 推送一次的盘口快照（不是单笔成交）。含 `LastPrice`、买卖一档、累计成交量、持仓量等。 |
| **K线** | 把一段时间内的价格浓缩成「开/高/低/收」4 个数。本文用 **1 分钟 K线**。 |
| **MA5 / MA10** | 最近 5 / 10 根 K线**收盘价**的平均值。 |
| **金叉** | 前一根 MA5 ≤ MA10，当前根 MA5 > MA10（短均线上穿长均线 → 看多）。 |
| **死叉** | 前一根 MA5 ≥ MA10，当前根 MA5 < MA10（短均线下穿长均线 → 看空/平多）。 |

---

## 3. 环境与依赖

### 3.1 需要下载的东西

- **CTP API（v6.7.13，Linux 版）**：4 个头文件 + 2 个 `.so`
  - 头文件：`ThostFtdcMdApi.h`、`ThostFtdcTraderApi.h`、`ThostFtdcUserApiStruct.h`、`ThostFtdcUserApiDataType.h`
  - 库：`thostmduserapi_se.so`、`thosttraderapi_se.so`
  - 放到项目下 `third_party/ctp/include/` 和 `third_party/ctp/lib/`（✅ 已就位）
- **nlohmann/json v3.11.3（单头文件）**：读 `config.json` 用
  - 放到 `third_party/json/include/nlohmann/json.hpp`（✅ 已就位）
- **Simnow 模拟账号**：注册后拿到，填入 `config.json` 的 `account` 段
  - `broker_id` = `9999`
  - `user_id` / `password`
  - `appid` / `authcode`（登录前必须先 `ReqAuthenticate` 认证）

### 3.2 Simnow 前置地址（示例，以官网为准）

- 行情（7x24 测试）：`tcp://180.168.146.187:10131`
- 交易（7x24 测试）：`tcp://180.168.146.187:10130`

### 3.3 运行时注意

- `.so` 运行时需能被找到：`LD_LIBRARY_PATH` 包含 `third_party/ctp/lib/`，或 rpath 配好。

---

## 4. CTP API 机制要点

### 4.1 两套独立接口

| 接口 | 类 | SPI 回调类 | 作用 |
|------|----|-----------|------|
| 行情 | `CThostFtdcMdApi` | `CThostFtdcMdSpi` | 接 tick |
| 交易 | `CThostFtdcTraderApi` | `CThostFtdcTraderSpi` | 认证/登录/下单/查持仓 |

### 4.2 API + SPI 回调模式

- 你继承 SPI，重写 `OnXxx` 回调函数
- API 是你主动调用（`ReqXxx`），结果异步通过 SPI 回调返回
- 例：调用 `ReqOrderInsert()` 后，通过 `OnRtnOrder()` 收到报单状态、`OnRtnTrade()` 收到成交

### 4.3 ⚠️ 线程模型（跨线程安全的根源）

- Md 和 Trader 各有**自己的内部线程**，回调在这些线程里触发，不是主线程
- 策略读写的 **K线序列、持仓表是跨线程共享数据，必须加锁**
- 行情线程、交易回报线程、主线程三者都要访问 `PositionManager` 和 `Strategy`，统一用 `std::mutex` 保护

### 4.4 关键回调一览

**行情 MdSpi：**
- `OnFrontConnected()` → 调 `ReqUserLogin`
- `OnRspUserLogin()` → 调 `SubscribeMarketData` 订阅合约
- `OnRtnDepthMarketData()` → **拿到 tick，推给 Strategy**

**交易 TraderSpi：**
- `OnFrontConnected()` → 调 `ReqAuthenticate` 认证
- `OnRspAuthenticate()` → 调 `ReqUserLogin`
- `OnRspUserLogin()` → 调 `ReqSettlementInfoConfirm`（确认结算单）
- `OnRspSettlementInfoConfirm()` → **登录完成，可下单**
- `OnRtnOrder()` → 报单状态回报（未成/部成/全成/撤单）
- `OnRtnTrade()` → **成交回报（持仓表靠它增减）**
- `OnRspQryInvestorPosition()` → 查询服务端持仓结果（启动对账用）

---

## 5. 系统架构

```
┌──────────────┐   tick    ┌─────────────────────┐  信号   ┌──────────────────┐
│  MdHandler   │──────────▶│      Strategy       │────────▶│  TraderHandler   │
│  (MdSpi)     │           │  K线合成→MA→金叉死叉 │  (开/平) │   (TraderSpi)    │
└──────────────┘           └─────────────────────┘         └────────┬─────────┘
                                    ▲                               │ 成交回报
                                    │ 读持仓/状态                    ▼
                                    │                      ┌──────────────────┐
                                    └──────────────────────│ PositionManager  │
                                       (mutex 保护)         │  本地持仓表 + 锁  │
                                                            └──────────────────┘
```

四个模块各自职责清晰，唯一共享可变状态是 `PositionManager`（和 K线序列）。

---

## 6. 关键设计决策

### 6.1 K线周期：先用 1 分钟（不是日线）

**为什么不直接用日 K：**
- CTP 实时只推 tick，**不给历史日 K**。日 K 的 MA5 需要攒满 5 个交易日才能算，启动当天策略无法工作
- 日 K 金叉信号**几天才一次**，反馈太慢，不利于调试
- **代码逻辑完全一样**，只是"多久攒一根 K"的参数不同。分钟K跑通后，换日线只改一处

**先用分钟 K 是验证手段，不是终点。**

### 6.2 单向策略（只做多）起步

- 金叉 → 开多；死叉 → 平多
- 后续可扩展为双向（死叉开空、金叉平空），但**先把单向链路跑对**

---

## 7. 策略逻辑

### 7.1 K线合成（在 `OnRtnDepthMarketData` 里）

```
收到 tick:
  if (tick 的"分钟" != 当前K线的分钟):
      上一根 K线收盘 → 存入序列 bars
      触发"K线收盘"判断（7.3 金叉/死叉，只在收盘时判一次）
      新建一根 K线
  更新当前 K线:
      open  = 第一笔 tick.LastPrice（仅新K第一笔）
      high  = max(high, tick.LastPrice)
      low   = min(low,  tick.LastPrice)
      close = tick.LastPrice（不断覆盖）
```

### 7.2 计算 MA

```
MA(n) = 最近 n 根已收盘 K线收盘价的平均
当 bars.size() < 10 时，MA10 无效，不交易
```

### 7.3 金叉/死叉判断（仅在 K线收盘时）

```
prev_ma5 = 上一根收盘时的 MA5；prev_ma10 = 上一根收盘时的 MA10
curr_ma5 = 当前 MA5；          curr_ma10 = 当前 MA10

金叉 = (prev_ma5 <= prev_ma10) && (curr_ma5 >  curr_ma10)  → 开多
死叉 = (prev_ma5 >= prev_ma10) && (curr_ma5 <  curr_ma10)  → 平多
```

**只在 K线收盘那一刻判断一次**，避免盘中反复触发。

---

## 8. 持仓管理（重点）

这是整个策略**最容易出 bug** 的地方，逐条保证：

### 8.1 本地持仓表 + 成交回报驱动

- 维护 `map<合约, {多仓, 空仓, 成本, 冻结(下单中)}>`
- **不要每次下单前去 `ReqQryInvestorPosition`**（有流控、慢）
- 靠 `OnRtnTrade()` 增减：开仓成交 → 仓 +；平仓成交 → 仓 −
- 程序启动时查一次服务端持仓，初始化本地表

### 8.2 平仓要区分交易所（容易拒单）

- **上期所 SHFE**：必须区分 **平今（`CloseToday`）** 和 **平昨（`Close`）**
- **其他交易所**（中金所/郑商所/大商所）：直接用 `Close`
- 错用平今/平昨 → 被拒单

### 8.3 报单状态机（防重复下单）

- 加"下单中"标志位：发出报单 → 置位；收到成交/撤单回报 → 清位
- `OnRtnOrder` 识别：`未成交 / 部分成交 / 全部成交 / 已撤`
- **在"下单中"期间，同方向不再发新单**
- 超时未成交应主动撤单（`ReqOrderAction`）

### 8.4 请求流控

- TraderApi 的**查询请求通常 1 秒 1 个**
- 查询要排队节流（如 `ReqQryInvestorPosition`），否则报流控错误
- 下单 `ReqOrderInsert` 也有频率限制，避免信号密集时轰炸

### 8.5 信号只在 K线收盘触发

- 配合 7.3，**一根 K线最多触发一次开/平仓动作**
- 避免一个金叉信号在同一根 K线内反复下单

---

## 9. 项目文件结构

```
simnow_ctp_demo/
├── CMakeLists.txt
├── PLAN.md                      # 本文档
├── config.json                  # 运行配置（账号/前置/合约/策略参数）— 不入版本库
├── third_party/                 # 第三方依赖（不入版本库）
│   ├── ctp/                     # CTP API v6.7.13
│   │   ├── include/             # 4 个 .h
│   │   └── lib/                 # 2 个 .so
│   └── json/
│       └── include/nlohmann/
│           └── json.hpp         # nlohmann/json v3.11.3 单头文件
├── src/
│   ├── main.cpp                 # 程序入口：加载 config.json，启动 Md + Trader
│   ├── Config.h / .cpp          # 读取并校验 config.json，转成强类型结构体
│   ├── MdHandler.h / .cpp       # 继承 MdSpi，收 tick
│   ├── TraderHandler.h / .cpp   # 继承 TraderSpi，认证/登录/下单/回报
│   ├── Strategy.h / .cpp        # K线合成 + MA + 金叉死叉判断
│   └── PositionManager.h / .cpp # 持仓表 + mutex + 报单状态
└── build/
```

### 配置文件 config.json 结构

账号信息合并成 `account` 段（Simnow 行情/交易共用同一账号），前置地址和策略参数分开：

```json
{
  "account":   { "broker_id": "9999", "user_id": "", "password": "",
                 "appid": "", "authcode": "" },
  "md":        { "front_addr": "tcp://180.168.146.187:10131" },
  "trader":    { "front_addr": "tcp://180.168.146.187:10130" },
  "instrument": "rb2610",
  "strategy":  { "bar_minutes": 1, "ma_fast": 5, "ma_slow": 10, "lots": 1 }
}
```

---

## 10. 实现里程碑（全部完成 ✅）

| # | 里程碑 | 状态 | 实际验证 |
|---|--------|------|---------|
| M1 | CMake 链接 CTP + json | ✅ | 编译链接通过（解决 `-l:` / RUNPATH 两个坑） |
| M2 | MdHandler 登录 + 打印 tick | ✅ | 实盘收到 rb2610 tick |
| M3 | tick → 1 分钟 K线合成 | ✅ | 实盘合成真实 K线 |
| M4 | MA5/MA10 + 金叉/死叉 | ✅ | 单元测试 PASS |
| M5 | TraderHandler 认证→登录→结算确认 | ✅ | 真账号认证登录成功 |
| M6 | PositionManager 持仓管理 | ✅ | 实盘持仓查询正确 |
| M7 | 金叉开多 / 死叉平多 | ✅ | `--trade-test` 真实成交 |
| M8 | 防重复下单 + 平今平昨 + 流控 | ✅ | 真实下单：卖平今正确、报单状态机正常 |

---

## 11. 已知风险与坑

1. **认证**：登录前必须 `ReqAuthenticate`，`AppID/AuthCode` 要在 Simnow 申请
2. **结算单确认**：登录后必须 `ReqSettlementInfoConfirm`，否则不能下单
3. **流控**：查询请求 1 秒 1 个，要节流队列
4. **平今/平昨**：SHFE 必须区分，否则拒单
5. **线程安全**：行情/交易/主线程共享持仓和 K线，必须加锁
6. **累计成交量**：`tick.Volume` 是当天累计，单根成交量要相减（当前策略非必需）
7. **合约到期**：期货合约有到期日，订阅前确认合约代码当期有效
8. **Simnow 7x24 环境**：测试环境行情可能与真实交易时段不同，注意区分

---

## 12. 已确认的配置

| 项 | 值 |
|----|----|
| CTP API 版本 | **v6.7.13** |
| CTP API 存放目录 | **`third_party/ctp/`**（`include/` + `lib/`） |
| 目标合约 | **螺纹钢 rb**（具体月份取当期主力，如 `rb2610`，需在 Simnow 确认当期有效） |
| 策略方向 | **单向（只做多）**：金叉开多、死叉平多 |
| K线周期 | 1 分钟 |

### ⚠️ 开工前阻塞项

- [x] **下载 CTP API v6.7.13** 到 `third_party/ctp/`（已完成，4 头文件 + 2 so + error.xml，依赖齐全）
- [ ] 拿到 Simnow 账号的 `UserID / Password / AppID / AuthCode`（运行时才需要，不影响编译）
