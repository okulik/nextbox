// SPDX-License-Identifier: GPL-3.0-only
// Search checks in headless Chrome over DevTools (real time, since Pagefind loads wasm):
//   node site/tests/search.mjs SITE_URL SCHEME
// Prints "ok <check>" or "FAIL <check>" lines: the placeholder's contrast (4.5:1), the input's accessible name, and
// no page wider than the viewport at 320 and 375 px, also with the results drawer open.
import { spawn } from "node:child_process";
import { mkdtempSync } from "node:fs";
import { tmpdir } from "node:os";
const [base, scheme] = process.argv.slice(2);
const chrome = process.env.CHROME || "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome";
const port = 20000 + Math.floor(Math.random() * 20000);
const ch = spawn(chrome, ["--headless=new", "--disable-gpu", "--no-first-run",
  "--user-data-dir=" + mkdtempSync(tmpdir() + "/nbs-"), "--remote-debugging-port=" + port, "about:blank"],
{ stdio: "ignore" });
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let tabs;
for (let n = 0; n < 50 && !tabs; n++) {
  await sleep(200);
  try { tabs = await (await fetch(`http://127.0.0.1:${port}/json`)).json(); } catch {}
}
const ws = new WebSocket(tabs.find((t) => t.type === "page").webSocketDebuggerUrl);
await new Promise((r) => (ws.onopen = r));
let id = 0; const pend = {};
ws.onmessage = (e) => { const m = JSON.parse(e.data); if (m.id && pend[m.id]) pend[m.id](m); };
const send = (method, params = {}) => new Promise((r) => {
  const i = ++id; pend[i] = r; ws.send(JSON.stringify({ id: i, method, params }));
});
const ev = async (x) =>
  (await send("Runtime.evaluate", { expression: x, awaitPromise: true, returnByValue: true })).result.result.value;
await send("Emulation.setEmulatedMedia", { features: [{ name: "prefers-color-scheme", value: scheme }] });
let failed = 0;
const report = (ok, name, why) => {
  if (!ok) failed = 1;
  console.log(`${ok ? "ok" : "FAIL"} ${scheme} ${name}: ${why}`);
};
const lum = `const lum=(c)=>{const v=c.match(/[\\d.]+/g).slice(0,3).map((x)=>{x/=255;
  return x<=0.03928?x/12.92:((x+0.055)/1.055)**2.4});return 0.2126*v[0]+0.7152*v[1]+0.0722*v[2]};
const ratio=(a,b)=>{const [x,y]=[lum(a),lum(b)].sort((p,q)=>q-p);return (x+0.05)/(y+0.05)};`;
for (const w of [320, 375, 1000]) {
  await send("Emulation.setDeviceMetricsOverride", { width: w, height: 800, deviceScaleFactor: 1, mobile: w < 600 });
  await send("Page.navigate", { url: base + "/manual/first-steps/" });
  await sleep(1500);
  if (w === 1000) {
    const r = JSON.parse(await ev(`(()=>{${lum}const i=document.querySelector(".pagefind-ui__search-input");
      const p=getComputedStyle(i,"::placeholder"),paper=getComputedStyle(document.body).backgroundColor;
      const c=p.color.replace(/rgba?\\(([^)]*)\\)/,(m,s)=>"rgb("+s.split(",").slice(0,3).join(",")+")");
      const a=parseFloat(p.opacity);
      const [pr,pg,pb]=c.match(/[\\d.]+/g).map(Number),[br,bg,bb]=paper.match(/[\\d.]+/g).map(Number);
      const mix="rgb("+[[pr,br],[pg,bg],[pb,bb]].map(([f,b])=>f*a+b*(1-a)).join(",")+")";
      const name=i.getAttribute("aria-label")||(i.labels&&i.labels[0]&&i.labels[0].textContent)||"";
      return JSON.stringify({ratio:ratio(mix,paper),op:a,name})})()`));
    report(r.ratio >= 4.5, "placeholder", `opacity ${r.op}, ${r.ratio.toFixed(2)}:1`);
    report(r.name.trim() !== "", "input-name", `"${r.name}"`);
    continue;
  }
  const measure = `(()=>{const d=document.documentElement;return d.scrollWidth+" vs "+d.clientWidth+" drawer "
    +(function(){const e=document.querySelector(".pagefind-ui__drawer");if(!e)return "none";
    const b=e.getBoundingClientRect();return Math.round(b.left)+".."+Math.round(b.right)})()})()`;
  const same = (s) => { const m = s.match(/^(\d+) vs (\d+)/); return m[1] === m[2]; };
  let s = await ev(measure);
  report(same(s), `no-overflow ${w}`, s);
  await ev(`(async()=>{const i=document.querySelector(".pagefind-ui__search-input");i.focus();i.value="PUNCH";
    i.dispatchEvent(new Event("input",{bubbles:true}));
    for(let n=0;n<50&&!document.querySelector(".pagefind-ui__result-link");n++)await new Promise(r=>setTimeout(r,200))
  })()`);
  s = await ev(measure);
  const m = s.match(/drawer (\d+)\.\.(\d+)/);
  report(same(s) && m && Number(m[1]) >= 0 && Number(m[2]) <= w, `no-overflow-open ${w}`, s);
}
ch.kill();
process.exit(failed);
