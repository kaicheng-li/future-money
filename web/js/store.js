export const state={info:null,account:null,strategies:[],contracts:[],history:[],reports:[],busy:false,phase:'',drafts:JSON.parse(localStorage.getItem('research-drafts')||'{}'),selected:new Set(),dataSymbol:'RB',chart:null};
state.lastError="";
export const costFields=[['capital','初始资金（元）',100000],['lots','基础手数',1],['slippage_ticks','每边滑点（tick）',1],['multiplier','合约乘数'],['tick','最小变动价位'],['margin','保证金率（0.1 = 10%）'],['limit','涨跌停幅度（0.1 = 10%）'],['fee_open_fixed','开仓手续费（元/手）'],['fee_open_rate','开仓手续费（成交额比例）'],['fee_close_fixed','平仓手续费（元/手）'],['fee_close_rate','平仓手续费（成交额比例）'],['fee_today_fixed','平今手续费（元/手）'],['fee_today_rate','平今手续费（成交额比例）']];
export const nav=[['home','工作台'],['strategies','策略库'],['backtest','回测'],['checkup','体检'],['reports','报告'],['data','数据与合约']];
