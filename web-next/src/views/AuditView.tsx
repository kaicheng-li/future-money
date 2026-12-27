import { useRef, useState } from 'react';
import { useMutation } from '@tanstack/react-query';
import {
  Upload,
  CheckCircle2,
  AlertTriangle,
  XCircle,
  Info,
  FileText,
  TrendingUp,
  TrendingDown,
  ChevronDown,
  ChevronUp,
} from 'lucide-react';
import { rpc, fmtNum, fmtPct } from '../lib/api';
import { useWorkbenchStore } from '../store/useWorkbenchStore';
import { EquityChart } from '../components/EquityChart';
import type { AccountInfo } from '../types/api';

interface AuditTrade {
  row: number;
  contract: string;
  symbol: string;
  direction: number;
  lots: number;
  entry_time: string;
  exit_time: string;
  entry: number;
  exit: number;
  commission_computed: number;
  commission_reported: number | null;
  pnl_computed: number;
  pnl_reported: number | null;
  pnl_diff: number | null;
  margin_required: number;
  entry_check: 'ok' | 'out_of_range' | 'no_data' | 'no_bar';
  exit_check: 'ok' | 'out_of_range' | 'no_data' | 'no_bar';
}

interface CheckItem {
  name: string;
  status: '通过' | '警告' | '不通过';
  evidence: string;
}

interface AuditResult {
  verdict: '通过' | '需谨慎' | '不通过';
  total_trades: number;
  total_pnl: number;
  total_commission: number;
  win_rate: number;
  profit_factor: number | null;
  max_drawdown: number;
  yearly_pnl: Record<string, number>;
  checks: CheckItem[];
  price_warnings: Array<{ row: number; contract: string; type: string; price: number; date: string; low: number; high: number; msg: string }>;
  cost_warnings: Array<{ row: number; contract: string; reported: number; computed: number; msg: string }>;
  impossible_trades: number[];
  trades: AuditTrade[];
  equity_series: [string, number][];
}

const TEMPLATE_CSV = `contract,direction,lots,entry_time,exit_time,entry,exit,pnl,commission
RB2410,多,1,2024-10-08,2024-10-15,3450,3520,700,6.9
RB2410,空,1,2024-10-16,2024-10-18,3510,3480,300,6.9
RB2501,多,2,2024-11-01,2024-11-05,3400,3360,-920,13.8`;

interface Props {
  account: AccountInfo;
}

export function AuditView({ account: _account }: Props) {
  const pushToast = useWorkbenchStore((s) => s.pushToast);
  const fileRef = useRef<HTMLInputElement>(null);
  const [csvText, setCsvText] = useState('');
  const [result, setResult] = useState<AuditResult | null>(null);
  const [showAllTrades, setShowAllTrades] = useState(false);
  const [activeTab, setActiveTab] = useState<'checks' | 'trades' | 'warnings'>('checks');

  const parseMutation = useMutation({
    mutationFn: (text: string) =>
      rpc<{ trade_count: number; symbols: string[]; date_range: [string, string]; preview: AuditTrade[] }>(
        'audit.parse',
        { csv: text },
      ),
    onError: (e: Error) => pushToast(e.message, 'error'),
  });

  const auditMutation = useMutation({
    mutationFn: (text: string) => rpc<AuditResult>('audit.run', { csv: text }),
    onSuccess: (data) => {
      setResult(data);
      pushToast('体检完成', 'success');
    },
    onError: (e: Error) => pushToast(e.message, 'error'),
  });

  const handleFile = (file: File) => {
    if (file.size > 2 * 1024 * 1024) {
      pushToast('文件不能超过 2 MB', 'error');
      return;
    }
    const reader = new FileReader();
    reader.onload = (e) => {
      const text = (e.target?.result as string) || '';
      setCsvText(text);
      setResult(null);
      parseMutation.mutate(text);
    };
    reader.readAsText(file, 'utf-8');
  };

  const handleDrop = (e: React.DragEvent) => {
    e.preventDefault();
    const file = e.dataTransfer.files[0];
    if (file) handleFile(file);
  };

  const verdictColor = (v: string) => {
    if (v === '通过') return 'bg-emerald-100 text-emerald-800';
    if (v === '需谨慎') return 'bg-amber-100 text-amber-800';
    return 'bg-rose-100 text-rose-800';
  };

  const checkIcon = (status: string) => {
    if (status === '通过') return <CheckCircle2 className="h-4 w-4 text-emerald-600" />;
    if (status === '警告') return <AlertTriangle className="h-4 w-4 text-amber-500" />;
    return <XCircle className="h-4 w-4 text-rose-600" />;
  };

  const checkRowColor = (trade: AuditTrade) => {
    const bad = trade.entry_check === 'out_of_range' || trade.exit_check === 'out_of_range';
    const warn = trade.entry_check === 'no_data' || trade.exit_check === 'no_data';
    if (bad) return 'bg-rose-50';
    if (warn) return 'bg-amber-50';
    return '';
  };

  const previewData = parseMutation.data;

  return (
    <div className="space-y-6">
      {/* Header */}
      <div className="rounded-2xl border border-slate-200 bg-white p-6">
        <div className="flex items-start gap-4">
          <div className="flex h-12 w-12 shrink-0 items-center justify-center rounded-xl bg-indigo-600 text-white">
            <FileText className="h-6 w-6" />
          </div>
          <div className="flex-1">
            <h1 className="text-xl font-bold text-slate-900">外部成交记录体检</h1>
            <p className="mt-1 text-sm text-slate-600">
              导入你从其他平台导出的成交记录 CSV，系统将进行
              <strong>成本重算</strong>、<strong>成交价真实性校验</strong>和<strong>收益指标复核</strong>，
              帮你识别"回测美化"或成本漏算问题。
            </p>
          </div>
        </div>

        {/* 适用场景说明 */}
        <div className="mt-5 grid gap-3 sm:grid-cols-3">
          {[
            ['成本重算', '按交易所标准规格重新计算每笔手续费、保证金，对比你记录中的金额'],
            ['价格真实性', '验证每笔成交价是否在当日高低价区间内，检测统计不可能的完美时机'],
            ['收益复核', '重算净盈亏、胜率、盈亏比、最大回撤，与你的报告对比'],
          ].map(([title, desc]) => (
            <div key={title} className="rounded-xl bg-slate-50 p-3.5">
              <div className="text-xs font-semibold text-slate-900">{title}</div>
              <div className="mt-1 text-xs leading-relaxed text-slate-500">{desc}</div>
            </div>
          ))}
        </div>
      </div>

      {/* Upload + Paste Area */}
      <div className="rounded-2xl border border-slate-200 bg-white p-6">
        <div className="mb-4 flex items-center justify-between">
          <h2 className="text-sm font-semibold text-slate-900">上传成交记录</h2>
          <button
            type="button"
            onClick={() => {
              setCsvText(TEMPLATE_CSV);
              setResult(null);
              parseMutation.mutate(TEMPLATE_CSV);
            }}
            className="text-xs font-medium text-blue-600 hover:text-blue-700"
          >
            填入示例数据
          </button>
        </div>

        {/* Drop zone */}
        <div
          onDrop={handleDrop}
          onDragOver={(e) => e.preventDefault()}
          onClick={() => fileRef.current?.click()}
          className="mb-4 flex cursor-pointer flex-col items-center justify-center rounded-xl border-2 border-dashed border-slate-300 bg-slate-50 p-8 transition hover:border-blue-400 hover:bg-blue-50/30"
        >
          <Upload className="h-8 w-8 text-slate-400" />
          <div className="mt-2 text-sm font-medium text-slate-700">点击或拖拽上传 CSV 文件</div>
          <div className="mt-1 text-xs text-slate-500">支持 UTF-8 / GBK，最大 2 MB</div>
          <input
            ref={fileRef}
            type="file"
            accept=".csv,text/csv"
            className="hidden"
            onChange={(e) => {
              const f = e.target.files?.[0];
              if (f) handleFile(f);
              e.target.value = '';
            }}
          />
        </div>

        {/* Paste area */}
        <textarea
          value={csvText}
          onChange={(e) => {
            setCsvText(e.target.value);
            setResult(null);
          }}
          placeholder={`也可以直接粘贴 CSV 内容，格式示例：\n${TEMPLATE_CSV}`}
          rows={6}
          className="w-full rounded-xl border border-slate-200 bg-slate-50 px-3.5 py-3 font-mono text-xs text-slate-700 placeholder:text-slate-400 focus:border-blue-500 focus:bg-white focus:outline-none"
        />

        {/* Column format guide */}
        <div className="mt-3 rounded-xl bg-slate-50 p-3">
          <div className="flex items-center gap-1.5 text-xs font-semibold text-slate-700">
            <Info className="h-3.5 w-3.5 text-blue-500" />
            必填列（中英文均可识别）
          </div>
          <div className="mt-2 flex flex-wrap gap-2">
            {[
              ['contract', '合约代码（如 RB2410）'],
              ['direction', '方向（多/空 或 1/-1）'],
              ['lots', '手数'],
              ['entry_time', '开仓时间'],
              ['exit_time', '平仓时间'],
              ['entry', '开仓价'],
              ['exit', '平仓价'],
            ].map(([col, desc]) => (
              <div key={col} className="rounded-lg bg-white px-2.5 py-1 text-[11px] shadow-2xs">
                <span className="font-mono font-semibold text-blue-700">{col}</span>
                <span className="ml-1.5 text-slate-500">{desc}</span>
              </div>
            ))}
          </div>
          <div className="mt-2 text-[11px] text-slate-500">
            可选列：<span className="font-mono">pnl（盈亏）</span>、
            <span className="font-mono">commission（手续费）</span>——有这两列时会进行差异对比。
          </div>
        </div>

        {/* Parse preview */}
        {parseMutation.isPending && (
          <div className="mt-4 text-xs text-slate-500">正在解析 CSV…</div>
        )}
        {previewData && !parseMutation.isPending && (
          <div className="mt-4 rounded-xl border border-blue-200 bg-blue-50/60 px-4 py-3 text-xs">
            <span className="font-semibold text-blue-900">解析成功：</span>
            <span className="text-blue-800">
              共 {previewData.trade_count} 笔交易，品种{' '}
              {previewData.symbols.join('、')}，日期{' '}
              {previewData.date_range[0]} ~ {previewData.date_range[1]}
            </span>
          </div>
        )}
        {parseMutation.isError && (
          <div className="mt-4 rounded-xl border border-rose-200 bg-rose-50 px-4 py-3 text-xs text-rose-800">
            {(parseMutation.error as Error).message}
          </div>
        )}

        {/* Run button */}
        <div className="mt-5">
          <button
            type="button"
            disabled={!csvText.trim() || auditMutation.isPending}
            onClick={() => auditMutation.mutate(csvText)}
            className="inline-flex items-center gap-2 rounded-xl bg-indigo-600 px-5 py-2.5 text-sm font-semibold text-white shadow hover:bg-indigo-700 disabled:opacity-50"
          >
            <FileText className="h-4 w-4" />
            {auditMutation.isPending ? '体检运行中…' : '开始体检'}
          </button>
          <span className="ml-3 text-xs text-slate-500">
            不消耗报告额度，仅用于成交记录分析
          </span>
        </div>
      </div>

      {/* Results */}
      {result && (
        <div className="space-y-5">
          {/* Verdict + KPIs */}
          <div className="rounded-2xl border border-slate-200 bg-white p-6">
            <div className="flex flex-wrap items-start gap-4">
              <div className="flex-1">
                <div className="flex items-center gap-3">
                  <span
                    className={`rounded-full px-3.5 py-1 text-sm font-bold ${verdictColor(result.verdict)}`}
                  >
                    体检结论：{result.verdict}
                  </span>
                </div>
                <p className="mt-2 text-xs text-slate-500">
                  共 {result.total_trades} 笔交易 ·{' '}
                  {result.price_warnings.length > 0
                    ? `${result.price_warnings.length} 笔价格异常`
                    : '价格均在合理区间'}{' '}
                  · {result.impossible_trades.length > 0 ? `${result.impossible_trades.length} 笔疑似完美时机` : '无异常时机'}
                </p>
              </div>
            </div>

            {/* KPI strip */}
            <div className="mt-5 grid grid-cols-2 gap-3 sm:grid-cols-3 lg:grid-cols-6">
              {[
                ['复核净盈亏', `${fmtNum(result.total_pnl)} 元`],
                ['复核手续费', `${fmtNum(result.total_commission)} 元`],
                ['胜率', fmtPct(result.win_rate)],
                ['盈亏比 PF', result.profit_factor === null ? '∞' : fmtNum(result.profit_factor)],
                ['最大回撤', `${fmtNum(result.max_drawdown)} 元`],
                ['交易笔数', `${result.total_trades}`],
              ].map(([k, v]) => (
                <div key={k} className="rounded-xl bg-slate-50 p-3">
                  <div className="text-[11px] text-slate-500">{k}</div>
                  <div
                    className={`mt-0.5 text-sm font-bold tabular-nums ${
                      k === '复核净盈亏'
                        ? result.total_pnl >= 0
                          ? 'text-rose-600'
                          : 'text-emerald-600'
                        : 'text-slate-900'
                    }`}
                  >
                    {v}
                  </div>
                </div>
              ))}
            </div>

            {/* Yearly PnL */}
            {Object.keys(result.yearly_pnl).length > 0 && (
              <div className="mt-4">
                <div className="mb-2 text-xs font-semibold text-slate-700">分年度复核盈亏</div>
                <div className="flex flex-wrap gap-2">
                  {Object.entries(result.yearly_pnl)
                    .sort(([a], [b]) => a.localeCompare(b))
                    .map(([yr, pnl]) => (
                      <div key={yr} className="rounded-lg bg-slate-50 px-3 py-2 text-xs">
                        <span className="text-slate-500">{yr}：</span>
                        <span
                          className={`font-semibold tabular-nums ${pnl >= 0 ? 'text-rose-600' : 'text-emerald-600'}`}
                        >
                          {fmtNum(pnl)} 元
                        </span>
                      </div>
                    ))}
                </div>
              </div>
            )}

            {/* Equity curve */}
            {result.equity_series.length > 2 && (
              <div className="mt-5">
                <div className="mb-2 text-xs font-semibold text-slate-700">复核净值曲线</div>
                <EquityChart
                  dates={result.equity_series.map(([d]) => d)}
                  equity={result.equity_series.map(([, v]) => v)}
                  drawdown={[]}
                />
              </div>
            )}
          </div>

          {/* Tabs: Checks / Trades / Warnings */}
          <div className="rounded-2xl border border-slate-200 bg-white p-6">
            <div className="mb-5 flex gap-1 border-b border-slate-200">
              {(
                [
                  ['checks', '六项体检'],
                  ['trades', `逐笔明细 (${result.trades.length})`],
                  ['warnings', `异常汇总 (${result.price_warnings.length + result.cost_warnings.length + result.impossible_trades.length})`],
                ] as const
              ).map(([k, label]) => (
                <button
                  key={k}
                  onClick={() => setActiveTab(k)}
                  className={`border-b-2 px-4 py-2.5 text-xs font-semibold transition ${
                    activeTab === k
                      ? 'border-indigo-600 text-indigo-600'
                      : 'border-transparent text-slate-500 hover:text-slate-800'
                  }`}
                >
                  {label}
                </button>
              ))}
            </div>

            {/* Checks */}
            {activeTab === 'checks' && (
              <div className="grid gap-3 sm:grid-cols-2">
                {result.checks.map((c, i) => (
                  <div key={i} className="rounded-xl border border-slate-200 p-4 text-xs">
                    <div className="flex items-center justify-between font-semibold text-slate-900">
                      <span>{c.name}</span>
                      {checkIcon(c.status)}
                    </div>
                    <div
                      className={`mt-1.5 rounded-lg px-2.5 py-1.5 text-[11px] ${
                        c.status === '通过'
                          ? 'bg-emerald-50 text-emerald-800'
                          : c.status === '警告'
                            ? 'bg-amber-50 text-amber-800'
                            : 'bg-rose-50 text-rose-800'
                      }`}
                    >
                      {c.evidence}
                    </div>
                  </div>
                ))}
              </div>
            )}

            {/* Trades */}
            {activeTab === 'trades' && (
              <div>
                <div className="max-h-96 overflow-auto rounded-xl border border-slate-200">
                  <table className="w-full min-w-[800px] whitespace-nowrap text-left text-xs">
                    <thead className="sticky top-0 bg-slate-50 text-slate-600">
                      <tr>
                        <th className="px-2.5 py-2">合约</th>
                        <th className="px-2.5 py-2">方向</th>
                        <th className="px-2.5 py-2 text-right">手数</th>
                        <th className="px-2.5 py-2">开仓</th>
                        <th className="px-2.5 py-2">平仓</th>
                        <th className="px-2.5 py-2 text-right">开仓价</th>
                        <th className="px-2.5 py-2 text-right">平仓价</th>
                        <th className="px-2.5 py-2 text-right">手续费</th>
                        <th className="px-2.5 py-2 text-right">净盈亏</th>
                        <th className="px-2.5 py-2 text-center">价格校验</th>
                      </tr>
                    </thead>
                    <tbody className="divide-y divide-slate-100 tabular-nums">
                      {(showAllTrades ? result.trades : result.trades.slice(0, 50)).map((t) => (
                        <tr key={t.row} className={checkRowColor(t)}>
                          <td className="px-2.5 py-1.5 font-medium">{t.contract}</td>
                          <td className={`px-2.5 py-1.5 font-semibold ${t.direction > 0 ? 'text-rose-600' : 'text-emerald-600'}`}>
                            {t.direction > 0 ? '多' : '空'}
                          </td>
                          <td className="px-2.5 py-1.5 text-right">{t.lots}</td>
                          <td className="px-2.5 py-1.5 text-slate-600">{t.entry_time.slice(0, 10)}</td>
                          <td className="px-2.5 py-1.5 text-slate-600">{t.exit_time.slice(0, 10)}</td>
                          <td className="px-2.5 py-1.5 text-right">{fmtNum(t.entry)}</td>
                          <td className="px-2.5 py-1.5 text-right">{fmtNum(t.exit)}</td>
                          <td className="px-2.5 py-1.5 text-right">
                            {fmtNum(t.commission_computed)}
                            {t.commission_reported !== null && Math.abs(t.commission_computed - t.commission_reported) > 0.5 && (
                              <span className="ml-1 text-amber-600">(报告:{fmtNum(t.commission_reported)})</span>
                            )}
                          </td>
                          <td
                            className={`px-2.5 py-1.5 text-right font-medium ${
                              t.pnl_computed >= 0 ? 'text-rose-600' : 'text-emerald-600'
                            }`}
                          >
                            {fmtNum(t.pnl_computed)}
                            {t.pnl_diff !== null && Math.abs(t.pnl_diff) > 1 && (
                              <span className="ml-1 text-amber-600 font-normal">(差{fmtNum(t.pnl_diff)})</span>
                            )}
                          </td>
                          <td className="px-2.5 py-1.5 text-center">
                            {t.entry_check === 'out_of_range' || t.exit_check === 'out_of_range' ? (
                              <span className="inline-flex items-center gap-0.5 text-rose-600">
                                <XCircle className="h-3.5 w-3.5" /> 价格异常
                              </span>
                            ) : t.entry_check === 'no_data' || t.exit_check === 'no_data' ? (
                              <span className="inline-flex items-center gap-0.5 text-amber-600">
                                <Info className="h-3.5 w-3.5" /> 无数据
                              </span>
                            ) : (
                              <span className="inline-flex items-center gap-0.5 text-emerald-600">
                                <CheckCircle2 className="h-3.5 w-3.5" /> 正常
                              </span>
                            )}
                          </td>
                        </tr>
                      ))}
                    </tbody>
                  </table>
                </div>
                {result.trades.length > 50 && (
                  <button
                    type="button"
                    onClick={() => setShowAllTrades(!showAllTrades)}
                    className="mt-3 inline-flex items-center gap-1.5 text-xs font-medium text-blue-600 hover:text-blue-700"
                  >
                    {showAllTrades ? (
                      <><ChevronUp className="h-3.5 w-3.5" /> 收起，只显示前 50 笔</>
                    ) : (
                      <><ChevronDown className="h-3.5 w-3.5" /> 展开全部 {result.trades.length} 笔</>
                    )}
                  </button>
                )}
              </div>
            )}

            {/* Warnings */}
            {activeTab === 'warnings' && (
              <div className="space-y-5">
                {result.price_warnings.length === 0 &&
                result.cost_warnings.length === 0 &&
                result.impossible_trades.length === 0 ? (
                  <div className="flex flex-col items-center py-10 text-center">
                    <CheckCircle2 className="h-10 w-10 text-emerald-500" />
                    <div className="mt-3 text-sm font-semibold text-slate-800">未发现任何异常</div>
                    <div className="mt-1 text-xs text-slate-500">价格真实性、手续费、完美时机均通过校验。</div>
                  </div>
                ) : (
                  <>
                    {result.impossible_trades.length > 0 && (
                      <section>
                        <div className="mb-2 flex items-center gap-2 text-xs font-semibold text-rose-800">
                          <TrendingUp className="h-4 w-4" />
                          完美时机异常（{result.impossible_trades.length} 笔）
                        </div>
                        <div className="rounded-xl bg-rose-50 px-4 py-3 text-xs text-rose-800">
                          第 {result.impossible_trades.join('、')} 行的成交价均在当日极端值附近（买在最低 / 卖在最高），统计概率极低。若这是系统策略，请核实信号执行方式。
                        </div>
                      </section>
                    )}
                    {result.price_warnings.length > 0 && (
                      <section>
                        <div className="mb-2 flex items-center gap-2 text-xs font-semibold text-rose-800">
                          <TrendingDown className="h-4 w-4" />
                          成交价超出当日区间（{result.price_warnings.length} 笔）
                        </div>
                        <div className="space-y-2">
                          {result.price_warnings.map((w, i) => (
                            <div key={i} className="rounded-xl border border-rose-200 bg-rose-50 px-3 py-2.5 text-xs">
                              <span className="font-semibold text-rose-900">第 {w.row} 行 {w.contract}</span>
                              <span className="ml-2 text-rose-700">{w.msg}</span>
                            </div>
                          ))}
                        </div>
                      </section>
                    )}
                    {result.cost_warnings.length > 0 && (
                      <section>
                        <div className="mb-2 flex items-center gap-2 text-xs font-semibold text-amber-800">
                          <AlertTriangle className="h-4 w-4" />
                          手续费差异（{result.cost_warnings.length} 笔）
                        </div>
                        <div className="space-y-2">
                          {result.cost_warnings.map((w, i) => (
                            <div key={i} className="rounded-xl border border-amber-200 bg-amber-50 px-3 py-2.5 text-xs">
                              <span className="font-semibold text-amber-900">第 {w.row} 行 {w.contract}</span>
                              <span className="ml-2 text-amber-700">{w.msg}</span>
                            </div>
                          ))}
                        </div>
                      </section>
                    )}
                  </>
                )}
              </div>
            )}
          </div>
        </div>
      )}
    </div>
  );
}
