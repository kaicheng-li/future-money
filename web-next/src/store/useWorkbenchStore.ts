import { create } from 'zustand';
import type { ActiveJob } from '../types/api';

export interface StrategyDraft {
  mode: number;
  symbol: string;
  contract: string;
  start: string;
  end: string;
  params: string[];
  costs: Record<string, number>;
}

interface ToastItem {
  id: string;
  message: string;
  tone: 'info' | 'success' | 'error';
}

interface WorkbenchState {
  selectedStrategyKey: string;
  drafts: Record<string, StrategyDraft>;
  activeRunId: string | null;
  compareIds: string[];
  activeJobs: ActiveJob[];
  accountDrawerOpen: boolean;
  toasts: ToastItem[];
  setSelectedStrategyKey: (key: string) => void;
  updateDraft: (key: string, patch: Partial<StrategyDraft>) => void;
  resetDraftCosts: (key: string) => void;
  setActiveRunId: (id: string | null) => void;
  toggleCompareId: (id: string) => void;
  clearCompareIds: () => void;
  upsertJob: (job: ActiveJob) => void;
  removeJob: (id: string) => void;
  setActiveJobs: (jobs: ActiveJob[]) => void;
  setAccountDrawerOpen: (open: boolean) => void;
  pushToast: (message: string, tone?: 'info' | 'success' | 'error') => void;
  dismissToast: (id: string) => void;
}

const loadDrafts = (): Record<string, StrategyDraft> => {
  try {
    return JSON.parse(localStorage.getItem('sc-drafts-v2') || '{}');
  } catch {
    return {};
  }
};

export const useWorkbenchStore = create<WorkbenchState>((set, get) => ({
  selectedStrategyKey: 'dual-ma',
  drafts: loadDrafts(),
  activeRunId: null,
  compareIds: [],
  activeJobs: [],
  accountDrawerOpen: false,
  toasts: [],

  setSelectedStrategyKey: (key) => set({ selectedStrategyKey: key }),

  updateDraft: (key, patch) => {
    const prev = get().drafts[key] || {
      mode: 2,
      symbol: 'RB',
      contract: '',
      start: '2020-01-01',
      end: '2020-12-31',
      params: ['', '', '', ''],
      costs: {},
    };
    const next = { ...get().drafts, [key]: { ...prev, ...patch } };
    localStorage.setItem('sc-drafts-v2', JSON.stringify(next));
    set({ drafts: next });
  },

  resetDraftCosts: (key) => {
    const cur = get().drafts[key];
    if (!cur) return;
    const next = { ...get().drafts, [key]: { ...cur, costs: {} } };
    localStorage.setItem('sc-drafts-v2', JSON.stringify(next));
    set({ drafts: next });
  },

  setActiveRunId: (id) => set({ activeRunId: id }),

  toggleCompareId: (id) => {
    const cur = get().compareIds;
    if (cur.includes(id)) {
      set({ compareIds: cur.filter((x) => x !== id) });
    } else if (cur.length >= 3) {
      get().pushToast('最多同时对比 3 份运行记录', 'error');
    } else {
      set({ compareIds: [...cur, id] });
    }
  },

  clearCompareIds: () => set({ compareIds: [] }),

  upsertJob: (job) =>
    set((s) => {
      const idx = s.activeJobs.findIndex((j) => j.id === job.id);
      if (idx === -1) return { activeJobs: [job, ...s.activeJobs] };
      const copy = [...s.activeJobs];
      copy[idx] = { ...copy[idx], ...job };
      return { activeJobs: copy };
    }),

  removeJob: (id) =>
    set((s) => ({ activeJobs: s.activeJobs.filter((j) => j.id !== id) })),

  setActiveJobs: (jobs) => set({ activeJobs: jobs }),

  setAccountDrawerOpen: (open) => set({ accountDrawerOpen: open }),

  pushToast: (message, tone = 'info') => {
    const id = Math.random().toString(36).slice(2);
    set((s) => ({ toasts: [...s.toasts, { id, message, tone }] }));
    setTimeout(() => get().dismissToast(id), 4500);
  },

  dismissToast: (id) =>
    set((s) => ({ toasts: s.toasts.filter((t) => t.id !== id) })),
}));
