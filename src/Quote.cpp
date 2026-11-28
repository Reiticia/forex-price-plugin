#include "Quote.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <iomanip>
#include <sstream>

namespace fxprice
{
namespace
{
std::wstring AsciiToWide(const std::string& value)
{
    std::wstring result;
    result.reserve(value.size());
    for (const char character : value)
        result.push_back(static_cast<wchar_t>(character));
    return result;
}

struct ValueBuilder
{
    static void Append(std::wstring& result, bool& first, bool enabled,
                       const wchar_t* label, const std::wstring& value)
    {
        if (!enabled) return;
        if (!first) result += L' ';
        first = false;
        result += label;
        // 符号直接连接数值，减少任务栏占用宽度。
        result += value;
    }
};
} // namespace

std::wstring NormalizeSymbol(std::wstring value)
{
    value.erase(std::remove_if(value.begin(), value.end(), [](wchar_t character) {
        return std::iswspace(character) != 0 || character == L'/' ||
               character == L'-' || character == L'_';
    }), value.end());
    std::transform(value.begin(), value.end(), value.begin(), [](wchar_t character) {
        return static_cast<wchar_t>(std::towupper(character));
    });
    if (value.size() > 2 && value.substr(value.size() - 2) == L".S")
        value.erase(value.size() - 2);
    if (value.size() > 4 && value.substr(value.size() - 4) == L".PRO")
        value.erase(value.size() - 4);
    return value;
}

bool IsValidSymbol(const std::wstring& value)
{
    return value.size() == 6 &&
           std::all_of(value.begin(), value.end(), [](wchar_t character) {
               return character >= L'A' && character <= L'Z';
           });
}

std::wstring DisplaySymbol(const std::wstring& value, QuoteSource source)
{
    if (!IsValidSymbol(value)) return value;
    return value + SourceSuffix(source);
}

std::string WideToAscii(const std::wstring& value)
{
    std::string result;
    result.reserve(value.size());
    for (const wchar_t character : value)
        result.push_back(static_cast<char>(character));
    return result;
}

std::wstring FormatNumber(double value, int precision)
{
    if (!std::isfinite(value)) return L"--";
    std::wostringstream stream;
    stream << std::fixed << std::setprecision(std::clamp(precision, 0, 10)) << value;
    return stream.str();
}

std::wstring FormatPercentage(const std::optional<double>& value)
{
    if (!value || !std::isfinite(*value)) return L"--";
    std::wostringstream stream;
    if (*value >= 0.0) stream << L'+';
    stream << std::fixed << std::setprecision(2) << *value << L'%';
    return stream.str();
}

std::wstring FormatSampleNumber(int precision, const std::wstring& symbol)
{
    const std::wstring code = NormalizeSymbol(symbol);
    const bool yen = code.size() == 6 && code.substr(3) == L"JPY";
    const bool gold = code.size() == 6 && (code.substr(0, 3) == L"XAU" ||
                                          code.substr(0, 3) == L"XPT" ||
                                          code.substr(0, 3) == L"XPD");
    const bool silver = code.size() == 6 && code.substr(0, 3) == L"XAG";
    const int automatic = (gold || silver) ? 2 : (yen ? 3 : 5);
    const int effective = std::clamp(precision >= 0 ? precision : automatic, 0, 10);
    // 宿主通常只在布局变化时测量，必须在首次报价前就给出合理量级。
    const std::wstring quoteCurrency = code.size() == 6 ? code.substr(3) : L"";
    const bool threeDigits = yen || silver || quoteCurrency == L"HUF" ||
                             quoteCurrency == L"PKR";
    const bool twoDigits = quoteCurrency == L"CNH" || quoteCurrency == L"CNY" ||
                           quoteCurrency == L"HKD" || quoteCurrency == L"NOK" ||
                           quoteCurrency == L"SEK" || quoteCurrency == L"ZAR" ||
                           quoteCurrency == L"MXN" || quoteCurrency == L"TRY" ||
                           quoteCurrency == L"CZK" || quoteCurrency == L"THB" ||
                           quoteCurrency == L"INR";
    const bool fiveDigits = quoteCurrency == L"IDR" || quoteCurrency == L"VND";
    const bool fourDigits = gold || quoteCurrency == L"KRW" || quoteCurrency == L"CLP";
    const int integerDigits = fiveDigits ? 5 : (fourDigits ? 4 : (threeDigits ? 3 : (twoDigits ? 2 : 1)));
    std::wstring result(integerDigits, L'8');
    if (effective > 0)
    {
        result += L'.';
        result.append(static_cast<std::size_t>(effective), L'8');
    }
    return result;
}

std::wstring FormatQuoteValue(const Quote& quote, const DisplayOptions& options, int precision)
{
    const int effective = precision >= 0 ? precision : quote.precision;
    std::wstring result;
    bool first = true;
    ValueBuilder::Append(result, first, options.showBid, L"◀",
                         FormatNumber(quote.bid, effective));
    ValueBuilder::Append(result, first, options.showAsk, L"▶",
                         FormatNumber(quote.ask, effective));
    ValueBuilder::Append(result, first, options.showMid, L"≈",
                         FormatNumber(quote.midpoint, effective));
    ValueBuilder::Append(result, first, options.showChange, L"Δ",
                         FormatPercentage(quote.dailyChangePercent));
    ValueBuilder::Append(result, first, options.showChange24h, L"Δ24",
                         FormatPercentage(quote.change24hPercent));
    return result;
}

std::wstring FormatQuoteSummary(const Quote& quote, const DisplayOptions& options, int precision)
{
    const int effective = precision >= 0 ? precision : quote.precision;
    double primary = 0.0;
    bool hasPrimary = false;
    if (options.showMid)
    {
        primary = quote.midpoint;
        hasPrimary = true;
    }
    else if (options.showBid)
    {
        primary = quote.bid;
        hasPrimary = true;
    }
    else if (options.showAsk)
    {
        primary = quote.ask;
        hasPrimary = true;
    }
    std::wstring result;
    if (hasPrimary) result = FormatNumber(primary, effective);
    // 同时显示两种涨跌时给今日值加“日”前缀，避免两个百分比无法区分。
    const bool labelDaily = options.showChange && options.showChange24h;
    if (options.showChange)
    {
        if (!result.empty()) result += L' ';
        if (labelDaily) result += L'日';
        result += FormatPercentage(quote.dailyChangePercent);
    }
    if (options.showChange24h)
    {
        if (!result.empty()) result += L' ';
        result += L"24H";
        result += FormatPercentage(quote.change24hPercent);
    }
    return result;
}

std::wstring FormatQuoteDetail(const Quote& quote, const DisplayOptions& options, int precision)
{
    const int effective = precision >= 0 ? precision : quote.precision;
    std::wstring result;
    bool first = true;
    auto append = [&](bool enabled, const wchar_t* label, const std::wstring& value) {
        if (!enabled) return;
        if (!first) result += L" | ";
        first = false;
        result += label;
        result += L' ';
        result += value;
    };
    append(options.showBid, L"买一", FormatNumber(quote.bid, effective));
    append(options.showAsk, L"卖一", FormatNumber(quote.ask, effective));
    append(options.showMid, L"中间价", FormatNumber(quote.midpoint, effective));
    append(options.showChange, L"今日涨跌", FormatPercentage(quote.dailyChangePercent));
    append(options.showChange24h, L"24H涨跌", FormatPercentage(quote.change24hPercent));
    // 仅当至少显示一个字段时才添加描述前缀，避免产生"desc | "尾部悬空。
    if (!quote.description.empty() && !result.empty())
        result = AsciiToWide(quote.description) + L" | " + result;
    return result;
}

std::wstring FormatQuoteSample(const DisplayOptions& options, int precision,
                               const std::wstring& symbol)
{
    const std::wstring placeholder = FormatSampleNumber(precision, symbol);
    std::wstring result;
    bool first = true;
    ValueBuilder::Append(result, first, options.showBid, L"◀", placeholder);
    ValueBuilder::Append(result, first, options.showAsk, L"▶", placeholder);
    ValueBuilder::Append(result, first, options.showMid, L"≈", placeholder);
    ValueBuilder::Append(result, first, options.showChange, L"Δ", L"+88.88%");
    ValueBuilder::Append(result, first, options.showChange24h, L"Δ24", L"+88.88%");
    return result;
}

std::wstring FormatQuoteSummarySample(const DisplayOptions& options, int precision,
                                      const std::wstring& symbol)
{
    std::wstring result;
    if (options.showMid || options.showBid || options.showAsk)
        result = FormatSampleNumber(precision, symbol);
    const bool labelDaily = options.showChange && options.showChange24h;
    if (options.showChange)
    {
        if (!result.empty()) result += L' ';
        if (labelDaily) result += L'日';
        result += L"+88.88%";
    }
    if (options.showChange24h)
    {
        if (!result.empty()) result += L' ';
        result += L"24H+88.88%";
    }
    return result;
}
} // namespace fxprice
