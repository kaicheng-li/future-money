export class ApiError extends Error {
  code?: string;
  status?: number;
  constructor(message: string, code?: string, status?: number) {
    super(message);
    this.code = code;
    this.status = status;
  }
}

export async function rpc<T>(method: string, params: Record<string, unknown> = {}): Promise<T> {
  const res = await fetch('/api/rpc', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    credentials: 'same-origin',
    body: JSON.stringify({ method, params }),
  });
  const json = await res.json().catch(() => ({ ok: false, message: '服务响应格式异常' }));
  if (!res.ok || !json.ok) {
    throw new ApiError(json.message || '请求失败', json.code, res.status);
  }
  return json.data as T;
}

export function fmtNum(v: number | undefined | null, digits = 2): string {
  if (v === undefined || v === null || Number.isNaN(v)) return '—';
  return Number(v).toLocaleString('zh-CN', {
    minimumFractionDigits: digits,
    maximumFractionDigits: digits,
  });
}

export function fmtPct(v: number | undefined | null, digits = 2): string {
  if (v === undefined || v === null || Number.isNaN(v)) return '—';
  return `${(v * 100).toFixed(digits)}%`;
}

export const STAGE_RANK: Record<string, number> = {
  queued: 0,
  reserving: 1,
  running: 2,
  computed: 3,
  registering: 4,
  done: 5,
  failed: 5,
};

export const STAGE_LABELS: Record<string, string> = {
  queued: '排队等待计算资源',
  reserving: '校验并预扣额度',
  running: '拉取行情并运行 C++ 引擎',
  computed: '计算完成，正在落库',
  registering: '生成并登记 SHA-256 报告',
  done: '已完成',
  failed: '运行失败',
};
