#include <pybind11/pybind11.h>
#include <pybind11/stl.h>
#include "core/checkup.h"
#include "strategy_parameters.h"
#include "data.h"
#include "checkup_report.h"
#include <algorithm>
#include <cmath>
namespace py=pybind11;
using namespace py::literals;
namespace {
const char* keys[]={"boll","macd","dual-ma","boll-reversion","turtle","fieri","dual-thrust","r-breaker","atr-channel","momentum","rsi","ma-atr"};
const char* descriptions[]={"突破布林通道入场，回到中轨退出，可按指标比例补一手。","MACD方向切换，支持快/慢/DEA周期与补仓比例。","快慢均线交叉形成多空方向。","偏离布林带后入场，回归中轨退出。","突破历史高低点入场，短周期通道退出。","突破昨日高低点，日盘收盘退出。","以昨日区间和开盘价计算突破阈值。","结合观察、反转与突破价位交易。","价格突破均值的ATR通道。","比较当前价格与历史价格的动量方向。","RSI超买超卖反转，回到中性区退出。","均线信号结合ATR止损。"};
template<class T>T get(const py::dict& d,const char* key,T fallback){return d.contains(key)?d[key].cast<T>():fallback;}
py::dict contract(const checkup::Contract& c){return py::dict("symbol"_a=c.symbol,"exchange"_a=c.exchange,"multiplier"_a=c.multiplier,"tick"_a=c.tick,"margin"_a=c.margin,"limit"_a=c.limit,"fee_open_fixed"_a=c.open.fixed,"fee_open_rate"_a=c.open.rate,"fee_close_fixed"_a=c.close.fixed,"fee_close_rate"_a=c.close.rate,"fee_today_fixed"_a=c.today.fixed,"fee_today_rate"_a=c.today.rate);}
}
PYBIND11_MODULE(_checkup,m){
    m.attr("version")=checkup::version;
    m.def("catalog",[]{py::list strategies,contracts;
        for(int i=0;i<12;++i){auto mode=static_cast<StrategyMode>(i);py::list params;int slot=0;for(const auto& field:parameter_fields(mode)){if(field.label)params.append(py::dict("key"_a=slot,"label"_a=std::wstring(field.label),"default"_a=std::wstring(field.initial)));++slot;}
            strategies.append(py::dict("key"_a=keys[i],"mode"_a=i,"name"_a=checkup::strategy_name(mode),"group"_a=(i<2?"原版策略":"扩展策略"),"description"_a=descriptions[i],"params"_a=params,"intraday"_a=(i>=5&&i<=7)));}
        for(const auto& c:checkup::contracts())contracts.append(contract(c));return py::dict("strategies"_a=strategies,"contracts"_a=contracts);});
    m.def("run",[](const py::dict& request,const py::dict& overrides,bool full,long long user_id){
        if(user_id<=0)throw std::runtime_error("缺少报告所属账户");
        Query q;int mode=get(request,"mode",0);if(mode<0||mode>=12)throw std::runtime_error("策略不存在");q.mode=static_cast<StrategyMode>(mode);
        q.main_code=get(request,"symbol",std::string("RB"));q.contract_code=get(request,"contract",std::string());q.exchange=get(request,"exchange",std::string("上期所"));
        q.start_date=get(request,"start",std::string());q.end_date=get(request,"end",std::string());for(auto* v:{&q.start_date,&q.end_date})v->erase(std::remove(v->begin(),v->end(),'-'),v->end());
        std::array<std::string,4> values;auto fields=parameter_fields(q.mode);for(size_t i=0;i<4;++i)values[i]=py::cast(std::wstring(fields[i].initial)).cast<std::string>();
        if(request.contains("params")){auto supplied=request["params"].cast<std::vector<std::string>>();if(supplied.size()!=4)throw std::runtime_error("策略参数须包含4个字段");std::copy(supplied.begin(),supplied.end(),values.begin());}
        q.parameters=parse_strategy_parameters(q.mode,values);
        checkup::Settings s;s.contract=checkup::contract_for(q.main_code);auto& c=s.contract;
        #define COST(field) c.field=get(overrides,#field,c.field)
        COST(multiplier);COST(tick);COST(margin);COST(limit);
        #undef COST
        c.open={get(overrides,"fee_open_fixed",c.open.fixed),get(overrides,"fee_open_rate",c.open.rate)};c.close={get(overrides,"fee_close_fixed",c.close.fixed),get(overrides,"fee_close_rate",c.close.rate)};c.today={get(overrides,"fee_today_fixed",c.today.fixed),get(overrides,"fee_today_rate",c.today.rate)};
        s.capital=get(overrides,"capital",s.capital);s.lots=get(overrides,"lots",s.lots);s.slippage_ticks=get(overrides,"slippage_ticks",q.parameters.slippage);
        std::vector<Candle> rows;DataCoverage coverage;
        checkup::Assessment a;SavedReport report;
        {py::gil_scoped_release release;
            rows=DataProvider{}.fetch(q,&coverage);
            if(full)a=checkup::assess(rows,q,s);else{a.baseline=checkup::backtest(rows,q,s);a.verdict="基础回测（未体检）";}
            if(q.contract_code.empty()||coverage.limited){if(a.verdict=="通过")a.verdict="需谨慎";a.baseline.notice+="；数据范围不完整或主连缺少换月映射，不能给出通过结论";}
            if(full)report=save_checkup_report(a,q,s,coverage.source,coverage.message,user_id);
        }
        const auto& r=a.baseline;const auto& v=r.metrics;py::dict metrics;
        #define METRIC(field) metrics[#field]=v.field
        METRIC(net);METRIC(annual_return);METRIC(volatility);METRIC(sharpe);METRIC(sortino);METRIC(calmar);METRIC(drawdown);METRIC(drawdown_percent);METRIC(win_rate);METRIC(payoff);METRIC(profit_factor);METRIC(average_holding);METRIC(max_margin);METRIC(trades);METRIC(max_losses);METRIC(drawdown_bars);METRIC(yearly);METRIC(monthly);
        #undef METRIC
        py::list checks,scan,trades,dates;for(const auto& x:a.checks)checks.append(py::dict("name"_a=x.name,"status"_a=x.status,"evidence"_a=x.evidence));for(const auto& x:a.scan)scan.append(py::dict("x"_a=x.x,"y"_a=x.y,"net"_a=x.net));
        for(const auto& t:r.trades)trades.append(py::dict("direction"_a=t.direction,"lots"_a=t.lots,"entry_time"_a=t.entry_time,"exit_time"_a=t.exit_time,"entry"_a=t.entry,"exit"_a=t.exit,"commission"_a=t.commission,"slippage"_a=t.slippage,"net"_a=t.net,"holding_bars"_a=t.holding_bars,"entry_reason"_a=t.entry_reason));
        for(const auto& row:r.rows)dates.append(row.date);
        return py::dict("metrics"_a=metrics,"verdict"_a=a.verdict,"checks"_a=checks,"scan"_a=scan,"trades"_a=trades,"dates"_a=dates,"equity"_a=r.equity,"drawdown"_a=r.drawdown,"provider"_a=coverage.source,"coverage"_a=coverage.message,"notice"_a=r.notice,"limited"_a=coverage.limited,"valid"_a=r.valid,"report"_a=py::dict("id"_a=report.id,"path"_a=report.path,"payload"_a=report.payload,"hash"_a=report.hash),"engine"_a=checkup::version);
    },py::arg("query"),py::arg("costs"),py::arg("full"),py::arg("user_id"));
}

