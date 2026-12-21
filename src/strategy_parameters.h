#pragma once

#include "model.h"

#include <array>
#include <cmath>
#include <stdexcept>

struct ParameterField { const wchar_t* label; const wchar_t* initial; };
using ParameterFields = std::array<ParameterField, 4>;

inline ParameterFields parameter_fields(StrategyMode mode) {
    switch (mode) {
    case StrategyMode::AtrChannel: return {{{L"ATR周期(日)", L"20"}, {L"ATR倍数", L"2"}, {nullptr, L""}, {L"成交滑点(tick)", L"0"}}};
    case StrategyMode::Momentum: return {{{L"动量周期(日)", L"20"}, {nullptr, L""}, {nullptr, L""}, {L"成交滑点(tick)", L"0"}}};
    case StrategyMode::RsiReversion: return {{{L"RSI周期(日)", L"14"}, {nullptr, L""}, {nullptr, L""}, {L"成交滑点(tick)", L"0"}}};
    case StrategyMode::MovingAverageAtr: return {{{L"快线周期(日)", L"10"}, {L"慢线周期(日)", L"30"}, {L"ATR倍数(20日)", L"2"}, {L"成交滑点(tick)", L"0"}}};
    case StrategyMode::Bollinger: return {{{L"BOLL指标（补仓比例）", L""}, {L"布林周期(日)", L"26"}, {L"标准差倍数", L"2"}, {L"成交滑点(tick)", L"0"}}};
    case StrategyMode::Macd: return {{{L"MACD指标（补仓比例）", L""}, {L"快线周期", L"12"}, {L"慢线周期", L"26"}, {L"DEA周期", L"9"}}};
    case StrategyMode::DualMovingAverage: return {{{L"快线周期(日)", L"10"}, {L"慢线周期(日)", L"30"}, {nullptr, L""}, {L"成交滑点(tick)", L"0"}}};
    case StrategyMode::BollingerReversion: return {{{L"均线周期(日)", L"20"}, {L"标准差倍数", L"2"}, {nullptr, L""}, {L"成交滑点(tick)", L"0"}}};
    case StrategyMode::Turtle: return {{{L"入场周期(日)", L"20"}, {L"离场周期(日)", L"10"}, {nullptr, L""}, {L"成交滑点(tick)", L"0"}}};
    case StrategyMode::Fieri: return {{{L"K线周期(分)", L"5"}, {nullptr, L""}, {nullptr, L""}, {L"成交滑点(tick)", L"0"}}};
    case StrategyMode::DualThrust: return {{{L"上轨系数K1", L"0.7"}, {L"下轨系数K2", L"0.7"}, {L"K线周期(分)", L"5"}, {L"成交滑点(tick)", L"0"}}};
    case StrategyMode::RBreaker: return {{{L"观察系数", L"0.35"}, {L"反转系数", L"0.07"}, {L"突破系数", L"0.25"}, {L"成交滑点(tick)", L"0"}}};
    }
    throw std::runtime_error("未知策略");
}

inline void validate_strategy_parameters(StrategyMode mode, const StrategyParameters& p) {
    const auto period = [](int value) { return value >= 2 && value <= 1000; };
    const auto positive = [](double value) { return std::isfinite(value) && value > 0 && value <= 100; };
    if (!std::isfinite(p.add_ratio)) throw std::runtime_error("补仓比例必须是有限数值；留空表示不补仓");
    if (mode == StrategyMode::Bollinger && (!period(p.boll_period) || !positive(p.band_width)))
        throw std::runtime_error("布林周期须为2–1000的整数，标准差倍数须大于0且不超过100");
    if (mode == StrategyMode::Macd && (!period(p.macd_fast) || !period(p.macd_slow) || !period(p.macd_signal) || p.macd_fast >= p.macd_slow))
        throw std::runtime_error("MACD周期须为2–1000的整数，快线须小于慢线");
    if (!std::isfinite(p.slippage) || p.slippage < 0) throw std::runtime_error("成交滑点必须为非负有限数值（价格点数）");
    if (mode == StrategyMode::DualMovingAverage && (!period(p.fast_period) || !period(p.slow_period) || p.fast_period >= p.slow_period))
        throw std::runtime_error("快慢均线周期须为 2–1000 的整数，且快线小于慢线");
    if (mode == StrategyMode::BollingerReversion && (!period(p.band_period) || !positive(p.band_width)))
        throw std::runtime_error("布林周期须为 2–1000 的整数，标准差倍数须大于 0 且不超过 100");
    if (mode == StrategyMode::Turtle && (!period(p.entry_period) || !period(p.exit_period) || p.exit_period > p.entry_period))
        throw std::runtime_error("海龟周期须为 2–1000 的整数，离场周期不得大于入场周期");
    if ((mode == StrategyMode::Fieri || mode == StrategyMode::DualThrust) &&
        p.bar_minutes != 1 && p.bar_minutes != 5 && p.bar_minutes != 15 && p.bar_minutes != 30 && p.bar_minutes != 60)
        throw std::runtime_error("K线周期仅支持 1、5、15、30、60 分钟");
    if (mode == StrategyMode::DualThrust && (!positive(p.dual_up) || !positive(p.dual_down)))
        throw std::runtime_error("上下轨系数须大于 0 且不超过 100");
    if (mode == StrategyMode::RBreaker && (!positive(p.observe) || !positive(p.reversal) || !positive(p.breakout)))
        throw std::runtime_error("观察、反转、突破系数须大于 0 且不超过 100");
}

inline StrategyParameters parse_strategy_parameters(StrategyMode mode, const std::array<std::string, 4>& text) {
    StrategyParameters p;
    const auto number = [&](size_t index) {
        size_t end = 0;
        double value;
        try { value = std::stod(text[index], &end); }
        catch (...) { throw std::runtime_error("请填写完整的数字参数"); }
        if (!std::isfinite(value) || text[index].find_first_not_of(" \t\r\n", end) != std::string::npos)
            throw std::runtime_error("参数必须是有限数值，不能包含其他字符");
        return value;
    };
    const auto integer = [&](size_t index) {
        const double value = number(index);
        if (value != std::floor(value) || value < 1 || value > 1000) throw std::runtime_error("周期必须为 1–1000 的整数");
        return static_cast<int>(value);
    };
    if (mode == StrategyMode::Bollinger || mode == StrategyMode::Macd) {
        p.add_enabled = text[0].find_first_not_of(" \t\r\n") != std::string::npos;
        if (p.add_enabled) p.add_ratio = number(0);
        if (mode == StrategyMode::Bollinger) { p.boll_period = integer(1); p.band_width = number(2); p.slippage = number(3); }
        else { p.macd_fast = integer(1); p.macd_slow = integer(2); p.macd_signal = integer(3); }
        validate_strategy_parameters(mode, p);
        return p;
    }
    p.slippage = number(3);
    switch (mode) {
    case StrategyMode::AtrChannel: p.band_period = integer(0); p.band_width = number(1); break;
    case StrategyMode::Momentum: p.entry_period = integer(0); break;
    case StrategyMode::RsiReversion: p.band_period = integer(0); break;
    case StrategyMode::MovingAverageAtr: p.fast_period = integer(0); p.slow_period = integer(1); p.band_width = number(2); break;
    case StrategyMode::DualMovingAverage: p.fast_period = integer(0); p.slow_period = integer(1); break;
    case StrategyMode::BollingerReversion: p.band_period = integer(0); p.band_width = number(1); break;
    case StrategyMode::Turtle: p.entry_period = integer(0); p.exit_period = integer(1); break;
    case StrategyMode::Fieri: p.bar_minutes = integer(0); break;
    case StrategyMode::DualThrust: p.dual_up = number(0); p.dual_down = number(1); p.bar_minutes = integer(2); break;
    case StrategyMode::RBreaker: p.observe = number(0); p.reversal = number(1); p.breakout = number(2); break;
    default: break;
    }
    validate_strategy_parameters(mode, p);
    return p;
}
