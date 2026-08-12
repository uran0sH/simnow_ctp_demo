#pragma once

#include "ThostFtdcUserApiDataType.h"
#include "ThostFtdcUserApiStruct.h"

#include <map>
#include <mutex>
#include <string>

// 某合约的净持仓摘要（多头/空头 + 今仓，今仓用于上期所平今/平昨判断）。
struct NetPosition {
  int long_total = 0;   // 多头总持仓
  int long_today = 0;   // 多头今仓（可平今）
  int short_total = 0;  // 空头总持仓
  int short_today = 0;  // 空头今仓
};

// 持仓管理：维护本地持仓表。
//   - 启动时用 ReqQryInvestorPosition 的回报做对账初始化（程序重启不丢仓位）
//   - 后续用 OnRtnTrade 成交回报增量更新（避免每次下单前查询，规避流控）
//   - 行情线程(策略读)与交易线程(回报写)都会访问 → 加锁
class PositionManager {
 public:
  void reset(const std::string& instrument);  // 查询前清空该合约旧值
  void on_position_field(const CThostFtdcInvestorPositionField* p);
  void on_trade(const CThostFtdcTradeField* p);
  NetPosition get(const std::string& instrument) const;
  void print(const std::string& instrument) const;

 private:
  mutable std::mutex mtx_;
  std::map<std::string, NetPosition> pos_;
};

// 平多头时按今/昨仓位决定平仓标志（上期所要区分平今/平昨）。
// 返回 THOST_FTDC_OF_CloseToday 或 THOST_FTDC_OF_CloseYesterday。
// 说明：仅在 vol 能被单一今/昨来源覆盖时精确；混合且 vol>今仓 时按平昨处理（demo 简化）。
char close_offset_for_long(const NetPosition& pos, int vol);
