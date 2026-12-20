"""C++ BOLL/MACD 与原始源码 BOLL.py / MACD.py 的 strategy() 逐行对照。

直接从源码文件里取出 strategy() 原样执行（不导入 PyQt/akshare/tushare），
用随机行情构造与 data() 相同的 DataFrame（开始日去重后），再与 C++ 结果比较。
用法: python tests/legacy_parity.py <pythonProject 目录> <legacy_parity 可执行文件>
"""
import ast
from pathlib import Path
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import warnings

import numpy as np
import pandas as pd

pd.options.mode.copy_on_write = False
warnings.filterwarnings('ignore')


def load_strategy(path):
    tree = ast.parse(Path(path).read_text(encoding='utf-8'))
    widget = next(n for n in tree.body if isinstance(n, ast.ClassDef) and n.name == 'Widget')
    func = next(n for n in widget.body if isinstance(n, ast.FunctionDef) and n.name == 'strategy')
    namespace = {'pd': pd, 'print': lambda *a, **k: None,
                 'QFileDialog': SimpleNamespace(getExistingDirectory=lambda *a: '')}
    exec(compile(ast.Module([func], []), str(path), 'exec'), namespace)
    return namespace['strategy']


def source_frame(dates, closes, start, mode):
    """data() 的计算：含 100 天预热的数据算指标，筛出开始日之后，NaN 填 0。"""
    df = pd.DataFrame({'date': pd.to_datetime(dates), 'close': closes})
    if mode == 'BOLL':
        df['MID'] = df['close'].rolling(window=26).mean()
        df['tmp2'] = df['close'].rolling(window=26).std()
        df['top'] = df['MID'] + 2 * df['tmp2']
        df['bottom'] = df['MID'] - 2 * df['tmp2']
    else:
        df['Diff'] = df['close'].ewm(span=12, adjust=False).mean().round(2) - df['close'].ewm(span=26, adjust=False).mean().round(2)
        df['Dea'] = df['Diff'].ewm(span=9, adjust=False).mean().round(2)
        df['MACD'] = (df['Diff'] - df['Dea']) * 2
    df = df[df['date'] >= pd.Timestamp(start)]
    return df.fillna(value=0).reset_index(drop=True)


def main():
    source_dir, executable = Path(sys.argv[1]), Path(sys.argv[2]).resolve()
    strategies = {'BOLL': load_strategy(source_dir / 'BOLL.py'), 'MACD': load_strategy(source_dir / 'MACD.py')}
    rng = np.random.default_rng(20261126)
    work = Path(tempfile.mkdtemp())
    prices_file, parameter_file = work / 'prices.txt', work / 'parameter.txt'
    cases = 0
    for mode, strategy in strategies.items():
        for sample in range(40):
            n = int(rng.integers(30, 260))
            steps = rng.normal(0, rng.choice([5, 20, 60]), n)
            closes = (3000 + np.cumsum(steps)).round(0)
            if sample == 0: closes = np.full(n, 3000.0)
            dates = pd.bdate_range('2025-01-01', periods=n)
            start = dates[int(rng.integers(0, min(n - 1, 80)))]
            prices_file.write_text(''.join(f'{d:%Y%m%d} {c}\n' for d, c in zip(dates, closes)), encoding='utf-8')
            for parameter in ['', '0', '0.002', '0.01', '0.03', '-0.01']:
                frame = source_frame(dates, closes, start, mode)
                me = SimpleNamespace(data=lambda f=frame: f, atr1=lambda p=parameter: p,
                                     ui=SimpleNamespace(textEdit=SimpleNamespace(setText=lambda t: None)))
                expected_total = strategy(me)
                parameter_file.write_text(parameter, encoding='utf-8')
                out = subprocess.check_output([str(executable), str(prices_file), mode, str(parameter_file), f'{start:%Y%m%d}'], text=True).splitlines()
                label = f'{mode} 样本{sample} 指标"{parameter}"'
                assert out[0] == 'OK', label
                rows = np.array([[float(v) for v in line.split(',')] for line in out[2:]])
                assert len(rows) == len(frame), label
                np.testing.assert_allclose(float(out[1]), expected_total, rtol=1e-9, atol=1e-6, err_msg=label)
                for col, idx, empty_idx in [('buy', 1, 4), ('sell', 2, 5)]:
                    values = frame[col].tolist()
                    np.testing.assert_array_equal(rows[:, empty_idx].astype(bool), [v == '' for v in values], err_msg=label + col)
                    np.testing.assert_allclose(rows[:, idx], [0 if v == '' else float(v) for v in values], rtol=1e-9, atol=1e-6, err_msg=label + col)
                if mode == 'MACD':
                    np.testing.assert_array_equal(rows[:, 0], frame['state'].astype(int), err_msg=label + 'state')
                    profit = frame['profit'].tolist()
                    np.testing.assert_allclose(rows[:, 3], [0 if v == '' else float(v) for v in profit], rtol=1e-9, atol=1e-6, err_msg=label + 'profit')
                    if 'note' in frame:
                        np.testing.assert_array_equal(rows[:, 7].astype(bool), frame['note'] == '补一手', err_msg=label + 'note')
                # 每行盈亏合计必须等于源码算出的总利润
                np.testing.assert_allclose(rows[:, 3].sum(), expected_total, rtol=1e-9, atol=1e-6, err_msg=label + ' 行合计')
                cases += 1
    print(f'{cases} 组与 BOLL.py / MACD.py 源码对照全部一致')


if __name__ == '__main__':
    main()
