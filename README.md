# simnow_ctp_demo

基于 **CTP API** + **Simnow 模拟环境** 的双均线期货策略（C++20）。
MA5/MA10 **金叉开多、死叉平多**，重点在于**持仓管理的正确性**。

> ⚠️ 仅用于 Simnow 模拟盘学习。接入真实交易前请自行审计，风险自负。

## 功能

- 接 Simnow 行情（tick）→ 合成 1 分钟 K线 → 计算 MA5/MA10 → 判断金叉/死叉
- 金叉自动**开多**、死叉自动**平多**
- **持仓管理**：启动查服务端持仓对账、`OnRtnTrade` 成交回报增量更新、mutex 加锁
- 护栏：持仓门控、防重复下单、报单状态机、rb 上期所平今/平昨、查询流控重试
- `--trade-test` 一键自检（真实开平 1 手，端到端验证下单/回报/持仓链路）

## 目录结构

```
simnow_ctp_demo/
├── CMakeLists.txt
├── README.md
├── PLAN.md                     # 设计方案（里程碑已全部完成）
├── config.example.json         # 配置模板（提交入库）
├── config.json                 # 你的真实配置（gitignore，含密码）
├── .gitignore
├── third_party/                # 第三方依赖（提交入库，开箱即用）
│   ├── ctp/                    # CTP API v6.7.13
│   │   ├── include/            # 4 个头文件
│   │   ├── lib/                # thostmduserapi_se.so / thosttraderapi_se.so
│   │   └── error.xml           # 错误码字典
│   └── json/include/nlohmann/json.hpp   # nlohmann/json v3.11.3 单头
├── src/
│   ├── main.cpp                # 入口 + --trade-test 自检
│   ├── Config.h/.cpp           # 读取并校验 config.json
│   ├── MdHandler.h/.cpp        # 行情：tick → K线 → 信号
│   ├── TraderHandler.h/.cpp    # 交易：认证/登录/下单/回报
│   ├── Strategy.h/.cpp         # K线合成 + MA + 金叉死叉
│   └── PositionManager.h/.cpp  # 持仓表 + mutex
├── tests/
│   ├── test_strategy.cpp       # 金叉/死叉判断
│   └── test_position_logic.cpp # 平今/平昨决策
└── flow/                       # CTP 运行时流水（gitignore，自动生成）
```

## 依赖

全部内置在 `third_party/`，无需额外下载：

- **CTP API v6.7.13**（头文件 + `.so`）
- **nlohmann/json v3.11.3**（单头文件）
- 编译要求：CMake ≥ 3.16、支持 C++20 的编译器（g++ 11.4 验证通过）

## 配置

复制模板并填账号：

```bash
cp config.example.json config.json
# 编辑 config.json，填 account.user_id / password（行情需要）
#                 和 account.appid / authcode（交易下单需要）
```

| 字段 | 说明 |
|------|------|
| `account.broker_id` | 经纪公司代码，Simnow 固定 `9999` |
| `account.user_id` / `password` | 投资者代码 / 密码（行情、交易都需要） |
| `account.appid` / `authcode` | 客户端认证，**仅交易下单需要**；Simnow 测试可用 `simnow_client_test` / `0000000000000000` |
| `md.front_addr` / `trader.front_addr` | 行情 / 交易前置地址（Simnow 测试前置） |
| `instrument` | 合约代码，如 `rb2610`（注意取当期主力月份） |
| `strategy.bar_minutes` | K线周期（分钟），当前仅支持 `1` |
| `strategy.ma_fast` / `ma_slow` | 快 / 慢均线周期 |
| `strategy.lots` | 每次开仓手数 |

## 编译

```bash
cmake -B build -S .
cmake --build build -j
```

## 运行

```bash
# 正常策略模式：金叉自动开多、死叉自动平多
./build/simnow_ctp_demo

# 交易自检：登录后真实开 1 手再平 1 手，验证整条链路
./build/simnow_ctp_demo --trade-test

# 指定其他配置文件
./build/simnow_ctp_demo /path/to/config.json
```

## 单元测试

```bash
cd build && ctest --output-on-failure
```

- `test_strategy`：喂假 tick 序列，验证金叉在死叉之前出现
- `test_position_logic`：验证平今/平昨标志决策

## 已知坑（CTP on Linux，本项目已处理）

1. CTP 的 `.so` **没有 `lib` 前缀** → CMake 用 `-l:thostmduserapi_se.so` 精确文件名链接
2. `.so` **没有 SONAME** → `DT_NEEDED` 用纯文件名 + 绝对 `RUNPATH` 解析
3. 头文件是 **GBK 编码**注释 → `grep` 需加 `-a` 当文本处理
4. 行情、交易**各自独立线程**回调 → 共享状态（持仓/K线）必须加锁
5. **上期所（rb）平仓要分平今/平昨**，否则拒单
6. 登录紧邻的查询请求易触发**流控**（1 秒 1 个）→ 延迟 + 重试

## 进度

8 个里程碑全部完成，并在 Simnow 真实账号上验证（行情 tick、K线、持仓查询、真实下单成交）。详见 [PLAN.md](PLAN.md)。

## 免责声明

本项目面向 Simnow 模拟盘，仅供学习 CTP 接口与策略开发。接入真实交易前请充分测试并自行承担风险。
