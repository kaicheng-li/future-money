#include "core/checkup.h"
#include "data_coverage.h"
#include "strategy_parameters.h"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>
#include <set>
#include <sstream>

namespace checkup {
const std::vector<Contract>& contracts() {
    // Specifications are editable. Fees/margin/limits are research assumptions,
    // not dated exchange or broker fee schedules.
    static const std::vector<Contract> values = {
        {"RB","SHF",10,1},{"HC","SHF",10,1},{"CU","SHF",5,10},
        {"AL","SHF",5,5},{"ZN","SHF",5,5},{"AU","SHF",1000,.02},
        {"AG","SHF",15,1},{"RU","SHF",10,5},{"BU","SHF",10,1},
        {"I","DCE",100,.5},{"J","DCE",100,.5},{"JM","DCE",60,.5},
        {"M","DCE",10,1},{"Y","DCE",10,2},{"P","DCE",10,2},
        {"C","DCE",10,1},{"SR","ZCE",10,1},{"CF","ZCE",5,5},
        {"TA","ZCE",5,2},{"MA","ZCE",10,1}};
    return values;
}
const Contract& contract_for(const std::string& symbol) {
    for (const auto& c: contracts()) if(c.symbol==symbol) return c;
    throw std::runtime_error("该品种没有内置合约参数，请先补充合约元数据");
}
const char* strategy_name(StrategyMode mode) {
    static const char* names[]={"BOLL","MACD","双均线","布林均值回归","海龟","菲阿里四价","Dual Thrust","R-Breaker","ATR通道","动量","RSI反转","双均线+ATR止损"};
    return names[static_cast<int>(mode)];
}
namespace {
bool intraday(StrategyMode m) {return m==StrategyMode::Fieri||m==StrategyMode::DualThrust||m==StrategyMode::RBreaker;}
double mean(const std::vector<Candle>& r,size_t i,int n) {
    if(n<2 || i+1<static_cast<size_t>(n)) return 0;
    double v=0;for(size_t j=i+1-n;j<=i;++j)v+=r[j].close;return v/n;
}
std::vector<int> signals(const std::vector<Candle>& r,const Query& q) {
    std::vector<int> targets(r.size());
    int position=0;bool added=false;double fast=0,slow=0,dea=0,entry=0,hi=0,lo=0;
    const auto& p=q.parameters;
    const bool intra=intraday(q.mode);
    for(size_t i=0;i<r.size();++i) {
        const auto& b=r[i];
        if(intra && (!i||b.date.substr(0,10)!=r[i-1].date.substr(0,10))) {position=0;hi=b.open;lo=b.open;entry=b.open;}
        hi=std::max(hi,b.high);lo=std::min(lo,b.low);
        const bool active=q.start_date.empty() || candle_date_key(b.date)>=q.start_date;
        const double alpha12=2./(p.macd_fast+1),alpha26=2./(p.macd_slow+1);
        fast=i?fast+alpha12*(b.close-fast):b.close;slow=i?slow+alpha26*(b.close-slow):b.close;
        const double diff=fast-slow;dea=i?dea+2./(p.macd_signal+1)*(diff-dea):diff;
        if(!active)continue; // Warm-up never creates a position.
        const double mid=mean(r,i,p.band_period);
        double atr=0;
        if(i>=static_cast<size_t>(p.band_period)) {
            for(size_t j=i+1-p.band_period;j<=i;++j)
                atr+=std::max(r[j].high-r[j].low,std::max(std::abs(r[j].high-r[j-1].close),std::abs(r[j].low-r[j-1].close)));
            atr/=p.band_period;
        }
        const int before=position;
        double signal_entry=b.close;
        bool add_region=true;
        switch(q.mode) {
        case StrategyMode::Macd:position=diff>dea?1:(diff<dea?-1:position);break;
        case StrategyMode::DualMovingAverage:case StrategyMode::MovingAverageAtr: {
            if(i+1<static_cast<size_t>(p.slow_period))break;
            double spread=mean(r,i,p.fast_period)-mean(r,i,p.slow_period);
            position=spread>0?1:(spread<0?-1:position);
            if(q.mode==StrategyMode::MovingAverageAtr && before && atr>0 &&
               ((before>0&&b.close<entry-p.band_width*atr)||(before<0&&b.close>entry+p.band_width*atr)))position=0;
            break;}
        case StrategyMode::Bollinger:case StrategyMode::BollingerReversion: {
            const int n=q.mode==StrategyMode::Bollinger?p.boll_period:p.band_period;
            const double m=mean(r,i,n);if(!m)break;
            double sd=0;for(size_t j=i+1-n;j<=i;++j)sd+=(r[j].close-m)*(r[j].close-m);
            sd=std::sqrt(sd/(q.mode==StrategyMode::Bollinger?n-1:n));const double width=p.band_width;
            if(q.mode==StrategyMode::Bollinger) {
                signal_entry=b.close>m+width*sd?m+width*sd:m-width*sd;
                add_region=(position>0&&b.close>m+width*sd)||(position<0&&b.close<m-width*sd);
                if(b.close>m+width*sd)position=1;else if(b.close<m-width*sd)position=-1;
                else if((position>0&&b.close<=m)||(position<0&&b.close>=m))position=0;
            } else if((position>0&&b.close>=m)||(position<0&&b.close<=m))position=0;
            else if(!position)position=b.close<m-width*sd?1:(b.close>m+width*sd?-1:0);
            break;}
        case StrategyMode::Turtle: {
            if(i<static_cast<size_t>(p.entry_period))break;
            double h=r[i-1].high,l=r[i-1].low,eh=h,el=l;
            for(size_t j=i-p.entry_period;j<i;++j){h=std::max(h,r[j].high);l=std::min(l,r[j].low);}
            for(size_t j=i-p.exit_period;j<i;++j){eh=std::max(eh,r[j].high);el=std::min(el,r[j].low);}
            if(position>0&&b.close<el)position=0;else if(position<0&&b.close>eh)position=0;
            else if(!position)position=b.close>h?1:(b.close<l?-1:0);break;}
        case StrategyMode::AtrChannel:if(atr>0)position=b.close>mid+p.band_width*atr?1:(b.close<mid-p.band_width*atr?-1:position);break;
        case StrategyMode::Momentum:if(i>=static_cast<size_t>(p.entry_period))position=b.close>r[i-p.entry_period].close?1:-1;break;
        case StrategyMode::RsiReversion: {
            if(i<static_cast<size_t>(p.band_period))break;
            double up=0,down=0;for(size_t j=i+1-p.band_period;j<=i;++j){double d=r[j].close-r[j-1].close;up+=std::max(0.,d);down+=std::max(0.,-d);}
            double rsi=up+down?100*up/(up+down):50;
            if((position>0&&rsi>=50)||(position<0&&rsi<=50))position=0;
            else if(!position)position=rsi<30?1:(rsi>70?-1:0);break;}
        default: {
            if(b.previous_high<=0||b.previous_low<=0||b.previous_close<=0)break;
            double upper=b.previous_high,lower=b.previous_low;
            if(q.mode==StrategyMode::DualThrust) {
                double range=std::max(b.previous_high-b.previous_close,b.previous_close-b.previous_low);
                upper=entry+p.dual_up*range;lower=entry-p.dual_down*range;
            } else if(q.mode==StrategyMode::RBreaker) {
                double ss=b.previous_high+p.observe*(b.previous_close-b.previous_low),bs=b.previous_low-p.observe*(b.previous_high-b.previous_close);
                upper=ss+p.breakout*(ss-bs);lower=bs-p.breakout*(ss-bs);
                double se=(1+p.reversal)/2*(b.previous_high+b.previous_low)-p.reversal*b.previous_low;
                double be=(1+p.reversal)/2*(b.previous_high+b.previous_low)-p.reversal*b.previous_high;
                if(position>0&&hi>ss&&b.close<se){position=-1;break;}
                if(position<0&&lo<bs&&b.close>be){position=1;break;}
            }
            if(q.mode!=StrategyMode::Fieri||!position) {if(b.close>upper)position=1;else if(b.close<lower)position=-1;}
            break;}
        }
        if(!intra && position!=before){entry=signal_entry;added=false;}
        if((q.mode==StrategyMode::Bollinger||q.mode==StrategyMode::Macd) && p.add_enabled &&
           position!=0 && position==before && !added && add_region) {
            const double threshold=entry*(1+(position>0?p.add_ratio:-p.add_ratio));
            if(q.mode==StrategyMode::Bollinger)
                added=position>0?b.close>threshold:b.close<threshold;
            else added=position>0?b.close>=threshold:b.close<=threshold;
        }
        targets[i]=position*(added?2:1);
    }
    return targets;
}
double fee(Fee f,double price,const Settings& s,int lots=0){return (f.fixed+price*s.contract.multiplier*f.rate)*(lots?lots:s.lots);}
}

Result backtest(const std::vector<Candle>& input,const Query& q,const Settings& s) {
    if(input.empty())throw std::runtime_error("没有行情");
    const auto& c=s.contract;
    if(s.capital<=0||s.lots<1||c.multiplier<=0||c.tick<=0||c.margin<=0||c.margin>1||c.limit<=0||s.slippage_ticks<0)
        throw std::runtime_error("合约参数、初始资金或滑点无效");
    const auto& p=q.parameters;
    if(p.fast_period<2||p.slow_period<=p.fast_period||p.band_period<2||p.entry_period<2||p.exit_period<2||
       (q.mode==StrategyMode::Turtle&&p.exit_period>p.entry_period)||p.band_width<=0)
        throw std::runtime_error("策略周期/倍数无效");
    validate_strategy_parameters(q.mode, p);
    auto targets=signals(input,q);
    Result result;double cash=s.capital;int pos=0;
    struct Leg { Trade trade; double raw_entry=0, entry_fee=0; size_t index=0; };
    std::vector<Leg> legs;
    const double slip=s.slippage_ticks*c.tick;
    auto held_lots=[&](){int lots=0;for(const auto& l:legs)lots+=l.trade.lots;return lots;};
    auto equity_at=[&](double price){double eq=cash;for(const auto& l:legs)eq+=(price-l.trade.entry)*c.multiplier*l.trade.lots*l.trade.direction;return eq;};
    auto fill=[&](size_t i,int desired,double price,const std::string& reason) {
        const int wanted=desired>0?1:(desired<0?-1:0);
        const int quantity=wanted?s.lots+(std::abs(desired)>1&&wanted==pos&&!legs.empty()?1:0):0;
        if(wanted==pos&&quantity==held_lots())return;
        const auto& b=input[i];
        if(price<=0||b.volume<=0)return;
        const int direction=wanted==pos?(quantity>held_lots()?pos:-pos):(wanted?wanted:-pos);
        double reference=b.previous_close>0?b.previous_close:(i?input[i-1].settle:0);
        if(reference<=0&&i)reference=input[i-1].close;
        if(reference>0 && ((direction>0&&b.low>=reference*(1+c.limit)-c.tick*.5)||
                          (direction<0&&b.high<=reference*(1-c.limit)+c.tick*.5)))return;
        const double executed=(direction>0?std::ceil((price+slip)/c.tick):std::floor((price-slip)/c.tick))*c.tick;
        if(pos && wanted!=pos) {
            for(auto& leg:legs) {
                auto& trade=leg.trade;const double units=c.multiplier*trade.lots;
                trade.exit_time=b.date;trade.exit_signal=i?input[i-1].date:b.date;trade.exit=executed;trade.reason=reason;
                const bool today=candle_date_key(trade.entry_time)==candle_date_key(b.date);
                const double exit_fee=fee(today?c.today:c.close,executed,s,trade.lots);
                trade.gross=(price-leg.raw_entry)*units*pos;
                trade.slippage=((trade.entry-leg.raw_entry)*pos+(price-executed)*pos)*units;
                trade.commission=leg.entry_fee+exit_fee;trade.net=(executed-trade.entry)*units*pos-trade.commission;
                trade.holding_bars=i-leg.index;cash+=(executed-trade.entry)*units*pos-exit_fee;
                result.trades.push_back(trade);
            }
            legs.clear();pos=0;
        }
        if(wanted && quantity>held_lots()) {
            const int lots=quantity-held_lots();
            const double commission=fee(c.open,executed,s,lots),margin=executed*c.multiplier*lots*c.margin;
            const double total_margin=price*c.multiplier*held_lots()*c.margin+margin;
            if(total_margin+commission>equity_at(price)){result.notice="部分开仓/补仓因保证金不足未成交";return;}
            Leg leg;leg.trade.direction=wanted;leg.trade.lots=lots;leg.trade.entry=executed;leg.trade.entry_time=b.date;
            leg.trade.entry_signal=i?input[i-1].date:b.date;leg.trade.margin=margin;
            leg.trade.entry_reason=legs.empty()?"开仓":"补一手";
            leg.raw_entry=price;leg.entry_fee=commission;leg.index=i;cash-=commission;pos=wanted;legs.push_back(leg);
        }
    };
    for(size_t i=0;i<input.size();++i) {
        if(!q.start_date.empty()&&candle_date_key(input[i].date)<q.start_date)continue;
        if(!q.end_date.empty()&&candle_date_key(input[i].date)>q.end_date)break;
        if(i) {
            int desired=targets[i-1];
            if(intraday(q.mode)&&candle_date_key(input[i].date)!=candle_date_key(input[i-1].date))desired=0;
            fill(i,desired,input[i].open,"signal");
        }
        const bool sample_end=i+1==input.size()||(!q.end_date.empty()&&candle_date_key(input[i+1].date)>q.end_date);
        const bool day_end=sample_end||candle_date_key(input[i].date)!=candle_date_key(input[i+1].date);
        if(intraday(q.mode)&&day_end)fill(i,0,input[i].close,"session_close");
        if(sample_end)fill(i,0,input[i].close,"sample_end");
        result.rows.push_back(input[i]);
        result.equity.push_back(equity_at(input[i].close));
        result.margin.push_back(input[i].close*c.multiplier*held_lots()*c.margin);
    }
    if(pos){result.valid=false;result.notice+="；期末持仓因停牌/涨跌停未能平仓，权益含浮盈亏";}
    calculate_metrics(result,s.capital);return result;
}

void calculate_metrics(Result& r,double capital) {
    auto& m=r.metrics;if(r.equity.empty())return;
    double peak=capital,last=capital,wins=0,losses=0;size_t losing=0,underwater=0;
    std::map<std::string,double> daily;
    for(size_t i=0;i<r.equity.size();++i) {
        const double eq=r.equity[i],pnl=eq-last;const std::string date=candle_date_key(r.rows[i].date);
        m.yearly[date.substr(0,4)]+=pnl;m.monthly[date.substr(0,6)]+=pnl;daily[date]=eq;
        peak=std::max(peak,eq);r.drawdown.push_back(eq-peak);m.drawdown=std::min(m.drawdown,eq-peak);
        m.drawdown_percent=std::max(m.drawdown_percent,peak>0?(peak-eq)/peak:0);
        underwater=eq<peak?underwater+1:0;m.drawdown_bars=std::max(m.drawdown_bars,underwater);
        m.max_margin=std::max(m.max_margin,r.margin[i]);last=eq;
    }
    std::vector<double> returns;last=capital;
    for(const auto& d:daily){returns.push_back(last>0?d.second/last-1:0);last=d.second;}
    double avg=std::accumulate(returns.begin(),returns.end(),0.)/returns.size(),variance=0,down=0;
    for(double v:returns){variance+=(v-avg)*(v-avg);down+=std::min(0.,v)*std::min(0.,v);}
    m.volatility=std::sqrt(variance/returns.size()*252);
    m.sharpe=m.volatility?avg*252/m.volatility:0;m.sortino=down?avg*std::sqrt(252.)/std::sqrt(down/returns.size()):0;
    m.net=r.equity.back()-capital;m.annual_return=r.equity.back()>0?std::pow(r.equity.back()/capital,252./daily.size())-1:-1;
    m.calmar=m.drawdown_percent?m.annual_return/m.drawdown_percent:0;m.trades=r.trades.size();
    size_t winning=0;
    for(const auto& t:r.trades){m.average_holding+=t.holding_bars;if(t.net>0){wins+=t.net;++winning;losing=0;}else if(t.net<0){losses-=t.net;++losing;}else losing=0;m.max_losses=std::max(m.max_losses,losing);}
    if(m.trades){m.win_rate=double(winning)/m.trades;m.average_holding/=m.trades;}
    m.profit_factor=losses?wins/losses:(wins?1e9:0);
    const size_t loss_count=std::count_if(r.trades.begin(),r.trades.end(),[](const Trade& t){return t.net<0;});
    m.payoff=winning&&loss_count?(wins/winning)/(losses/loss_count):0;
}

Assessment assess(const std::vector<Candle>& rows,const Query& q,const Settings& s) {
    Assessment a;a.baseline=backtest(rows,q,s);
    auto add=[&](std::string name,bool pass,std::string evidence){a.checks.push_back({name,pass?"通过":"警告",evidence});};
    std::ostringstream costs;bool cost_ok=false;
    for(int k=0;k<=3;++k){auto stress=s;stress.slippage_ticks*=k;stress.contract.open.fixed*=k;stress.contract.open.rate*=k;stress.contract.close.fixed*=k;stress.contract.close.rate*=k;stress.contract.today.fixed*=k;stress.contract.today.rate*=k;
        auto r=backtest(rows,q,stress);costs<<k<<"倍净利="<<r.metrics.net<<" PF="<<r.metrics.profit_factor<<"; ";if(k==2)cost_ok=a.baseline.metrics.net>0&&r.metrics.profit_factor>=1.1;}
    add("成本压力",cost_ok,costs.str());
    int positive=0;
    for(double x:{.8,.9,1.,1.1,1.2})for(double y:{.8,.9,1.,1.1,1.2}) {
        auto variant=q;
        if(q.mode==StrategyMode::Bollinger){variant.parameters.boll_period=std::max(2,int(q.parameters.boll_period*x));variant.parameters.band_width*=y;}
        else if(q.mode==StrategyMode::Macd){variant.parameters.macd_fast=std::max(2,int(q.parameters.macd_fast*x));variant.parameters.macd_slow=std::max(variant.parameters.macd_fast+1,int(q.parameters.macd_slow*y));}
        else if(q.mode==StrategyMode::DualMovingAverage||q.mode==StrategyMode::MovingAverageAtr){variant.parameters.fast_period=std::max(2,int(q.parameters.fast_period*x));variant.parameters.slow_period=std::max(variant.parameters.fast_period+1,int(q.parameters.slow_period*y));}
        else if(q.mode==StrategyMode::Turtle){variant.parameters.entry_period=std::max(2,int(q.parameters.entry_period*x));variant.parameters.exit_period=std::max(2,std::min(variant.parameters.entry_period,int(q.parameters.exit_period*y)));}
        else if(q.mode==StrategyMode::DualThrust){variant.parameters.dual_up*=x;variant.parameters.dual_down*=y;}
        else if(q.mode==StrategyMode::RBreaker){variant.parameters.observe*=x;variant.parameters.breakout*=y;}
        else {variant.parameters.band_period=std::max(2,int(q.parameters.band_period*x));variant.parameters.band_width*=y;variant.parameters.entry_period=std::max(2,int(q.parameters.entry_period*x));}
        auto r=backtest(rows,variant,s);positive+=r.metrics.net>0;a.scan.push_back({x,y,r.metrics.net});
    }
    const bool parameterized=q.mode!=StrategyMode::Fieri;
    add("参数邻域",parameterized&&positive>=15,parameterized?std::to_string(positive)+"/25 组合盈利，参数缩放 80%–120%":"固定规则模板，无可扫描的信号参数，不能判定稳定性");
    Query train=q,test=q;size_t start=0;while(start<rows.size()&&candle_date_key(rows[start].date)<q.start_date)++start;
    bool oos=false;
    if(rows.size()>start+10){size_t cut=start+(rows.size()-start)*7/10;while(cut+1<rows.size()&&candle_date_key(rows[cut].date)==candle_date_key(rows[cut-1].date))++cut;
        train.end_date=candle_date_key(rows[cut-1].date);test.start_date=candle_date_key(rows[cut].date);
        auto left=rows;left.resize(cut);auto ri=backtest(left,train,s),ro=backtest(rows,test,s);
        oos=ro.metrics.net>0&&ro.metrics.sharpe>=ri.metrics.sharpe*.5;
        add("样本内外",oos,"前70%净利="+std::to_string(ri.metrics.net)+"，后30%净利="+std::to_string(ro.metrics.net));
    }else add("样本内外",false,"样本不足，无法拆分");
    size_t profitable=0;for(const auto& y:a.baseline.metrics.yearly)profitable+=y.second>0;
    add("分年度",a.baseline.metrics.yearly.size()>=2&&profitable>=a.baseline.metrics.yearly.size()*.6,std::to_string(profitable)+"/"+std::to_string(a.baseline.metrics.yearly.size())+" 年盈利；不足2年不作稳定性结论");
    std::vector<double> pnl;for(const auto& t:a.baseline.trades)pnl.push_back(t.net);std::sort(pnl.rbegin(),pnl.rend());
    double top=0;const size_t count=(pnl.size()+19)/20;for(size_t i=0;i<count;++i)top+=pnl[i];
    const double concentration=a.baseline.metrics.net>0?top/a.baseline.metrics.net:1e9;
    add("盈利集中度",pnl.size()>=40&&concentration<=.5,"前5%交易贡献="+std::to_string(concentration*100)+"%；交易数="+std::to_string(pnl.size()));
    double benchmark=0,benchmark_dd=0,peak=s.capital;
    if(!a.baseline.rows.empty()){const double entry=a.baseline.rows.front().open;for(const auto& b:a.baseline.rows){double eq=s.capital+(b.close-entry)*s.contract.multiplier*s.lots;peak=std::max(peak,eq);benchmark_dd=std::min(benchmark_dd,eq-peak);}
        const double exit=a.baseline.rows.back().close;benchmark=(exit-entry)*s.contract.multiplier*s.lots-fee(s.contract.open,entry,s)-fee(s.contract.close,exit,s)-2*s.slippage_ticks*s.contract.tick*s.contract.multiplier*s.lots;}
    add("基准对比",a.baseline.metrics.net>benchmark&&std::abs(a.baseline.metrics.drawdown)<=std::abs(benchmark_dd)*1.5,"买入持有净利="+std::to_string(benchmark)+"，最大回撤="+std::to_string(benchmark_dd));
    size_t warnings=0;for(const auto& c:a.checks)warnings+=c.status!="通过";
    a.verdict=!cost_ok||!oos||!a.baseline.valid?"不通过":(warnings>=2?"需谨慎":"通过");return a;
}
}
