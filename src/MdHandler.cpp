#include "MdHandler.h"

#include <algorithm>
#include <cstring>
#include <iostream>

namespace {

// 把 std::string 安全拷进 CTP 定长 char[]：清零、末尾保证 '\0'、过长截断。
void fill_char_arr(char* dst, std::size_t n, const std::string& src) {
  std::memset(dst, 0, n);
  if (n == 0) return;
  const std::size_t m = std::min(src.size(), n - 1);
  std::memcpy(dst, src.data(), m);
}

// CTP 用 DBL_MAX 表示“无效价格”，打印时需过滤。
bool valid_price(double p) { return p < 1e300; }

}  // namespace

MdHandler::MdHandler(Config cfg, std::function<void(Signal, double)> on_signal)
    : cfg_(std::move(cfg)) {
  auto wrapped = [cb = std::move(on_signal)](Signal sig, double price) {
    std::cout << "[signal] "
              << (sig == Signal::GoldenCross ? "★ 金叉(开多)" : "☆ 死叉(平多)")
              << " @ price=" << price << "\n";
    if (cb) cb(sig, price);
  };
  strategy_ = std::make_unique<Strategy>(cfg_.ma_fast, cfg_.ma_slow, cfg_.bar_minutes,
                                         std::move(wrapped));
}

int MdHandler::next_request_id() {
  return ++req_id_;
}

bool MdHandler::rsp_ok(const char* tag, CThostFtdcRspInfoField* pRspInfo, bool bIsLast) {
  if (bIsLast && pRspInfo && pRspInfo->ErrorID != 0) {
    std::cerr << "[md] " << tag << " 失败: ErrorID=" << pRspInfo->ErrorID
              << " Msg=" << pRspInfo->ErrorMsg << "\n";
    return false;
  }
  return true;
}

void MdHandler::OnFrontConnected() {
  std::cout << "[md] 已连接前置，开始登录...\n";

  CThostFtdcReqUserLoginField req{};
  fill_char_arr(req.BrokerID, sizeof(req.BrokerID), cfg_.broker_id);
  fill_char_arr(req.UserID,   sizeof(req.UserID),   cfg_.user_id);
  fill_char_arr(req.Password, sizeof(req.Password), cfg_.password);

  api_->ReqUserLogin(&req, next_request_id());
}

void MdHandler::OnFrontDisconnected(int nReason) {
  std::cerr << "[md] 与前置断开, nReason=0x" << std::hex << nReason << std::dec << "\n";
}

void MdHandler::OnRspUserLogin(CThostFtdcRspUserLoginField* pRspUserLogin,
                               CThostFtdcRspInfoField* pRspInfo,
                               int /*nRequestID*/,
                               bool bIsLast) {
  if (!rsp_ok("登录", pRspInfo, bIsLast)) return;

  std::cout << "[md] 登录成功, 交易日=" << pRspUserLogin->TradingDay
            << "，开始订阅 " << cfg_.instrument << "\n";

  // SubscribeMarketData 需要 char*[]（非常量）。std::string::data() 在 C++17+ 返回 char*。
  std::string instr = cfg_.instrument;  // 须存活到调用返回
  char* pp[1] = {instr.data()};
  api_->SubscribeMarketData(pp, 1);
}

void MdHandler::OnRspSubMarketData(CThostFtdcSpecificInstrumentField* pSpecificInstrument,
                                   CThostFtdcRspInfoField* pRspInfo,
                                   int /*nRequestID*/,
                                   bool bIsLast) {
  if (!rsp_ok("订阅", pRspInfo, bIsLast)) return;
  std::cout << "[md] 订阅成功: " << pSpecificInstrument->InstrumentID << "\n";
}

void MdHandler::OnRtnDepthMarketData(CThostFtdcDepthMarketDataField* d) {
  const bool lp_ok = valid_price(d->LastPrice);

  // 记录最新盘口 + 喂给策略
  if (lp_ok) {
    last_price_ = d->LastPrice;
    strategy_->on_tick(d->UpdateTime, d->LastPrice);
  }
  if (valid_price(d->BidPrice1)) bid1_ = d->BidPrice1;
  if (valid_price(d->AskPrice1)) ask1_ = d->AskPrice1;

  // tick 打印节流：每秒最多一条，避免刷屏
  const std::string sec(d->UpdateTime);
  if (sec != last_tick_sec_) {
    last_tick_sec_ = sec;
    std::cout << "[tick] " << d->InstrumentID
              << " last=" << (lp_ok ? d->LastPrice : 0.0)
              << " bid1=" << (valid_price(d->BidPrice1) ? d->BidPrice1 : 0.0)
              << " ask1=" << (valid_price(d->AskPrice1) ? d->AskPrice1 : 0.0)
              << " vol=" << d->Volume
              << " " << d->UpdateTime << "." << d->UpdateMillisec
              << "\n";
  }
}
