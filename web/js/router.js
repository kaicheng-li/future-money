export function go(path){location.hash='/'+String(path||'').replace(/^\/+/,'');}
export function route(){let [path,query='']=(location.hash.replace(/^#\/?/,'')||'home').split('?');return {parts:path.split('/'),query:new URLSearchParams(query)};}
