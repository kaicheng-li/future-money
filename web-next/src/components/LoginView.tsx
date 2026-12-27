import { useState } from 'react';
import { useMutation, useQueryClient } from '@tanstack/react-query';
import { ShieldCheck, Activity, Layers } from 'lucide-react';
import { rpc } from '../lib/api';

export function LoginView() {
  const [isRegister, setIsRegister] = useState(false);
  const [account, setAccount] = useState('');
  const [password, setPassword] = useState('');
  const [inviteCode, setInviteCode] = useState('');
  const [error, setError] = useState('');
  const qc = useQueryClient();

  const authMutation = useMutation({
    mutationFn: () =>
      rpc(
        isRegister ? 'auth.register' : 'auth.login',
        isRegister
          ? { email: account.trim(), password, invite_code: inviteCode }
          : { email: account.trim(), password },
      ),
    onSuccess: (data) => {
      setError('');
      qc.setQueryData(['account'], data);
      qc.invalidateQueries({ queryKey: ['account'] });
    },
    onError: (e: Error) => setError(e.message),
  });

  return (
    <div className="flex min-h-screen bg-slate-950 text-slate-100">
      <div className="hidden flex-1 flex-col justify-between bg-gradient-to-br from-slate-900 via-slate-950 to-blue-950 p-12 lg:flex">
        <div className="flex items-center gap-2.5 text-lg font-semibold tracking-tight text-white">
          <ShieldCheck className="h-6 w-6 text-blue-400" />
          期货策略体检 · 量化研究工作台
        </div>
        <div className="max-w-lg space-y-6">
          <h1 className="text-4xl font-bold leading-tight tracking-tight text-white">
            先过体检，再上资金。
          </h1>
          <p className="text-base leading-relaxed text-slate-300">
            把真实手续费、平今、滑点、参数邻域稳定性与样本外表现，变成一份可复核、可验真的专业研究报告。
          </p>
          <div className="grid grid-cols-2 gap-4 pt-4">
            <div className="rounded-xl border border-white/10 bg-white/5 p-4">
              <Activity className="h-5 w-5 text-blue-400" />
              <div className="mt-2 text-sm font-medium text-white">高可用异步计算</div>
              <div className="mt-1 text-xs text-slate-400">
                PostgreSQL + Redis + 独立 C++ 引擎，支持多任务并发提交与实时推送。
              </div>
            </div>
            <div className="rounded-xl border border-white/10 bg-white/5 p-4">
              <Layers className="h-5 w-5 text-emerald-400" />
              <div className="mt-2 text-sm font-medium text-white">六项风控证据</div>
              <div className="mt-1 text-xs text-slate-400">
                参数邻域热力图、成本敏感性与 SHA-256 报告验真一次到位。
              </div>
            </div>
          </div>
        </div>
        <div className="text-xs text-slate-500">
          历史统计不保证未来收益 · 仅供量化策略研究与风控评估
        </div>
      </div>

      <div className="flex w-full items-center justify-center bg-white p-6 text-slate-900 lg:w-[480px]">
        <form
          className="w-full max-w-sm space-y-5"
          onSubmit={(e) => {
            e.preventDefault();
            setError('');
            authMutation.mutate();
          }}
        >
          <div>
            <h2 className="text-2xl font-bold tracking-tight text-slate-900">
              {isRegister ? '注册研究账户' : '登录研究工作台'}
            </h2>
            <p className="mt-1 text-sm text-slate-500">
              登录后按账户权益运行回测并保存报告
            </p>
          </div>

          {error && (
            <div className="rounded-lg border border-rose-200 bg-rose-50 px-3.5 py-2.5 text-sm text-rose-700">
              {error}
            </div>
          )}

          <div className="space-y-3.5">
            <div>
              <label className="block text-xs font-medium text-slate-700">
                {isRegister ? '邮箱' : '邮箱 / 手机号'}
              </label>
              <input
                type="text"
                inputMode="email"
                autoComplete={isRegister ? 'email' : 'username'}
                required
                value={account}
                onChange={(e) => setAccount(e.target.value)}
                placeholder={isRegister ? 'name@example.com' : '已注册的邮箱或手机号'}
                className="mt-1 w-full rounded-lg border border-slate-300 px-3.5 py-2 text-sm focus:border-blue-600 focus:outline-none focus:ring-2 focus:ring-blue-600/20"
              />
              {isRegister && (
                <p className="mt-1 text-[11px] text-slate-400">
                  直接使用邮箱创建账号，无需验证码
                </p>
              )}
            </div>

            <div>
              <label className="block text-xs font-medium text-slate-700">密码</label>
              <input
                type="password"
                required
                value={password}
                onChange={(e) => setPassword(e.target.value)}
                placeholder="6~64 位密码"
                className="mt-1 w-full rounded-lg border border-slate-300 px-3.5 py-2 text-sm focus:border-blue-600 focus:outline-none focus:ring-2 focus:ring-blue-600/20"
              />
            </div>

            {isRegister && (
              <div>
                <label className="block text-xs font-medium text-slate-700">邀请码（可选）</label>
                <input
                  value={inviteCode}
                  onChange={(e) => setInviteCode(e.target.value)}
                  placeholder="如有邀请码可填写"
                  className="mt-1 w-full rounded-lg border border-slate-300 px-3.5 py-2 text-sm focus:border-blue-600 focus:outline-none"
                />
              </div>
            )}
          </div>

          <button
            type="submit"
            disabled={authMutation.isPending}
            className="w-full rounded-lg bg-blue-600 py-2.5 text-sm font-semibold text-white hover:bg-blue-700 disabled:opacity-60"
          >
            {authMutation.isPending ? '正在处理...' : isRegister ? '注册并进入工作台' : '登录'}
          </button>

          <div className="text-center">
            <button
              type="button"
              onClick={() => {
                setIsRegister(!isRegister);
                setError('');
              }}
              className="text-xs font-medium text-blue-600 hover:text-blue-700"
            >
              {isRegister ? '已有账户，返回登录' : '没有账户？立即注册'}
            </button>
          </div>
        </form>
      </div>
    </div>
  );
}
