import { useMutation, useQueryClient } from '@tanstack/react-query';
import { X, Copy, RefreshCw, LogOut, ShieldCheck } from 'lucide-react';
import { rpc, fmtNum } from '../lib/api';
import { useWorkbenchStore } from '../store/useWorkbenchStore';
import type { AccountInfo } from '../types/api';
import { copyText } from '../lib/clipboard';

const PLAN_NAMES: Record<string, string> = {
  single: '单份报告',
  personal: '个人版',
  professional: '专业版',
};

export function AccountDrawer({ account }: { account: AccountInfo }) {
  const open = useWorkbenchStore((s) => s.accountDrawerOpen);
  const setOpen = useWorkbenchStore((s) => s.setAccountDrawerOpen);
  const pushToast = useWorkbenchStore((s) => s.pushToast);
  const qc = useQueryClient();

  const orderMutation = useMutation({
    mutationFn: (plan: string) =>
      rpc<{ id: string; amount_fen: number }>('account.createOrder', { plan }),
    onSuccess: (order) => {
      pushToast(
        `订单 ${order.id} 已创建（¥${fmtNum(order.amount_fen / 100)}），请联系管理员确认开通`,
        'success',
      );
    },
    onError: (e: Error) => pushToast(e.message, 'error'),
  });

  const logoutMutation = useMutation({
    mutationFn: () => rpc('auth.logout'),
    onSuccess: () => {
      setOpen(false);
      qc.setQueryData(['account'], null);
      qc.invalidateQueries({ queryKey: ['account'] });
    },
  });

  if (!open) return null;

  const accessBadge =
    account.access_kind === 'admin'
      ? '管理员（不限次）'
      : account.access_kind === 'paid'
        ? '正式会员'
        : account.access_kind === 'trial'
          ? '限时试用'
          : '免费基础版';

  return (
    <div className="fixed inset-0 z-50 flex justify-end">
      <div
        className="fixed inset-0 bg-slate-900/40 backdrop-blur-[1px]"
        onClick={() => setOpen(false)}
      />
      <aside className="relative z-10 flex h-full w-full max-w-md flex-col bg-white shadow-2xl">
        <div className="flex items-center justify-between border-b border-slate-200 px-6 py-4">
          <div className="flex items-center gap-2">
            <ShieldCheck className="h-5 w-5 text-blue-600" />
            <h2 className="text-base font-semibold text-slate-900">账户与套餐额度</h2>
          </div>
          <button
            onClick={() => setOpen(false)}
            className="rounded-lg p-1.5 text-slate-400 hover:bg-slate-100 hover:text-slate-600"
          >
            <X className="h-5 w-5" />
          </button>
        </div>

        <div className="flex-1 space-y-6 overflow-y-auto p-6">
          <div className="rounded-xl border border-slate-200 bg-slate-50 p-4">
            <div className="flex items-center justify-between">
              <span className="text-sm font-medium text-slate-900">{account.email || account.phone}</span>
              <span className="rounded-full bg-blue-100 px-2.5 py-0.5 text-xs font-medium text-blue-700">
                {accessBadge}
              </span>
            </div>
            <div className="mt-4 grid grid-cols-2 gap-3 text-sm">
              <div className="rounded-lg bg-white p-3 ring-1 ring-slate-200/70">
                <div className="text-xs text-slate-500">完整体检报告额度</div>
                <div className="mt-1 text-lg font-semibold tabular-nums text-slate-900">
                  {account.remaining < 0 ? '不限' : `${account.remaining} 份`}
                </div>
              </div>
              <div className="rounded-lg bg-white p-3 ring-1 ring-slate-200/70">
                <div className="text-xs text-slate-500">本月基础回测</div>
                <div className="mt-1 text-lg font-semibold tabular-nums text-slate-900">
                  {account.free_remaining === null ? '不限' : `剩 ${account.free_remaining} 次`}
                </div>
              </div>
            </div>
            <div className="mt-3 flex items-center justify-between">
              <button
                onClick={() => qc.invalidateQueries({ queryKey: ['account'] })}
                className="inline-flex items-center gap-1.5 text-xs font-medium text-blue-600 hover:text-blue-700"
              >
                <RefreshCw className="h-3.5 w-3.5" />
                刷新额度状态
              </button>
              {account.invite_code && (
                <button
                  onClick={async () => {
                    const ok = await copyText(account.invite_code || '');
                    if (ok) {
                      pushToast('邀请码已复制', 'success');
                    } else {
                      pushToast(`复制失败，请手动记下：${account.invite_code}`, 'error');
                    }
                  }}
                  className="inline-flex items-center gap-1 text-xs text-slate-600 hover:text-slate-900"
                >
                  邀请码：{account.invite_code}
                  <Copy className="h-3 w-3" />
                </button>
              )}
            </div>
          </div>

          <div>
            <h3 className="text-sm font-semibold text-slate-900">可用套餐</h3>
            <p className="mt-1 text-xs text-slate-500">
              {account.payment_hint || '支付沿用人工确认，创建订单后请联系管理员核对开通。'}
            </p>
            <div className="mt-3 space-y-3">
              {Object.entries(account.plans || {}).map(([key, plan]) => (
                <div
                  key={key}
                  className="flex items-center justify-between rounded-xl border border-slate-200 p-4"
                >
                  <div>
                    <div className="font-medium text-slate-900">{PLAN_NAMES[key] || key}</div>
                    <div className="mt-0.5 text-xs text-slate-500">
                      {plan.reports < 0 ? '不限报告' : `${plan.reports} 份报告`} · {plan.days} 天有效
                    </div>
                  </div>
                  <div className="flex items-center gap-3">
                    <span className="text-sm font-semibold tabular-nums text-slate-900">
                      {plan.price_fen > 0 ? `¥${fmtNum(plan.price_fen / 100)}` : '待配置'}
                    </span>
                    <button
                      disabled={plan.price_fen <= 0 || orderMutation.isPending}
                      onClick={() => orderMutation.mutate(key)}
                      className="rounded-lg bg-slate-900 px-3 py-1.5 text-xs font-medium text-white hover:bg-slate-800 disabled:cursor-not-allowed disabled:bg-slate-200 disabled:text-slate-400"
                    >
                      下单
                    </button>
                  </div>
                </div>
              ))}
            </div>
          </div>
        </div>

        <div className="border-t border-slate-200 p-4">
          <button
            onClick={() => logoutMutation.mutate()}
            className="flex w-full items-center justify-center gap-2 rounded-lg border border-slate-200 py-2 text-sm font-medium text-slate-700 hover:bg-slate-50"
          >
            <LogOut className="h-4 w-4" />
            退出登录
          </button>
        </div>
      </aside>
    </div>
  );
}
