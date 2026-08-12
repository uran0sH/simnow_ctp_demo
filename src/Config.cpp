#include "Config.h"

#include <nlohmann/json.hpp>

#include <fstream>
#include <stdexcept>

using json = nlohmann::json;

namespace {

std::string get_str(const json& j, const std::string& key) {
  return j.at(key).get<std::string>();
}

void ensure_nonempty(const std::string& key, const std::string& value) {
  if (value.empty()) {
    throw std::runtime_error("配置缺少必填项或为空: " + key);
  }
}

}  // namespace

Config load_config(const std::string& path) {
  std::ifstream in(path);
  if (!in) {
    throw std::runtime_error("无法打开配置文件: " + path);
  }

  json j;
  try {
    j = json::parse(in);
  } catch (const std::exception& e) {
    throw std::runtime_error(std::string("config.json 解析失败: ") + e.what());
  }

  Config c;

  const auto& acc = j.at("account");
  c.broker_id = get_str(acc, "broker_id");
  c.user_id   = get_str(acc, "user_id");
  c.password  = get_str(acc, "password");
  c.appid     = get_str(acc, "appid");
  c.authcode  = get_str(acc, "authcode");

  c.md_front     = j.at("md").at("front_addr").get<std::string>();
  c.trader_front = j.at("trader").at("front_addr").get<std::string>();
  c.instrument   = j.at("instrument").get<std::string>();

  const auto& strat = j.at("strategy");
  c.bar_minutes = strat.value("bar_minutes", 1);
  c.ma_fast     = strat.value("ma_fast", 5);
  c.ma_slow     = strat.value("ma_slow", 10);
  c.lots        = strat.value("lots", 1);

  // M2（行情）阶段用到的必填项；appid/authcode 留到交易阶段再强制。
  ensure_nonempty("account.broker_id", c.broker_id);
  ensure_nonempty("account.user_id",   c.user_id);
  ensure_nonempty("account.password",  c.password);
  ensure_nonempty("md.front_addr",     c.md_front);
  ensure_nonempty("instrument",        c.instrument);

  return c;
}
