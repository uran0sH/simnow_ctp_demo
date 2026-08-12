#pragma once

#include "Config.h"
#include "PositionManager.h"
#include "ThostFtdcTraderApi.h"

#include <atomic>

// 交易回调实现：认证(ReqAuthenticate) → 登录(ReqUserLogin) → 结算单确认。
// M5 只做到“交易就绪”，不下单；M6/M7 再扩展持仓查询与报单。
//
// ⚠️ 线程：所有 OnXxx 都在 CTP 交易线程触发，与行情线程、主线程相互独立，
//         后续读写共享状态（持仓）需加锁。
class TraderHandler : public CThostFtdcTraderSpi {
 public:
  explicit TraderHandler(Config cfg);
  void set_api(CThostFtdcTraderApi* api) { api_ = api; }

  // 策略信号触发（由行情线程的信号回调调用）。
  void open_long(double price, int lots);
  void close_long(double price, int lots);
  bool is_ready() const { return ready_.load(); }
  NetPosition position(const std::string& instr) const { return position_mgr_.get(instr); }

  // ---- CThostFtdcTraderSpi overrides ----
  void OnFrontConnected() override;
  void OnFrontDisconnected(int nReason) override;
  void OnRspAuthenticate(CThostFtdcRspAuthenticateField* pRspAuthenticateField,
                         CThostFtdcRspInfoField* pRspInfo,
                         int nRequestID,
                         bool bIsLast) override;
  void OnRspUserLogin(CThostFtdcRspUserLoginField* pRspUserLogin,
                      CThostFtdcRspInfoField* pRspInfo,
                      int nRequestID,
                      bool bIsLast) override;
  void OnRspSettlementInfoConfirm(CThostFtdcSettlementInfoConfirmField* pSettlementInfoConfirm,
                                  CThostFtdcRspInfoField* pRspInfo,
                                  int nRequestID,
                                  bool bIsLast) override;
  void OnRspError(CThostFtdcRspInfoField* pRspInfo, int nRequestID, bool bIsLast) override;

  // ---- M6: 持仓查询 / 成交回报 ----
  void OnRspQryInvestorPosition(CThostFtdcInvestorPositionField* pInvestorPosition,
                                CThostFtdcRspInfoField* pRspInfo,
                                int nRequestID,
                                bool bIsLast) override;
  void OnRtnTrade(CThostFtdcTradeField* pTrade) override;
  void OnRtnOrder(CThostFtdcOrderField* pOrder) override;
  void OnRspOrderInsert(CThostFtdcInputOrderField* pInputOrder,
                        CThostFtdcRspInfoField* pRspInfo,
                        int nRequestID,
                        bool bIsLast) override;

 private:
  int  next_request_id();
  bool rsp_ok(const char* tag, CThostFtdcRspInfoField* pRspInfo, bool bIsLast);
  void query_position();                                    // 发送 ReqQryInvestorPosition（带流控重试）
  void send_order(char direction, char offset, double price, int lots);

  Config cfg_;
  CThostFtdcTraderApi* api_ = nullptr;
  std::atomic<int> req_id_{0};
  PositionManager position_mgr_;
  std::atomic<int> query_retry_{0};
  std::atomic<int> order_ref_{0};
  std::atomic<bool> in_flight_{false};  // 有报单在途 → 防重复下单
  std::atomic<bool> ready_{false};      // 结算单确认后置 true
};
