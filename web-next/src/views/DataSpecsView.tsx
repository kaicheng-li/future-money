import { useState } from 'react';
import { useNavigate } from 'react-router-dom';
import { useMutation, useQueryClient } from '@tanstack/react-query';
import { Database, RotateCcw, ArrowRight } from 'lucide-react';
import { fmtPct, rpc } from '../lib/api';
import { useWorkbenchStore } from '../store/useWorkbenchStore';
import type { ContractSpec } from '../types/api';

const EDIT_FIELDS: [keyof ContractSpec, string][] = [
  ['multiplier', '合约乘数'],
  ['tick', '最小变动价位'],
  ['margin', '保证金率（0.1 = 10%）'],
  ['limit', '涨跌停幅度（0.1 = 10%）'],
  ['fee_open_fixed', '开仓手续费（元/手）'],
  ['fee_open_rate', '开仓手续费（成交额比例）'],
  ['fee_close_fixed', '平仓手续费（元/手）'],
  ['fee_close_rate', '平仓手续费（成交额比例）'],
  ['fee_today_fixed', '平今手续费（元/手）'],
  ['fee_today_rate', '平今手续费（成交额比例）'],
];

export function DataSpecsView({ contracts }: { contracts: ContractSpec[] }) {
  const navigate = useNavigate();
  const qc = useQueryClient();
  const pushToast = useWorkbenchStore((s) => s.pushToast);
  const selectedKey = useWorkbenchStore((s) => s.selectedStrategyKey);
  const updateDraft = useWorkbenchStore((s) => s.updateDraft);

  const [selectedSymbol, setSelectedSymbol] = useState(contracts[0]?.symbol || 'RB');
  const current = contracts.find((c) => c.symbol === selectedSymbol) || contracts[0];
  const [formPatch, setFormPatch] = useState<Record<string, number>>({});

  const selectSymbol = (sym: string) => {
    setSelectedSymbol(sym);
    setFormPatch({});
  };

  const saveMutation = useMutation({
    mutationFn: (reset: boolean) =>
      rpc<ContractSpec[]>(
        'contracts.save',
        reset
          ? { symbol: selectedSymbol, reset: true }
          : { symbol: selectedSymbol, patch: { ...current, ...formPatch } },
      ),
    onSuccess: (_data, reset) => {
      qc.invalidateQueries({ queryKey: ['contracts'] });
      setFormPatch({});
      pushToast(reset ? '已恢复内置默认规格' : '合约研究假设已保存，下次回测自动带入', 'success');
    },
    onError: (e: Error) => pushToast(e.message, 'error'),
  });

  if (!current) return null;

  return (
    <div className="grid gap-6 lg:grid-cols-12">
      <section className="rounded-2xl border border-slate-200 bg-white p-5 lg:col-span-7">
        <div className="flex items-start justify-between gap-3 border-b border-slate-100 pb-4">
          <div>
            <h1 className="flex items-center gap-2 text-lg font-bold text-slate-900">
              <Database className="h-5 w-5 text-blue-600" />
              数据源与 20 品种合约规格
            </h1>
            <p className="mt-1 text-xs text-slate-500">
              日线：新浪优先，Tushare 备用；分钟线：最近约 1023 根日盘。已接入 Redis 6 小时共享缓存与防击穿保护。
            </p>
          </div>
        </div>

        <div className="mt-4 overflow-x-auto">
          <table className="w-full text-left text-xs">
            <thead className="border-b border-slate-200 bg-slate-50 text-slate-600">
              <tr>
                <th className="px-3 py-2.5">品种</th>
                <th className="px-3 py-2.5">交易所</th>
                <th className="px-3 py-2.5">乘数</th>
                <th className="px-3 py-2.5">最小变动</th>
                <th className="px-3 py-2.5">保证金率</th>
                <th className="px-3 py-2.5">状态</th>
              </tr>
            </thead>
            <tbody className="divide-y divide-slate-100 tabular-nums">
              {contracts.map((c) => (
                <tr
                  key={c.symbol}
                  onClick={() => selectSymbol(c.symbol)}
                  className={`cursor-pointer transition ${
                    c.symbol === selectedSymbol ? 'bg-blue-50/70' : 'hover:bg-slate-50'
                  }`}
                >
                  <td className="px-3 py-2 font-bold text-slate-900">{c.symbol}</td>
                  <td className="px-3 py-2 text-slate-600">{c.exchange}</td>
                  <td className="px-3 py-2">{c.multiplier}</td>
                  <td className="px-3 py-2">{c.tick}</td>
                  <td className="px-3 py-2">{fmtPct(c.margin, 1)}</td>
                  <td className="px-3 py-2">
                    <span
                      className={`rounded-full px-2 py-0.5 text-[10px] font-medium ${
                        c.overridden
                          ? 'bg-amber-100 text-amber-800'
                          : 'bg-slate-100 text-slate-600'
                      }`}
                    >
                      {c.overridden ? '个人覆盖' : '内置默认'}
                    </span>
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      </section>

      <section className="rounded-2xl border border-slate-200 bg-white p-5 lg:col-span-5">
        <div className="flex items-center justify-between border-b border-slate-100 pb-3">
          <div>
            <h2 className="text-base font-bold text-slate-900">
              编辑 {current.symbol} 研究假设
            </h2>
            <p className="mt-0.5 text-xs text-slate-500">
              请按实际期货公司费率与研究区间确认，保存后立即生效。
            </p>
          </div>
          <span className="rounded-full bg-slate-100 px-2.5 py-0.5 text-xs font-medium text-slate-700">
            {current.overridden ? '已覆盖' : '默认'}
          </span>
        </div>

        <form
          className="mt-4 space-y-4"
          onSubmit={(e) => {
            e.preventDefault();
            saveMutation.mutate(false);
          }}
        >
          <div className="grid grid-cols-2 gap-3">
            {EDIT_FIELDS.map(([key, label]) => (
              <div key={key}>
                <label className="block text-[11px] font-medium text-slate-600">{label}</label>
                <input
                  type="number"
                  step="any"
                  value={formPatch[key] ?? (current[key] as number)}
                  onChange={(e) =>
                    setFormPatch((p) => ({ ...p, [key]: Number(e.target.value) }))
                  }
                  className="mt-1 w-full rounded-lg border border-slate-300 px-2.5 py-1.5 text-xs tabular-nums focus:border-blue-600 focus:outline-none"
                />
              </div>
            ))}
          </div>

          <div className="flex flex-wrap items-center gap-2.5 pt-2">
            <button
              type="submit"
              disabled={saveMutation.isPending}
              className="rounded-lg bg-blue-600 px-4 py-2 text-xs font-semibold text-white hover:bg-blue-700"
            >
              保存个人覆盖
            </button>
            <button
              type="button"
              onClick={() => saveMutation.mutate(true)}
              className="inline-flex items-center gap-1 rounded-lg border border-slate-200 px-3 py-2 text-xs text-slate-700 hover:bg-slate-50"
            >
              <RotateCcw className="h-3.5 w-3.5" />
              恢复默认
            </button>
            <button
              type="button"
              onClick={() => {
                updateDraft(selectedKey, { symbol: current.symbol, costs: {} });
                navigate('/studio');
              }}
              className="ml-auto inline-flex items-center gap-1 text-xs font-semibold text-blue-600 hover:text-blue-700"
            >
              带入策略工坊 <ArrowRight className="h-3.5 w-3.5" />
            </button>
          </div>
        </form>
      </section>
    </div>
  );
}
