"""外部成交记录体检模块。
接收用户提交的 CSV 成交记录，进行：
1. 解析与字段校验
2. 成本重算（手续费、滑点、保证金）
3. 价格真实性校验（成交价是否在当日高低范围内）
4. 收益与回撤指标复核
5. 生成可读报告
"""
import csv
import io
import json
import math
import statistics
import time
from typing import Optional

import httpx

import cache
import db

# ───────────────────────── 合约规格 ─────────────────────────
# 仅含常见品种，补充优先从 C++ catalog 对照
CONTRACT_SPECS: dict[str, dict] = {
    "RB": {"name": "螺纹钢", "exchange": "上期所", "multiplier": 10, "tick": 1,
           "margin": 0.07, "fee_open_rate": 0.0001, "fee_close_rate": 0.0001,
           "fee_today_rate": 0.0, "fee_open_fixed": 0, "fee_close_fixed": 0, "fee_today_fixed": 0},
    "HC": {"name": "热轧卷板", "exchange": "上期所", "multiplier": 10, "tick": 1,
           "margin": 0.07, "fee_open_rate": 0.0001, "fee_close_rate": 0.0001,
           "fee_today_rate": 0.0, "fee_open_fixed": 0, "fee_close_fixed": 0, "fee_today_fixed": 0},
    "I":  {"name": "铁矿石", "exchange": "大商所", "multiplier": 100, "tick": 0.5,
           "margin": 0.07, "fee_open_rate": 0.0, "fee_close_rate": 0.0,
           "fee_today_rate": 0.0, "fee_open_fixed": 3, "fee_close_fixed": 3, "fee_today_fixed": 3},
    "MA": {"name": "甲醇", "exchange": "郑商所", "multiplier": 10, "tick": 1,
           "margin": 0.06, "fee_open_rate": 0.0, "fee_close_rate": 0.0,
           "fee_today_rate": 0.0, "fee_open_fixed": 2, "fee_close_fixed": 2, "fee_today_fixed": 0},
    "SA": {"name": "纯碱", "exchange": "郑商所", "multiplier": 20, "tick": 1,
           "margin": 0.06, "fee_open_rate": 0.0, "fee_close_rate": 0.0,
           "fee_today_rate": 0.0, "fee_open_fixed": 2, "fee_close_fixed": 2, "fee_today_fixed": 0},
    "TA": {"name": "PTA", "exchange": "郑商所", "multiplier": 5, "tick": 2,
           "margin": 0.06, "fee_open_rate": 0.0, "fee_close_rate": 0.0,
           "fee_today_rate": 0.0, "fee_open_fixed": 3, "fee_close_fixed": 3, "fee_today_fixed": 0},
    "V":  {"name": "PVC", "exchange": "大商所", "multiplier": 5, "tick": 5,
           "margin": 0.06, "fee_open_rate": 0.0, "fee_close_rate": 0.0,
           "fee_today_rate": 0.0, "fee_open_fixed": 2, "fee_close_fixed": 2, "fee_today_fixed": 0},
    "M":  {"name": "豆粕", "exchange": "大商所", "multiplier": 10, "tick": 1,
           "margin": 0.06, "fee_open_rate": 0.0, "fee_close_rate": 0.0,
           "fee_today_rate": 0.0, "fee_open_fixed": 1.5, "fee_close_fixed": 1.5, "fee_today_fixed": 0},
    "Y":  {"name": "豆油", "exchange": "大商所", "multiplier": 10, "tick": 2,
           "margin": 0.06, "fee_open_rate": 0.0, "fee_close_rate": 0.0,
           "fee_today_rate": 0.0, "fee_open_fixed": 2.5, "fee_close_fixed": 2.5, "fee_today_fixed": 0},
    "P":  {"name": "棕榈油", "exchange": "大商所", "multiplier": 10, "tick": 2,
           "margin": 0.06, "fee_open_rate": 0.0, "fee_close_rate": 0.0,
           "fee_today_rate": 0.0, "fee_open_fixed": 2.5, "fee_close_fixed": 2.5, "fee_today_fixed": 0},
    "SR": {"name": "白糖", "exchange": "郑商所", "multiplier": 10, "tick": 1,
           "margin": 0.07, "fee_open_rate": 0.0003, "fee_close_rate": 0.0003,
           "fee_today_rate": 0.0, "fee_open_fixed": 0, "fee_close_fixed": 0, "fee_today_fixed": 0},
    "CF": {"name": "棉花", "exchange": "郑商所", "multiplier": 5, "tick": 5,
           "margin": 0.07, "fee_open_rate": 0.00018, "fee_close_rate": 0.00018,
           "fee_today_rate": 0.0, "fee_open_fixed": 0, "fee_close_fixed": 0, "fee_today_fixed": 0},
    "AL": {"name": "铝", "exchange": "上期所", "multiplier": 5, "tick": 5,
           "margin": 0.06, "fee_open_fixed": 3, "fee_close_fixed": 3, "fee_today_fixed": 0,
           "fee_open_rate": 0.0, "fee_close_rate": 0.0, "fee_today_rate": 0.0},
    "CU": {"name": "铜", "exchange": "上期所", "multiplier": 5, "tick": 10,
           "margin": 0.07, "fee_open_rate": 0.00005, "fee_close_rate": 0.00005,
           "fee_today_rate": 0.0, "fee_open_fixed": 0, "fee_close_fixed": 0, "fee_today_fixed": 0},
    "NI": {"name": "镍", "exchange": "上期所", "multiplier": 1, "tick": 10,
           "margin": 0.09, "fee_open_rate": 0.00009, "fee_close_rate": 0.00009,
           "fee_today_rate": 0.0, "fee_open_fixed": 0, "fee_close_fixed": 0, "fee_today_fixed": 0},
    "AG": {"name": "白银", "exchange": "上期所", "multiplier": 15, "tick": 1,
           "margin": 0.08, "fee_open_rate": 0.00005, "fee_close_rate": 0.00005,
           "fee_today_rate": 0.0, "fee_open_fixed": 0, "fee_close_fixed": 0, "fee_today_fixed": 0},
    "AU": {"name": "黄金", "exchange": "上期所", "multiplier": 1000, "tick": 0.02,
           "margin": 0.07, "fee_open_rate": 0.0001, "fee_close_rate": 0.0001,
           "fee_today_rate": 0.0, "fee_open_fixed": 0, "fee_close_fixed": 0, "fee_today_fixed": 0},
    "IF": {"name": "沪深300股指", "exchange": "中金所", "multiplier": 300, "tick": 0.2,
           "margin": 0.12, "fee_open_rate": 0.00023, "fee_close_rate": 0.00023,
           "fee_today_rate": 0.00345, "fee_open_fixed": 0, "fee_close_fixed": 0, "fee_today_fixed": 0},
    "IC": {"name": "中证500股指", "exchange": "中金所", "multiplier": 200, "tick": 0.2,
           "margin": 0.15, "fee_open_rate": 0.00023, "fee_close_rate": 0.00023,
           "fee_today_rate": 0.00345, "fee_open_fixed": 0, "fee_close_fixed": 0, "fee_today_fixed": 0},
}

# CSV 字段别名映射（允许中英文列名）
FIELD_ALIASES: dict[str, str] = {
    # 合约
    "contract": "contract", "合约": "contract", "symbol": "contract", "品种合约": "contract",
    # 方向
    "direction": "direction", "方向": "direction", "dir": "direction",
    # 手数
    "lots": "lots", "手数": "lots", "数量": "lots", "volume": "lots",
    # 开仓时间
    "entry_time": "entry_time", "开仓时间": "entry_time", "entry_date": "entry_time",
    "开仓日期": "entry_time", "买入时间": "entry_time",
    # 平仓时间
    "exit_time": "exit_time", "平仓时间": "exit_time", "exit_date": "exit_time",
    "平仓日期": "exit_time", "卖出时间": "exit_time",
    # 开仓价
    "entry": "entry", "开仓价": "entry", "entry_price": "entry", "买入价": "entry",
    # 平仓价
    "exit": "exit", "平仓价": "exit", "exit_price": "exit", "卖出价": "exit",
    # 盈亏（可选，用于对比）
    "pnl": "pnl", "盈亏": "pnl", "net": "pnl", "profit": "pnl",
    # 手续费（可选）
    "commission": "commission", "手续费": "commission", "fee": "commission",
    # 备注（可选）
    "remark": "remark", "备注": "remark", "note": "remark",
}

REQUIRED_FIELDS = {"contract", "direction", "lots", "entry_time", "exit_time", "entry", "exit"}


# ───────────────────────── CSV 解析 ─────────────────────────
def _normalize_direction(val: str) -> int:
    v = val.strip().lower()
    if v in ("1", "多", "long", "buy", "买"):
        return 1
    if v in ("-1", "0", "空", "short", "sell", "卖"):
        return -1
    raise ValueError(f"无法识别方向值 '{val}'，应为 多/1 或 空/-1/0")


def _parse_date_prefix(val: str) -> str:
    """提取 YYYY-MM-DD 或 YYYYMMDD 前缀，统一返回 YYYYMMDD"""
    val = val.strip()
    if len(val) >= 10 and val[4] == "-":
        return val[:10].replace("-", "")
    if len(val) >= 8 and val[:8].isdigit():
        return val[:8]
    raise ValueError(f"无法识别日期格式 '{val}'")


def parse_csv(text: str) -> list[dict]:
    """解析 CSV 文本，返回标准化后的交易记录列表"""
    # 自动处理 BOM
    if text.startswith("\ufeff"):
        text = text[1:]
    reader = csv.DictReader(io.StringIO(text))
    if not reader.fieldnames:
        raise ValueError("CSV 文件没有表头行")

    # 映射列名
    col_map: dict[str, str] = {}
    for raw_col in reader.fieldnames:
        normalized = raw_col.strip().lower()
        if normalized in FIELD_ALIASES:
            col_map[raw_col] = FIELD_ALIASES[normalized]

    missing = REQUIRED_FIELDS - set(col_map.values())
    if missing:
        raise ValueError(f"缺少必填列：{', '.join(sorted(missing))}。必须包含：contract（合约）、direction（方向）、lots（手数）、entry_time（开仓时间）、exit_time（平仓时间）、entry（开仓价）、exit（平仓价）")

    trades = []
    for row_num, raw in enumerate(reader, start=2):
        mapped: dict[str, str] = {col_map[k]: v for k, v in raw.items() if k in col_map}
        try:
            trade = {
                "contract": mapped["contract"].strip().upper(),
                "direction": _normalize_direction(mapped["direction"]),
                "lots": float(mapped["lots"]),
                "entry_time": mapped["entry_time"].strip(),
                "exit_time": mapped["exit_time"].strip(),
                "entry": float(mapped["entry"]),
                "exit": float(mapped["exit"]),
                "pnl_reported": float(mapped["pnl"]) if mapped.get("pnl", "").strip() else None,
                "commission_reported": float(mapped["commission"]) if mapped.get("commission", "").strip() else None,
                "remark": mapped.get("remark", "").strip(),
                "_row": row_num,
            }
            if trade["lots"] <= 0:
                raise ValueError("手数必须大于 0")
            trade["entry_date"] = _parse_date_prefix(trade["entry_time"])
            trade["exit_date"] = _parse_date_prefix(trade["exit_time"])
        except (ValueError, KeyError) as e:
            raise ValueError(f"第 {row_num} 行数据错误：{e}") from e
        trades.append(trade)

    if not trades:
        raise ValueError("CSV 中没有有效交易记录")
    return trades


def _extract_symbol(contract: str) -> str:
    """从合约代码提取品种代码。RB2405 → RB，IF2412 → IF，MA401 → MA"""
    sym = "".join(c for c in contract if c.isalpha()).upper()
    return sym


# ───────────────────────── 行情拉取 ─────────────────────────
def _fetch_daily(symbol: str) -> dict[str, dict]:
    """拉取某品种主连日线，返回 {YYYYMMDD: {high, low, close, ...}} 字典"""
    url = (
        "https://stock2.finance.sina.com.cn/futures/api/jsonp.php"
        "/var=/InnerFuturesNewService.getDailyKLine?symbol=" + symbol + "0"
    )
    cache_key = "audit_daily_" + symbol
    cached = cache.get_market_cache(cache_key)
    if cached:
        return json.loads(cached)

    try:
        with httpx.Client(timeout=20, follow_redirects=True,
                          headers={"User-Agent": "StrategyCheckup/1.0 (audit)"}) as client:
            resp = client.get(url)
            resp.raise_for_status()
            text = resp.text
    except Exception as e:
        return {}  # 无法拉取时，标注"无法校验"

    # 解析新浪 JSONP：var ={"data":[...]}
    import re
    m = re.search(r"\[(.+)\]", text, re.DOTALL)
    if not m:
        return {}
    try:
        rows_raw = json.loads("[" + m.group(1) + "]")
    except Exception:
        return {}

    result: dict[str, dict] = {}
    for row in rows_raw:
        if not isinstance(row, (list, tuple)) or len(row) < 5:
            continue
        date_raw = str(row[0]).replace("-", "")[:8]
        try:
            result[date_raw] = {
                "open": float(row[1]),
                "high": float(row[2]),
                "low": float(row[3]),
                "close": float(row[4]),
            }
        except (TypeError, ValueError):
            continue

    if result:
        cache.set_market_cache(cache_key, json.dumps(result), ttl=3600 * 6)
    return result


# ───────────────────────── 成本计算 ─────────────────────────
def _calc_commission(trade: dict, spec: dict, overrides: dict) -> float:
    """按合约规格计算单笔手续费（开仓 + 平仓）"""
    s = {**spec, **overrides}
    lots = trade["lots"]
    entry = trade["entry"]
    exit_p = trade["exit"]
    mult = s.get("multiplier", 1)
    is_today = trade["entry_date"] == trade["exit_date"]

    if is_today and (s.get("fee_today_rate", 0) > 0 or s.get("fee_today_fixed", 0) > 0):
        close_rate = s.get("fee_today_rate", 0)
        close_fixed = s.get("fee_today_fixed", 0)
    else:
        close_rate = s.get("fee_close_rate", 0)
        close_fixed = s.get("fee_close_fixed", 0)

    open_comm = lots * (s.get("fee_open_rate", 0) * entry * mult + s.get("fee_open_fixed", 0))
    close_comm = lots * (close_rate * exit_p * mult + close_fixed)
    return round(open_comm + close_comm, 4)


def _calc_margin(trade: dict, spec: dict, overrides: dict) -> float:
    """计算开仓保证金占用"""
    s = {**spec, **overrides}
    return trade["lots"] * trade["entry"] * s.get("multiplier", 1) * s.get("margin", 0.1)


def _calc_pnl(trade: dict, spec: dict, overrides: dict, comm: float) -> float:
    s = {**spec, **overrides}
    gross = trade["direction"] * (trade["exit"] - trade["entry"]) * trade["lots"] * s.get("multiplier", 1)
    return round(gross - comm, 4)


# ───────────────────────── 主体检逻辑 ─────────────────────────
def run_audit(trades: list[dict], overrides: dict | None = None) -> dict:
    """
    对解析后的交易记录执行完整体检。
    overrides: {symbol: {multiplier, margin, fee_open_rate, ...}} 用户自定义合约规格覆盖
    返回结构化报告字典。
    """
    overrides = overrides or {}

    # 1. 收集需要查询的品种
    symbols: set[str] = set()
    for t in trades:
        symbols.add(_extract_symbol(t["contract"]))

    # 2. 拉日线行情（每品种一次）
    daily_data: dict[str, dict[str, dict]] = {}
    for sym in symbols:
        daily_data[sym] = _fetch_daily(sym)

    # 3. 逐笔处理
    results = []
    total_pnl = 0.0
    total_comm = 0.0
    equity_series: list[tuple[str, float]] = []  # (date, cumulative_pnl)
    cum = 0.0

    price_warnings = []
    cost_warnings = []
    impossible_trades = []

    for t in trades:
        sym = _extract_symbol(t["contract"])
        spec = CONTRACT_SPECS.get(sym, {})
        ov = overrides.get(sym, {})

        comm = _calc_commission(t, spec, ov)
        pnl = _calc_pnl(t, spec, ov, comm)
        margin = _calc_margin(t, spec, ov)
        cum += pnl
        equity_series.append((t["exit_date"], round(cum, 2)))

        # 价格真实性校验
        entry_check = "ok"
        exit_check = "ok"
        daily_sym = daily_data.get(sym, {})
        entry_bar = daily_sym.get(t["entry_date"])
        exit_bar = daily_sym.get(t["exit_date"])

        if not daily_sym:
            entry_check = exit_check = "no_data"
        else:
            if entry_bar:
                lo, hi = entry_bar["low"], entry_bar["high"]
                if t["entry"] < lo * 0.995 or t["entry"] > hi * 1.005:
                    entry_check = "out_of_range"
                    price_warnings.append({
                        "row": t["_row"], "contract": t["contract"],
                        "type": "entry", "price": t["entry"],
                        "date": t["entry_date"], "low": lo, "high": hi,
                        "msg": f"开仓价 {t['entry']} 超出当日区间 [{lo}, {hi}]"
                    })
            else:
                entry_check = "no_bar"

            if exit_bar:
                lo, hi = exit_bar["low"], exit_bar["high"]
                if t["exit"] < lo * 0.995 or t["exit"] > hi * 1.005:
                    exit_check = "out_of_range"
                    price_warnings.append({
                        "row": t["_row"], "contract": t["contract"],
                        "type": "exit", "price": t["exit"],
                        "date": t["exit_date"], "low": lo, "high": hi,
                        "msg": f"平仓价 {t['exit']} 超出当日区间 [{lo}, {hi}]"
                    })
            else:
                exit_check = "no_bar"

        # 检测"每次都买在最低、卖在最高"异常
        if entry_bar and exit_bar and entry_check == "ok" and exit_check == "ok":
            entry_range = entry_bar["high"] - entry_bar["low"]
            exit_range = exit_bar["high"] - exit_bar["low"]
            if entry_range > 0 and exit_range > 0:
                entry_pct = (t["entry"] - entry_bar["low"]) / entry_range  # 多: 越低越好
                exit_pct = (t["exit"] - exit_bar["low"]) / exit_range      # 多: 越高越好
                if t["direction"] == 1:
                    if entry_pct < 0.05 and exit_pct > 0.95:
                        impossible_trades.append(t["_row"])
                else:
                    if entry_pct > 0.95 and exit_pct < 0.05:
                        impossible_trades.append(t["_row"])

        # 手续费差异校验
        if t.get("commission_reported") is not None:
            diff_ratio = abs(comm - t["commission_reported"]) / max(abs(comm), 1)
            if diff_ratio > 0.3:
                cost_warnings.append({
                    "row": t["_row"], "contract": t["contract"],
                    "reported": t["commission_reported"], "computed": round(comm, 2),
                    "msg": f"手续费差异过大：你报告 {t['commission_reported']:.2f} 元，按规格计算 {comm:.2f} 元（相差 {diff_ratio*100:.0f}%）"
                })

        # 盈亏差异校验
        pnl_diff = None
        if t.get("pnl_reported") is not None:
            pnl_diff = round(t["pnl_reported"] - pnl, 2)

        results.append({
            "row": t["_row"],
            "contract": t["contract"],
            "symbol": sym,
            "direction": t["direction"],
            "lots": t["lots"],
            "entry_time": t["entry_time"],
            "exit_time": t["exit_time"],
            "entry": t["entry"],
            "exit": t["exit"],
            "commission_computed": round(comm, 2),
            "commission_reported": t.get("commission_reported"),
            "pnl_computed": pnl,
            "pnl_reported": t.get("pnl_reported"),
            "pnl_diff": pnl_diff,
            "margin_required": round(margin, 0),
            "entry_check": entry_check,
            "exit_check": exit_check,
        })
        total_pnl += pnl
        total_comm += comm

    # 4. 整体指标
    n = len(results)
    winners = [r for r in results if r["pnl_computed"] > 0]
    losers = [r for r in results if r["pnl_computed"] <= 0]
    win_rate = len(winners) / n if n else 0

    gross_win = sum(r["pnl_computed"] for r in winners)
    gross_loss = sum(r["pnl_computed"] for r in losers)
    profit_factor = abs(gross_win / gross_loss) if gross_loss != 0 else float("inf")

    # 最大回撤
    peak, max_dd = 0.0, 0.0
    for _, eq in equity_series:
        if eq > peak:
            peak = eq
        dd = peak - eq
        if dd > max_dd:
            max_dd = dd

    # 分年度
    yearly: dict[str, float] = {}
    for d, eq in equity_series:
        yr = d[:4]
        yearly[yr] = eq  # 取最后一个等于年末
    # 转成每年增量
    yearly_pnl: dict[str, float] = {}
    prev_eq = 0.0
    for yr in sorted(yearly):
        yearly_pnl[yr] = round(yearly[yr] - prev_eq, 2)
        prev_eq = yearly[yr]

    # 5. 检查项列表（对标体检报告风格）
    checks = []

    # 价格真实性
    n_out = len([w for w in price_warnings if w["type"] in ("entry", "exit")])
    n_no_data = sum(1 for r in results if r["entry_check"] == "no_data")
    if n_out == 0 and n_no_data == 0:
        checks.append({"name": "成交价真实性", "status": "通过",
                       "evidence": f"全部 {n} 笔成交价均在当日高低区间内，未发现异常。"})
    elif n_out == 0 and n_no_data > 0:
        checks.append({"name": "成交价真实性", "status": "警告",
                       "evidence": f"{n_no_data} 笔无法拉到行情数据，标注为无法校验；其余价格正常。"})
    else:
        checks.append({"name": "成交价真实性", "status": "不通过",
                       "evidence": f"{n_out} 笔成交价超出当日价格区间，可能存在虚构成交。"})

    # 完美时机检测
    if len(impossible_trades) == 0:
        checks.append({"name": "完美时机检测", "status": "通过",
                       "evidence": "未发现多头'每次买在最低卖在最高'或空头反之的统计异常。"})
    elif len(impossible_trades) <= 2:
        checks.append({"name": "完美时机检测", "status": "警告",
                       "evidence": f"第 {', '.join(map(str, impossible_trades))} 行成交价靠近当日极端值，可能是幸运但需留意。"})
    else:
        checks.append({"name": "完美时机检测", "status": "不通过",
                       "evidence": f"{len(impossible_trades)} 笔成交价均接近当日极端值，统计概率极低，建议核实信号执行方式。"})

    # 手续费校验
    if not cost_warnings:
        checks.append({"name": "手续费校验", "status": "通过" if any(r.get("commission_reported") is not None for r in results) else "警告",
                       "evidence": "按标准规格重算手续费，与记录一致。" if any(r.get("commission_reported") is not None for r in results) else "记录中未提供手续费列，按标准规格推算了手续费。"})
    else:
        checks.append({"name": "手续费校验", "status": "警告",
                       "evidence": f"{len(cost_warnings)} 笔手续费与规格差异 >30%，可能使用了非标准手续费设置。"})

    # 盈利集中度
    if len(winners) >= 3:
        sorted_wins = sorted([r["pnl_computed"] for r in winners], reverse=True)
        top3_share = sum(sorted_wins[:3]) / max(gross_win, 0.01)
        if top3_share > 0.6:
            checks.append({"name": "盈利集中度", "status": "警告",
                           "evidence": f"前 3 笔盈利占总利润 {top3_share*100:.0f}%，策略收益高度依赖少数几笔，稳定性存疑。"})
        else:
            checks.append({"name": "盈利集中度", "status": "通过",
                           "evidence": f"前 3 笔盈利占总利润 {top3_share*100:.0f}%，收益分布相对均匀。"})
    else:
        checks.append({"name": "盈利集中度", "status": "警告",
                       "evidence": f"盈利笔数仅 {len(winners)} 笔，样本太少无法判断集中度。"})

    # 整体收益质量
    if profit_factor == float("inf"):
        pf_str = "∞（无亏损交易）"
    else:
        pf_str = f"{profit_factor:.2f}"
    pf_ok = profit_factor >= 1.5 or profit_factor == float("inf")
    checks.append({"name": "盈亏比（PF）", "status": "通过" if pf_ok else "警告",
                   "evidence": f"盈亏比 PF={pf_str}，胜率 {win_rate*100:.1f}%。{'PF≥1.5 表示盈利空间较充裕。' if pf_ok else 'PF<1.5，每元亏损只换回不足 1.5 元盈利，策略较脆弱。'}"})

    # 最大回撤
    dd_pct = max_dd / max(abs(total_pnl) + max_dd, 1)
    dd_ok = dd_pct < 0.3
    checks.append({"name": "最大回撤", "status": "通过" if dd_ok else "警告",
                   "evidence": f"最大回撤 {max_dd:,.0f} 元（占峰值收益比 {dd_pct*100:.0f}%）。{'在可接受范围内。' if dd_ok else '回撤较大，请评估实际可承受能力。'}"})

    # 6. 总裁决
    fail_items = [c for c in checks if c["status"] == "不通过"]
    warn_items = [c for c in checks if c["status"] == "警告"]
    if fail_items:
        verdict = "不通过"
    elif len(warn_items) >= 2:
        verdict = "需谨慎"
    else:
        verdict = "通过"

    return {
        "verdict": verdict,
        "total_trades": n,
        "total_pnl": round(total_pnl, 2),
        "total_commission": round(total_comm, 2),
        "win_rate": round(win_rate, 4),
        "profit_factor": None if math.isinf(profit_factor) else round(profit_factor, 2),
        "max_drawdown": round(max_dd, 2),
        "yearly_pnl": yearly_pnl,
        "checks": checks,
        "price_warnings": price_warnings,
        "cost_warnings": cost_warnings,
        "impossible_trades": impossible_trades,
        "trades": results,
        "equity_series": equity_series[-500:],  # 最多返回 500 个点
    }
