import { useEffect } from 'react';
import { BrowserRouter, NavLink, Route, Routes, Navigate } from 'react-router-dom';
import { useQuery } from '@tanstack/react-query';
import {
  Compass,
  Sliders,
  GitCompare,
  FileCheck2,
  Database,
  User,
  Activity,
  ShieldCheck,
  X,
  ClipboardCheck,
  BookOpen,
} from 'lucide-react';
import { rpc, STAGE_LABELS } from './lib/api';
import { useWorkbenchStore } from './store/useWorkbenchStore';
import { useJobStream } from './hooks/useJobStream';
import { LoginView } from './components/LoginView';
import { AccountDrawer } from './components/AccountDrawer';
import { StartHubView } from './views/StartHubView';
import { StrategyStudioView } from './views/StrategyStudioView';
import { RunsCompareView } from './views/RunsCompareView';
import { ReportVaultView } from './views/ReportVaultView';
import { DataSpecsView } from './views/DataSpecsView';
import { AuditView } from './views/AuditView';
import { DocsView } from './views/DocsView';
import type {
  AccountInfo,
  ActiveJob,
  ContractSpec,
  ReportItem,
  RunSummary,
  StrategySpec,
} from './types/api';

const NAV_ITEMS = [
  { to: '/', label: '启动中心', icon: Compass },
  { to: '/studio', label: '策略工坊', icon: Sliders },
  { to: '/audit', label: '成交记录体检', icon: ClipboardCheck },
  { to: '/runs', label: '运行与对比', icon: GitCompare },
  { to: '/reports', label: '报告档案库', icon: FileCheck2 },
  { to: '/data', label: '数据与合约', icon: Database },
  { to: '/docs', label: '文档中心', icon: BookOpen },
];

function WorkbenchShell({ account }: { account: AccountInfo }) {
  useJobStream();

  const activeJobs = useWorkbenchStore((s) => s.activeJobs);
  const setActiveJobs = useWorkbenchStore((s) => s.setActiveJobs);
  const setAccountDrawerOpen = useWorkbenchStore((s) => s.setAccountDrawerOpen);
  const toasts = useWorkbenchStore((s) => s.toasts);
  const dismissToast = useWorkbenchStore((s) => s.dismissToast);

  const { data: info } = useQuery({
    queryKey: ['app-info'],
    queryFn: () => rpc<{ version: string; engine: string }>('app.info'),
  });

  const { data: strategies = [] } = useQuery({
    queryKey: ['strategies'],
    queryFn: () => rpc<StrategySpec[]>('catalog.strategies'),
  });

  const { data: contracts = [] } = useQuery({
    queryKey: ['contracts'],
    queryFn: () => rpc<ContractSpec[]>('catalog.contracts'),
  });

  const { data: runsData } = useQuery({
    queryKey: ['runs', 0, ''],
    queryFn: () =>
      rpc<{ items: RunSummary[]; total: number }>('history.summaries', {
        limit: 20,
        offset: 0,
      }),
  });

  const { data: reports = [] } = useQuery({
    queryKey: ['reports'],
    queryFn: () => rpc<ReportItem[]>('reports.list'),
  });

  const { data: initialActiveJobs } = useQuery({
    queryKey: ['jobs-active'],
    queryFn: () => rpc<ActiveJob[]>('jobs.active'),
  });

  useEffect(() => {
    if (initialActiveJobs && initialActiveJobs.length > 0) {
      setActiveJobs(initialActiveJobs);
    }
  }, [initialActiveJobs, setActiveJobs]);

  return (
    <div className="flex min-h-screen bg-slate-50 text-slate-900">
      {/* Sidebar */}
      <aside className="hidden w-60 shrink-0 flex-col border-r border-slate-200 bg-white lg:flex">
        <div className="flex items-center gap-2.5 border-b border-slate-100 px-5 py-4">
          <ShieldCheck className="h-6 w-6 text-blue-600" />
          <div>
            <div className="text-sm font-bold tracking-tight text-slate-900">期货策略体检</div>
            <div className="text-[11px] text-slate-500">量化研究工作台 v2</div>
          </div>
        </div>

        <nav className="flex-1 space-y-1 p-3">
          {NAV_ITEMS.map(({ to, label, icon: Icon }) => (
            <NavLink
              key={to}
              to={to}
              end={to === '/'}
              className={({ isActive }) =>
                `flex items-center gap-3 rounded-xl px-3.5 py-2.5 text-sm font-medium transition ${
                  isActive
                    ? 'bg-blue-50 text-blue-700'
                    : 'text-slate-600 hover:bg-slate-100 hover:text-slate-900'
                }`
              }
            >
              <Icon className="h-4 w-4" />
              {label}
            </NavLink>
          ))}
        </nav>

        <div className="border-t border-slate-100 p-4 text-[11px] leading-relaxed text-slate-400">
          引擎：{info?.engine || '加载中'}
          <br />
          历史统计不保证未来收益
        </div>
      </aside>

      {/* Main Content */}
      <div className="flex min-w-0 flex-1 flex-col">
        <header className="sticky top-0 z-30 flex items-center justify-between border-b border-slate-200 bg-white/95 px-4 py-3 backdrop-blur-xs lg:px-6">
          {/* Mobile nav */}
          <div className="flex items-center gap-2 overflow-x-auto lg:hidden">
            {NAV_ITEMS.map(({ to, label }) => (
              <NavLink
                key={to}
                to={to}
                end={to === '/'}
                className={({ isActive }) =>
                  `shrink-0 rounded-lg px-2.5 py-1.5 text-xs font-medium ${
                    isActive ? 'bg-blue-600 text-white' : 'text-slate-600'
                  }`
                }
              >
                {label}
              </NavLink>
            ))}
          </div>

          <div className="hidden items-center gap-3 lg:flex">
            {activeJobs.length > 0 && (
              <div className="inline-flex items-center gap-2 rounded-full border border-blue-200 bg-blue-50 px-3 py-1 text-xs font-medium text-blue-800">
                <Activity className="h-3.5 w-3.5 animate-pulse text-blue-600" />
                {activeJobs.length} 个后台任务：
                {STAGE_LABELS[activeJobs[0].stage] || activeJobs[0].stage}
              </div>
            )}
          </div>

          <div className="flex items-center gap-3">
            <span className="hidden text-xs text-slate-500 sm:inline">
              {account.email || account.phone} ·{' '}
              {account.remaining < 0 ? '不限报告' : `余 ${account.remaining} 份报告`}
            </span>
            <button
              onClick={() => setAccountDrawerOpen(true)}
              className="inline-flex items-center gap-1.5 rounded-xl border border-slate-200 bg-white px-3 py-1.5 text-xs font-medium text-slate-700 hover:bg-slate-50"
            >
              <User className="h-3.5 w-3.5 text-blue-600" />
              账户与套餐
            </button>
          </div>
        </header>

        <main className="mx-auto w-full max-w-[1440px] flex-1 p-4 lg:p-6">
          <Routes>
            <Route
              path="/"
              element={
                <StartHubView
                  account={account}
                  strategies={strategies}
                  runs={runsData?.items || []}
                  reports={reports}
                />
              }
            />
            <Route
              path="/studio"
              element={
                <StrategyStudioView
                  account={account}
                  strategies={strategies}
                  contracts={contracts}
                />
              }
            />
            <Route path="/audit" element={<AuditView account={account} strategies={strategies} contracts={contracts} />} />
            <Route
              path="/runs"
              element={<RunsCompareView strategies={strategies} contracts={contracts} />}
            />
            <Route path="/reports" element={<ReportVaultView reports={reports} />} />
            <Route path="/data" element={<DataSpecsView contracts={contracts} />} />
            <Route path="/docs" element={<DocsView strategies={strategies} />} />
            <Route path="*" element={<Navigate to="/" replace />} />
          </Routes>
        </main>
      </div>

      <AccountDrawer account={account} />

      {/* Toasts */}
      <div className="fixed bottom-4 right-4 z-50 flex flex-col gap-2">
        {toasts.map((t) => (
          <div
            key={t.id}
            className={`flex items-center gap-2 rounded-xl px-4 py-2.5 text-xs font-medium text-white shadow-lg ${
              t.tone === 'error'
                ? 'bg-rose-600'
                : t.tone === 'success'
                  ? 'bg-emerald-600'
                  : 'bg-slate-900'
            }`}
          >
            <span>{t.message}</span>
            <button onClick={() => dismissToast(t.id)} className="opacity-70 hover:opacity-100">
              <X className="h-3.5 w-3.5" />
            </button>
          </div>
        ))}
      </div>
    </div>
  );
}

function Root() {
  const { data: account, isLoading } = useQuery({
    queryKey: ['account'],
    queryFn: () => rpc<AccountInfo | null>('auth.status'),
    retry: false,
  });

  if (isLoading) {
    return (
      <div className="flex min-h-screen items-center justify-center bg-slate-50 text-sm text-slate-500">
        正在连接量化研究工作台…
      </div>
    );
  }

  if (!account) {
    return <LoginView />;
  }

  return <WorkbenchShell account={account} />;
}

export default function App() {
  return (
    <BrowserRouter>
      <Root />
    </BrowserRouter>
  );
}
