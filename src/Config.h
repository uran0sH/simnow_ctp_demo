#pragma once

#include <string>

// 运行配置：由 load_config() 从 config.json 读取并校验后填充。
struct Config {
  // 账号（Simnow 行情/交易共用同一组）
  std::string broker_id;
  std::string user_id;
  std::string password;
  std::string appid;
  std::string authcode;

  // 前置地址
  std::string md_front;
  std::string trader_front;

  // 交易标的与策略参数
  std::string instrument;
  int bar_minutes = 1;
  int ma_fast = 5;
  int ma_slow = 10;
  int lots = 1;
};

// 读取并校验 config.json；失败抛 std::runtime_error。
Config load_config(const std::string& path);
