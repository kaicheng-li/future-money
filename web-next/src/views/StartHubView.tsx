import { useNavigate } from 'react-router-dom';
import {
  Rocket,
  ShieldAlert,
  GitCompare,
  ArrowRight,
  FileCheck2,
  Clock,
  Sparkles,
  CheckCircle2,
  ClipboardCheck,
} from 'lucide-react';
import { fmtNum, fmtPct, STAGE_LABELS } from '../lib/api';
import { useWorkbenchStore } from '../store/useWorkbenchStore';
import type { AccountInfo, ReportItem, RunSummary, StrategySpec } from '../types/api';

interface Props {
  account: AccountInfo;
  strategies: StrategySpec[];
  runs: RunSummary[];
  reports: ReportItem[];
}

export function StartHubView({ account, strategies, runs, reports }: Props) {
  const navigate = useNavigate();
  const setSelectedStrategyKey = useWorkbenchStore((s) => s.setSelectedStrategyKey);
  const setActiveRunId = useWorkbenchStore((s) => s.setActiveRunId);
  const activeJobs = useWorkbenchStore((s) => s.activeJobs);

  const quickStart = (strategyKey: string) => {
    setSelectedStrategyKey(strategyKey);
    navigate('/studio');
  };

  return (
    <div className="space-y-8">
      {/* Hero & Guided Entry */}
      <section className="rounded-2xl border border-slate-200 bg-white p-6 shadow-xs lg:p-8">
        <div className="flex flex-col justify-between gap-6 lg:flex-row lg:items-center">
          <div className="max-w-2xl">
            <div className="inline-flex items-center gap-1.5 rounded-full bg-blue-50 px-3 py-1 text-xs font-medium text-blue-700">
              <Sparkles className="h-3.5 w-3.5" />
              量化研究启动中心 · 目标导向工作台
            </div>
            <h1 className="mt-3 text-2xl font-bold tracking-tight text-slate-900">
              不知道从哪开始？选择一个研究目标直接进入
            </h1>
            <p className="mt-2 text-sm leading-relaxed text-slate-600">
              不再需要按顺序翻找 6 个页面。所有策略选择、参数配置、真实成本假设与六项体检结果均已在「策略工坊」中打通，支持多任务并发运行与实时推送。
            </p>
          </div>
          <div className="flex shrink-0 gap-3">
            <div className="rounded-xl border border-slate-200 bg-slate-50 px-4 py-3 text-right">
              <div className="text-xs text-slate-500">可用体检报告</div>
              <div className="mt-0.5 text-xl font-bold tabular-nums text-slate-900">
                {account.remaining < 0 ? '不限' : `${account.remaining} 份`}
              </div>
            </div>
            <div className="rounded-xl border border-slate-200 bg-slate-50 px-4 py-3 text-right">
              <div className="text-xs text-slate-500">本月基础回测</div>
              <div className="mt-0.5 text-xl font-bold tabular-nums text-slate-900">
                {account.free_remaining === null ? '不限' : `剩 ${account.free_remaining} 次`}
              </div>
            </div>
          </div>
        </div>

        {/* 4 Scenario Entry Cards */}
        <div className="mt-6 grid gap-4 md:grid-cols-2 xl:grid-cols-4">
          <button
            onClick={() => quickStart(strategies[2]?.key || strategies[0]?.key || 'dual-ma')}
            className="group flex flex-col justify-between rounded-xl border border-slate-200 bg-slate-50/70 p-5 text-left transition hover:border-blue-500 hover:bg-blue-50/40"
          >
            <div>
              <div className="flex h-10 w-10 items-center justify-center rounded-lg bg-blue-600 text-white">
                <Rocket className="h-5 w-5" />
              </div>
              <h3 className="mt-4 text-base font-semibold text-slate-900">
                1. 快速验证策略想法
              </h3>
              <p className="mt-1.5 text-xs leading-relaxed text-slate-600">
                直接进入策略工坊，默认载入经典双均线与螺纹钢 RB 合约，30 秒内跑出净值曲线与交易明细。
              </p>
            </div>
            <span className="mt-4 inline-flex items-center gap-1 text-xs font-semibold text-blue-600 group-hover:translate-x-0.5">
              进入策略工坊 <ArrowRight className="h-3.5 w-3.5" />
            </span>
          </button>

          <button
            onClick={() => quickStart(strategies[0]?.key || 'boll')}
            className="group flex flex-col justify-between rounded-xl border border-slate-200 bg-slate-50/70 p-5 text-left transition hover:border-emerald-500 hover:bg-emerald-50/40"
          >
            <div>
              <div className="flex h-10 w-10 items-center justify-center rounded-lg bg-emerald-600 text-white">
                <ShieldAlert className="h-5 w-5" />
              </div>
              <h3 className="mt-4 text-base font-semibold text-slate-900">
                2. 实盘前深度风险体检
              </h3>
              <p className="mt-1.5 text-xs leading-relaxed text-slate-600">
                运行六项风控核验（成本敏感性、样本外、80%-120% 参数邻域热力图），生成可验真 SHA-256 报告。
              </p>
            </div>
            <span className="mt-4 inline-flex items-center gap-1 text-xs font-semibold text-emerald-600 group-hover:translate-x-0.5">
              去生成体检报告 <ArrowRight className="h-3.5 w-3.5" />
            </span>
          </button>

          <button
            onClick={() => navigate('/audit')}
            className="group flex flex-col justify-between rounded-xl border border-slate-200 bg-slate-50/70 p-5 text-left transition hover:border-violet-500 hover:bg-violet-50/40"
          >
            <div>
              <div className="flex h-10 w-10 items-center justify-center rounded-lg bg-violet-600 text-white">
                <ClipboardCheck className="h-5 w-5" />
              </div>
              <h3 className="mt-4 text-base font-semibold text-slate-900">
                3. 外部成交记录体检
              </h3>
              <p className="mt-1.5 text-xs leading-relaxed text-slate-600">
                上传从其他平台导出的成交 CSV，自动复核手续费、验证成交价真实性、检测统计不可能的完美时机。
              </p>
            </div>
            <span className="mt-4 inline-flex items-center gap-1 text-xs font-semibold text-violet-600 group-hover:translate-x-0.5">
              导入成交记录 <ArrowRight className="h-3.5 w-3.5" />
            </span>
          </button>

          <button
            onClick={() => navigate('/runs')}
            className="group flex flex-col justify-between rounded-xl border border-slate-200 bg-slate-50/70 p-5 text-left transition hover:border-indigo-500 hover:bg-indigo-50/40"
          >
            <div>
              <div className="flex h-10 w-10 items-center justify-center rounded-lg bg-indigo-600 text-white">
                <GitCompare className="h-5 w-5" />
              </div>
              <h3 className="mt-4 text-base font-semibold text-slate-900">
                4. 历史对比与报告档案
              </h3>
              <p className="mt-1.5 text-xs leading-relaxed text-slate-600">
                查看所有历史回测摘要，勾选最多 3 份记录并排对比收益风险指标，或导出正式 HTML / PDF 报告。
              </p>
            </div>
            <span className="mt-4 inline-flex items-center gap-1 text-xs font-semibold text-indigo-600 group-hover:translate-x-0.5">
              查看运行与对比 <ArrowRight className="h-3.5 w-3.5" />
            </span>
          </button>
        </div>

        {/* 4-Step Visual Workflow Strip */}
        <div className="mt-6 flex flex-wrap items-center gap-2 rounded-xl bg-slate-100/80 px-4 py-3 text-xs text-slate-600">
          <span className="font-semibold text-slate-800">研究闭环参考：</span>
          {[
            ['选策略与品种', '/studio'],
            ['确认真实成本假设', '/data'],
            ['并发回测 / 六项体检', '/studio'],
            ['外部成交记录体检', '/audit'],
            ['对比与存档验真', '/reports'],
          ].map(([label, path], idx) => (
            <button
              key={label}
              onClick={() => navigate(path)}
              className="inline-flex items-center gap-1.5 rounded-md bg-white px-2.5 py-1 font-medium text-slate-700 shadow-2xs hover:text-blue-600"
            >
              <CheckCircle2 className="h-3.5 w-3.5 text-blue-500" />
              {idx + 1}. {label}
            </button>
          ))}
        </div>
      </section>

      {/* Active Jobs if any */}
      {activeJobs.length > 0 && (
        <section className="rounded-xl border border-blue-200 bg-blue-50/70 p-4">
          <div className="flex items-center gap-2 text-sm font-semibold text-blue-900">
            <Clock className="h-4 w-4 animate-spin" />
            正在后台运行的计算任务（{activeJobs.length}）
          </div>
          <div className="mt-2 grid gap-2 sm:grid-cols-2 lg:grid-cols-3">
            {activeJobs.map((j) => (
              <div
                key={j.id}
                className="flex items-center justify-between rounded-lg bg-white px-3 py-2 text-xs shadow-2xs"
              >
                <span className="font-mono text-slate-500">{j.id.slice(0, 8)}</span>
                <span className="font-medium text-blue-700">
                  {STAGE_LABELS[j.stage] || j.stage}
                </span>
              </div>
            ))}
          </div>
        </section>
      )}

      {/* Recent Runs & Reports */}
      <div className="grid gap-6 lg:grid-cols-2">
        <section className="rounded-2xl border border-slate-200 bg-white p-6">
          <div className="flex items-center justify-between">
            <h2 className="text-base font-semibold text-slate-900">最近回测记录</h2>
            <button
              onClick={() => navigate('/runs')}
              className="text-xs font-medium text-blue-600 hover:text-blue-700"
            >
              全部记录 →
            </button>
          </div>
          <div className="mt-4 divide-y divide-slate-100">
            {runs.slice(0, 5).map((r) => {
              const st = strategies.find((s) => s.mode === r.query?.mode);
              return (
                <button
                  key={r.id}
                  onClick={() => {
                    if (st) setSelectedStrategyKey(st.key);
                    setActiveRunId(r.id);
                    navigate('/studio');
                  }}
                  className="flex w-full items-center justify-between py-3 text-left hover:bg-slate-50/80"
                >
                  <div>
                    <div className="text-sm font-medium text-slate-900">
                      {r.query?.symbol} · {st?.name || `策略#${r.query?.mode}`}
                    </div>
                    <div className="mt-0.5 text-xs text-slate-500">
                      {r.query?.start} ~ {r.query?.end} · {r.full ? '完整体检' : '基础回测'}
                    </div>
                  </div>
                  <div className="text-right">
                    <div
                      className={`text-sm font-semibold tabular-nums ${
                        (r.metrics?.net || 0) >= 0 ? 'text-rose-600' : 'text-emerald-600'
                      }`}
                    >
                      {fmtNum(r.metrics?.net)} 元
                    </div>
                    <div className="text-xs text-slate-500 tabular-nums">
                      回撤 {fmtPct(r.metrics?.drawdown_percent)}
                    </div>
                  </div>
                </button>
              );
            })}
            {runs.length === 0 && (
              <div className="py-8 text-center text-sm text-slate-400">
                还没有运行记录，点击上方「快速验证策略想法」开始第一次回测。
              </div>
            )}
          </div>
        </section>

        <section className="rounded-2xl border border-slate-200 bg-white p-6">
          <div className="flex items-center justify-between">
            <h2 className="text-base font-semibold text-slate-900">最近体检报告</h2>
            <button
              onClick={() => navigate('/reports')}
              className="text-xs font-medium text-blue-600 hover:text-blue-700"
            >
              报告档案库 →
            </button>
          </div>
          <div className="mt-4 divide-y divide-slate-100">
            {reports.slice(0, 5).map((rep) => (
              <div
                key={rep.id}
                className="flex items-center justify-between py-3"
              >
                <div className="flex items-center gap-3">
                  <FileCheck2 className="h-4 w-4 text-blue-600" />
                  <div>
                    <div className="text-sm font-medium text-slate-900">
                      {rep.symbol} · {rep.strategyName}
                    </div>
                    <div className="mt-0.5 text-xs text-slate-500">
                      {new Date(rep.createdAt * 1000).toLocaleString()} · {rep.id}
                    </div>
                  </div>
                </div>
                <span className="rounded-full bg-slate-100 px-2.5 py-0.5 text-xs font-medium text-slate-700">
                  {rep.verdict}
                </span>
              </div>
            ))}
            {reports.length === 0 && (
              <div className="py-8 text-center text-sm text-slate-400">
                暂无已登记的正式体检报告。
              </div>
            )}
          </div>
        </section>
      </div>
    </div>
  );
}
