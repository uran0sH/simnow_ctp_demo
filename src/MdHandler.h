#pragma once

#include "Config.h"
#include "Strategy.h"
#include "ThostFtdcMdApi.h"

#include <atomic>
#include <functional>
#include <memory>
#include <string>

// 行情回调实现：连接前置 → 登录 → 订阅 instrument → 打印 tick。
//
// ⚠️ 线程模型：下面所有 OnXxx 回调都由 CTP 内部线程调用，不是主线程。
// 后续若要读写共享数据（K线序列、持仓表），必须加锁。本阶段只做打印。
class MdHandler : public CThostFtdcMdSpi {
 public:
  // on_signal: 策略产生金叉/死叉时回调（带 K线收盘价），由 main 接到交易下单。
  explicit MdHandler(Config cfg, std::function<void(Signal, double)> on_signal);

  // 在 main 里 CreateFtdcMdApi 之后调用，把 api 指针回填进来。
  void set_api(CThostFtdcMdApi* api) { api_ = api; }

  // 最新盘口（供 trade-test 取价下单用）
  double last_price() const { return last_price_.load(); }
  double bid1() const { return bid1_.load(); }
  double ask1() const { return ask1_.load(); }

  // ---- CThostFtdcMdSpi overrides ----
  void OnFrontConnected() override;
  void OnFrontDisconnected(int nReason) override;
  void OnRspUserLogin(CThostFtdcRspUserLoginField* pRspUserLogin,
                      CThostFtdcRspInfoField* pRspInfo,
                      int nRequestID,
                      bool bIsLast) override;
  void OnRspSubMarketData(CThostFtdcSpecificInstrumentField* pSpecificInstrument,
                          CThostFtdcRspInfoField* pRspInfo,
                          int nRequestID,
                          bool bIsLast) override;
  void OnRtnDepthMarketData(CThostFtdcDepthMarketDataField* pDepthMarketData) override;

 private:
  int  next_request_id();
  bool rsp_ok(const char* tag, CThostFtdcRspInfoField* pRspInfo, bool bIsLast);

  Config cfg_;
  CThostFtdcMdApi* api_ = nullptr;
  std::atomic<int> req_id_{0};
  std::unique_ptr<Strategy> strategy_;  // tick → K线 → MA → 信号
  std::string last_tick_sec_;           // tick 打印节流（每秒最多1条）
  std::atomic<double> last_price_{0};   // 最新价
  std::atomic<double> bid1_{0};         // 买一价
  std::atomic<double> ask1_{0};         // 卖一价
};
