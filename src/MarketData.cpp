#include "MarketData.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fxprice
{
namespace
{
struct JsonValue
{
    enum class Type { Null, Boolean, Number, String, Array, Object };

    Type type{Type::Null};
    bool boolean{};
    std::string text;
    std::vector<JsonValue> array;
    std::unordered_map<std::string, JsonValue> object;
};

class JsonParser
{
public:
    explicit JsonParser(std::string_view input) : input_(input) {}

    bool Parse(JsonValue& output, std::string& error)
    {
        SkipWhitespace();
        if (!ParseValue(output, 0))
        {
            error = error_.empty() ? "JSON 格式无效" : error_;
            return false;
        }
        SkipWhitespace();
        if (position_ != input_.size())
        {
            error = "JSON 末尾包含多余内容";
            return false;
        }
        return true;
    }

private:
    bool ParseValue(JsonValue& output, int depth)
    {
        if (depth > 64) return Fail("JSON 嵌套过深");
        SkipWhitespace();
        if (position_ >= input_.size()) return Fail("JSON 意外结束");
        const char character = input_[position_];
        if (character == '{') return ParseObject(output, depth + 1);
        if (character == '[') return ParseArray(output, depth + 1);
        if (character == '"')
        {
            output.type = JsonValue::Type::String;
            return ParseString(output.text);
        }
        if (character == 't') return ParseLiteral("true", JsonValue::Type::Boolean, output, true);
        if (character == 'f') return ParseLiteral("false", JsonValue::Type::Boolean, output, false);
        if (character == 'n') return ParseLiteral("null", JsonValue::Type::Null, output, false);
        if (character == '-' || std::isdigit(static_cast<unsigned char>(character)))
            return ParseNumber(output);
        return Fail("JSON 包含无法识别的值");
    }

    bool ParseObject(JsonValue& output, int depth)
    {
        output.type = JsonValue::Type::Object;
        output.object.clear();
        ++position_;
        SkipWhitespace();
        if (Consume('}')) return true;
        for (;;)
        {
            std::string key;
            if (!ParseString(key)) return false;
            SkipWhitespace();
            if (!Consume(':')) return Fail("JSON 对象缺少冒号");
            JsonValue value;
            if (!ParseValue(value, depth)) return false;
            output.object[std::move(key)] = std::move(value);
            SkipWhitespace();
            if (Consume('}')) return true;
            if (!Consume(',')) return Fail("JSON 对象缺少逗号");
            SkipWhitespace();
        }
    }

    bool ParseArray(JsonValue& output, int depth)
    {
        output.type = JsonValue::Type::Array;
        output.array.clear();
        ++position_;
        SkipWhitespace();
        if (Consume(']')) return true;
        for (;;)
        {
            JsonValue value;
            if (!ParseValue(value, depth)) return false;
            output.array.push_back(std::move(value));
            SkipWhitespace();
            if (Consume(']')) return true;
            if (!Consume(',')) return Fail("JSON 数组缺少逗号");
            SkipWhitespace();
        }
    }

    bool ParseString(std::string& output)
    {
        if (!Consume('"')) return Fail("JSON 字符串缺少引号");
        output.clear();
        while (position_ < input_.size())
        {
            const char character = input_[position_++];
            if (character == '"') return true;
            if (static_cast<unsigned char>(character) < 0x20)
                return Fail("JSON 字符串包含控制字符");
            if (character != '\\')
            {
                output.push_back(character);
                continue;
            }
            if (position_ >= input_.size()) return Fail("JSON 转义序列不完整");
            const char escaped = input_[position_++];
            switch (escaped)
            {
            case '"': output.push_back('"'); break;
            case '\\': output.push_back('\\'); break;
            case '/': output.push_back('/'); break;
            case 'b': output.push_back('\b'); break;
            case 'f': output.push_back('\f'); break;
            case 'n': output.push_back('\n'); break;
            case 'r': output.push_back('\r'); break;
            case 't': output.push_back('\t'); break;
            case 'u':
                if (position_ + 4 > input_.size()) return Fail("JSON Unicode 转义不完整");
                position_ += 4;
                output.push_back('?');
                break;
            default: return Fail("JSON 转义序列无效");
            }
        }
        return Fail("JSON 字符串未结束");
    }

    bool ParseNumber(JsonValue& output)
    {
        const std::size_t start = position_;
        if (input_[position_] == '-') ++position_;
        while (position_ < input_.size() &&
               std::isdigit(static_cast<unsigned char>(input_[position_])))
            ++position_;
        if (position_ < input_.size() && input_[position_] == '.')
        {
            ++position_;
            while (position_ < input_.size() &&
                   std::isdigit(static_cast<unsigned char>(input_[position_])))
                ++position_;
        }
        if (position_ < input_.size() && (input_[position_] == 'e' || input_[position_] == 'E'))
        {
            ++position_;
            if (position_ < input_.size() && (input_[position_] == '+' || input_[position_] == '-'))
                ++position_;
            while (position_ < input_.size() &&
                   std::isdigit(static_cast<unsigned char>(input_[position_])))
                ++position_;
        }
        output.type = JsonValue::Type::Number;
        output.text = std::string(input_.substr(start, position_ - start));
        return !output.text.empty();
    }

    bool ParseLiteral(std::string_view literal, JsonValue::Type type,
                      JsonValue& output, bool boolean)
    {
        if (input_.substr(position_, literal.size()) != literal)
            return Fail("JSON 字面量无效");
        position_ += literal.size();
        output.type = type;
        output.boolean = boolean;
        return true;
    }

    void SkipWhitespace()
    {
        while (position_ < input_.size() &&
               std::isspace(static_cast<unsigned char>(input_[position_])))
            ++position_;
    }

    bool Consume(char expected)
    {
        if (position_ >= input_.size() || input_[position_] != expected) return false;
        ++position_;
        return true;
    }

    bool Fail(const char* message)
    {
        if (error_.empty()) error_ = message;
        return false;
    }

    std::string_view input_;
    std::size_t position_{};
    std::string error_;
};

const JsonValue* Member(const JsonValue& value, const char* key)
{
    if (value.type != JsonValue::Type::Object) return nullptr;
    const auto found = value.object.find(key);
    return found == value.object.end() ? nullptr : &found->second;
}

bool ReadString(const JsonValue& object, const char* key, std::string& output)
{
    const JsonValue* value = Member(object, key);
    if (!value || value->type != JsonValue::Type::String) return false;
    output = value->text;
    return true;
}

bool ParseDecimal(const std::string& text, double& output)
{
    char* end = nullptr;
    output = std::strtod(text.c_str(), &end);
    return end != text.c_str() && *end == '\0' && std::isfinite(output);
}

int DecimalPlaces(const std::string& text)
{
    const std::size_t point = text.find('.');
    if (point == std::string::npos) return 0;
    const std::size_t exponent = text.find_first_of("eE", point + 1);
    return static_cast<int>((exponent == std::string::npos ? text.size() : exponent) - point - 1);
}

bool ReadNumber(const JsonValue& value, double& output)
{
    return value.type == JsonValue::Type::Number && ParseDecimal(value.text, output);
}

// biquote K 线只返回 UTC ISO 8601（如 2026-11-27T21:00:00Z）。
bool ParseIso8601Utc(const std::string& text, long long& milliseconds)
{
    int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
    if (sscanf_s(text.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d",
                 &year, &month, &day, &hour, &minute, &second) != 6)
        return false;
    if (year < 1970 || month < 1 || month > 12 || day < 1 || day > 31 ||
        hour < 0 || hour > 23 || minute < 0 || minute > 59 ||
        second < 0 || second > 60)
        return false;
    std::tm value{};
    value.tm_year = year - 1900;
    value.tm_mon = month - 1;
    value.tm_mday = day;
    value.tm_hour = hour;
    value.tm_min = minute;
    value.tm_sec = second;
    const __time64_t seconds = _mkgmtime64(&value);
    if (seconds < 0) return false;
    milliseconds = static_cast<long long>(seconds) * 1000;
    return true;
}
} // namespace

std::string BuildLatestQuery(const std::vector<std::wstring>& symbols)
{
    std::string query = "/api/latest";
    bool first = true;
    for (const std::wstring& raw : symbols)
    {
        const std::wstring symbol = NormalizeSymbol(raw);
        if (!IsValidSymbol(symbol)) continue;
        query += (first ? "?symbols=" : "&symbols=") + WideToAscii(symbol);
        first = false;
    }
    return query;
}

std::string BuildBiquoteOhlcPath(const std::wstring& symbol)
{
    const std::wstring normalized = NormalizeSymbol(symbol);
    if (!IsValidSymbol(normalized)) return {};
    // H1 滚动窗口 168 根，足以覆盖周末后仍找到 24 小时前的价格。
    return "/api/" + WideToAscii(normalized) + "/ohlc?interval=1h&limit=168";
}

std::wstring BuildBitgetCandlePath(const std::wstring& symbol, QuoteSource source)
{
    const std::wstring normalized = NormalizeSymbol(symbol);
    if (!IsValidSymbol(normalized)) return {};
    // side=buy 与报价中的买价同口径；100 根小时线覆盖休市后的 24 小时目标。
    return L"/api/v3/cfd/market/history-candlestick?symbol=" +
           DisplaySymbol(normalized, source) + L"&interval=1h&side=buy&limit=100";
}

bool ParseBiquoteOhlcResponse(const std::string& json, std::vector<Candle>& candles,
                              std::string& error)
{
    candles.clear();
    JsonValue root;
    if (!JsonParser(json).Parse(root, error)) return false;
    const JsonValue* bars = Member(root, "bars");
    if (!bars || bars->type != JsonValue::Type::Array)
    {
        error = "biquote OHLC 响应缺少 bars 数组";
        return false;
    }
    for (const JsonValue& bar : bars->array)
    {
        if (bar.type != JsonValue::Type::Object) continue;
        std::string openTime;
        const JsonValue* closeValue = Member(bar, "close");
        Candle candle;
        if (!ReadString(bar, "openTime", openTime) || !closeValue ||
            !ReadNumber(*closeValue, candle.close) ||
            !ParseIso8601Utc(openTime, candle.openTimeMilliseconds) ||
            candle.close <= 0.0)
            continue;
        candles.push_back(candle);
    }
    if (candles.empty())
    {
        error = "biquote OHLC 响应中没有有效 K 线";
        return false;
    }
    std::sort(candles.begin(), candles.end(), [](const Candle& left, const Candle& right) {
        return left.openTimeMilliseconds < right.openTimeMilliseconds;
    });
    error.clear();
    return true;
}

bool ParseBitgetCandleResponse(const std::string& json, std::vector<Candle>& candles,
                               std::string& error)
{
    candles.clear();
    JsonValue root;
    if (!JsonParser(json).Parse(root, error)) return false;
    std::string code;
    if (!ReadString(root, "code", code) || code != "00000")
    {
        error = "Bitget K 线请求失败（检查权限、限流或服务状态）";
        return false;
    }
    const JsonValue* data = Member(root, "data");
    if (!data || data->type != JsonValue::Type::Array)
    {
        error = "Bitget K 线响应缺少 data 数组";
        return false;
    }
    for (const JsonValue& row : data->array)
    {
        // 每根 K 线为 [timestamp, open, high, low, close]，时间戳为毫秒字符串。
        if (row.type != JsonValue::Type::Array || row.array.size() < 5) continue;
        const JsonValue& time = row.array[0];
        const JsonValue& close = row.array[4];
        if (time.type != JsonValue::Type::String ||
            close.type != JsonValue::Type::String)
            continue;
        char* end = nullptr;
        const long long milliseconds = std::strtoll(time.text.c_str(), &end, 10);
        Candle candle;
        candle.openTimeMilliseconds = milliseconds;
        if (end == time.text.c_str() || *end != '\0' || milliseconds <= 0 ||
            !ParseDecimal(close.text, candle.close) || candle.close <= 0.0)
            continue;
        candles.push_back(candle);
    }
    if (candles.empty())
    {
        error = "Bitget K 线响应中没有有效 K 线";
        return false;
    }
    std::sort(candles.begin(), candles.end(), [](const Candle& left, const Candle& right) {
        return left.openTimeMilliseconds < right.openTimeMilliseconds;
    });
    error.clear();
    return true;
}

std::optional<double> FindBaseline24h(const std::vector<Candle>& candles,
                                      long long nowMilliseconds)
{
    constexpr long long kHourMilliseconds = 60LL * 60 * 1000;
    constexpr long long kDayMilliseconds = 24LL * kHourMilliseconds;
    if (nowMilliseconds <= kDayMilliseconds) return std::nullopt;
    const long long latestOpen = nowMilliseconds - kDayMilliseconds - kHourMilliseconds;
    const Candle* baseline = nullptr;
    for (const Candle& candle : candles)
    {
        if (!std::isfinite(candle.close) || candle.close <= 0.0 ||
            candle.openTimeMilliseconds > latestOpen)
            continue;
        if (!baseline || candle.openTimeMilliseconds > baseline->openTimeMilliseconds)
            baseline = &candle;
    }
    return baseline ? std::optional<double>(baseline->close) : std::nullopt;
}

std::optional<double> ComputeChange24h(const std::vector<Candle>& candles,
                                       double current, long long nowMilliseconds)
{
    if (!std::isfinite(current) || current <= 0.0) return std::nullopt;
    const auto baseline = FindBaseline24h(candles, nowMilliseconds);
    if (!baseline) return std::nullopt;
    const double change = (current - *baseline) / *baseline * 100.0;
    return std::isfinite(change) ? std::optional<double>(change) : std::nullopt;
}

long long UnixNowMilliseconds()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

bool ParseLatestResponse(const std::string& json,
                         std::unordered_map<std::string, Quote>& quotes,
                         std::string& error)
{
    JsonValue root;
    if (!JsonParser(json).Parse(root, error)) return false;
    if (root.type != JsonValue::Type::Object)
    {
        error = "biquote 响应格式无效：根节点应为对象";
        return false;
    }

    quotes.clear();
    for (const auto& entry : root.object)
    {
        const JsonValue& value = entry.second;
        if (value.type != JsonValue::Type::Object) continue;

        Quote quote;
        if (!ReadString(value, "symbol", quote.symbol)) quote.symbol = entry.first;
        const std::wstring wideSymbol(quote.symbol.begin(), quote.symbol.end());
        if (!IsValidSymbol(wideSymbol)) continue;
        const JsonValue* bidValue = Member(value, "bid");
        const JsonValue* askValue = Member(value, "ask");
        if (!bidValue || !ReadNumber(*bidValue, quote.bid) ||
            !askValue || !ReadNumber(*askValue, quote.ask) ||
            quote.bid <= 0.0 || quote.ask <= 0.0)
            continue;
        const JsonValue* midValue = Member(value, "mid");
        if (!midValue || !ReadNumber(*midValue, quote.midpoint) ||
            quote.midpoint <= 0.0)
            quote.midpoint = (quote.bid + quote.ask) / 2.0;
        ReadString(value, "description", quote.description);

        quote.precision = std::clamp((std::max)(DecimalPlaces(bidValue->text),
                                                DecimalPlaces(askValue->text)),
                                     0, 10);
        const JsonValue* changeValue = Member(value, "dayDiffPercent");
        double change = 0.0;
        if (changeValue && ReadNumber(*changeValue, change))
            quote.dailyChangePercent = change;
        quotes[quote.symbol] = std::move(quote);
    }

    if (quotes.empty())
    {
        error = "biquote 响应中没有有效的外汇买卖报价";
        return false;
    }
    error.clear();
    return true;
}
bool ParseBitgetCfdResponse(const std::string& json, QuoteSource source,
                            std::unordered_map<std::string, Quote>& quotes,
                            std::string& error)
{
    quotes.clear();
    JsonValue root;
    if (!JsonParser(json).Parse(root, error)) return false;
    std::string code;
    if (!ReadString(root, "code", code) || code != "00000")
    {
        // 不回显任意服务端文本；权限或限流错误不能当作成功行情。
        error = "Bitget CFD 请求失败（检查权限、限流或服务状态）";
        return false;
    }
    const JsonValue* data = Member(root, "data");
    if (!data || data->type != JsonValue::Type::Array)
    {
        error = "Bitget CFD 响应缺少 data 数组";
        return false;
    }
    for (const auto& value : data->array)
    {
        std::string wireSymbol, bid, ask;
        if (!ReadString(value, "symbol", wireSymbol)) continue;
        const std::wstring symbol = NormalizeSymbol(std::wstring(wireSymbol.begin(), wireSymbol.end()));
        if (!IsValidSymbol(symbol) || WideToAscii(DisplaySymbol(symbol, source)) != wireSymbol)
            continue;
        Quote quote;
        quote.symbol = WideToAscii(symbol);
        if (!ReadString(value, "bid1", bid) || !ReadString(value, "ask1", ask) ||
            !ParseDecimal(bid, quote.bid) || !ParseDecimal(ask, quote.ask) ||
            quote.bid <= 0 || quote.ask <= 0 || quote.ask < quote.bid)
            continue;
        quote.midpoint = quote.bid / 2 + quote.ask / 2;
        quote.precision = std::clamp((std::max)(DecimalPlaces(bid), DecimalPlaces(ask)), 0, 10);
        std::string changeText;
        double change = 0;
        if (ReadString(value, "bidOpenPriceChange", changeText) &&
            ParseDecimal(changeText, change) && std::isfinite(change * 100))
            quote.dailyChangePercent = change * 100;
        quotes[quote.symbol] = std::move(quote);
    }
    if (quotes.empty())
    {
        error = "Bitget CFD 没有该模式的有效外汇/贵金属报价";
        return false;
    }
    error.clear();
    return true;
}
} // namespace fxprice
