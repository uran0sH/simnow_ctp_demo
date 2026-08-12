// Strategy 算法的单元测试（不依赖 CTP）。
// 构造一段 先平→上涨→下跌 的价格序列，验证：
//   1) 会产生金叉信号和死叉信号；
//   2) 金叉在死叉之前出现。
#include "Strategy.h"

#include <cstdio>
#include <string>
#include <vector>

int main() {
  std::vector<Signal> signals;
  Strategy s(5, 10, 1, [&](Signal sig, double) { signals.push_back(sig); });

  auto feed = [&](const std::string& mm, double price) {
    // 每分钟喂 2 个 tick（同分钟只更新同一根 K线），下一分钟到来时收盘。
    s.on_tick("10:" + mm + ":00", price);
    s.on_tick("10:" + mm + ":30", price);
  };

  // Phase 1: 平盘 12 根（MA5 == MA10 == 100）
  for (int i = 0; i < 12; ++i) {
    char mm[8];
    std::snprintf(mm, sizeof(mm), "%02d", i);
    feed(mm, 100.0);
  }
  // Phase 2: 上涨 8 根（MA5 上穿 MA10 → 金叉）
  for (int i = 0; i < 8; ++i) {
    char mm[8];
    std::snprintf(mm, sizeof(mm), "%02d", 12 + i);
    feed(mm, 100.0 + (i + 1));
  }
  // Phase 3: 下跌 14 根（MA5 下穿 MA10 → 死叉）
  for (int i = 0; i < 14; ++i) {
    char mm[8];
    std::snprintf(mm, sizeof(mm), "%02d", 20 + i);
    feed(mm, 108.0 - (i + 1));
  }

  int first_golden = -1, first_death = -1;
  for (int i = 0; i < static_cast<int>(signals.size()); ++i) {
    if (first_golden < 0 && signals[i] == Signal::GoldenCross) first_golden = i;
    if (first_death < 0 && signals[i] == Signal::DeathCross) first_death = i;
  }

  std::printf("signals total=%zu  golden@%d  death@%d\n", signals.size(),
              first_golden, first_death);

  const bool ok = (first_golden >= 0) && (first_death >= 0) &&
                  (first_golden < first_death);
  std::printf(ok ? "TEST PASS\n" : "TEST FAIL\n");
  return ok ? 0 : 1;
}
