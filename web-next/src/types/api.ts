export interface PlanSpec {
  price_fen: number;
  reports: number;
  days: number;
}

export interface AccountInfo {
  phone: string;
  email?: string;
  role: string;
  invite_code?: string;
  remaining: number;
  free_remaining: number | null;
  member_expires_at: number;
  access_kind: 'admin' | 'paid' | 'trial' | 'free';
  is_admin: boolean;
  is_member: boolean;
  trial_remaining: number;
  trial_expires_at: number;
  plans: Record<string, PlanSpec>;
  payment_hint?: string;
}

export interface StrategyParamSpec {
  key: number;
  label: string;
  default: string;
}

export interface StrategySpec {
  key: string;
  mode: number;
  name: string;
  group: string;
  intraday: boolean;
  description: string;
  params: StrategyParamSpec[];
}

export interface ContractSpec {
  symbol: string;
  exchange: string;
  multiplier: number;
  tick: number;
  margin: number;
  limit: number;
  fee_open_fixed: number;
  fee_open_rate: number;
  fee_close_fixed: number;
  fee_close_rate: number;
  fee_today_fixed: number;
  fee_today_rate: number;
  overridden?: boolean;
}

export interface RunQuery {
  mode: number;
  symbol: string;
  contract: string;
  start: string;
  end: string;
  params: string[];
  exchange?: string;
}

export interface RunMetrics {
  net?: number;
  annual_return?: number;
  drawdown?: number;
  drawdown_percent?: number;
  drawdown_bars?: number;
  max_margin?: number;
  sharpe?: number;
  sortino?: number;
  calmar?: number;
  volatility?: number;
  win_rate?: number;
  payoff?: number;
  profit_factor?: number;
  max_losses?: number;
  average_holding?: number;
  trades?: number;
  yearly?: Record<string, number>;
  monthly?: Record<string, number>;
  [key: string]: unknown;
}

export interface RunReportRef {
  id: string;
  hash?: string;
  verifyUrl?: string;
}

export interface RunSummary {
  id: string;
  createdAt: number;
  full: boolean;
  query: RunQuery;
  costs: Record<string, number>;
  metrics: RunMetrics;
  verdict?: string;
  engine?: string;
  provider?: string;
  coverage?: string;
  report?: RunReportRef | null;
  tradeCount?: number;
}

export interface CheckItem {
  name: string;
  status: string;
  evidence?: string;
  summary?: string;
  detail?: string;
}

export interface ScanCell {
  x: number;
  y: number;
  net: number;
}

export interface TradeRow {
  direction?: number;
  lots?: number;
  entry_time?: string;
  exit_time?: string;
  entry?: number;
  exit?: number;
  commission?: number;
  slippage?: number;
  net?: number;
  holding_bars?: number;
  entry_reason?: string;
  [key: string]: string | number | undefined;
}

export interface RunDetail extends RunSummary {
  dates?: string[];
  equity?: number[];
  drawdown?: number[];
  trades?: TradeRow[];
  checks?: CheckItem[];
  scan?: ScanCell[];
  notice?: string;
  limited?: boolean;
  valid?: boolean;
}

export interface ReportItem {
  id: string;
  createdAt: number;
  strategyName: string;
  symbol: string;
  verdict: string;
  engine: string;
  verifyUrl: string;
  runId?: string;
  metrics: RunMetrics;
}

export interface ActiveJob {
  id: string;
  stage: string;
  params?: string;
  created_at?: number;
  error?: string;
}
