#include "Tooltip.h"

namespace fxprice
{
std::wstring BuildCompactTooltip(const std::vector<std::wstring>& lines, bool weekendPaused,
                                 QuoteSource source, ChangeMode changeMode)
{
    std::wstring result = std::wstring(SourceName(source)) + L" 外汇行情（◀买一 ▶卖一 ≈中间价";
    if (changeMode == ChangeMode::Today)
        result += source == QuoteSource::Biquote ? L" Δ今日" : L" Δ买价今日";
    else if (changeMode == ChangeMode::Rolling24h)
        result += source == QuoteSource::Biquote ? L" Δ24滚动24H" : L" Δ24买价24H";
    result += L"）";
    if (weekendPaused) result += L"\n周末休市，已暂停抓取（UTC+3）；周一 00:00 恢复。";
    constexpr wchar_t marker[] = L"\n…（更多见插件设置）";
    constexpr std::size_t contentLimit = kMaxTooltipLength - (sizeof(marker) / sizeof(wchar_t) - 1);
    for (const std::wstring& line : lines)
    {
        if (line.size() + 1 > contentLimit - result.size())
        {
            result += marker;
            break;
        }
        result += L'\n';
        result += line;
    }
    return result;
}
} // namespace fxprice
