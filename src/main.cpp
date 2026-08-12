#include "Config.h"
#include "MdHandler.h"
#include "TraderHandler.h"
#include "ThostFtdcMdApi.h"
#include "ThostFtdcTraderApi.h"

#include <atomic>
#include <chrono>
#include <csignal>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

namespace {
std::atomic<bool> g_running{true};
void on_signal(int) { g_running = false; }
}  // namespace

int main(int argc, char** argv) {
  // 解析参数：第一个非 -- 开头的位置参数为 config 路径；--trade-test 触发下单自检
  std::string cfg_path = "config.json";
  bool trade_test = false;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    if (a == "--trade-test") {
      trade_test = true;
    } else if (a.rfind("--", 0) != 0) {
      cfg_path = a;
    }
  }

  Config cfg;
  try {
    cfg = load_config(cfg_path);
    std::cout << "[main] 配置加载成功: instrument=" << cfg.instrument
              << " md=" << cfg.md_front << " trader=" << cfg.trader_front
              << (trade_test ? "  [交易自检模式]" : "") << "\n";
  } catch (const std::exception& e) {
    std::cerr << "[main] 配置错误: " << e.what() << "\n";
    return 1;
  }

  std::error_code ec;
  std::filesystem::create_directories("./flow/md", ec);
  std::filesystem::create_directories("./flow/trader", ec);

  // ---- 交易接口（先建，供行情信号回调引用）----
  CThostFtdcTraderApi* td_api = CThostFtdcTraderApi::CreateFtdcTraderApi("./flow/trader");
  TraderHandler td_handler(cfg);
  td_handler.set_api(td_api);
  td_api->RegisterSpi(&td_handler);
  td_api->RegisterFront(const_cast<char*>(cfg.trader_front.c_str()));
  td_api->SubscribePublicTopic(THOST_TERT_QUICK);
  td_api->SubscribePrivateTopic(THOST_TERT_QUICK);
  td_api->Init();

  // ---- 行情接口（金叉开多 / 死叉平多，接到交易）----
  const int lots = cfg.lots;
  CThostFtdcMdApi* md_api = CThostFtdcMdApi::CreateFtdcMdApi("./flow/md");
  MdHandler md_handler(cfg, [&td_handler, lots](Signal sig, double price) {
    if (sig == Signal::GoldenCross)
      td_handler.open_long(price, lots);
    else
      td_handler.close_long(price, lots);
  });
  md_handler.set_api(md_api);
  md_api->RegisterSpi(&md_handler);
  md_api->RegisterFront(const_cast<char*>(cfg.md_front.c_str()));
  md_api->Init();

  // ---- 交易自检：开 1 手再平 1 手，端到端验证下单/回报/持仓链路 ----
  if (trade_test) {
    std::thread([&]() {
      const auto ms200 = std::chrono::milliseconds(200);
      // 等交易就绪 + 有卖一价
      double ask = 0;
      while (g_running) {
        if (td_handler.is_ready() && (ask = md_handler.ask1()) > 0) break;
        std::this_thread::sleep_for(ms200);
      }
      if (!g_running) return;

      std::cout << "[trade-test] 买开 1 手 @卖一价 " << ask << "\n";
      td_handler.open_long(ask, 1);

      bool opened = false;
      for (int i = 0; i < 50 && g_running; ++i) {  // 最多等 10 秒
        std::this_thread::sleep_for(ms200);
        if (td_handler.position(cfg.instrument).long_total > 0) {
          opened = true;
          break;
        }
      }
      if (!opened) {
        std::cerr << "[trade-test] 开仓未成交，结束（可能价格变动或被拒，看上面的日志）\n";
        return;
      }
      std::cout << "[trade-test] 开仓成交，等待 1 秒后平仓\n";
      std::this_thread::sleep_for(std::chrono::seconds(1));
      if (!g_running) return;

      double bid = md_handler.bid1();
      if (bid <= 0) bid = md_handler.last_price();
      td_handler.close_long(bid, 1);
      for (int i = 0; i < 50 && g_running; ++i) {
        std::this_thread::sleep_for(ms200);
        if (td_handler.position(cfg.instrument).long_total == 0) {
          std::cout << "[trade-test] 平仓成交 ✓ 端到端交易链路验证通过\n";
          return;
        }
      }
      std::cerr << "[trade-test] 平仓超时未成交\n";
    }).detach();
  }

  std::cout << "[main] 行情+交易接口已启动。"
            << (trade_test ? "正在执行交易自检..." : "金叉自动开多、死叉自动平多。")
            << " Ctrl+C 退出。\n";
  std::signal(SIGINT, on_signal);
  while (g_running) {
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
  }

  std::cout << "[main] 正在释放接口...\n";
  md_api->Release();
  td_api->Release();
  return 0;
}
