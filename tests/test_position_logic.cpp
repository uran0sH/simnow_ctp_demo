// 持仓相关纯逻辑的单元测试（不依赖 CTP 库，只用头文件常量）。
#include "PositionManager.h"

#include <cstdio>

int main() {
  bool ok = true;

  {  // 全是今仓 → 平今
    NetPosition p;
    p.long_total = 1;
    p.long_today = 1;
    if (close_offset_for_long(p, 1) != THOST_FTDC_OF_CloseToday) ok = false;
  }
  {  // 全是昨仓 → 平昨
    NetPosition p;
    p.long_total = 1;
    p.long_today = 0;
    if (close_offset_for_long(p, 1) != THOST_FTDC_OF_CloseYesterday) ok = false;
  }
  {  // 混合，vol 完全落在今仓 → 平今
    NetPosition p;
    p.long_total = 3;
    p.long_today = 2;
    if (close_offset_for_long(p, 2) != THOST_FTDC_OF_CloseToday) ok = false;
  }
  {  // 混合，vol 超过今仓 → 平昨（demo 简化策略）
    NetPosition p;
    p.long_total = 3;
    p.long_today = 1;
    if (close_offset_for_long(p, 2) != THOST_FTDC_OF_CloseYesterday) ok = false;
  }

  std::printf(ok ? "TEST PASS\n" : "TEST FAIL\n");
  return ok ? 0 : 1;
}
