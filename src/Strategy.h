#pragma once

#include <deque>
#include <functional>
#include <string>

// 一根 K线（OHLC + 所属分钟 "HH:MM"）。
struct Bar {
  std::string minute;  // 分桶 key，也用于日志
  double open = 0;
  double high = 0;
  double low = 0;
  double close = 0;
};

enum class Signal { None, GoldenCross, DeathCross };

// 双均线策略：tick → 1 分钟 K线 → MA(ma_fast)/MA(ma_slow) → 金叉/死叉。
//
// ⚠️ 线程：on_tick 由行情线程调用，当前只有该线程访问 Strategy 状态（单线程），
//         暂不加锁。后续若有其它线程读取 K线/持仓，再补 mutex。
class Strategy {
 public:
  using SignalCallback = std::function<void(Signal, double price)>;

  // 要求 0 < ma_fast < ma_slow。cb 在 on_tick 同线程被调用（发信号时）。
  Strategy(int ma_fast, int ma_slow, int bar_minutes, SignalCallback cb);

  // 喂一个 tick。update_time 为 CTP 的 "HH:MM:SS"，price 为已校验的 LastPrice。
  void on_tick(const std::string& update_time, double price);

  // 最近一次（最近一根收盘 K线计算出的）均线值，供回调/日志使用。
  double last_ma_fast() const { return last_ma_fast_; }
  double last_ma_slow() const { return last_ma_slow_; }
  std::size_t closed_bar_count() const { return closed_bars_.size(); }

 private:
  void on_bar_closed();
  static double ma_of_last(const std::deque<Bar>& bars, int n);

  int ma_fast_;
  int ma_slow_;
  int bar_minutes_;
  SignalCallback cb_;

  Bar current_;            // 正在累积的当根 K线
  bool has_current_ = false;
  std::deque<Bar> closed_bars_;  // 已收盘 K线，最新在尾部

  bool has_prev_ma_ = false;
  double prev_ma_fast_ = 0;  // 上一根收盘时的 MA，用于判断穿越
  double prev_ma_slow_ = 0;
  double last_ma_fast_ = 0;  // 最近一次（当前根收盘后）的 MA
  double last_ma_slow_ = 0;
};
