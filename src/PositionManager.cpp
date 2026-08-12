#include "PositionManager.h"

#include <iostream>

void PositionManager::reset(const std::string& instrument) {
  std::lock_guard<std::mutex> lk(mtx_);
  pos_[instrument] = NetPosition{};
}

void PositionManager::on_position_field(const CThostFtdcInvestorPositionField* p) {
  if (!p) return;
  std::lock_guard<std::mutex> lk(mtx_);
  NetPosition& np = pos_[p->InstrumentID];
  // CTP 按方向×日期(today/history)拆多条记录返回；按方向累加 Position 与 TodayPosition。
  const int vol = p->Position;
  const int today = p->TodayPosition;
  if (p->PosiDirection == THOST_FTDC_PD_Long) {  // '2' 多头
    np.long_total += vol;
    np.long_today += today;
  } else if (p->PosiDirection == THOST_FTDC_PD_Short) {  // '3' 空头
    np.short_total += vol;
    np.short_today += today;
  }
}

void PositionManager::on_trade(const CThostFtdcTradeField* p) {
  if (!p) return;
  std::lock_guard<std::mutex> lk(mtx_);
  NetPosition& np = pos_[p->InstrumentID];
  const int vol = p->Volume;
  const bool is_buy = p->Direction == THOST_FTDC_D_Buy;              // '0' 买
  const bool is_open = p->OffsetFlag == THOST_FTDC_OF_Open;          // '0' 开
  const bool close_today = p->OffsetFlag == THOST_FTDC_OF_CloseToday;  // '3' 平今

  if (is_open) {
    if (is_buy) {  // 买开 → 多头
      np.long_total += vol;
      np.long_today += vol;
    } else {       // 卖开 → 空头
      np.short_total += vol;
      np.short_today += vol;
    }
  } else {         // 平仓：卖平多 / 买平空
    if (is_buy) {  // 买平 → 平空头
      np.short_total -= vol;
      if (close_today) np.short_today -= vol;
    } else {       // 卖平 → 平多头
      np.long_total -= vol;
      if (close_today) np.long_today -= vol;
    }
  }
}

NetPosition PositionManager::get(const std::string& instrument) const {
  std::lock_guard<std::mutex> lk(mtx_);
  auto it = pos_.find(instrument);
  return it != pos_.end() ? it->second : NetPosition{};
}

void PositionManager::print(const std::string& instrument) const {
  const NetPosition np = get(instrument);  // 锁在 get() 内
  std::cout << "[position] " << instrument << " 多头=" << np.long_total
            << "(今" << np.long_today << ") 空头=" << np.short_total << "(今"
            << np.short_today << ")\n";
}

char close_offset_for_long(const NetPosition& pos, int vol) {
  // 今仓够覆盖 → 平今；否则平昨（上期所 SHFE 要求）。
  return (pos.long_today >= vol) ? THOST_FTDC_OF_CloseToday
                                 : THOST_FTDC_OF_CloseYesterday;
}
