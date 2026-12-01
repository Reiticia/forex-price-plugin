#pragma once

#include "Quote.h"

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace fxprice
{
// 1 小时 K 线（时间升序），仅保留计算滚动 24H 涨跌所需字段。
struct Candle
{
    long long openTimeMilliseconds{};
    double close{};
};

// 24H 涨跌所需的历史窗口：覆盖周末及休市后的 7 个自然日。
std::string BuildBiquoteOhlcPath(const std::wstring& symbol);
std::wstring BuildBitgetCandlePath(const std::wstring& symbol, QuoteSource source);
bool ParseBiquoteOhlcResponse(const std::string& json, std::vector<Candle>& candles,
                              std::string& error);
bool ParseBitgetCandleResponse(const std::string& json, std::vector<Candle>& candles,
                               std::string& error);
// 取目标时刻前已收盘的最近一根 H1 K 线；历史不足返回空。
std::optional<double> FindBaseline24h(const std::vector<Candle>& candles,
                                      long long nowMilliseconds);
std::optional<double> ComputeChange24h(const std::vector<Candle>& candles,
                                       double current, long long nowMilliseconds);
long long UnixNowMilliseconds();

// 构造 biquote /api/latest 批量查询串（重复 symbols 参数，不含域名部分）。
std::string BuildLatestQuery(const std::vector<std::wstring>& symbols);
// 解析 biquote /api/latest 响应（以标的代码为键的 tick 对象字典）。
bool ParseLatestResponse(const std::string& json,
                         std::unordered_map<std::string, Quote>& quotes,
                         std::string& error);
// Bitget CFD: 仅接受所选模式的精确代码；日涨跌取 bidOpenPriceChange × 100。
bool ParseBitgetCfdResponse(const std::string& json, QuoteSource source,
                            std::unordered_map<std::string, Quote>& quotes,
                            std::string& error);
} // namespace fxprice
