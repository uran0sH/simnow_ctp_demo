#include "Strategy.h"

#include <algorithm>
#include <iostream>

namespace {
constexpr std::size_t kMaxBars = 256;  // 滑窗大小，足够算 MA 并限制内存
}

Strategy::Strategy(int ma_fast, int ma_slow, int bar_minutes, SignalCallback cb)
    : ma_fast_(ma_fast),
      ma_slow_(ma_slow),
      bar_minutes_(bar_minutes),
      cb_(std::move(cb)) {
  if (ma_fast_ <= 0 || ma_slow_ <= 0 || ma_fast_ >= ma_slow_) {
    std::cerr << "[strategy] 警告: 要求 0 < ma_fast < ma_slow，已回退为 5/10\n";
    ma_fast_ = 5;
    ma_slow_ = 10;
  }
  if (bar_minutes_ != 1) {
    std::cerr << "[strategy] 警告: 当前仅实现 1 分钟 K线，将按 1 分钟分桶\n";
  }
}

double Strategy::ma_of_last(const std::deque<Bar>& bars, int n) {
  double sum = 0.0;
  int cnt = 0;
  for (auto it = bars.rbegin(); it != bars.rend() && cnt < n; ++it, ++cnt) {
    sum += it->close;
  }
  return cnt ? sum / cnt : 0.0;
}

void Strategy::on_tick(const std::string& update_time, double price) {
  const std::string minute =
      (update_time.size() >= 5) ? update_time.substr(0, 5) : update_time;

  if (!has_current_) {
    current_ = Bar{minute, price, price, price, price};
    has_current_ = true;
    return;
  }
  if (minute != current_.minute) {
    // 跨分钟 → 收盘当前 K线
    closed_bars_.push_back(current_);
    if (closed_bars_.size() > kMaxBars) closed_bars_.pop_front();
    on_bar_closed();
    current_ = Bar{minute, price, price, price, price};
  } else {
    current_.high = std::max(current_.high, price);
    current_.low = std::min(current_.low, price);
    current_.close = price;
  }
}

void Strategy::on_bar_closed() {
  const Bar& b = closed_bars_.back();
  const std::size_t n = closed_bars_.size();

  // 不足 ma_slow_ 根时无法算慢线，只打印 K线、不发信号。
  if (n < static_cast<std::size_t>(ma_slow_)) {
    std::cout << "[bar] " << b.minute << " O=" << b.open << " H=" << b.high
              << " L=" << b.low << " C=" << b.close << "  (bars=" << n << "/"
              << ma_slow_ << " 等待数据)\n";
    return;
  }

  const double f = ma_of_last(closed_bars_, ma_fast_);
  const double s = ma_of_last(closed_bars_, ma_slow_);
  last_ma_fast_ = f;
  last_ma_slow_ = s;

  std::cout << "[bar] " << b.minute << " O=" << b.open << " H=" << b.high
            << " L=" << b.low << " C=" << b.close << " | MA" << ma_fast_ << "="
            << f << " MA" << ma_slow_ << "=" << s;

  Signal sig = Signal::None;
  if (has_prev_ma_) {
    const bool golden = (prev_ma_fast_ <= prev_ma_slow_) && (f > s);
    const bool death = (prev_ma_fast_ >= prev_ma_slow_) && (f < s);
    if (golden) {
      sig = Signal::GoldenCross;
      std::cout << "  >>> 金叉(开多)";
    } else if (death) {
      sig = Signal::DeathCross;
      std::cout << "  >>> 死叉(平多)";
    }
  }
  std::cout << "\n";

  prev_ma_fast_ = f;
  prev_ma_slow_ = s;
  has_prev_ma_ = true;

  if (sig != Signal::None && cb_) cb_(sig, b.close);
}
