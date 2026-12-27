import { useMemo, useState } from 'react';
import { FileText, Copy, Download, ExternalLink, X, Search } from 'lucide-react';
import { useWorkbenchStore } from '../store/useWorkbenchStore';
import type { ReportItem } from '../types/api';
import { copyText } from '../lib/clipboard';

export function ReportVaultView({ reports }: { reports: ReportItem[] }) {
  const [search, setSearch] = useState('');
  const [verdictFilter, setVerdictFilter] = useState('');
  const [viewingId, setViewingId] = useState<string | null>(null);
  const pushToast = useWorkbenchStore((s) => s.pushToast);

  const filtered = useMemo(() => {
    const q = search.trim().toLowerCase();
    return reports.filter((r) => {
      if (verdictFilter && r.verdict !== verdictFilter) return false;
      if (!q) return true;
      return (
        r.id.toLowerCase().includes(q) ||
        r.symbol.toLowerCase().includes(q) ||
        r.strategyName.toLowerCase().includes(q)
      );
    });
  }, [reports, search, verdictFilter]);

  const verdicts = useMemo(
    () => Array.from(new Set(reports.map((r) => r.verdict).filter(Boolean))),
    [reports],
  );

  const viewing = reports.find((r) => r.id === viewingId);

  return (
    <div className="space-y-5">
      <div className="flex flex-wrap items-center justify-between gap-3 rounded-2xl border border-slate-200 bg-white p-5">
        <div>
          <h1 className="text-lg font-bold text-slate-900">报告档案库</h1>
          <p className="mt-0.5 text-xs text-slate-500">
            本账户全部正式体检报告永久保存，原始 HTML 与 SHA-256 登记哈希严格一致，支持浏览器打印为 PDF。
          </p>
        </div>
        <div className="flex flex-wrap items-center gap-2.5">
          <div className="relative">
            <Search className="absolute left-2.5 top-2 h-3.5 w-3.5 text-slate-400" />
            <input
              value={search}
              onChange={(e) => setSearch(e.target.value)}
              placeholder="搜索编号 / 品种 / 策略..."
              className="rounded-lg border border-slate-300 py-1.5 pl-8 pr-3 text-xs focus:border-blue-500 focus:outline-none"
            />
          </div>
          <select
            value={verdictFilter}
            onChange={(e) => setVerdictFilter(e.target.value)}
            className="rounded-lg border border-slate-300 bg-white px-3 py-1.5 text-xs"
          >
            <option value="">全部结论</option>
            {verdicts.map((v) => (
              <option key={v} value={v}>
                {v}
              </option>
            ))}
          </select>
        </div>
      </div>

      <div className="grid gap-4 md:grid-cols-2 lg:grid-cols-3">
        {filtered.map((rep) => (
          <div
            key={rep.id}
            className="flex flex-col justify-between rounded-2xl border border-slate-200 bg-white p-5 shadow-2xs transition hover:border-blue-300"
          >
            <div>
              <div className="flex items-start justify-between gap-2">
                <div className="flex items-center gap-2">
                  <FileText className="h-4 w-4 text-blue-600" />
                  <span className="font-mono text-xs font-semibold text-slate-700">{rep.id}</span>
                </div>
                <span className="rounded-full bg-slate-100 px-2.5 py-0.5 text-[11px] font-semibold text-slate-800">
                  {rep.verdict}
                </span>
              </div>
              <h3 className="mt-3 text-base font-bold text-slate-900">
                {rep.symbol} · {rep.strategyName}
              </h3>
              <p className="mt-1 text-xs text-slate-500">
                {new Date(rep.createdAt * 1000).toLocaleString()} · 引擎 {rep.engine}
              </p>
            </div>

            <div className="mt-4 flex flex-wrap items-center gap-2 border-t border-slate-100 pt-3">
              <button
                onClick={() => setViewingId(rep.id)}
                className="rounded-lg bg-blue-600 px-3 py-1.5 text-xs font-semibold text-white hover:bg-blue-700"
              >
                打开报告
              </button>
              <a
                href={`/api/reports/${encodeURIComponent(rep.id)}?download=true`}
                className="inline-flex items-center gap-1 rounded-lg border border-slate-200 px-2.5 py-1.5 text-xs text-slate-700 hover:bg-slate-50"
              >
                <Download className="h-3.5 w-3.5" />
                HTML
              </a>
              {rep.verifyUrl && (
                <button
                  onClick={async () => {
                    const url = location.origin + rep.verifyUrl;
                    const ok = await copyText(url);
                    if (ok) {
                      pushToast('验真链接已复制', 'success');
                    } else {
                      pushToast(`复制失败，请手动复制：${url}`, 'error');
                    }
                  }}
                  className="inline-flex items-center gap-1 rounded-lg border border-slate-200 px-2.5 py-1.5 text-xs text-slate-700 hover:bg-slate-50"
                >
                  <Copy className="h-3.5 w-3.5" />
                  验真链接
                </button>
              )}
            </div>
          </div>
        ))}
        {filtered.length === 0 && (
          <div className="col-span-full rounded-2xl border border-dashed border-slate-200 bg-white py-12 text-center text-sm text-slate-400">
            没有找到匹配的体检报告，请在「策略工坊」生成完整体检报告。
          </div>
        )}
      </div>

      {/* Report Viewer Modal */}
      {viewing && (
        <div className="fixed inset-0 z-50 flex flex-col bg-slate-900/70 backdrop-blur-xs">
          <div className="flex items-center justify-between bg-slate-900 px-6 py-3 text-white">
            <div className="flex items-center gap-3">
              <span className="font-semibold">
                {viewing.symbol} · {viewing.strategyName}
              </span>
              <span className="font-mono text-xs text-slate-400">{viewing.id}</span>
            </div>
            <div className="flex items-center gap-3">
              {viewing.verifyUrl && (
                <a
                  href={viewing.verifyUrl}
                  target="_blank"
                  rel="noreferrer"
                  className="inline-flex items-center gap-1 rounded-lg bg-white/10 px-3 py-1.5 text-xs hover:bg-white/20"
                >
                  <ExternalLink className="h-3.5 w-3.5" />
                  登记核对
                </a>
              )}
              <button
                onClick={() => setViewingId(null)}
                className="rounded-lg p-1.5 text-slate-300 hover:bg-white/10 hover:text-white"
              >
                <X className="h-5 w-5" />
              </button>
            </div>
          </div>
          <iframe
            title="体检报告"
            src={`/api/reports/${encodeURIComponent(viewing.id)}`}
            sandbox="allow-scripts allow-same-origin allow-downloads allow-modals"
            className="flex-1 bg-white"
          />
        </div>
      )}
    </div>
  );
}
