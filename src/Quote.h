#pragma once

#include "Config.h"

#include <optional>
#include <string>

namespace fxprice
{
struct Quote
{
    std::string symbol;
    std::string description;
    double bid{};
    double ask{};
    double midpoint{};
    // 今日涨跌幅：biquote dayDiffPercent / Bitget bidOpenPriceChange × 100。
    std::optional<double> dailyChangePercent;
    // 滚动 24H 涨跌幅：当前价对比 24 小时前历史 K 线。
    std::optional<double> change24hPercent;
    int precision{5};
};

std::wstring NormalizeSymbol(std::wstring value);
bool IsValidSymbol(const std::wstring& value);
std::wstring DisplaySymbol(const std::wstring& value, QuoteSource source = QuoteSource::Biquote);
std::string WideToAscii(const std::wstring& value);
std::wstring FormatNumber(double value, int precision);
std::wstring FormatPercentage(const std::optional<double>& value);

// 任务栏独立项文本：包含勾选的价格及今日/24H 涨跌幅，使用 ◀ / ▶ / ≈ / Δ / Δ24 紧凑排布。
// precision 为该标的配置的小数位数（-1 表示自动，用 quote.precision 推断）。
std::wstring FormatQuoteValue(const Quote& quote, const DisplayOptions& options, int precision);
// 汇总项主价格（优先取中间价，其次买价、卖价），按勾选追加今日/24H 涨跌幅。
std::wstring FormatQuoteSummary(const Quote& quote, const DisplayOptions& options, int precision);
// 工具提示详细文本：完整中文标签，竖线分隔，仅包含勾选字段。
std::wstring FormatQuoteDetail(const Quote& quote, const DisplayOptions& options, int precision);
// 按标的量级及配置精度生成稳定宽度样本，不按每次价格跳动改变宽度。
std::wstring FormatQuoteSample(const DisplayOptions& options, int precision,
                               const std::wstring& symbol = L"EURUSD");
std::wstring FormatQuoteSummarySample(const DisplayOptions& options, int precision,
                                      const std::wstring& symbol = L"EURUSD");
} // namespace fxprice
