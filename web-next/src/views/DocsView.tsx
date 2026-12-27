import { useState } from 'react';
import {
  BookOpen,
  TrendingUp,
  Shield,
  BarChart3,
  FileText,
  ChevronDown,
  ChevronRight,
  AlertTriangle,
  Info,
  Target,
  Zap,
} from 'lucide-react';

interface Props {
  strategies: Array<{
    key: string;
    name: string;
    group: string;
    intraday: boolean;
    description: string;
    params: Array<{ key: number; label: string; default: string }>;
  }>;
}

const SECTIONS = [
  { id: 'intro', label: '期货入门', icon: BookOpen },
  { id: 'strategies', label: '公共策略详解', icon: TrendingUp },
  { id: 'guide', label: '使用手册', icon: FileText },
  { id: 'risk', label: '风险提示', icon: AlertTriangle },
] as const;

export function DocsView({ strategies }: Props) {
  const [activeSection, setActiveSection] = useState<string>('intro');
  const [expandedStrategy, setExpandedStrategy] = useState<string | null>(null);

  return (
    <div className="grid gap-6 lg:grid-cols-12">
      {/* Sidebar TOC */}
      <aside className="lg:col-span-3">
        <div className="sticky top-24 space-y-1 rounded-2xl border border-slate-200 bg-white p-4">
          <div className="mb-3 px-2 text-xs font-semibold uppercase tracking-wider text-slate-400">
            文档目录
          </div>
          {SECTIONS.map(({ id, label, icon: Icon }) => (
            <button
              key={id}
              onClick={() => setActiveSection(id)}
              className={`flex w-full items-center gap-2.5 rounded-lg px-3 py-2.5 text-sm font-medium transition ${
                activeSection === id
                  ? 'bg-blue-50 text-blue-700'
                  : 'text-slate-600 hover:bg-slate-50 hover:text-slate-900'
              }`}
            >
              <Icon className="h-4 w-4 shrink-0" />
              {label}
            </button>
          ))}
        </div>
      </aside>

      {/* Content */}
      <div className="lg:col-span-9">
        {activeSection === 'intro' && <IntroSection />}
        {activeSection === 'strategies' && (
          <StrategiesSection
            strategies={strategies}
            expandedStrategy={expandedStrategy}
            setExpandedStrategy={setExpandedStrategy}
          />
        )}
        {activeSection === 'guide' && <GuideSection />}
        {activeSection === 'risk' && <RiskSection />}
      </div>
    </div>
  );
}

/* ───────────────────────── 期货入门 ───────────────────────── */
function IntroSection() {
  return (
    <div className="space-y-8">
      <section className="rounded-2xl border border-slate-200 bg-white p-6">
        <h2 className="text-xl font-bold text-slate-900">期货入门：你需要知道的基础知识</h2>
        <p className="mt-2 text-sm leading-relaxed text-slate-600">
          本文档面向没有期货交易经验的用户，用最简洁的语言解释期货交易的核心概念。
        </p>

        <div className="mt-6 space-y-6">
          <div className="rounded-xl bg-blue-50/60 p-5">
            <div className="flex items-center gap-2">
              <Target className="h-5 w-5 text-blue-600" />
              <h3 className="font-semibold text-slate-900">什么是期货？</h3>
            </div>
            <p className="mt-2 text-sm leading-relaxed text-slate-700">
              期货是一种<strong>标准化合约</strong>，约定在未来某个时间以某个价格买卖某种商品（如螺纹钢、豆粕、黄金）。
              你不需要真的拥有这些商品，只需要判断价格涨跌方向，通过"做多"（看涨）或"做空"（看跌）赚取差价。
            </p>
            <div className="mt-3 grid gap-2 sm:grid-cols-2">
              <div className="rounded-lg bg-white p-3 text-xs">
                <span className="font-semibold text-rose-600">做多（买入）</span>
                <p className="mt-1 text-slate-600">预期价格上涨，先买后卖，低买高卖赚差价</p>
              </div>
              <div className="rounded-lg bg-white p-3 text-xs">
                <span className="font-semibold text-emerald-600">做空（卖出）</span>
                <p className="mt-1 text-slate-600">预期价格下跌，先卖后买，高卖低买赚差价</p>
              </div>
            </div>
          </div>

          <div className="rounded-xl bg-amber-50/60 p-5">
            <div className="flex items-center gap-2">
              <BarChart3 className="h-5 w-5 text-amber-600" />
              <h3 className="font-semibold text-slate-900">合约与乘数</h3>
            </div>
            <p className="mt-2 text-sm leading-relaxed text-slate-700">
              每个期货品种都有固定的<strong>合约乘数</strong>，决定了价格变动 1 个最小单位时你的盈亏。
              例如螺纹钢（RB）乘数为 10，价格从 3500 涨到 3510（涨 10 点），每手盈利 = 10 × 10 = <strong>100 元</strong>。
            </p>
            <table className="mt-3 w-full text-xs">
              <thead>
                <tr className="border-b border-slate-200 text-left text-slate-500">
                  <th className="pb-2 font-medium">品种</th>
                  <th className="pb-2 font-medium">代码</th>
                  <th className="pb-2 font-medium">乘数</th>
                  <th className="pb-2 font-medium">示例</th>
                </tr>
              </thead>
              <tbody className="divide-y divide-slate-100">
                {[
                  ['螺纹钢', 'RB', '10 吨/手', '涨 1 点 = 10 元/手'],
                  ['铁矿石', 'I', '100 吨/手', '涨 1 点 = 100 元/手'],
                  ['豆粕', 'M', '10 吨/手', '涨 1 点 = 10 元/手'],
                  ['黄金', 'AU', '1000 克/手', '涨 0.02 = 20 元/手'],
                  ['沪深300', 'IF', '300 元/点', '涨 1 点 = 300 元/手'],
                ].map(([name, code, mult, example]) => (
                  <tr key={code}>
                    <td className="py-1.5 font-medium text-slate-800">{name}</td>
                    <td className="py-1.5 font-mono text-blue-700">{code}</td>
                    <td className="py-1.5 text-slate-600">{mult}</td>
                    <td className="py-1.5 text-slate-500">{example}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>

          <div className="rounded-xl bg-emerald-50/60 p-5">
            <div className="flex items-center gap-2">
              <Shield className="h-5 w-5 text-emerald-600" />
              <h3 className="font-semibold text-slate-900">保证金：以小博大，也以小博爆</h3>
            </div>
            <p className="mt-2 text-sm leading-relaxed text-slate-700">
              期货采用<strong>保证金交易</strong>，你只需支付合约价值的一定比例（通常 5%–15%）即可控制全额仓位。
              这既是期货的魅力（资金效率高），也是风险所在（亏损可能超过保证金）。
            </p>
            <div className="mt-3 rounded-lg bg-white p-3 text-xs">
              <strong>例子：</strong>螺纹钢价格 3500 元/吨，乘数 10，一手合约价值 = 3500 × 10 = <strong>35,000 元</strong>。
              保证金率 7%，你只需 <strong>2,450 元</strong>即可开一手。价格涨 10 点，你赚 100 元（保证金收益率 4%）；
              价格跌 350 点（10%），你的保证金就亏完了。
            </div>
          </div>

          <div className="rounded-xl bg-rose-50/60 p-5">
            <div className="flex items-center gap-2">
              <AlertTriangle className="h-5 w-5 text-rose-600" />
              <h3 className="font-semibold text-slate-900">涨跌停与强平</h3>
            </div>
            <p className="mt-2 text-sm leading-relaxed text-slate-700">
              每个交易日价格波动有<strong>涨跌停限制</strong>（通常 ±3%–±7%），防止极端波动。
              当你的账户权益低于维持保证金时，期货公司会<strong>强制平仓</strong>（强平），可能造成巨额亏损。
            </p>
          </div>

          <div className="rounded-xl bg-slate-50 p-5">
            <div className="flex items-center gap-2">
              <Info className="h-5 w-5 text-slate-600" />
              <h3 className="font-semibold text-slate-900">主力合约与换月</h3>
            </div>
            <p className="mt-2 text-sm leading-relaxed text-slate-700">
              同一品种有多个交割月份的合约（如 RB2410、RB2501）。<strong>主力合约</strong>是持仓量和成交量最大的那个，
              通常在交割前 1–2 个月换月。回测使用"主连"数据时，换月处会出现价格跳空，这是期货回测的固有挑战。
            </p>
          </div>
        </div>
      </section>
    </div>
  );
}

/* ───────────────────────── 公共策略详解 ───────────────────────── */
function StrategiesSection({
  strategies,
  expandedStrategy,
  setExpandedStrategy,
}: {
  strategies: Props['strategies'];
  expandedStrategy: string | null;
  setExpandedStrategy: (key: string | null) => void;
}) {
  const groups = [...new Set(strategies.map((s) => s.group))];

  return (
    <div className="space-y-6">
      <section className="rounded-2xl border border-slate-200 bg-white p-6">
        <h2 className="text-xl font-bold text-slate-900">平台内置公共策略</h2>
        <p className="mt-2 text-sm text-slate-600">
          以下 {strategies.length} 个策略模板覆盖了趋势跟踪、均值回归、突破等主流交易思想。
          你无需编写代码，只需选择策略、填写参数、设定日期范围即可回测。
        </p>

        {groups.map((group) => (
          <div key={group} className="mt-6">
            <h3 className="mb-3 text-sm font-semibold text-slate-700">{group}</h3>
            <div className="space-y-2">
              {strategies
                .filter((s) => s.group === group)
                .map((s) => {
                  const expanded = expandedStrategy === s.key;
                  return (
                    <div
                      key={s.key}
                      className="overflow-hidden rounded-xl border border-slate-200"
                    >
                      <button
                        onClick={() => setExpandedStrategy(expanded ? null : s.key)}
                        className="flex w-full items-center justify-between gap-3 px-4 py-3 text-left transition hover:bg-slate-50"
                      >
                        <div className="flex items-center gap-3">
                          <span className="rounded-md bg-slate-100 px-2 py-0.5 text-[10px] font-semibold text-slate-600">
                            {s.key}
                          </span>
                          <div>
                            <div className="text-sm font-semibold text-slate-900">{s.name}</div>
                            <div className="mt-0.5 text-xs text-slate-500">{s.description}</div>
                          </div>
                        </div>
                        <div className="flex items-center gap-2">
                          {s.intraday && (
                            <span className="rounded bg-amber-100 px-1.5 py-0.5 text-[10px] font-medium text-amber-700">
                              日内
                            </span>
                          )}
                          {expanded ? (
                            <ChevronDown className="h-4 w-4 text-slate-400" />
                          ) : (
                            <ChevronRight className="h-4 w-4 text-slate-400" />
                          )}
                        </div>
                      </button>

                      {expanded && (
                        <div className="border-t border-slate-100 bg-slate-50/50 px-4 py-4">
                          <div className="grid gap-4 sm:grid-cols-2">
                            <div>
                              <div className="text-xs font-semibold text-slate-700">策略参数</div>
                              <div className="mt-2 space-y-1.5">
                                {s.params
                                  .filter((p) => p.label && !p.label.includes('滑点'))
                                  .map((p) => (
                                    <div key={p.key} className="flex items-center justify-between text-xs">
                                      <span className="text-slate-600">{p.label}</span>
                                      <span className="font-mono font-medium text-slate-900">
                                        {p.default || '留空'}
                                      </span>
                                    </div>
                                  ))}
                              </div>
                            </div>
                            <div>
                              <div className="text-xs font-semibold text-slate-700">适用场景</div>
                              <p className="mt-1.5 text-xs leading-relaxed text-slate-600">
                                {getStrategyAdvice(s.key)}
                              </p>
                            </div>
                          </div>
                        </div>
                      )}
                    </div>
                  );
                })}
            </div>
          </div>
        ))}
      </section>
    </div>
  );
}

function getStrategyAdvice(key: string): string {
  const advice: Record<string, string> = {
    boll: '趋势行情中表现较好，震荡行情中容易反复止损。适合中等周期（20-60 分钟）或日线。',
    macd: '经典趋势跟踪策略，对趋势启动和延续敏感。参数（12/26/9）是默认值，可根据品种波动率调整。',
    'dual-ma': '最简单直观的趋势策略。快线周期越短，信号越灵敏但假信号越多；慢线周期决定趋势判断的稳定性。',
    'boll-reversion': '均值回归策略，适合震荡行情。在趋势行情中可能持续亏损，需配合止损。',
    turtle: '海龟交易法则，经典的突破策略。入场周期（20日）决定突破灵敏度，离场周期（10日）决定持仓时间。',
    fieri: '日内突破策略，适合日内交易者。只在日盘交易，收盘自动平仓，不隔夜。',
    'dual-thrust': '基于昨日高低点和开盘价计算突破阈值，适合日内趋势行情。K1/K2 控制上下轨宽度。',
    'r-breaker': '结合观察、反转、突破三个价位的复杂日内策略，适合有一定经验的交易者。',
    'atr-channel': '基于 ATR（真实波幅）的动态通道，自动适应市场波动率变化。',
    momentum: '动量策略，比较当前价格与 N 日前价格，判断趋势方向。简单有效但对震荡市敏感。',
    rsi: 'RSI 超买超卖反转策略，适合震荡行情。在单边趋势中可能过早离场。',
    'ma-atr': '双均线 + ATR 止损的组合策略，在趋势跟踪基础上增加了风险控制。',
  };
  return advice[key] || '暂无详细说明。';
}

/* ───────────────────────── 使用手册 ───────────────────────── */
function GuideSection() {
  return (
    <div className="space-y-6">
      <section className="rounded-2xl border border-slate-200 bg-white p-6">
        <h2 className="text-xl font-bold text-slate-900">使用手册</h2>
        <p className="mt-2 text-sm text-slate-600">
          从注册到生成第一份体检报告的完整流程。
        </p>

        <div className="mt-6 space-y-6">
          <Step
            num={1}
            title="注册与登录"
            desc="使用邮箱或手机号注册账号，无需验证码。注册后即可获得每月 3 次免费基础回测额度。"
          />
          <Step
            num={2}
            title="选择策略与品种"
            desc="在「策略工坊」中选择一个策略模板（如双均线），选择期货品种（如螺纹钢 RB），可选填具体合约代码（如 RB2410）。"
          />
          <Step
            num={3}
            title="设置日期与参数"
            desc="选择回测的起止日期，填写策略参数（如快线周期 10、慢线周期 30）。参数留空则使用默认值。"
          />
          <Step
            num={4}
            title="确认成本假设"
            desc="检查合约乘数、手续费、保证金率等成本参数。这些参数直接影响回测结果的真实性，建议使用默认值或按实际情况调整。"
          />
          <Step
            num={5}
            title="运行回测"
            desc="点击「基础回测」快速查看结果，或「完整体检报告」生成包含六项检查的详细报告。任务在后台运行，完成后自动推送结果。"
          />
          <Step
            num={6}
            title="查看与导出"
            desc="在结果页查看净值曲线、交易明细、六项体检结论。可导出 CSV 交易明细，或生成可验真的 HTML 报告。"
          />
          <Step
            num={7}
            title="外部成交记录体检"
            desc="如果你在其他平台有交易记录，可导出 CSV 并上传到「成交记录体检」页面，系统会自动校验价格真实性、重算成本、复核收益指标。"
          />
        </div>
      </section>

      <section className="rounded-2xl border border-slate-200 bg-white p-6">
        <h2 className="text-xl font-bold text-slate-900">常见问题</h2>
        <div className="mt-4 space-y-4">
          {[
            {
              q: '回测结果和实盘为什么会有差异？',
              a: '回测使用历史数据，无法完全模拟实盘中的滑点、流动性、情绪等因素。我们的体检报告会通过成本压力测试、参数邻域分析等六项检查，帮助你评估策略的稳健性。',
            },
            {
              q: '主连数据和具体合约有什么区别？',
              a: '主连（如 RB0）是主力合约的拼接序列，换月处会有价格跳空。具体合约（如 RB2410）是单一合约，价格连续但有到期日。回测建议使用主连，但需注意换月影响。',
            },
            {
              q: '体检报告中的"六项检查"是什么？',
              a: '成本压力（手续费/滑点翻倍后是否仍盈利）、参数邻域（参数微调后是否稳定）、样本内外（后半段是否也盈利）、分年度（每年是否都盈利）、盈利集中度（收益是否依赖少数几笔）、基准对比（是否跑赢买入持有）。',
            },
            {
              q: '成交记录体检支持哪些格式？',
              a: '支持 CSV 格式，必须包含合约、方向、手数、开仓时间、平仓时间、开仓价、平仓价字段。可选包含盈亏和手续费列用于差异对比。',
            },
            {
              q: '我的数据安全吗？',
              a: '所有回测和体检在服务器端完成，成交记录仅用于分析，不会被用于其他用途。报告生成后可公开验证，但不包含你的账户信息。',
            },
          ].map((item, i) => (
            <details key={i} className="group rounded-xl border border-slate-200">
              <summary className="flex cursor-pointer items-center justify-between px-4 py-3 text-sm font-medium text-slate-900 hover:bg-slate-50">
                {item.q}
                <ChevronRight className="h-4 w-4 text-slate-400 transition group-open:rotate-90" />
              </summary>
              <div className="border-t border-slate-100 px-4 py-3 text-sm leading-relaxed text-slate-600">
                {item.a}
              </div>
            </details>
          ))}
        </div>
      </section>
    </div>
  );
}

function Step({ num, title, desc }: { num: number; title: string; desc: string }) {
  return (
    <div className="flex gap-4">
      <div className="flex h-8 w-8 shrink-0 items-center justify-center rounded-full bg-blue-600 text-sm font-bold text-white">
        {num}
      </div>
      <div>
        <div className="text-sm font-semibold text-slate-900">{title}</div>
        <p className="mt-1 text-sm leading-relaxed text-slate-600">{desc}</p>
      </div>
    </div>
  );
}

/* ───────────────────────── 风险提示 ───────────────────────── */
function RiskSection() {
  return (
    <div className="space-y-6">
      <section className="rounded-2xl border border-rose-200 bg-rose-50/50 p-6">
        <div className="flex items-center gap-3">
          <AlertTriangle className="h-6 w-6 text-rose-600" />
          <h2 className="text-xl font-bold text-slate-900">风险提示</h2>
        </div>
        <div className="mt-4 space-y-4 text-sm leading-relaxed text-slate-700">
          <p>
            <strong>本平台仅提供策略研究与回测工具，不构成投资建议。</strong>
            历史回测结果不代表未来收益，所有策略均存在亏损风险。
          </p>
          <p>
            期货交易具有高杠杆特性，可能导致本金全部亏损甚至负债。
            请根据自身风险承受能力谨慎决策，切勿投入无法承受损失的资金。
          </p>
          <p>
            本平台不提供实盘交易功能，不代客理财，不承诺收益。
            所有策略模板仅供研究参考，实际交易需自行承担风险。
          </p>
          <div className="rounded-xl border border-rose-200 bg-white p-4">
            <div className="flex items-center gap-2 text-xs font-semibold text-rose-800">
              <Zap className="h-4 w-4" />
              特别提示
            </div>
            <ul className="mt-2 list-inside list-disc space-y-1 text-xs text-rose-700">
              <li>回测使用历史数据，无法预测未来行情</li>
              <li>实盘交易存在滑点、流动性、情绪等回测无法模拟的因素</li>
              <li>过拟合是策略失效的主要原因，体检报告可帮助识别但不能完全避免</li>
              <li>任何声称"稳赚不赔"的策略或服务均为骗局，请勿轻信</li>
            </ul>
          </div>
        </div>
      </section>
    </div>
  );
}
