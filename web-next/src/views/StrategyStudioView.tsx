import { useMemo, useState } from 'react';
import { useMutation, useQuery } from '@tanstack/react-query';
import {
  Play,
  ShieldCheck,
  Search,
  SlidersHorizontal,
  Download,
  ExternalLink,
  RotateCcw,
  CheckCircle2,
  AlertTriangle,
  XCircle,
} from 'lucide-react';
import { fmtNum, fmtPct, rpc } from '../lib/api';
import { useWorkbenchStore } from '../store/useWorkbenchStore';
import { EquityChart } from '../components/EquityChart';
import type {
  AccountInfo,
  ContractSpec,
  RunDetail,
  ScanCell,
  StrategySpec,
} from '../types/api';

interface Props {
  account: AccountInfo;
  strategies: StrategySpec[];
  contracts: ContractSpec[];
}

const COST_FIELDS: [keyof ContractSpec | 'capital' | 'lots' | 'slippage_ticks', string][] = [
  ['capital', '初始资金（元）'],
  ['lots', '基础手数'],
  ['slippage_ticks', '每边滑点（tick）'],
  ['multiplier', '合约乘数'],
  ['tick', '最小变动价位'],
  ['margin', '保证金率'],
  ['limit', '涨跌停幅度'],
  ['fee_open_fixed', '开仓固定（元/手）'],
  ['fee_open_rate', '开仓费率'],
  ['fee_close_fixed', '平仓固定（元/手）'],
  ['fee_close_rate', '平仓费率'],
  ['fee_today_fixed', '平今固定（元/手）'],
  ['fee_today_rate', '平今费率'],
];

const EXCHANGE_MAP: Record<string, string> = {
  SHF: '上期所',
  DCE: '大商所',
  ZCE: '郑商所',
};

export function StrategyStudioView({ account, strategies, contracts }: Props) {
  const selectedKey = useWorkbenchStore((s) => s.selectedStrategyKey);
  const setSelectedKey = useWorkbenchStore((s) => s.setSelectedStrategyKey);
  const drafts = useWorkbenchStore((s) => s.drafts);
  const updateDraft = useWorkbenchStore((s) => s.updateDraft);
  const resetDraftCosts = useWorkbenchStore((s) => s.resetDraftCosts);
  const activeRunId = useWorkbenchStore((s) => s.activeRunId);
  const upsertJob = useWorkbenchStore((s) => s.upsertJob);
  const pushToast = useWorkbenchStore((s) => s.pushToast);

  const [search, setSearch] = useState('');
  const [showCosts, setShowCosts] = useState(false);
  const [resultTab, setResultTab] = useState<'chart' | 'checkup' | 'trades'>('chart');
  const [selectedCell, setSelectedCell] = useState<ScanCell | null>(null);

  const strategy = useMemo(
    () => strategies.find((s) => s.key === selectedKey) || strategies[0],
    [strategies, selectedKey],
  );

  const draft = useMemo(() => {
    if (!strategy) return null;
    const saved = drafts[strategy.key];
    if (saved) return saved;
    const params = ['', '', '', ''];
    strategy.params.forEach((p) => {
      params[p.key] = p.default;
    });
    return {
      mode: strategy.mode,
      symbol: 'RB',
      contract: '',
      start: '2020-01-01',
      end: '2020-12-31',
      params,
      costs: {},
    };
  }, [strategy, drafts]);

  const contract = useMemo(
    () => contracts.find((c) => c.symbol === (draft?.symbol || 'RB')) || contracts[0],
    [contracts, draft?.symbol],
  );

  const mergedCosts = useMemo(() => {
    if (!contract || !draft) return {};
    return {
      ...contract,
      capital: 100000,
      lots: 1,
      slippage_ticks: 1,
      ...draft.costs,
    };
  }, [contract, draft]);

  const { data: runDetail, isFetching: loadingRun } = useQuery({
    queryKey: ['run', activeRunId],
    queryFn: () => rpc<RunDetail>('history.get', { id: activeRunId }),
    enabled: Boolean(activeRunId),
  });

  const submitMutation = useMutation({
    mutationFn: async (full: boolean) => {
      if (!draft || !contract) throw new Error('参数未就绪');
      const exchange = EXCHANGE_MAP[contract.exchange] || contract.exchange;
      return rpc<{ runId: string }>('backtest.run', {
        query: { ...draft, exchange },
        costs: mergedCosts,
        full,
      });
    },
    onSuccess: (res, full) => {
      upsertJob({ id: res.runId, stage: 'queued' });
      pushToast(
        full
          ? '完整体检任务已提交后台，可继续配置其他策略'
          : '基础回测任务已提交后台，结果将实时推送',
        'info',
      );
    },
    onError: (e: Error) => pushToast(e.message, 'error'),
  });

  const filteredStrategies = useMemo(() => {
    const q = search.trim().toLowerCase();
    if (!q) return strategies;
    return strategies.filter(
      (s) => s.name.toLowerCase().includes(q) || s.description.toLowerCase().includes(q),
    );
  }, [strategies, search]);

  if (!strategy || !draft || !contract) {
    return <div className="p-8 text-sm text-slate-500">正在加载策略与合约目录…</div>;
  }

  return (
    <div className="grid gap-5 lg:grid-cols-12">
      {/* Left: 12 Strategy Templates */}
      <aside className="rounded-2xl border border-slate-200 bg-white p-4 lg:col-span-3">
        <div className="relative">
          <Search className="absolute left-3 top-2.5 h-4 w-4 text-slate-400" />
          <input
            value={search}
            onChange={(e) => setSearch(e.target.value)}
            placeholder="搜索 12 个策略模板..."
            className="w-full rounded-lg border border-slate-200 bg-slate-50 py-2 pl-9 pr-3 text-xs focus:border-blue-500 focus:bg-white focus:outline-none"
          />
        </div>
        <div className="mt-3 max-h-[680px] space-y-1.5 overflow-y-auto pr-1">
          {filteredStrategies.map((s) => {
            const active = s.key === strategy.key;
            return (
              <button
                key={s.key}
                onClick={() => setSelectedKey(s.key)}
                className={`w-full rounded-xl border p-3 text-left transition ${
                  active
                    ? 'border-blue-600 bg-blue-50/70 shadow-2xs'
                    : 'border-transparent hover:border-slate-200 hover:bg-slate-50'
                }`}
              >
                <div className="flex items-center justify-between gap-2">
                  <span className="text-sm font-semibold text-slate-900">{s.name}</span>
                  <span className="shrink-0 rounded bg-slate-100 px-1.5 py-0.5 text-[10px] font-medium text-slate-600">
                    {s.intraday ? '日内' : '日线'}
                  </span>
                </div>
                <p className="mt-1 line-clamp-2 text-xs text-slate-500">{s.description}</p>
              </button>
            );
          })}
        </div>
      </aside>

      {/* Center: Parameters, Costs & Concurrent Submit */}
      <section className="space-y-4 rounded-2xl border border-slate-200 bg-white p-5 lg:col-span-4">
        <div className="border-b border-slate-100 pb-3">
          <div className="flex items-center justify-between">
            <h2 className="text-base font-bold text-slate-900">{strategy.name}</h2>
            <span className="rounded-full bg-slate-100 px-2.5 py-0.5 text-xs font-medium text-slate-600">
              {strategy.group}
            </span>
          </div>
          <p className="mt-1 text-xs text-slate-500">{strategy.description}</p>
        </div>

        {/* Symbol & Dates */}
        <div className="grid grid-cols-2 gap-3">
          <div>
            <label className="block text-xs font-medium text-slate-700">期货品种</label>
            <select
              value={draft.symbol}
              onChange={(e) =>
                updateDraft(strategy.key, { symbol: e.target.value, costs: {} })
              }
              className="mt-1 w-full rounded-lg border border-slate-300 bg-white px-2.5 py-2 text-sm focus:border-blue-600 focus:outline-none"
            >
              {contracts.map((c) => (
                <option key={c.symbol} value={c.symbol}>
                  {c.symbol} ({EXCHANGE_MAP[c.exchange] || c.exchange})
                </option>
              ))}
            </select>
          </div>
          <div>
            <label className="block text-xs font-medium text-slate-700">具体合约（可选）</label>
            <input
              value={draft.contract}
              onChange={(e) => updateDraft(strategy.key, { contract: e.target.value })}
              placeholder="留空为主连"
              className="mt-1 w-full rounded-lg border border-slate-300 px-2.5 py-2 text-sm focus:border-blue-600 focus:outline-none"
            />
          </div>
          <div>
            <label className="block text-xs font-medium text-slate-700">开始日期</label>
            <input
              type="date"
              value={draft.start}
              onChange={(e) => updateDraft(strategy.key, { start: e.target.value })}
              className="mt-1 w-full rounded-lg border border-slate-300 px-2.5 py-2 text-sm focus:border-blue-600 focus:outline-none"
            />
          </div>
          <div>
            <label className="block text-xs font-medium text-slate-700">结束日期</label>
            <input
              type="date"
              value={draft.end}
              onChange={(e) => updateDraft(strategy.key, { end: e.target.value })}
              className="mt-1 w-full rounded-lg border border-slate-300 px-2.5 py-2 text-sm focus:border-blue-600 focus:outline-none"
            />
          </div>
        </div>

        {/* Dynamic Strategy Parameters */}
        <div className="space-y-2.5 border-t border-slate-100 pt-3">
          <div className="text-xs font-semibold text-slate-800">策略参数</div>
          <div className="grid grid-cols-2 gap-3">
            {strategy.params
              .filter((p) => !p.label.startsWith('成交滑点'))
              .map((p) => (
                <div key={p.key}>
                  <label className="block text-xs text-slate-600">{p.label}</label>
                  <input
                    inputMode="decimal"
                    value={draft.params[p.key] ?? ''}
                    placeholder={
                      strategy.mode < 2 && p.key === 0 ? '留空不补仓; 0.02=2%' : p.default
                    }
                    onChange={(e) => {
                      const nextParams = [...draft.params];
                      nextParams[p.key] = e.target.value;
                      updateDraft(strategy.key, { params: nextParams });
                    }}
                    className="mt-1 w-full rounded-lg border border-slate-300 px-2.5 py-1.5 text-sm tabular-nums focus:border-blue-600 focus:outline-none"
                  />
                </div>
              ))}
          </div>
        </div>

        {/* Collapsible Costs */}
        <div className="rounded-xl border border-slate-200 bg-slate-50/70 p-3">
          <button
            type="button"
            onClick={() => setShowCosts(!showCosts)}
            className="flex w-full items-center justify-between text-xs font-semibold text-slate-800"
          >
            <span className="inline-flex items-center gap-1.5">
              <SlidersHorizontal className="h-3.5 w-3.5 text-blue-600" />
              成本与保证金假设 · {contract.symbol}（乘数 {contract.multiplier}）
            </span>
            <span className="text-blue-600">{showCosts ? '收起' : '展开微调'}</span>
          </button>

          {showCosts && (
            <div className="mt-3 space-y-3 border-t border-slate-200 pt-3">
              <div className="grid grid-cols-2 gap-2.5">
                {COST_FIELDS.map(([key, label]) => (
                  <div key={key}>
                    <label className="block text-[11px] text-slate-600">{label}</label>
                    <input
                      type="number"
                      step="any"
                      value={(mergedCosts as Record<string, number>)[key] ?? ''}
                      onChange={(e) =>
                        updateDraft(strategy.key, {
                          costs: { ...draft.costs, [key]: Number(e.target.value) },
                        })
                      }
                      className="mt-0.5 w-full rounded border border-slate-300 bg-white px-2 py-1 text-xs tabular-nums"
                    />
                  </div>
                ))}
              </div>
              <button
                type="button"
                onClick={() => resetDraftCosts(strategy.key)}
                className="inline-flex items-center gap-1 text-xs text-slate-600 hover:text-slate-900"
              >
                <RotateCcw className="h-3 w-3" />
                恢复本品种默认假设
              </button>
            </div>
          )}
        </div>

        {/* Submit Actions (Never locked by background jobs!) */}
        <div className="grid grid-cols-2 gap-3 pt-1">
          <button
            type="button"
            disabled={submitMutation.isPending}
            onClick={() => submitMutation.mutate(false)}
            className="inline-flex items-center justify-center gap-1.5 rounded-xl border border-slate-300 bg-white py-2.5 text-sm font-semibold text-slate-800 hover:bg-slate-50 disabled:opacity-50"
          >
            <Play className="h-4 w-4 text-blue-600" />
            基础回测
            {account.free_remaining !== null && (
              <span className="text-xs font-normal text-slate-500">
                (剩{account.free_remaining})
              </span>
            )}
          </button>
          <button
            type="button"
            disabled={submitMutation.isPending}
            onClick={() => submitMutation.mutate(true)}
            className="inline-flex items-center justify-center gap-1.5 rounded-xl bg-blue-600 py-2.5 text-sm font-semibold text-white hover:bg-blue-700 disabled:opacity-50"
          >
            <ShieldCheck className="h-4 w-4" />
            完整体检报告
          </button>
        </div>
      </section>

      {/* Right: Results & Diagnostics Canvas */}
      <section className="rounded-2xl border border-slate-200 bg-white p-5 lg:col-span-5">
        {!activeRunId ? (
          <div className="flex h-full min-h-[420px] flex-col items-center justify-center text-center">
            <ShieldCheck className="h-12 w-12 text-slate-200" />
            <h3 className="mt-3 text-base font-semibold text-slate-800">
              等待运行或选择历史记录
            </h3>
            <p className="mt-1 max-w-xs text-xs text-slate-500">
              在中间栏点击「基础回测」或「完整体检报告」，任务将在后台并发执行并在完成后自动在此展示图表与六项风控证据。
            </p>
          </div>
        ) : loadingRun || !runDetail ? (
          <div className="flex h-96 items-center justify-center text-sm text-slate-500">
            正在加载回测结果详情…
          </div>
        ) : (
          <div className="space-y-4">
            <div className="flex flex-wrap items-center justify-between gap-2 border-b border-slate-100 pb-3">
              <div>
                <div className="flex items-center gap-2">
                  <span className="text-base font-bold text-slate-900">
                    {runDetail.query?.symbol} ·{' '}
                    {strategies.find((s) => s.mode === runDetail.query?.mode)?.name}
                  </span>
                  {runDetail.verdict && (
                    <span className="rounded-full bg-blue-100 px-2.5 py-0.5 text-xs font-semibold text-blue-800">
                      {runDetail.verdict}
                    </span>
                  )}
                </div>
                <div className="mt-0.5 text-xs text-slate-500">
                  {runDetail.query?.start} ~ {runDetail.query?.end} · {runDetail.provider}
                </div>
              </div>
              {runDetail.full && (
                <div className="flex items-center gap-2">
                  <a
                    href={`/api/runs/${runDetail.id}/trades.csv`}
                    className="inline-flex items-center gap-1 rounded-lg border border-slate-200 px-2.5 py-1.5 text-xs font-medium text-slate-700 hover:bg-slate-50"
                  >
                    <Download className="h-3.5 w-3.5" />
                    CSV
                  </a>
                  {runDetail.report?.verifyUrl && (
                    <a
                      href={runDetail.report.verifyUrl}
                      target="_blank"
                      rel="noreferrer"
                      className="inline-flex items-center gap-1 rounded-lg bg-slate-900 px-2.5 py-1.5 text-xs font-medium text-white hover:bg-slate-800"
                    >
                      <ExternalLink className="h-3.5 w-3.5" />
                      验真
                    </a>
                  )}
                </div>
              )}
            </div>

            {/* KPI Strip */}
            <div className="grid grid-cols-3 gap-2.5 sm:grid-cols-6">
              {[
                ['净盈亏', `${fmtNum(runDetail.metrics?.net)}元`],
                ['年化收益', fmtPct(runDetail.metrics?.annual_return)],
                ['最大回撤', fmtPct(runDetail.metrics?.drawdown_percent)],
                ['Sharpe', fmtNum(runDetail.metrics?.sharpe)],
                ['胜率', fmtPct(runDetail.metrics?.win_rate)],
                ['交易数', `${runDetail.metrics?.trades ?? runDetail.trades?.length ?? 0}`],
              ].map(([k, v]) => (
                <div key={k} className="rounded-xl bg-slate-50 p-2.5">
                  <div className="text-[11px] text-slate-500">{k}</div>
                  <div className="mt-0.5 text-sm font-bold tabular-nums text-slate-900">{v}</div>
                </div>
              ))}
            </div>

            {/* Result Tabs */}
            <div className="flex gap-1 border-b border-slate-200">
              {[
                ['chart', '净值曲线'],
                ['checkup', '六项体检与热力图'],
                ['trades', `交易明细 (${runDetail.trades?.length ?? 0})`],
              ].map(([k, label]) => (
                <button
                  key={k}
                  onClick={() => setResultTab(k as typeof resultTab)}
                  className={`border-b-2 px-3 py-2 text-xs font-semibold transition ${
                    resultTab === k
                      ? 'border-blue-600 text-blue-600'
                      : 'border-transparent text-slate-500 hover:text-slate-800'
                  }`}
                >
                  {label}
                </button>
              ))}
            </div>

            {resultTab === 'chart' && (
              <div className="space-y-2">
                <EquityChart
                  dates={runDetail.dates}
                  equity={runDetail.equity}
                  drawdown={runDetail.drawdown}
                />
                {runDetail.notice && (
                  <p className="rounded-lg bg-amber-50 px-3 py-2 text-[11px] text-amber-800">
                    {runDetail.notice}
                  </p>
                )}
              </div>
            )}

            {resultTab === 'checkup' && (
              <div className="space-y-4">
                {!runDetail.full ? (
                  <div className="rounded-xl border border-dashed border-slate-200 p-6 text-center text-xs text-slate-500">
                    本次为基础回测，未执行六项体检。点击中间栏「完整体检报告」即可生成。
                  </div>
                ) : (
                  <>
                    <div className="grid gap-2.5 sm:grid-cols-2">
                      {(runDetail.checks || []).map((c, idx) => (
                        <div
                          key={idx}
                          className="rounded-xl border border-slate-200 p-3 text-xs"
                        >
                          <div className="flex items-center justify-between font-semibold text-slate-900">
                            <span>{c.name}</span>
                            {c.status === '通过' ? (
                              <CheckCircle2 className="h-4 w-4 text-emerald-600" />
                            ) : c.status === '警告' ? (
                              <AlertTriangle className="h-4 w-4 text-amber-500" />
                            ) : (
                              <XCircle className="h-4 w-4 text-rose-600" />
                            )}
                          </div>
                          <p className="mt-1 text-slate-600">{c.evidence || c.summary || ''}</p>
                        </div>
                      ))}
                    </div>

                    {runDetail.scan && runDetail.scan.length > 0 && (
                      <div>
                        <div className="mb-2 flex items-center justify-between text-xs">
                          <span className="font-semibold text-slate-800">
                            参数邻域 · 80% — 120%
                          </span>
                          {selectedCell && (
                            <span className="text-blue-700">
                              缩放 {selectedCell.x}×{selectedCell.y} · 净盈亏{' '}
                              {fmtNum(selectedCell.net)} 元
                            </span>
                          )}
                        </div>
                        <div className="grid grid-cols-5 gap-1">
                          {runDetail.scan.map((cell, i) => (
                            <button
                              key={i}
                              onClick={() => setSelectedCell(cell)}
                              className={`rounded p-1.5 text-center text-[11px] tabular-nums transition hover:ring-2 hover:ring-blue-500 ${
                                cell.net > 0
                                  ? 'bg-rose-100 text-rose-900'
                                  : cell.net < 0
                                    ? 'bg-emerald-100 text-emerald-900'
                                    : 'bg-slate-100 text-slate-700'
                              }`}
                            >
                              <div className="text-[10px] opacity-70">
                                {cell.x}×{cell.y}
                              </div>
                              <div className="font-semibold">{fmtNum(cell.net, 0)}</div>
                            </button>
                          ))}
                        </div>
                      </div>
                    )}
                  </>
                )}
              </div>
            )}

            {resultTab === 'trades' && (
              <div className="max-h-80 overflow-auto rounded-lg border border-slate-200">
                <table className="w-full min-w-[760px] whitespace-nowrap text-left text-xs">
                  <thead className="sticky top-0 bg-slate-50 text-slate-600">
                    <tr>
                      <th className="px-2.5 py-2">方向 / 类型</th>
                      <th className="px-2.5 py-2 text-right">手数</th>
                      <th className="px-2.5 py-2">开仓时间</th>
                      <th className="px-2.5 py-2">平仓时间</th>
                      <th className="px-2.5 py-2 text-right">开仓价</th>
                      <th className="px-2.5 py-2 text-right">平仓价</th>
                      <th className="px-2.5 py-2 text-right">手续费</th>
                      <th className="px-2.5 py-2 text-right">净盈亏</th>
                    </tr>
                  </thead>
                  <tbody className="divide-y divide-slate-100 tabular-nums">
                    {(runDetail.trades || []).slice(0, 200).map((t, i) => (
                      <tr key={i} className="hover:bg-slate-50">
                        <td className="px-2.5 py-1.5">
                          <span className={(t.direction || 0) > 0 ? 'text-rose-600' : 'text-emerald-600'}>
                            {(t.direction || 0) > 0 ? '多' : '空'}
                          </span>
                          <span className="text-slate-400"> / {t.entry_reason || '策略信号'}</span>
                        </td>
                        <td className="px-2.5 py-1.5 text-right">{t.lots ?? '—'}</td>
                        <td className="px-2.5 py-1.5">{t.entry_time || '—'}</td>
                        <td className="px-2.5 py-1.5">{t.exit_time || '—'}</td>
                        <td className="px-2.5 py-1.5 text-right">{fmtNum(t.entry)}</td>
                        <td className="px-2.5 py-1.5 text-right">{fmtNum(t.exit)}</td>
                        <td className="px-2.5 py-1.5 text-right">{fmtNum(t.commission)}</td>
                        <td
                          className={`px-2.5 py-1.5 text-right font-medium ${
                            (t.net || 0) >= 0 ? 'text-rose-600' : 'text-emerald-600'
                          }`}
                        >
                          {fmtNum(t.net)}
                        </td>
                      </tr>
                    ))}
                    {(runDetail.trades || []).length === 0 && (
                      <tr>
                        <td colSpan={8} className="px-3 py-6 text-center text-slate-400">
                          本次回测没有产生完整交易
                        </td>
                      </tr>
                    )}
                  </tbody>
                </table>
              </div>
            )}
          </div>
        )}
      </section>
    </div>
  );
}
