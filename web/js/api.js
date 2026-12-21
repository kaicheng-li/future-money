export async function api(method, params = {}) {
  const response = await fetch('/api/rpc', {method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify({method,params})});
  const result = await response.json();
  if (!response.ok || result.ok === false) throw new Error(result.message || result.detail || '请求失败，请重试');
  return result.data;
}
export async function job(id) { const response = await fetch(`/api/jobs/${id}`); const data = await response.json(); if (!response.ok) throw Error(data.message || '任务查询失败'); return data; }
