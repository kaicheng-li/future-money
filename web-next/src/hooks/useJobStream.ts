import { useEffect, useRef } from 'react';
import { useQueryClient } from '@tanstack/react-query';
import { rpc, STAGE_RANK } from '../lib/api';
import { useWorkbenchStore } from '../store/useWorkbenchStore';

interface ActiveJobLite {
  id: string;
  stage: string;
}

export function useJobStream() {
  const activeJobs = useWorkbenchStore((s) => s.activeJobs);
  const upsertJob = useWorkbenchStore((s) => s.upsertJob);
  const removeJob = useWorkbenchStore((s) => s.removeJob);
  const setActiveRunId = useWorkbenchStore((s) => s.setActiveRunId);
  const pushToast = useWorkbenchStore((s) => s.pushToast);
  const qc = useQueryClient();
  const sourcesRef = useRef<Map<string, EventSource>>(new Map());

  useEffect(() => {
    const activeIds = new Set(activeJobs.map((j) => j.id));

    // Close streams for jobs no longer active
    for (const [id, es] of sourcesRef.current.entries()) {
      if (!activeIds.has(id)) {
        es.close();
        sourcesRef.current.delete(id);
      }
    }

    // Open SSE streams for new active jobs
    for (const job of activeJobs) {
      if (job.stage === 'done' || job.stage === 'failed') continue;
      if (sourcesRef.current.has(job.id)) continue;

      const es = new EventSource(`/api/jobs/${encodeURIComponent(job.id)}/events`, {
        withCredentials: true,
      });

      es.onmessage = (ev) => {
        try {
          const data = JSON.parse(ev.data);
          const current = useWorkbenchStore
            .getState()
            .activeJobs.find((j) => j.id === job.id);
          // Never let a stale/duplicate event move the stage backwards.
          if (
            current &&
            data.stage !== 'failed' &&
            (STAGE_RANK[data.stage] ?? -1) < (STAGE_RANK[current.stage] ?? -1)
          ) {
            return;
          }
          if (data.stage === 'done') {
            es.close();
            sourcesRef.current.delete(job.id);
            removeJob(job.id);
            setActiveRunId(job.id);
            qc.invalidateQueries({ queryKey: ['runs'] });
            qc.invalidateQueries({ queryKey: ['reports'] });
            qc.invalidateQueries({ queryKey: ['account'] });
            qc.invalidateQueries({ queryKey: ['jobs-active'] });
            qc.invalidateQueries({ queryKey: ['run', job.id] });
            pushToast(
              data.result?.full ? '完整体检报告已生成并登记' : '基础回测计算已完成',
              'success',
            );
          } else if (data.stage === 'failed') {
            es.close();
            sourcesRef.current.delete(job.id);
            removeJob(job.id);
            qc.invalidateQueries({ queryKey: ['account'] });
            qc.invalidateQueries({ queryKey: ['jobs-active'] });
            pushToast(data.error || '回测任务运行失败', 'error');
          } else {
            upsertJob({ id: job.id, stage: data.stage });
          }
        } catch {
          // ignore malformed ping
        }
      };

      es.onerror = () => {
        // EventSource auto-reconnects unless closed; if server closed, clean up
        if (es.readyState === EventSource.CLOSED) {
          sourcesRef.current.delete(job.id);
        }
      };

      sourcesRef.current.set(job.id, es);
    }
  }, [activeJobs, upsertJob, removeJob, setActiveRunId, pushToast, qc]);

  // Fallback reconciliation: if an SSE event is dropped (proxy restart, missed subscribe, sleep),
  // poll the authoritative active-job list so the UI can never stay stuck on a finished job.
  useEffect(() => {
    if (activeJobs.length === 0) return;
    let stopped = false;

    const reconcile = async () => {
      try {
        const serverJobs = await rpc<ActiveJobLite[]>('jobs.active');
        if (stopped) return;
        const store = useWorkbenchStore.getState();
        const serverMap = new Map(serverJobs.map((j) => [j.id, j.stage]));

        const finished = store.activeJobs.filter((j) => !serverMap.has(j.id));
        for (const job of finished) {
          store.removeJob(job.id);
          if (store.activeRunId === null) store.setActiveRunId(job.id);
          qc.invalidateQueries({ queryKey: ['run', job.id] });
        }
        if (finished.length > 0) {
          qc.invalidateQueries({ queryKey: ['runs'] });
          qc.invalidateQueries({ queryKey: ['reports'] });
          qc.invalidateQueries({ queryKey: ['account'] });
          qc.invalidateQueries({ queryKey: ['jobs-active'] });
          pushToast('后台任务已结束，结果已同步', 'success');
        }

        for (const [id, stage] of serverMap) {
          const local = store.activeJobs.find((j) => j.id === id);
          if (!local || local.stage === stage) continue;
          store.upsertJob({ id, stage });
          qc.invalidateQueries({ queryKey: ['run', id] });
        }
      } catch {
        // Network hiccup: retry on next tick.
      }
    };

    const timer = window.setInterval(reconcile, 5000);
    return () => {
      stopped = true;
      window.clearInterval(timer);
    };
  }, [activeJobs.length, qc, pushToast]);

  useEffect(() => {
    const map = sourcesRef.current;
    return () => {
      for (const es of map.values()) es.close();
      map.clear();
    };
  }, []);
}
