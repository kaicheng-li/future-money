import {state} from "../store.js";
import {route} from "../router.js";
import {api} from "../api.js";
import {chartHTML} from "../charts.js";
import {$,esc,fmt,pct,sign,link,stamp,metrics,checks,tradeTable,empty,title,strategyFor,costsHTML,reportRows,accountSummary} from "../components.js";
export function home(){let last=state.history[0];return title('研究工作台','先过体检，再上资金。把历史结果、成本假设与风险证据放在同一处。',link('strategies','新建研究','primary'))+`<div class="grid two"><section class="panel"><div class="panel-head"><h2>最近报告</h2>${link('reports','全部报告')}</div>${reportRows(state.reports.slice(0,3))}</section><section class="panel"><h2>账户与额度</h2>${accountSummary()}<button data-action="account">查看套餐 / 刷新额度</button><hr class="divider"><h3>最近数据状态</h3><p class="muted">${esc(last?.provider||'尚未取数')}</p><p class="source-line">${esc(last?.coverage||'运行一次回测后显示实际行情覆盖范围。')}</p></section></div>`;}
