import {state} from "../store.js";
import {route} from "../router.js";
import {api} from "../api.js";
import {chartHTML} from "../charts.js";
import {$,esc,fmt,pct,sign,link,stamp,metrics,checks,tradeTable,empty,title,strategyFor,costsHTML,reportRows,accountSummary} from "../components.js";
export function strategies(){return title('策略库','12 个策略模板。周期和指标比例由你配置，成交与成本采用同一引擎。')+['原版策略','扩展策略'].map(group=>`<h2>${group}</h2><div class="grid cards">${state.strategies.filter(s=>s.group===group).map(s=>{let last=state.history.find(r=>r.query.mode===s.mode);return `<article class="strategy"><div class="toolbar"><span class="tag">${s.intraday?'日内 / 分钟':'日线'}</span>${last?`<span class="tag">上次：${esc(last.verdict)}</span>`:''}</div><h2>${esc(s.name)}</h2><p>${esc(s.description)}</p><p>${s.params.filter(p=>!p.label.startsWith("成交滑点")).map(p=>`${esc(p.label)} ${esc(p.default)||'留空'}`).join(' · ')}</p>${link(`backtest?strategy=${s.key}`,'去回测','primary')}</article>`;}).join('')}</div><hr class="divider">`).join('');}
