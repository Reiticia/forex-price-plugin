#pragma once

#include "Quote.h"
#include "RequestControl.h"

#include <memory>

#include <string>
#include <unordered_map>
#include <vector>
#include <utility>

namespace fxprice
{
class IHttpTransport
{
public:
    virtual ~IHttpTransport() = default;
    virtual bool Get(const std::wstring& host, const std::wstring& path,
                     std::string& response, std::string& error) = 0;
    // Compatibility for test/custom transports; production transport aborts in-flight I/O.
    virtual bool GetControlled(const std::wstring& host, const std::wstring& path,
                               std::string& response, std::string& error,
                               const std::shared_ptr<RequestControl>& control)
    {
        if (!control->Check(error)) return false;
        return Get(host, path, response, error) && control->Check(error);
    }
};

class WinHttpTransport final : public IHttpTransport
{
public:
    explicit WinHttpTransport(unsigned short port = 443) : port_(port) {}
    bool Get(const std::wstring& host, const std::wstring& path,
             std::string& response, std::string& error) override;
    bool GetControlled(const std::wstring& host, const std::wstring& path,
                       std::string& response, std::string& error,
                       const std::shared_ptr<RequestControl>& control) override;
private:
    unsigned short port_;
};

// One source and target hour at a time; entries are limited to requested symbols.
struct HistoryCache
{
    QuoteSource source{};
    long long targetHour{-1};
    std::unordered_map<std::string, double> baselines;
};

class BiquoteClient
{
public:
    explicit BiquoteClient(IHttpTransport& transport,
        std::shared_ptr<RequestControl> control = nullptr,
        HistoryCache* history = nullptr, long long nowMilliseconds = 0)
        : transport_(transport), control_(std::move(control)), history_(history),
          nowMilliseconds_(nowMilliseconds) {}

    // include24h 为真时额外拉取每个标的的 H1 K 线，填充 change24hPercent。
    bool Fetch(const std::vector<std::wstring>& symbols,
               std::unordered_map<std::string, Quote>& quotes,
               std::string& error, bool include24h = false);

    // 仅在目标标的返回有效买卖报价时通过；不能用其他标的的报价代替。
    bool ValidateSymbol(const std::wstring& symbol, std::string& error);

private:
    IHttpTransport& transport_;
    std::shared_ptr<RequestControl> control_;
    HistoryCache* history_{};
    long long nowMilliseconds_{};
};
// 统一路由，禁止静默跨数据源或 CFD 模式回退。
class MarketClient
{
public:
    MarketClient(IHttpTransport& transport, QuoteSource source,
                 std::shared_ptr<RequestControl> control = nullptr,
                 HistoryCache* history = nullptr, long long nowMilliseconds = 0)
        : transport_(transport), source_(source), control_(std::move(control)),
          history_(history), nowMilliseconds_(nowMilliseconds) {}
    bool Fetch(const std::vector<std::wstring>& symbols,
               std::unordered_map<std::string, Quote>& quotes, std::string& error,
               bool include24h = false);
    bool ValidateSymbol(const std::wstring& symbol, std::string& error);
private:
    IHttpTransport& transport_;
    QuoteSource source_;
    std::shared_ptr<RequestControl> control_;
    HistoryCache* history_{};
    long long nowMilliseconds_{};
};
} // namespace fxprice
