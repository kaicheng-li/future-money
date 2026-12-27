import { useState } from 'react';
import { useNavigate } from 'react-router-dom';
import { useQuery } from '@tanstack/react-query';
import { GitCompare, ChevronLeft, ChevronRight, Eye } from 'lucide-react';
import { fmtNum, fmtPct, rpc } from '../lib/api';
import { useWorkbenchStore } from '../store/useWorkbenchStore';
import type { ContractSpec, RunSummary, StrategySpec } from '../types/api';

interface Props {
  strategies: StrategySpec[];
  contracts: ContractSpec[];
}

export function RunsCompareView({ strategies, contracts }: Props) {
  const navigate = useNavigate();
  const [page, setPage] = useState(0);
  const [symbolFilter, setSymbolFilter] = useState('');
  const [showCompare, setShowCompare] = useState(false);

  const compareIds = useWorkbenchStore((s) => s.compareIds);
  const toggleCompareId = useWorkbenchStore((s) => s.toggleCompareId);
  const clearCompareIds = useWorkbenchStore((s) => s.clearCompareIds);
  const setActiveRunId = useWorkbenchStore((s) => s.setActiveRunId);
  const setSelectedStrategyKey = useWorkbenchStore((s) => s.setSelectedStrategyKey);

  const limit = 20;
  const { data, isLoading } = useQuery({
    queryKey: ['runs', page, symbolFilter],
    queryFn: () =>
      rpc<{ items: RunSummary[]; total: number }>('history.summaries', {
        limit,
        offset: page * limit,
        symbol: symbolFilter || null,
      }),
  });

  const items = data?.items || [];
  const total = data?.total || 0;
  const totalPages = Math.max(1, Math.ceil(total / limit));
  const comparedRuns = items.filter((r) => compareIds.includes(r.id));

  return (
    <div className="space-y-5">
      <div className="flex flex-wrap items-center justify-between gap-3 rounded-2xl border border-slate-200 bg-white p-5">
        <div>
          <h1 className="text-lg font-bold text-slate-900">运行记录与多维对比</h1>
          <p className="mt-0.5 text-xs text-slate-500">
            采用分页摘要加载，秒级响应。勾选任意 2~3 条记录即可并排对比绩效指标与风控结论。
          </p>
        </div>
        <div className="flex items-center gap-2.5">
          <select
            value={symbolFilter}
            onChange={(e) => {
              setSymbolFilter(e.target.value);
              setPage(0);
            }}
            className="rounded-lg border border-slate-300 bg-white px-3 py-1.5 text-xs"
          >
            <option value="">全部品种</option>
            {contracts.map((c) => (
              <option key={c.symbol} value={c.symbol}>
                {c.symbol}
              </option>
            ))}
          </select>
          {compareIds.length > 0 && (
            <button
              onClick={() => clearCompareIds()}
              className="rounded-lg border border-slate-200 px-3 py-1.5 text-xs text-slate-600 hover:bg-slate-50"
            >
              清空选择
            </button>
          )}
          <button
            disabled={compareIds.length < 2}
            onClick={() => setShowCompare(!showCompare)}
            className="inline-flex items-center gap-1.5 rounded-lg bg-blue-600 px-3.5 py-1.5 text-xs font-semibold text-white hover:bg-blue-700 disabled:bg-slate-200 disabled:text-slate-400"
          >
            <GitCompare className="h-3.5 w-3.5" />
            并排对比 ({compareIds.length}/3)
          </button>
        </div>
      </div>

      {showCompare && comparedRuns.length >= 2 && (
        <section className="rounded-2xl border border-blue-200 bg-blue-50/40 p-5">
          <div className="mb-3 flex items-center justify-between">
            <h2 className="text-sm font-bold text-slate-900">并排对比视图</h2>
            <button
              onClick={() => setShowCompare(false)}
              className="text-xs font-medium text-blue-600"
            >
              收起对比
            </button>
          </div>
          <div className="grid gap-4 md:grid-cols-3">
            {comparedRuns.map((r) => {
              const st = strategies.find((s) => s.mode === r.query?.mode);
              return (
                <div key={r.id} className="rounded-xl border border-slate-200 bg-white p-4">
                  <div className="font-semibold text-slate-900">
                    {r.query?.symbol} · {st?.name}
                  </div>
                  <div className="mt-0.5 text-xs text-slate-500">
                    {r.query?.start} ~ {r.query?.end}
                  </div>
                  <dl className="mt-3 space-y-1.5 text-xs">
                    <div className="flex justify-between">
                      <dt className="text-slate-500">净盈亏</dt>
                      <dd className="font-semibold tabular-nums">{fmtNum(r.metrics?.net)} 元</dd>
                    </div>
                    <div className="flex justify-between">
                      <dt className="text-slate-500">年化收益</dt>
                      <dd className="font-semibold tabular-nums">{fmtPct(r.metrics?.annual_return)}</dd>
                    </div>
                    <div className="flex justify-between">
                      <dt className="text-slate-500">最大回撤</dt>
                      <dd className="font-semibold tabular-nums">{fmtPct(r.metrics?.drawdown_percent)}</dd>
                    </div>
                    <div className="flex justify-between">
                      <dt className="text-slate-500">Sharpe</dt>
                      <dd className="font-semibold tabular-nums">{fmtNum(r.metrics?.sharpe)}</dd>
                    </div>
                    <div className="flex justify-between">
                      <dt className="text-slate-500">胜率</dt>
                      <dd className="font-semibold tabular-nums">{fmtPct(r.metrics?.win_rate)}</dd>
                    </div>
                    <div className="flex justify-between">
                      <dt className="text-slate-500">参数</dt>
                      <dd className="font-mono text-slate-700">
                        {(r.query?.params || []).filter(Boolean).join(' / ') || '默认'}
                      </dd>
                    </div>
                  </dl>
                </div>
              );
            })}
          </div>
        </section>
      )}

      <div className="overflow-hidden rounded-2xl border border-slate-200 bg-white">
        <table className="w-full text-left text-xs">
          <thead className="border-b border-slate-200 bg-slate-50 text-slate-600">
            <tr>
              <th className="px-4 py-3">对比</th>
              <th className="px-4 py-3">时间</th>
              <th className="px-4 py-3">品种 / 策略</th>
              <th className="px-4 py-3">类型</th>
              <th className="px-4 py-3 text-right">净盈亏</th>
              <th className="px-4 py-3 text-right">最大回撤</th>
              <th className="px-4 py-3 text-right">Sharpe</th>
              <th className="px-4 py-3 text-right">操作</th>
            </tr>
          </thead>
          <tbody className="divide-y divide-slate-100">
            {isLoading ? (
              <tr>
                <td colSpan={8} className="px-4 py-10 text-center text-slate-400">
                  正在加载运行记录…
                </td>
              </tr>
            ) : items.length === 0 ? (
              <tr>
                <td colSpan={8} className="px-4 py-10 text-center text-slate-400">
                  暂无符合条件的运行记录
                </td>
              </tr>
            ) : (
              items.map((r) => {
                const st = strategies.find((s) => s.mode === r.query?.mode);
                return (
                  <tr key={r.id} className="hover:bg-slate-50/80">
                    <td className="px-4 py-3">
                      <input
                        type="checkbox"
                        checked={compareIds.includes(r.id)}
                        onChange={() => toggleCompareId(r.id)}
                        className="h-4 w-4 rounded border-slate-300"
                      />
                    </td>
                    <td className="px-4 py-3 text-slate-500">
                      {new Date(r.createdAt * 1000).toLocaleString()}
                    </td>
                    <td className="px-4 py-3 font-medium text-slate-900">
                      {r.query?.symbol} · {st?.name || `策略#${r.query?.mode}`}
                    </td>
                    <td className="px-4 py-3">
                      <span
                        className={`rounded-full px-2 py-0.5 text-[11px] font-medium ${
                          r.full
                            ? 'bg-blue-100 text-blue-800'
                            : 'bg-slate-100 text-slate-700'
                        }`}
                      >
                        {r.full ? r.verdict || '完整体检' : '基础回测'}
                      </span>
                    </td>
                    <td
                      className={`px-4 py-3 text-right font-semibold tabular-nums ${
                        (r.metrics?.net || 0) >= 0 ? 'text-rose-600' : 'text-emerald-600'
                      }`}
                    >
                      {fmtNum(r.metrics?.net)}
                    </td>
                    <td className="px-4 py-3 text-right tabular-nums">
                      {fmtPct(r.metrics?.drawdown_percent)}
                    </td>
                    <td className="px-4 py-3 text-right tabular-nums">
                      {fmtNum(r.metrics?.sharpe)}
                    </td>
                    <td className="px-4 py-3 text-right">
                      <button
                        onClick={() => {
                          if (st) setSelectedStrategyKey(st.key);
                          setActiveRunId(r.id);
                          navigate('/studio');
                        }}
                        className="inline-flex items-center gap-1 font-medium text-blue-600 hover:text-blue-700"
                      >
                        <Eye className="h-3.5 w-3.5" />
                        在工坊打开
                      </button>
                    </td>
                  </tr>
                );
              })
            )}
          </tbody>
        </table>

        {/* Pagination */}
        <div className="flex items-center justify-between border-t border-slate-200 px-4 py-3 text-xs text-slate-600">
          <span>共 {total} 条记录</span>
          <div className="flex items-center gap-2">
            <button
              disabled={page === 0}
              onClick={() => setPage((p) => Math.max(0, p - 1))}
              className="inline-flex items-center gap-1 rounded border border-slate-200 px-2.5 py-1 disabled:opacity-40"
            >
              <ChevronLeft className="h-3.5 w-3.5" /> 上一页
            </button>
            <span>
              {page + 1} / {totalPages}
            </span>
            <button
              disabled={page + 1 >= totalPages}
              onClick={() => setPage((p) => p + 1)}
              className="inline-flex items-center gap-1 rounded border border-slate-200 px-2.5 py-1 disabled:opacity-40"
            >
              下一页 <ChevronRight className="h-3.5 w-3.5" />
            </button>
          </div>
        </div>
      </div>
    </div>
  );
}
