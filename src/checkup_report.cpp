#include "checkup_report.h"
#include "web/runtime_bridge.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <chrono>
#include <algorithm>
#include <stdexcept>
namespace fs=std::filesystem;
namespace {
std::string escape(const std::string& text){std::string out;for(char c:text){switch(c){case '&':out+="&amp;";break;case '<':out+="&lt;";break;case '>':out+="&gt;";break;case '"':out+="&quot;";break;default:out+=c;}}return out;}
std::string hash(const std::string& value){return runtime::sha256(value);}

void write(const fs::path& path,const std::string& content){std::ofstream f(path,std::ios::binary);f<<content;if(!f)throw std::runtime_error("无法保存报告");}
std::string style(){return "<meta charset='utf-8'><style>body{font:16px system-ui;max-width:1100px;margin:40px auto;color:#12212E;padding:20px}table{border-collapse:collapse;width:100%;margin:20px 0}td,th{border:1px solid #D5DDE5;padding:9px;text-align:left}h1{color:#1D4E79}.stamp{display:inline-block;border:3px double currentColor;padding:14px 22px;font-size:26px;font-weight:700;letter-spacing:4px;transform:rotate(-2deg);color:#A8641C}.stamp.pass{color:#1F6B4F}.stamp.fail{color:#B23A2E}thead{display:table-header-group}@page{size:A4;margin:14mm}.muted{color:#5C6B7A}.report-actions{display:flex;align-items:center;gap:12px;padding:16px;background:#F1F3F6;border-radius:8px}.report-actions a,.report-actions button{font:inherit;padding:10px 16px;border:1px solid #1D4E79;border-radius:6px;color:#1D4E79;text-decoration:none;background:white;cursor:pointer}@media print{button,.report-actions{display:none}body{margin:0}tr{break-inside:avoid}}</style>";}
}
std::string report_directory(long long user_id){fs::path dir=fs::u8path(runtime::data_directory())/"web"/std::to_string(user_id)/"reports";fs::create_directories(dir);return dir.u8string();}

SavedReport save_checkup_report(const checkup::Assessment& a,const Query& q,const checkup::Settings& s,const std::string& provider,const std::string& coverage,long long user_id){
    const auto& m=a.baseline.metrics;std::ostringstream data;data<<std::setprecision(17);
    for(const auto& r:a.baseline.rows)data<<r.date<<','<<r.open<<','<<r.high<<','<<r.low<<','<<r.close<<','<<r.volume<<','<<r.settle<<'\n';
    SavedReport saved;saved.data_hash=hash(data.str());
    saved.id="SC-"+std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count())+"-"+runtime::report_nonce();
    std::ostringstream out;out<<std::setprecision(10)<<style()<<"<title>策略体检报告</title><div class='report-actions'><button onclick='print()'>打印 / 另存为PDF</button><a id='save-html' download='"<<saved.id<<".html'>保存HTML报告</a></div><script>document.getElementById('save-html').href=location.href;</script><h1>策略体检报告</h1><div class='stamp "<<(a.verdict=="通过"?"pass":a.verdict=="不通过"?"fail":"warn")<<"'>"<<escape(a.verdict)<<"</div><p>"<<escape(q.main_code+q.contract_code)<<" · "<<checkup::strategy_name(q.mode)<<" · 引擎 "<<checkup::version<<"</p>";
    out<<"<p>报告编号："<<saved.id<<"（以服务端登记成功为准）</p>";
    out<<"<p>数据源："<<escape(provider)<<"<br>"<<escape(coverage)<<"<br>数据 SHA-256："<<saved.data_hash<<"</p>";
    out<<"<h2>成交与成本假设</h2><p>信号收盘形成，下一根开盘执行；日内策略日盘收盘平仓；期末尝试平仓。涨跌停/无成交量时顺延。手续费为本次输入的固定研究假设。主连未提供换月映射，不能判定换月收益真实性。</p>";
    const auto& c=s.contract;const auto& p=q.parameters;
    out<<"<p>资金 "<<s.capital<<"；手数 "<<s.lots<<"；乘数 "<<c.multiplier<<"；tick "<<c.tick<<"；滑点 "<<s.slippage_ticks<<" tick/边；保证金率 "<<c.margin<<"；涨跌停幅度 "<<c.limit<<"；开/平/平今（元/手 + 成交额比例）："<<c.open.fixed<<"+"<<c.open.rate<<" / "<<c.close.fixed<<"+"<<c.close.rate<<" / "<<c.today.fixed<<"+"<<c.today.rate<<"</p>";
    if(q.mode!=StrategyMode::Bollinger&&q.mode!=StrategyMode::Macd)
        out<<"<p>参数：快/慢="<<p.fast_period<<'/'<<p.slow_period<<"；周期/倍数="<<p.band_period<<'/'<<p.band_width<<"；入/出="<<p.entry_period<<'/'<<p.exit_period<<"；分钟="<<p.bar_minutes<<"；Dual="<<p.dual_up<<'/'<<p.dual_down<<"；RBreaker="<<p.observe<<'/'<<p.reversal<<'/'<<p.breakout<<"</p>";
    if(q.mode==StrategyMode::Bollinger)out<<"<p>BOLL：周期="<<p.boll_period<<"，标准差倍数="<<p.band_width<<"</p>";
    if(q.mode==StrategyMode::Macd)out<<"<p>MACD：快/慢/DEA="<<p.macd_fast<<"/"<<p.macd_slow<<"/"<<p.macd_signal<<"</p>";
    if(q.mode==StrategyMode::Bollinger||q.mode==StrategyMode::Macd){
        out<<"<p>原指标配置：";if(p.add_enabled)out<<p.add_ratio<<"（"<<p.add_ratio*100<<"%）";else out<<"留空，不补仓";
        out<<"。启用时每轮最多补一手，信号形成后下一根开盘执行，补仓独立核算手续费和保证金。</p>";
    }
    out<<"<table><tr><th>体检项</th><th>结论</th><th>证据</th></tr>";
    for(const auto& item:a.checks)out<<"<tr><td>"<<escape(item.name)<<"</td><td>"<<item.status<<"</td><td>"<<escape(item.evidence)<<"</td></tr>";
    out<<"</table><table><tr><th>净利(元)</th><th>年化</th><th>最大回撤(元/%)</th><th>Sharpe / Calmar</th><th>交易 / 胜率</th></tr><tr><td>"<<m.net<<"</td><td>"<<m.annual_return*100<<"%</td><td>"<<m.drawdown<<" / "<<m.drawdown_percent*100<<"%</td><td>"<<m.sharpe<<" / "<<m.calmar<<"</td><td>"<<m.trades<<" / "<<m.win_rate*100<<"%</td></tr></table>";
    out<<"<p>年化波动 "<<m.volatility<<"；Sortino "<<m.sortino<<"；盈亏比 "<<m.payoff<<"；PF "<<m.profit_factor<<"；最大连亏 "<<m.max_losses<<"；平均持仓bar "<<m.average_holding<<"；回撤持续bar "<<m.drawdown_bars<<"；最大保证金 "<<m.max_margin<<"</p>";
    out<<"<h2>权益曲线</h2><svg viewBox='0 0 1000 220' style='width:100%;border:1px solid #ddd'><polyline fill='none' stroke='#1D4E79' stroke-width='2' points='";
    if(!a.baseline.equity.empty()){auto bounds=std::minmax_element(a.baseline.equity.begin(),a.baseline.equity.end());double span=std::max(1.,*bounds.second-*bounds.first);for(size_t i=0;i<a.baseline.equity.size();++i)out<<1000.*i/std::max(size_t(1),a.baseline.equity.size()-1)<<','<<210-200*(a.baseline.equity[i]-*bounds.first)/span<<' ';}out<<"'/></svg>";
    out<<"<h2>参数邻域热力图</h2><table>";for(size_t i=0;i<a.scan.size();++i){if(i%5==0)out<<"<tr>";const auto& v=a.scan[i];out<<"<td style='background:"<<(v.net>0?"#d7f0e2":"#f8dddd")<<"'>"<<v.x<<" × "<<v.y<<"<br>"<<v.net<<"</td>";if(i%5==4)out<<"</tr>";}out<<"</table>";
    out<<"<h2>年度 / 月度收益</h2><p>";for(const auto& y:m.yearly)out<<y.first<<": "<<y.second<<"； ";out<<"</p><p>";for(const auto& y:m.monthly)out<<y.first<<": "<<y.second<<"； ";out<<"</p>";
    out<<"<h2>完整交易明细</h2><table><tr><th>方向 / 手数 / 类型</th><th>开仓信号 / 成交</th><th>平仓信号 / 成交</th><th>开 / 平价格</th><th>毛利 / 手续费 / 滑点成本 / 净利</th></tr>";
    for(const auto& t:a.baseline.trades)out<<"<tr><td>"<<(t.direction>0?"多":"空")<<" / "<<t.lots<<"手 / "<<escape(t.entry_reason)<<"</td><td>"<<escape(t.entry_signal)<<" / "<<escape(t.entry_time)<<"</td><td>"<<escape(t.exit_signal)<<" / "<<escape(t.exit_time)<<"</td><td>"<<t.entry<<" / "<<t.exit<<"</td><td>"<<t.gross<<" / "<<t.commission<<" / "<<t.slippage<<" / "<<t.net<<"</td></tr>";
    out<<"</table><p>"<<escape(a.baseline.notice)<<"</p><p class='muted'>仅用于历史研究与统计，不构成投资建议，不保证未来收益。报告验真仅核对登记内容，不背书盈利能力。</p>";
    saved.payload=out.str();saved.hash=hash(saved.payload);
    const fs::path dir=fs::u8path(report_directory(user_id));saved.path=(dir/fs::u8path(saved.id+".html")).u8string();
    write(fs::u8path(saved.path),saved.payload);write(dir/fs::u8path(saved.id+".sha256"),saved.hash);
    write(dir/fs::u8path(saved.id+".data.csv"),data.str());
    return saved;
}
