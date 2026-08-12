#include "TraderHandler.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <thread>

namespace {

// 把 std::string 安全拷进 CTP 定长 char[]：清零、末尾保证 '\0'、过长截断。
void fill_char_arr(char* dst, std::size_t n, const std::string& src) {
  std::memset(dst, 0, n);
  if (n == 0) return;
  const std::size_t m = std::min(src.size(), n - 1);
  std::memcpy(dst, src.data(), m);
}

}  // namespace

TraderHandler::TraderHandler(Config cfg) : cfg_(std::move(cfg)) {}

int TraderHandler::next_request_id() { return ++req_id_; }

bool TraderHandler::rsp_ok(const char* tag, CThostFtdcRspInfoField* pRspInfo, bool bIsLast) {
  if (bIsLast && pRspInfo && pRspInfo->ErrorID != 0) {
    std::cerr << "[trader] " << tag << " 失败: ErrorID=" << pRspInfo->ErrorID
              << " Msg=" << pRspInfo->ErrorMsg << "\n";
    return false;
  }
  return true;
}

void TraderHandler::OnFrontConnected() {
  std::cout << "[trader] 已连接前置，开始认证...\n";

  CThostFtdcReqAuthenticateField req{};
  fill_char_arr(req.BrokerID,        sizeof(req.BrokerID),        cfg_.broker_id);
  fill_char_arr(req.UserID,          sizeof(req.UserID),          cfg_.user_id);
  fill_char_arr(req.UserProductInfo, sizeof(req.UserProductInfo), cfg_.appid);  // 部分版本要求与 AppID 一致
  fill_char_arr(req.AppID,           sizeof(req.AppID),           cfg_.appid);
  fill_char_arr(req.AuthCode,        sizeof(req.AuthCode),        cfg_.authcode);
  api_->ReqAuthenticate(&req, next_request_id());
}

void TraderHandler::OnRspAuthenticate(CThostFtdcRspAuthenticateField* /*pRspAuthenticateField*/,
                                      CThostFtdcRspInfoField* pRspInfo,
                                      int /*nRequestID*/,
                                      bool bIsLast) {
  if (!rsp_ok("认证", pRspInfo, bIsLast)) return;
  std::cout << "[trader] 认证成功，开始登录...\n";

  CThostFtdcReqUserLoginField req{};
  fill_char_arr(req.BrokerID, sizeof(req.BrokerID), cfg_.broker_id);
  fill_char_arr(req.UserID,   sizeof(req.UserID),   cfg_.user_id);
  fill_char_arr(req.Password, sizeof(req.Password), cfg_.password);
  api_->ReqUserLogin(&req, next_request_id());
}

void TraderHandler::OnRspUserLogin(CThostFtdcRspUserLoginField* pRspUserLogin,
                                   CThostFtdcRspInfoField* pRspInfo,
                                   int /*nRequestID*/,
                                   bool bIsLast) {
  if (!rsp_ok("登录", pRspInfo, bIsLast)) return;
  std::cout << "[trader] 登录成功, 交易日=" << pRspUserLogin->TradingDay << "，确认结算单...\n";

  CThostFtdcSettlementInfoConfirmField req{};
  fill_char_arr(req.BrokerID,   sizeof(req.BrokerID),   cfg_.broker_id);
  fill_char_arr(req.InvestorID, sizeof(req.InvestorID), cfg_.user_id);  // Simnow 投资者代码 == 登录账号
  api_->ReqSettlementInfoConfirm(&req, next_request_id());
}

void TraderHandler::OnRspSettlementInfoConfirm(
    CThostFtdcSettlementInfoConfirmField* /*pSettlementInfoConfirm*/,
    CThostFtdcRspInfoField* pRspInfo,
    int /*nRequestID*/,
    bool bIsLast) {
  if (!rsp_ok("结算单确认", pRspInfo, bIsLast)) return;
  ready_ = true;
  std::cout << "[trader] 结算单已确认 — 交易就绪\n";
  // 登录紧邻查询易触发流控，延迟 1 秒后查持仓做对账初始化
  std::thread([this] {
    std::this_thread::sleep_for(std::chrono::seconds(1));
    query_position();
  }).detach();
}

void TraderHandler::OnRspError(CThostFtdcRspInfoField* pRspInfo,
                               int /*nRequestID*/,
                               bool /*bIsLast*/) {
  if (pRspInfo) {
    std::cerr << "[trader] 异步错误: ErrorID=" << pRspInfo->ErrorID
              << " Msg=" << pRspInfo->ErrorMsg << "\n";
  }
}

void TraderHandler::OnFrontDisconnected(int nReason) {
  std::cerr << "[trader] 与前置断开, nReason=0x" << std::hex << nReason << std::dec << "\n";
}

void TraderHandler::query_position() {
  CThostFtdcQryInvestorPositionField req{};
  fill_char_arr(req.BrokerID, sizeof(req.BrokerID), cfg_.broker_id);
  fill_char_arr(req.InvestorID, sizeof(req.InvestorID), cfg_.user_id);
  fill_char_arr(req.InstrumentID, sizeof(req.InstrumentID), cfg_.instrument);
  position_mgr_.reset(cfg_.instrument);
  const int ret = api_->ReqQryInvestorPosition(&req, next_request_id());
  if (ret != 0) {
    std::cerr << "[trader] ReqQryInvestorPosition 发送失败 ret=" << ret << "\n";
  }
}

void TraderHandler::OnRspQryInvestorPosition(CThostFtdcInvestorPositionField* p,
                                             CThostFtdcRspInfoField* pRspInfo,
                                             int /*nRequestID*/,
                                             bool bIsLast) {
  // 流控/错误：延迟 1 秒重试（CTP 查询请求通常 1 秒 1 个）
  if (pRspInfo && pRspInfo->ErrorID != 0) {
    std::cerr << "[trader] 查询持仓失败(将重试): ErrorID=" << pRspInfo->ErrorID
              << " Msg=" << pRspInfo->ErrorMsg << "\n";
    if (++query_retry_ < 5) {
      std::thread([this] {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        query_position();
      }).detach();
    }
    return;
  }
  if (p) position_mgr_.on_position_field(p);
  if (bIsLast) {
    query_retry_ = 0;
    std::cout << "[trader] 持仓查询完成\n";
    position_mgr_.print(cfg_.instrument);
  }
}

void TraderHandler::OnRtnTrade(CThostFtdcTradeField* p) {
  const char* offset = "平";
  switch (p->OffsetFlag) {
    case THOST_FTDC_OF_Open:           offset = "开"; break;
    case THOST_FTDC_OF_CloseToday:     offset = "平今"; break;
    case THOST_FTDC_OF_CloseYesterday: offset = "平昨"; break;
    default: break;
  }
  std::cout << "[trader] 成交: " << p->InstrumentID << " "
            << (p->Direction == THOST_FTDC_D_Buy ? "买" : "卖") << offset
            << " vol=" << p->Volume << " price=" << p->Price << "\n";
  position_mgr_.on_trade(p);
  position_mgr_.print(cfg_.instrument);
}

void TraderHandler::send_order(char direction, char offset, double price, int lots) {
  CThostFtdcInputOrderField o{};
  fill_char_arr(o.BrokerID, sizeof(o.BrokerID), cfg_.broker_id);
  fill_char_arr(o.InvestorID, sizeof(o.InvestorID), cfg_.user_id);
  fill_char_arr(o.InstrumentID, sizeof(o.InstrumentID), cfg_.instrument);
  fill_char_arr(o.UserID, sizeof(o.UserID), cfg_.user_id);

  const int ref = ++order_ref_;
  char refbuf[13];
  std::snprintf(refbuf, sizeof(refbuf), "%012d", ref);
  fill_char_arr(o.OrderRef, sizeof(o.OrderRef), refbuf);

  o.OrderPriceType = THOST_FTDC_OPT_LimitPrice;     // 限价单
  o.Direction = direction;
  o.CombOffsetFlag[0] = offset;
  o.CombHedgeFlag[0] = THOST_FTDC_HF_Speculation;   // 投机
  o.LimitPrice = price;
  o.VolumeTotalOriginal = lots;
  o.TimeCondition = THOST_FTDC_TC_GFD;              // 当日有效
  o.VolumeCondition = THOST_FTDC_VC_AV;             // 任意成交量
  o.MinVolume = 1;
  o.ContingentCondition = THOST_FTDC_CC_Immediately;
  o.ForceCloseReason = THOST_FTDC_FCC_NotForceClose;
  o.IsAutoSuspend = 0;

  const int ret = api_->ReqOrderInsert(&o, next_request_id());
  const char* dname = (direction == THOST_FTDC_D_Buy) ? "买" : "卖";
  const char* oname = (offset == THOST_FTDC_OF_Open)         ? "开"
                      : (offset == THOST_FTDC_OF_CloseToday) ? "平今" : "平昨";
  if (ret == 0) {
    in_flight_ = true;
    std::cout << "[order] 已报单 " << dname << oname << " " << lots << "手 @" << price
              << " OrderRef=" << ref << "\n";
  } else {
    std::cerr << "[order] ReqOrderInsert 发送失败 ret=" << ret << "\n";
  }
}

void TraderHandler::open_long(double price, int lots) {
  if (!ready_.load()) {
    std::cerr << "[order] 交易未就绪，跳过开多\n";
    return;
  }
  if (in_flight_.load()) {
    std::cerr << "[order] 已有报单在途，跳过开多（防重复下单）\n";
    return;
  }
  const NetPosition pos = position_mgr_.get(cfg_.instrument);
  if (pos.long_total > 0) {
    std::cout << "[order] 已持多头 " << pos.long_total << " 手，不开新仓\n";
    return;
  }
  send_order(THOST_FTDC_D_Buy, THOST_FTDC_OF_Open, price, lots);
}

void TraderHandler::close_long(double price, int lots) {
  if (!ready_.load()) {
    std::cerr << "[order] 交易未就绪，跳过平多\n";
    return;
  }
  if (in_flight_.load()) {
    std::cerr << "[order] 已有报单在途，跳过平多（防重复下单）\n";
    return;
  }
  const NetPosition pos = position_mgr_.get(cfg_.instrument);
  if (pos.long_total <= 0) {
    std::cout << "[order] 无多头持仓，不平仓\n";
    return;
  }
  const int vol = std::min(lots, pos.long_total);
  const char offset = close_offset_for_long(pos, vol);  // rb 在上期所，分平今/平昨
  send_order(THOST_FTDC_D_Sell, offset, price, vol);
}

void TraderHandler::OnRtnOrder(CThostFtdcOrderField* p) {
  if (!p) return;
  const char s = p->OrderStatus;
  // 终态：全成 / 撤单 / 部成部撤 / 全部撤 → 释放“在途”锁
  const bool terminal =
      (s == THOST_FTDC_OST_AllTraded || s == THOST_FTDC_OST_Canceled ||
       s == THOST_FTDC_OST_PartTradedNotQueueing || s == THOST_FTDC_OST_NoTradeNotQueueing);
  if (terminal) {
    in_flight_ = false;
    std::cout << "[order] 报单终态 status='" << s << "' 成交=" << p->VolumeTraded << "/"
              << p->VolumeTotalOriginal << " OrderRef=" << p->OrderRef << "\n";
  }
}

void TraderHandler::OnRspOrderInsert(CThostFtdcInputOrderField* /*pInputOrder*/,
                                     CThostFtdcRspInfoField* pRspInfo,
                                     int /*nRequestID*/,
                                     bool /*bIsLast*/) {
  if (pRspInfo) {
    std::cerr << "[order] 报单被拒: ErrorID=" << pRspInfo->ErrorID
              << " Msg=" << pRspInfo->ErrorMsg << "\n";
  }
  in_flight_ = false;  // 被拒，释放“在途”锁
}
