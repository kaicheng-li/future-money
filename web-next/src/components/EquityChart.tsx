import { useEffect, useRef } from 'react';
import * as echarts from 'echarts';

interface Props {
  dates?: string[];
  equity?: number[];
  drawdown?: number[];
}

export function EquityChart({ dates, equity, drawdown }: Props) {
  const ref = useRef<HTMLDivElement>(null);
  const series = equity || [];
  const labels = dates || [];
  const underwater = drawdown || [];

  useEffect(() => {
    if (!ref.current || series.length === 0) return;
    const chart = echarts.init(ref.current);
    const x = series.map((_, i) => labels[i] || String(i + 1));
    const hasDrawdown = underwater.length === series.length;

    chart.setOption({
      grid: { left: 68, right: hasDrawdown ? 66 : 20, top: 26, bottom: hasDrawdown ? 58 : 44 },
      tooltip: {
        trigger: 'axis',
        backgroundColor: '#0f172a',
        borderColor: '#334155',
        textStyle: { color: '#f8fafc', fontSize: 12 },
        valueFormatter: (v: unknown) =>
          typeof v === 'number' ? v.toLocaleString('zh-CN', { maximumFractionDigits: 2 }) : String(v ?? '—'),
      },
      legend: {
        bottom: 0,
        left: 'center',
        itemGap: 20,
        itemWidth: 14,
        itemHeight: 8,
        textStyle: { color: '#64748b', fontSize: 11 },
        data: hasDrawdown ? ['账户权益', '回撤'] : ['账户权益'],
      },
      xAxis: {
        type: 'category',
        data: x,
        boundaryGap: false,
        axisLine: { lineStyle: { color: '#cbd5e1' } },
        axisLabel: { color: '#64748b', fontSize: 11, hideOverlap: true },
      },
      yAxis: [
        {
          type: 'value',
          name: '权益(元)',
          scale: true,
          nameTextStyle: { color: '#64748b', fontSize: 11 },
          splitLine: { lineStyle: { color: '#f1f5f9' } },
          axisLabel: { color: '#64748b', fontSize: 11 },
        },
        {
          type: 'value',
          name: '回撤(元)',
          show: hasDrawdown,
          scale: true,
          max: 0,
          nameTextStyle: { color: '#64748b', fontSize: 11 },
          splitLine: { show: false },
          axisLabel: { color: '#64748b', fontSize: 11 },
        },
      ],
      series: [
        {
          name: '账户权益',
          type: 'line',
          data: series,
          smooth: false,
          showSymbol: false,
          sampling: 'lttb',
          lineStyle: { width: 2, color: '#1d4ed8' },
          itemStyle: { color: '#1d4ed8' },
          areaStyle: {
            color: new echarts.graphic.LinearGradient(0, 0, 0, 1, [
              { offset: 0, color: 'rgba(29, 78, 216, 0.18)' },
              { offset: 1, color: 'rgba(29, 78, 216, 0.01)' },
            ]),
          },
        },
        ...(hasDrawdown
          ? [
              {
                name: '回撤',
                type: 'line' as const,
                yAxisIndex: 1,
                data: underwater,
                smooth: false,
                showSymbol: false,
                sampling: 'lttb' as const,
                lineStyle: { width: 1, color: '#dc2626' },
                itemStyle: { color: '#dc2626' },
                areaStyle: { color: 'rgba(220, 38, 38, 0.14)' },
              },
            ]
          : []),
      ],
    });

    const onResize = () => chart.resize();
    window.addEventListener('resize', onResize);
    return () => {
      window.removeEventListener('resize', onResize);
      chart.dispose();
    };
  }, [series, labels, underwater]);

  if (series.length === 0) {
    return (
      <div className="flex h-64 items-center justify-center rounded-lg border border-dashed border-slate-200 bg-slate-50 text-sm text-slate-400">
        暂无权益曲线数据
      </div>
    );
  }

  return <div ref={ref} className="h-72 w-full" />;
}
