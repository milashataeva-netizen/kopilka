'use strict';
/* Копилка — фронтенд (Vanilla JS). Данные отдаёт и принимает C++ сервер (/api/*). */

// ───────────────────────── Утилиты ─────────────────────────
const esc = s => String(s ?? '').replace(/[&<>"']/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
const $ = (s, r = document) => r.querySelector(s);
const $$ = (s, r = document) => [...r.querySelectorAll(s)];
const pad = n => String(n).padStart(2, '0');
const dstr = d => `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())}`;
const todayStr = () => dstr(new Date());
const curMonth = () => todayStr().slice(0, 7);
const daysInMonth = (y, m) => new Date(y, m, 0).getDate();
const fmtDate = s => { const [y, m, d] = String(s).split('-'); return `${d}.${m}.${y}`; };
const nf0 = new Intl.NumberFormat('ru-RU', { maximumFractionDigits: 0 });
const nf2 = new Intl.NumberFormat('ru-RU', { minimumFractionDigits: 2, maximumFractionDigits: 2 });
const money = n => { const v = Math.round((+n || 0) * 100) / 100; return (Number.isInteger(v) ? nf0 : nf2).format(v) + ' ₽'; };
const round2 = n => Math.round(n * 100) / 100;
const uid = () => Date.now().toString(36) + Math.random().toString(36).slice(2, 8);
const sum = a => round2(a.reduce((s, t) => s + t.amount, 0));
const monthLabel = ym => { const [y, m] = ym.split('-').map(Number); return new Date(y, m - 1, 1).toLocaleDateString('ru-RU', { month: 'long', year: 'numeric' }); };
const store = {
  get(k) { try { return localStorage.getItem(k); } catch { return null; } },
  set(k, v) { try { localStorage.setItem(k, v); } catch { /* ignore */ } },
  del(k) { try { localStorage.removeItem(k); } catch { /* ignore */ } },
};
function parseAmount(v) {
  const n = Number(String(v ?? '').replace(/\s/g, '').replace(',', '.'));
  return Number.isFinite(n) ? round2(n) : NaN;
}
function validAmount(n, allowZero = false) {
  return Number.isFinite(n) && (allowZero ? n >= 0 : n > 0) && n <= 1e12;
}
function cleanEmoji(s) {
  s = (s || '').trim();
  if (!s) return '🏷️';
  try { return [...new Intl.Segmenter(undefined, { granularity: 'grapheme' }).segment(s)].slice(0, 2).map(x => x.segment).join(''); }
  catch { return [...s].slice(0, 2).join(''); }
}
function lastDays(n) {
  const a = [], d = new Date(); d.setHours(12); d.setDate(d.getDate() - (n - 1));
  for (let i = 0; i < n; i++) { a.push(dstr(d)); d.setDate(d.getDate() + 1); }
  return a;
}
function monthDays(ym) {
  const [y, m] = ym.split('-').map(Number);
  return Array.from({ length: daysInMonth(y, m) }, (_, i) => `${ym}-${pad(i + 1)}`);
}

// ───────────────────────── Состояние ─────────────────────────
const TOKEN_KEY = 'kopilka_token';
let token = store.get(TOKEN_KEY);
let user = null, data = null, view = 'home';
const ui = { f: { q: '', type: '', cat: '', from: '', to: '' }, limit: 100, range: '30', anMonth: curMonth(), sync: 'ok', scan: null, authMode: 'login' };
let charts = [];
const AFTER = {}; // хуки после отрисовки представления (графики и т.п.)

// ───────────────────────── API ─────────────────────────
async function api(path, { method = 'GET', body, keepalive } = {}) {
  const headers = {};
  if (token) headers.Authorization = 'Bearer ' + token;
  if (body !== undefined) headers['Content-Type'] = 'application/json';
  let res;
  try {
    res = await fetch(path, { method, headers, keepalive, body: body === undefined ? undefined : JSON.stringify(body) });
  } catch { throw { status: 0, message: 'Нет связи с сервером' }; }
  let j = null;
  try { j = await res.json(); } catch { /* пустое тело */ }
  if (!res.ok) {
    if (res.status === 401 && token && !path.endsWith('/login')) { hardLogout(); }
    throw { status: res.status, message: (j && j.error) || 'Ошибка ' + res.status };
  }
  return j;
}

// ───────────────────────── Данные ─────────────────────────
function normalize(d) {
  d = d && typeof d === 'object' ? d : {};
  d.categories = d.categories && typeof d.categories === 'object' ? d.categories : {};
  for (const k of ['expense', 'income']) {
    d.categories[k] = (Array.isArray(d.categories[k]) ? d.categories[k] : []).filter(c => c && c.id && c.name);
  }
  for (const k of ['transactions', 'budgets', 'goals', 'subscriptions']) d[k] = Array.isArray(d[k]) ? d[k] : [];
  d.transactions = d.transactions
    .filter(t => t && (t.type === 'income' || t.type === 'expense') && Number.isFinite(+t.amount) && /^\d{4}-\d\d-\d\d$/.test(t.date || ''))
    .map(t => ({ ...t, amount: +t.amount }));
  d.budgets = d.budgets.filter(b => b && b.categoryId && Number.isFinite(+b.limit)).map(b => ({ ...b, limit: +b.limit }));
  d.goals = d.goals.filter(g => g && g.name).map(g => ({ ...g, target: +g.target || 0, current: +g.current || 0 }));
  d.subscriptions = d.subscriptions.filter(s => s && s.name).map(s => ({ ...s, paymentType: s.paymentType || 'subscription', amount: +s.amount || 0 }));
  return d;
}
const allCats = () => [...data.categories.expense.map(c => ({ ...c, type: 'expense' })), ...data.categories.income.map(c => ({ ...c, type: 'income' }))];
const catById = id => allCats().find(c => c.id === id);
const catName = id => { const c = catById(id); return c ? c.name : 'Без категории'; };
const catEmoji = id => { const c = catById(id); return c ? (c.emoji || '🏷️') : '❔'; };
const catLabel = id => { const c = catById(id); return c ? `${c.emoji || ''} ${c.name}`.trim() : 'Без категории'; };
const monthTx = (ym, type) => data.transactions.filter(t => t.date.startsWith(ym) && (!type || t.type === type));
const byDateDesc = (a, b) => b.date.localeCompare(a.date) || (b.created || 0) - (a.created || 0);
const balance = () => round2(sum(data.transactions.filter(t => t.type === 'income')) - sum(data.transactions.filter(t => t.type === 'expense')));
const budgetSpent = (b, ym) => sum(monthTx(ym, 'expense').filter(t => t.category === b.categoryId));
const subMonthly = s => s.period === 'year' ? s.amount / 12 : s.amount;
function catOptions(type, sel, withAll) {
  return (withAll ? '<option value="">Все категории</option>' : '') +
    data.categories[type].map(c => `<option value="${esc(c.id)}"${c.id === sel ? ' selected' : ''}>${esc((c.emoji || '') + ' ' + c.name)}</option>`).join('');
}

// ───────────────────────── Синхронизация с БД ─────────────────────────
let saveTimer = null, dirty = false, saving = false;
function setSync(s) {
  ui.sync = s;
  const el = $('#syncBox');
  if (!el) return;
  const txt = { ok: 'Синхронизировано с БД', saving: 'Сохранение…', error: 'Ошибка синхронизации — повторить' }[s];
  el.className = 'sync ' + s;
  el.innerHTML = `<span class="dot"></span>${txt}`;
  el.disabled = s !== 'error';
}
function save() {
  dirty = true; setSync('saving');
  clearTimeout(saveTimer);
  saveTimer = setTimeout(flush, 500);
}
async function flush() {
  if (!dirty || !token) return;
  if (saving) { saveTimer = setTimeout(flush, 300); return; }
  saving = true; dirty = false;
  try {
    await api('/api/sync', { method: 'PUT', body: data });
    if (!dirty) setSync('ok');
  } catch (e) {
    if (!token) { saving = false; return; }
    dirty = true; setSync('error');
    clearTimeout(saveTimer); saveTimer = setTimeout(flush, 10000);
  }
  saving = false;
}
window.addEventListener('pagehide', () => {
  if (dirty && token && data) {
    try { fetch('/api/sync', { method: 'PUT', keepalive: true, headers: { Authorization: 'Bearer ' + token, 'Content-Type': 'application/json' }, body: JSON.stringify(data) }); } catch { /* ignore */ }
  }
});

// ───────────────────────── Интерфейсные примитивы ─────────────────────────
function toast(msg) {
  const t = document.createElement('div');
  t.className = 'toast'; t.textContent = msg;
  const box = $('#toasts'); box.appendChild(t);
  while (box.children.length > 3) box.firstChild.remove();
  setTimeout(() => t.remove(), 2800);
}
function closeModal() { const m = $('#modal'); if (m) m.remove(); }
function openModal({ title, html, okText = 'Сохранить', okClass = '', onSubmit, onMount }) {
  closeModal();
  const ov = document.createElement('div');
  ov.className = 'overlay'; ov.id = 'modal';
  ov.innerHTML = `<div class="modal" role="dialog" aria-modal="true" aria-label="${esc(title)}"><h2>${esc(title)}</h2>
    <form novalidate>${html}<div class="err" hidden></div>
    <div class="acts"><button type="button" class="btn ghost" data-close>Отмена</button><button class="btn ${okClass}" type="submit">${esc(okText)}</button></div></form></div>`;
  document.body.appendChild(ov);
  const form = $('form', ov), err = $('.err', ov);
  ov.addEventListener('mousedown', e => { if (e.target === ov) closeModal(); });
  $('[data-close]', ov).onclick = closeModal;
  form.addEventListener('submit', e => {
    e.preventDefault();
    const r = onSubmit(Object.fromEntries(new FormData(form)), form);
    if (typeof r === 'string') { err.textContent = r; err.hidden = false; } else closeModal();
  });
  if (onMount) onMount(form);
  const first = $('input:not([type=radio]):not([type=hidden]):not([type=checkbox]),select,textarea', form);
  (first || $('button[type=submit]', form)).focus();
}
function confirmModal(text, onYes, okText = 'Удалить') {
  openModal({ title: 'Подтверждение', html: `<p>${esc(text)}</p>`, okText, okClass: 'danger', onSubmit: () => { onYes(); } });
}
const typeSeg = (type) => `<div class="seg" role="radiogroup">
  <label><input type="radio" name="type" value="expense"${type === 'expense' ? ' checked' : ''}> Расход</label>
  <label><input type="radio" name="type" value="income"${type === 'income' ? ' checked' : ''}> Доход</label></div>`;
const emptyBlock = (msg) => `<div class="empty"><span class="cat">🐱</span>${esc(msg)}</div>`;

// ───────────────────────── Авторизация ─────────────────────────
function renderAuth(msg) {
  destroyCharts();
  $('.scrim')?.remove();
  const reg = ui.authMode === 'register';
  $('#app').innerHTML = `<div class="auth"><div class="auth-card">
    <div class="auth-logo"><span class="cat">🐱</span><h1>Копилка</h1><div class="muted">Личный финансовый учёт</div></div>
    <div class="tabs"><button data-act="auth-tab" data-id="login" class="${reg ? '' : 'on'}">Вход</button><button data-act="auth-tab" data-id="register" class="${reg ? 'on' : ''}">Регистрация</button></div>
    <form id="authForm" novalidate>
      ${reg ? '<div class="field"><label for="a_name">Имя</label><input type="text" id="a_name" name="name" autocomplete="name" maxlength="60"></div>' : ''}
      <div class="field"><label for="a_email">Email</label><input type="email" id="a_email" name="email" autocomplete="email"></div>
      <div class="field"><label for="a_pw">Пароль${reg ? ' (не менее 8 символов)' : ''}</label><input type="password" id="a_pw" name="password" autocomplete="${reg ? 'new-password' : 'current-password'}"></div>
      ${reg ? '<div class="field"><label for="a_pw2">Повторите пароль</label><input type="password" id="a_pw2" name="password2" autocomplete="new-password"></div>' : ''}
      <div class="err" id="authErr" ${msg ? '' : 'hidden'}>${esc(msg || '')}</div>
      <button class="btn block" type="submit">${reg ? 'Создать аккаунт' : 'Войти'}</button>
    </form></div></div>`;
  $('input', $('#authForm')).focus();
}
async function submitAuth(form) {
  const reg = ui.authMode === 'register';
  const f = Object.fromEntries(new FormData(form));
  const err = m => { const e = $('#authErr'); e.textContent = m; e.hidden = false; };
  const email = (f.email || '').trim();
  if (reg && !(f.name || '').trim()) return err('Введите имя');
  if (!/^[^\s@]+@[^\s@]+\.[^\s@]+$/.test(email)) return err('Введите корректный email');
  if (!f.password) return err('Введите пароль');
  if (reg) {
    if (f.password.length < 8) return err('Пароль должен быть не короче 8 символов');
    if (f.password !== f.password2) return err('Пароли не совпадают');
  }
  const btn = $('button[type=submit]', form); btn.disabled = true;
  try {
    const res = await api(reg ? '/api/register' : '/api/login', { method: 'POST', body: reg ? { name: f.name.trim(), email, password: f.password, password2: f.password2 } : { email, password: f.password } });
    token = res.token; store.set(TOKEN_KEY, token);
    user = res.user; data = normalize(res.data);
    if (!location.hash) location.hash = '#/home';
    ui.f = { q: '', type: '', cat: '', from: '', to: '' };
    renderShell();
  } catch (e) { btn.disabled = false; err(e.message); }
}
function hardLogout() {
  token = null; user = null; data = null; dirty = false;
  store.del(TOKEN_KEY); closeModal();
  renderAuth();
}
async function logout() {
  clearTimeout(saveTimer);
  if (dirty) { saving = false; await flush(); }
  try { await api('/api/logout', { method: 'POST' }); } catch { /* ignore */ }
  hardLogout();
}

// ───────────────────────── Каркас приложения ─────────────────────────
const NAV = [
  ['home', '🏠', 'Главная'], ['ops', '💸', 'Операции'], ['scan', '🧾', 'Скан чека'], ['analytics', '📊', 'Аналитика'],
  ['budgets', '🎯', 'Бюджеты'], ['goals', '🐷', 'Цели'], ['subs', '🔁', 'Регулярные платежи'], ['cats', '🏷️', 'Категории'],
];
function renderShell() {
  $('#app').innerHTML = `<div class="shell">
    <div class="topbar"><button class="burger" data-act="nav-toggle" aria-label="Меню">☰</button><span>🐱 Копилка</span></div>
    <aside class="sidebar" id="sidebar">
      <div class="logo"><span class="cat">🐱</span>Копилка</div>
      <nav class="nav">${NAV.map(([k, i, t]) => `<a href="#/${k}" data-nav="${k}"><span class="ic">${i}</span>${t}</a>`).join('')}</nav>
      <div class="userbox">
        <div class="user"><div class="avatar">${esc((user.name || '?').trim().charAt(0).toUpperCase())}</div>
          <div><div class="nm">${esc(user.name)}</div><div class="em">${esc(user.email)}</div></div></div>
        <button class="sync ok" id="syncBox" data-act="sync-retry" disabled></button>
        <button class="btn ghost block sm" data-act="logout">Выйти</button>
      </div>
    </aside>
    <main class="main" id="main"></main></div>`;
  setSync(ui.sync);
  route();
}
function route() {
  const k = (location.hash.replace(/^#\//, '') || 'home');
  view = VIEWS[k] ? k : 'home';
  $('#sidebar')?.classList.remove('open'); $('.scrim')?.remove();
  render();
}
function render() {
  if (!data) return;
  destroyCharts();
  $$('.nav a').forEach(a => a.classList.toggle('on', a.dataset.nav === view));
  const m = $('#main');
  m.innerHTML = VIEWS[view]();
  if (AFTER[view]) AFTER[view]();
  window.scrollTo(0, 0);
}
function rerender() { // перерисовка без прокрутки наверх
  const y = window.scrollY; render(); window.scrollTo(0, y);
}
function destroyCharts() { charts.forEach(c => c.destroy()); charts = []; }
function mkChart(id, cfg) {
  const cv = document.getElementById(id);
  if (!cv) return;
  if (typeof Chart === 'undefined') { cv.parentElement.innerHTML = '<div class="empty"><span class="cat">😿</span>Chart.js не загрузился (нужен доступ к CDN)</div>'; return; }
  Chart.defaults.font.family = 'system-ui, -apple-system, "Segoe UI", Roboto, sans-serif';
  Chart.defaults.color = '#7a8780';
  charts.push(new Chart(cv, cfg));
}
const PALETTE = ['#7BC49F', '#F2B8A2', '#F6D186', '#9CC5E8', '#C9B6E4', '#F4A9B8', '#A8D5BA', '#E8C5A0', '#B7D3A8', '#CFCFCF'];
function dayBar(id, days, color) {
  const map = {};
  data.transactions.forEach(t => { if (t.type === 'expense') map[t.date] = (map[t.date] || 0) + t.amount; });
  mkChart(id, {
    type: 'bar',
    data: { labels: days.map(d => d.slice(8) + '.' + d.slice(5, 7)), datasets: [{ label: 'Расходы', data: days.map(d => round2(map[d] || 0)), backgroundColor: color, borderRadius: 6, maxBarThickness: 28 }] },
    options: { responsive: true, maintainAspectRatio: false, plugins: { legend: { display: false }, tooltip: { callbacks: { label: c => ' ' + money(c.parsed.y) } } }, scales: { y: { beginAtZero: true, grid: { color: '#f0ece2' } }, x: { grid: { display: false }, ticks: { maxRotation: 0, autoSkip: true } } } },
  });
}

// ───────────────────────── Общие блоки ─────────────────────────
function txRow(t, ops = true) {
  const title = t.description || t.store || catName(t.category);
  const sub = [catName(t.category), fmtDate(t.date), t.description && t.store ? t.store : ''].filter(Boolean).join(' · ');
  return `<div class="tx ${t.type === 'expense' ? 'exp' : 'inc'}"><div class="ico">${esc(catEmoji(t.category))}</div>
    <div class="mid"><div class="t1">${esc(title)}</div><div class="t2">${esc(sub)}</div></div>
    <div class="amt">${t.type === 'expense' ? '−' : '+'}${esc(money(t.amount))}</div>
    ${ops ? `<div class="ops"><button class="icon-btn" data-act="tx-edit" data-id="${esc(t.id)}" title="Изменить" aria-label="Изменить">✏️</button>
    <button class="icon-btn" data-act="tx-del" data-id="${esc(t.id)}" title="Удалить" aria-label="Удалить">🗑️</button></div>` : ''}</div>`;
}
function progressBlock(title, a, b, extra) {
  const p = b > 0 ? a / b * 100 : 0;
  return `<div class="pb"><div class="hd"><span>${title}</span><span>${Math.floor(p)}%</span></div>
    <div class="bar"><i style="width:${Math.min(100, p)}%"></i></div><div class="sub"><span>${esc(money(a))} из ${esc(money(b))}</span>${extra || ''}</div></div>`;
}

// ───────────────────────── Главная ─────────────────────────
function viewHome() {
  const ym = curMonth(), td = todayStr();
  const inc = sum(monthTx(ym, 'income')), exp = sum(monthTx(ym, 'expense'));
  const today = sum(data.transactions.filter(t => t.type === 'expense' && t.date === td));
  const bal = balance();
  const recent = [...data.transactions].sort(byDateDesc).slice(0, 8);
  const goals = data.goals.slice(0, 4);
  const hello = new Date().toLocaleDateString('ru-RU', { weekday: 'long', day: 'numeric', month: 'long' });
  return `<div class="page-head"><div><h1>Привет, ${esc(user.name.split(' ')[0])}! 🐱</h1><div class="muted">${esc(hello)}</div></div>
    <div class="acts"><a class="btn ghost" href="#/scan">🧾 Скан чека</a><button class="btn" data-act="tx-add">＋ Операция</button></div></div>
  <div class="grid g4">
    <div class="card stat hero"><div class="lbl">🐷 Общий баланс</div><div class="val">${esc(money(bal))}</div></div>
    <div class="card stat"><div class="lbl">📥 Доходы за месяц</div><div class="val pos">${esc(money(inc))}</div></div>
    <div class="card stat"><div class="lbl">📤 Расходы за месяц</div><div class="val neg">${esc(money(exp))}</div></div>
    <div class="card stat"><div class="lbl">☀️ Расходы сегодня</div><div class="val">${esc(money(today))}</div></div>
  </div>
  <div class="grid g-main mt">
    <div class="card"><div class="toolbar"><h2 style="margin:0">Расходы по дням</h2>
      <select data-bind="homeRange" aria-label="Период"><option value="7"${ui.range === '7' ? ' selected' : ''}>7 дней</option><option value="30"${ui.range === '30' ? ' selected' : ''}>30 дней</option><option value="month"${ui.range === 'month' ? ' selected' : ''}>Текущий месяц</option></select></div>
      <div class="chart-box"><canvas id="homeChart"></canvas></div></div>
    <div class="card"><h2>Финансовые цели</h2>${goals.length ? goals.map(g => progressBlock(esc(g.name), g.current, g.target)).join('') +
      '<a href="#/goals" class="small">Все цели →</a>' : emptyBlock('Целей пока нет — начните копить на мечту!') + '<div style="text-align:center"><a class="btn ghost sm" href="#/goals">Создать цель</a></div>'}</div>
  </div>
  <div class="card mt"><h2>Последние операции</h2>${recent.length ? recent.map(t => txRow(t, false)).join('') + '<div class="mt"><a href="#/ops" class="small">Все операции →</a></div>' : emptyBlock('Пока нет операций. Добавьте первую!')}</div>`;
}
AFTER.home = () => {
  const days = ui.range === 'month' ? monthDays(curMonth()) : lastDays(+ui.range);
  dayBar('homeChart', days, '#A8D5BA');
};

// ───────────────────────── Операции ─────────────────────────
function filteredTx() {
  const f = ui.f, q = f.q.trim().toLowerCase();
  return data.transactions.filter(t => (!f.type || t.type === f.type) && (!f.cat || t.category === f.cat) && (!f.from || t.date >= f.from) && (!f.to || t.date <= f.to) &&
    (!q || ((t.description || '') + ' ' + (t.store || '')).toLowerCase().includes(q))).sort(byDateDesc);
}
function viewOps() {
  const f = ui.f;
  const catSel = `<option value="">Все категории</option><optgroup label="Расходы">${catOptions('expense', f.cat)}</optgroup><optgroup label="Доходы">${catOptions('income', f.cat)}</optgroup>`;
  return `<div class="page-head"><h1>Операции</h1><div class="acts"><a class="btn ghost" href="#/scan">🧾 Скан чека</a><button class="btn" data-act="tx-add">＋ Добавить</button></div></div>
  <div class="card"><div class="filters">
    <div class="field"><label for="f_q">Поиск</label><input type="text" id="f_q" data-f="q" placeholder="Описание или магазин…" value="${esc(f.q)}"></div>
    <div class="field"><label for="f_t">Тип</label><select id="f_t" data-f="type"><option value="">Все</option><option value="expense"${f.type === 'expense' ? ' selected' : ''}>Расходы</option><option value="income"${f.type === 'income' ? ' selected' : ''}>Доходы</option></select></div>
    <div class="field"><label for="f_c">Категория</label><select id="f_c" data-f="cat">${catSel}</select></div>
    <div class="field"><label for="f_from">Дата от</label><input type="date" id="f_from" data-f="from" value="${esc(f.from)}"></div>
    <div class="field"><label for="f_to">Дата до</label><input type="date" id="f_to" data-f="to" value="${esc(f.to)}"></div>
  </div>
  <div class="toolbar"><div class="count-line" id="txCount"></div><button class="btn ghost sm" data-act="filters-reset">Сбросить фильтры</button></div>
  <div id="txList"></div></div>`;
}
function renderTxList() {
  const all = filteredTx(), shown = all.slice(0, ui.limit);
  const inc = sum(all.filter(t => t.type === 'income')), exp = sum(all.filter(t => t.type === 'expense'));
  $('#txCount').innerHTML = `Найдено: <b>${all.length}</b> · доходы <b style="color:var(--inc)">${esc(money(inc))}</b> · расходы <b style="color:var(--exp)">${esc(money(exp))}</b>`;
  $('#txList').innerHTML = shown.length ? shown.map(t => txRow(t)).join('') +
    (all.length > shown.length ? `<div style="text-align:center;margin-top:12px"><button class="btn ghost sm" data-act="tx-more">Показать ещё (${all.length - shown.length})</button></div>` : '')
    : emptyBlock(data.transactions.length ? 'По фильтрам ничего не найдено' : 'Операций пока нет');
}
AFTER.ops = renderTxList;

function txModal(t) {
  const type0 = t ? t.type : 'expense';
  openModal({
    title: t ? 'Изменить операцию' : 'Новая операция', okText: t ? 'Сохранить' : 'Добавить',
    html: `<div class="field">${typeSeg(type0)}</div>
      <div class="row2"><div class="field"><label for="m_amt">Сумма, ₽</label><input type="text" inputmode="decimal" id="m_amt" name="amount" value="${t ? esc(t.amount) : ''}" placeholder="0.00"></div>
      <div class="field"><label for="m_date">Дата</label><input type="date" id="m_date" name="date" value="${esc(t ? t.date : todayStr())}"></div></div>
      <div class="field"><label for="m_cat">Категория</label><select id="m_cat" name="category">${catOptions(type0, t && t.category)}</select></div>
      <div class="field"><label for="m_store">Магазин / место</label><input type="text" id="m_store" name="store" maxlength="80" value="${esc(t ? t.store : '')}"></div>
      <div class="field"><label for="m_desc">Описание</label><input type="text" id="m_desc" name="description" maxlength="120" value="${esc(t ? t.description : '')}"></div>
      ${t && t.details ? `<div class="field"><label for="m_det">Детали (текст чека)</label><textarea id="m_det" name="details" maxlength="2000">${esc(t.details)}</textarea></div>` : ''}`,
    onMount(form) {
      $$('input[name=type]', form).forEach(r => r.addEventListener('change', () => { $('#m_cat', form).innerHTML = catOptions(r.value, ''); }));
    },
    onSubmit(f) {
      const amount = parseAmount(f.amount);
      if (!validAmount(amount)) return 'Введите сумму больше нуля';
      if (!/^\d{4}-\d\d-\d\d$/.test(f.date || '')) return 'Укажите дату';
      if (!f.category || !catById(f.category) || catById(f.category).type !== f.type) return 'Выберите категорию';
      const rec = { type: f.type, amount, category: f.category, date: f.date, store: (f.store || '').trim(), description: (f.description || '').trim() };
      if (t) { Object.assign(t, rec); if (f.details !== undefined) t.details = f.details.trim(); }
      else data.transactions.push({ id: uid(), created: Date.now(), ...rec });
      save(); rerender(); toast(t ? 'Операция обновлена' : 'Операция добавлена');
    },
  });
}

// ───────────────────────── Сканирование чеков ─────────────────────────
let scanRun = 0;
function viewScan() {
  const s = ui.scan;
  const head = '<div class="page-head"><h1>Сканирование чека 🧾</h1></div>';
  if (!s || s.stage === 'idle') {
    return head + `<div class="card"><label class="drop" for="scanFile"><span class="cat">📷</span><b>Загрузите фото чека</b><div class="muted small">JPG или PNG. Распознавание идёт прямо в браузере — фото никуда не отправляется.</div></label>
      <input type="file" id="scanFile" accept="image/jpeg,image/png" hidden></div>`;
  }
  if (s.stage === 'busy') {
    return head + `<div class="card"><h2>Распознаём чек…</h2><div class="muted" id="scanMsg">${esc(s.msg || '')}</div><div class="bar mt"><i id="scanBar" style="width:${Math.round((s.progress || 0) * 100)}%"></i></div></div>`;
  }
  if (s.stage === 'error') {
    return head + `<div class="card">${emptyBlock('Не получилось распознать чек')}<div class="err">${esc(s.message)}</div><div style="text-align:center"><button class="btn" data-act="scan-reset">Попробовать снова</button></div></div>`;
  }
  const r = s.result;
  return head + `<div class="scan-grid"><div class="card"><img src="${esc(s.url)}" alt="Фото чека"></div>
    <div class="card"><h2>Проверьте данные</h2>
    ${r.amount ? '' : '<div class="err">Сумму найти не удалось — введите её вручную.</div>'}
    <form id="scanForm" novalidate>
      <div class="row2"><div class="field"><label for="s_amt">Сумма, ₽</label><input type="text" inputmode="decimal" id="s_amt" name="amount" value="${r.amount ? esc(r.amount) : ''}"></div>
      <div class="field"><label for="s_date">Дата</label><input type="date" id="s_date" name="date" value="${esc(r.date)}"></div></div>
      <div class="field"><label for="s_store">Магазин</label><input type="text" id="s_store" name="store" maxlength="80" value="${esc(r.store)}"></div>
      <div class="field"><label for="s_cat">Категория</label><select id="s_cat" name="category">${catOptions('expense', r.category)}</select></div>
      <div class="field"><label for="s_desc">Описание</label><input type="text" id="s_desc" name="description" maxlength="120" value="${esc(r.description || '')}"></div>
      <div class="field"><label for="s_det">Текст чека (сохранится в деталях операции)</label><textarea id="s_det" name="details" maxlength="2000" rows="5">${esc(r.details)}</textarea></div>
      <div class="err" id="scanErr" hidden></div>
      <div class="acts" style="display:flex;gap:10px;justify-content:flex-end"><button type="button" class="btn ghost" data-act="scan-reset">Отмена</button><button class="btn" type="submit">Сохранить расход</button></div>
    </form></div></div>`;
}
AFTER.scan = () => {};
function ruStatus(s) {
  return ({ 'loading tesseract core': 'Загрузка движка распознавания…', 'initializing tesseract': 'Запуск движка…', 'loading language traineddata': 'Загрузка языковых данных (при первом запуске)…',
    'initializing api': 'Инициализация…', 'recognizing text': 'Распознавание текста…' })[s] || 'Обработка…';
}
function loadImage(file) {
  return new Promise((res, rej) => {
    const u = URL.createObjectURL(file), im = new Image();
    im.onload = () => { URL.revokeObjectURL(u); res(im); };
    im.onerror = () => { URL.revokeObjectURL(u); rej(new Error('Не удалось открыть изображение')); };
    im.src = u;
  });
}
async function preprocess(file) { // масштаб + оттенки серого + растяжение контраста
  const im = await loadImage(file);
  const w = im.naturalWidth, h = im.naturalHeight, mx = Math.max(w, h);
  const scale = mx < 1400 ? Math.min(3, 1400 / mx) : mx > 2400 ? 2400 / mx : 1;
  const c = document.createElement('canvas');
  c.width = Math.round(w * scale); c.height = Math.round(h * scale);
  const ctx = c.getContext('2d', { willReadFrequently: true });
  ctx.fillStyle = '#fff'; ctx.fillRect(0, 0, c.width, c.height);
  ctx.drawImage(im, 0, 0, c.width, c.height);
  const img = ctx.getImageData(0, 0, c.width, c.height), d = img.data, hist = new Uint32Array(256);
  for (let i = 0; i < d.length; i += 4) { const g = (d[i] * 0.299 + d[i + 1] * 0.587 + d[i + 2] * 0.114) | 0; d[i] = d[i + 1] = d[i + 2] = g; hist[g]++; }
  const total = c.width * c.height; let acc = 0, lo = 0, hi = 255;
  for (let i = 0; i < 256; i++) { acc += hist[i]; if (acc >= total * 0.01) { lo = i; break; } }
  acc = 0;
  for (let i = 255; i >= 0; i--) { acc += hist[i]; if (acc >= total * 0.01) { hi = i; break; } }
  const span = Math.max(1, hi - lo);
  for (let i = 0; i < d.length; i += 4) { let v = (d[i] - lo) * 255 / span; v = v < 0 ? 0 : v > 255 ? 255 : v; d[i] = d[i + 1] = d[i + 2] = v; }
  ctx.putImageData(img, 0, 0);
  return c;
}
const CAT_KEYWORDS = [
  ['Здоровье', /аптек|apteka|pharm|лекарств|клиник|медицин|стоматолог|поликлиник|ригла|36[.,]6/i],
  ['Продукты', /пят[её]рочка|магнит|перекр[её]сток|лента|ашан|дикси|вкусвилл|азбука вкуса|продукт|супермаркет|гипермаркет|мясо|молоко|овощ|хлеб/i],
  ['Кафе и рестораны', /кафе|ресторан|кофе|coffee|пицц|суши|бургер|burger|mcdonald|макдоналдс|kfc|столов[аяой]|бистро|шаурма|кофейня/i],
  ['Транспорт', /азс|бензин|топлив|лукойл|газпромнефть|роснефть|shell|такси|taxi|метро|парковк|проезд|жд |ржд|автобус/i],
  ['Одежда', /одежд|обув|zara|h&m|lamoda|спортмастер|sportmaster|бельё|белье|ostin|gloria jeans/i],
  ['Жильё', /жку|коммунал|аренд|электроэнерг|водоканал|газ[пс]ром межрегион|мосэнерго|управляющая компания/i],
  ['Развлечения', /кино|театр|концерт|боулинг|квест|парк развлечений|игр[аы]|билет/i],
  ['Подписки', /подписк|netflix|spotify|яндекс плюс|ivi|кинопоиск|okko/i],
];
function parseReceipt(raw) {
  const text = raw.replace(/ /g, ' ');
  const lines = text.split(/\r?\n/).map(l => l.trim()).filter(Boolean);
  // сумма
  const numRe = /(\d{1,3}(?: \d{3})+|\d+)\s*[.,]\s*(\d{2})(?!\d)/g;
  const keyRe = /(итог|к оплате|всего|total|сумма)/i, skipRe = /(ндс|nds|vat|скидк|сдач|налич|bonus|бонус)/i;
  let best = null, key = null;
  for (const line of lines) {
    const nums = [...line.matchAll(numRe)].map(m => parseFloat(m[1].replace(/ /g, '') + '.' + m[2])).filter(n => n > 0 && n < 1e7);
    if (!nums.length) continue;
    const mx = Math.max(...nums);
    if (keyRe.test(line) && !skipRe.test(line)) key = key === null ? mx : Math.max(key, mx);
    best = best === null ? mx : Math.max(best, mx);
  }
  const amount = key ?? best;
  // дата
  let date = todayStr();
  const yMax = new Date().getFullYear() + 1;
  const m1 = text.match(/(\d{2})[./-](\d{2})[./-](\d{4}|\d{2})(?!\d)/), m2 = text.match(/(\d{4})-(\d{2})-(\d{2})/);
  const ok = (y, m, d) => y >= 2000 && y <= yMax && m >= 1 && m <= 12 && d >= 1 && d <= 31;
  if (m2 && ok(+m2[1], +m2[2], +m2[3])) date = `${m2[1]}-${m2[2]}-${m2[3]}`;
  else if (m1) { const y = m1[3].length === 2 ? 2000 + +m1[3] : +m1[3]; if (ok(y, +m1[2], +m1[1])) date = `${y}-${m1[2]}-${m1[1]}`; }
  // магазин
  let storeName = '';
  for (const l of lines.slice(0, 8)) {
    const letters = (l.match(/[A-Za-zА-Яа-яЁё]/g) || []).length;
    if (letters >= 3 && letters / l.length > 0.5 && !/кассов|чек|ккт|инн|товарн|смена|добро пожаловать/i.test(l)) { storeName = l.replace(/[^A-Za-zА-Яа-яЁё0-9 .,&'"«»-]/g, '').trim().slice(0, 60); break; }
  }
  // категория
  let cat = null;
  for (const [name, re] of CAT_KEYWORDS) if (re.test(text)) { cat = data.categories.expense.find(c => c.name === name); if (cat) break; }
  if (!cat) cat = data.categories.expense.find(c => c.name === 'Другое') || data.categories.expense[0];
  return { amount: amount ? round2(amount) : null, date, store: storeName, category: cat ? cat.id : '', details: text.trim().slice(0, 1500) };
}
async function runOcr(file) {
  if (!/^image\/(jpeg|png)$/.test(file.type)) { ui.scan = { stage: 'error', message: 'Поддерживаются только JPG и PNG.' }; return render(); }
  if (file.size > 15 * 1024 * 1024) { ui.scan = { stage: 'error', message: 'Файл больше 15 МБ.' }; return render(); }
  const run = ++scanRun;
  ui.scan = { stage: 'busy', msg: 'Подготовка изображения…', progress: 0 };
  render();
  try {
    if (typeof Tesseract === 'undefined') throw new Error('Не загрузилась библиотека Tesseract.js (нужен доступ к CDN). Можно добавить операцию вручную.');
    const canvas = await preprocess(file);
    const worker = await Tesseract.createWorker('rus+eng', 1, {
      logger: m => {
        if (run !== scanRun || !ui.scan || ui.scan.stage !== 'busy') return;
        ui.scan.msg = ruStatus(m.status);
        if (m.status === 'recognizing text') ui.scan.progress = m.progress;
        const bar = $('#scanBar'), msg = $('#scanMsg');
        if (bar) bar.style.width = Math.round(ui.scan.progress * 100) + '%';
        if (msg) msg.textContent = ui.scan.msg;
      },
    });
    const res = await worker.recognize(canvas);
    await worker.terminate();
    if (run !== scanRun) return;
    ui.scan = { stage: 'done', url: URL.createObjectURL(file), result: parseReceipt(res.data.text || '') };
  } catch (e) {
    if (run !== scanRun) return;
    ui.scan = { stage: 'error', message: e && e.message ? e.message : 'Ошибка распознавания' };
  }
  if (view === 'scan') render();
}
function scanReset() {
  scanRun++;
  if (ui.scan && ui.scan.url) URL.revokeObjectURL(ui.scan.url);
  ui.scan = null; render();
}
function scanSave(form) {
  const f = Object.fromEntries(new FormData(form)), err = m => { const e = $('#scanErr'); e.textContent = m; e.hidden = false; };
  const amount = parseAmount(f.amount);
  if (!validAmount(amount)) return err('Введите сумму больше нуля');
  if (!/^\d{4}-\d\d-\d\d$/.test(f.date || '')) return err('Укажите дату');
  if (!catById(f.category)) return err('Выберите категорию');
  data.transactions.push({ id: uid(), created: Date.now(), type: 'expense', amount, category: f.category, date: f.date, store: (f.store || '').trim(), description: (f.description || '').trim(), details: (f.details || '').trim() });
  save(); toast('Операция из чека сохранена');
  if (ui.scan && ui.scan.url) URL.revokeObjectURL(ui.scan.url);
  ui.scan = null; location.hash = '#/ops';
}

// ───────────────────────── Аналитика ─────────────────────────
function viewAnalytics() {
  const ym = ui.anMonth, [y, m] = ym.split('-').map(Number);
  const isCur = ym === curMonth();
  const days = isCur ? new Date().getDate() : daysInMonth(y, m);
  const exps = monthTx(ym, 'expense'), exp = sum(exps), inc = sum(monthTx(ym, 'income'));
  const by = {};
  exps.forEach(t => { by[t.category] = (by[t.category] || 0) + t.amount; });
  const rows = Object.entries(by).map(([id, v]) => ({ id, v: round2(v) })).sort((a, b) => b.v - a.v);
  const top = rows[0], diff = round2(inc - exp);
  ui._pie = rows;
  return `<div class="page-head"><h1>Аналитика</h1><div class="acts"><input type="month" data-bind="anMonth" value="${esc(ym)}" aria-label="Месяц" style="width:auto"></div></div>
  <div class="grid g4">
    <div class="card stat"><div class="lbl">📅 Средний расход в день</div><div class="val">${esc(money(exp / days))}</div><div class="muted small">за ${days} ${days === 1 ? 'день' : 'дн.'}</div></div>
    <div class="card stat"><div class="lbl">🏆 Самая затратная категория</div><div class="val" style="font-size:1.15rem">${top ? esc(catLabel(top.id)) : '—'}</div><div class="muted small">${top ? esc(money(top.v)) : 'нет расходов'}</div></div>
    <div class="card stat"><div class="lbl">🧮 Всего операций</div><div class="val">${data.transactions.length}</div><div class="muted small">в ${esc(monthLabel(ym))}: ${monthTx(ym).length}</div></div>
    <div class="card stat"><div class="lbl">⚖️ Доходы − расходы</div><div class="val ${diff >= 0 ? 'pos' : 'neg'}">${diff > 0 ? '+' : diff < 0 ? '−' : ''}${esc(money(Math.abs(diff)))}</div><div class="muted small">${esc(monthLabel(ym))}</div></div>
  </div>
  <div class="card mt"><h2>Расходы по категориям</h2>${rows.length ? `<div class="pie-wrap"><div class="chart-box" style="height:260px"><canvas id="pieChart"></canvas></div>
    <ul class="legend">${rows.map((r, i) => `<li><span class="sw" style="background:${PALETTE[i % PALETTE.length]}"></span><span class="n">${esc(catLabel(r.id))}</span><span class="muted small">${esc(money(r.v))}</span><span class="p">${(r.v / exp * 100).toFixed(1)}%</span></li>`).join('')}</ul></div>` : emptyBlock('В этом месяце расходов нет')}</div>
  <div class="card mt"><h2>Расходы по дням — ${esc(monthLabel(ym))}</h2><div class="chart-box"><canvas id="dayChart"></canvas></div></div>`;
}
AFTER.analytics = () => {
  const ym = ui.anMonth, rows = ui._pie || [], total = rows.reduce((s, r) => s + r.v, 0);
  if (rows.length) {
    mkChart('pieChart', {
      type: 'doughnut',
      data: { labels: rows.map(r => catLabel(r.id)), datasets: [{ data: rows.map(r => r.v), backgroundColor: rows.map((_, i) => PALETTE[i % PALETTE.length]), borderWidth: 2, borderColor: '#fff' }] },
      options: { responsive: true, maintainAspectRatio: false, cutout: '58%', plugins: { legend: { display: false }, tooltip: { callbacks: { label: c => ` ${money(c.parsed)} (${(c.parsed / total * 100).toFixed(1)}%)` } } } },
    });
  }
  dayBar('dayChart', monthDays(ym), '#7BC49F');
};

// ───────────────────────── Бюджеты ─────────────────────────
function viewBudgets() {
  const ym = curMonth();
  const cards = data.budgets.map(b => {
    const spent = budgetSpent(b, ym), p = b.limit > 0 ? spent / b.limit * 100 : 0, left = round2(b.limit - spent);
    return `<div class="card item-card"><div class="top"><div class="ttl">${esc(catLabel(b.categoryId))}</div><div>
      <button class="icon-btn" data-act="budget-edit" data-id="${esc(b.id)}" title="Изменить" aria-label="Изменить">✏️</button><button class="icon-btn" data-act="budget-del" data-id="${esc(b.id)}" title="Удалить" aria-label="Удалить">🗑️</button></div></div>
      <div class="bar ${p >= 100 ? 'over' : p >= 80 ? 'warn' : ''}"><i style="width:${Math.min(100, p)}%"></i></div>
      <div class="sub" style="display:flex;justify-content:space-between;margin-top:8px;font-weight:700"><span>${Math.floor(p)}% использовано</span><span style="color:${left < 0 ? 'var(--exp)' : 'var(--inc)'}">${left < 0 ? 'Перерасход ' + esc(money(-left)) : 'Остаток ' + esc(money(left))}</span></div>
      <div class="muted small" style="margin-top:6px">Лимит: ${esc(money(b.limit))} · потрачено: ${esc(money(spent))}</div></div>`;
  }).join('');
  return `<div class="page-head"><div><h1>Бюджеты</h1><div class="muted">Месячные лимиты · ${esc(monthLabel(ym))}</div></div><button class="btn" data-act="budget-add">＋ Бюджет</button></div>
    ${data.budgets.length ? `<div class="grid g-auto">${cards}</div>` : `<div class="card">${emptyBlock('Задайте месячный лимит на категорию — котик последит за расходами')}</div>`}`;
}
function budgetModal(b) {
  const used = new Set(data.budgets.map(x => x.categoryId));
  const cats = data.categories.expense.filter(c => b ? true : !used.has(c.id));
  if (!b && !cats.length) return toast('Для всех категорий расходов бюджеты уже заданы');
  openModal({
    title: b ? 'Изменить бюджет' : 'Новый бюджет',
    html: `<div class="field"><label for="b_cat">Категория расходов</label><select id="b_cat" name="category"${b ? ' disabled' : ''}>${cats.map(c => `<option value="${esc(c.id)}"${b && b.categoryId === c.id ? ' selected' : ''}>${esc((c.emoji || '') + ' ' + c.name)}</option>`).join('')}</select></div>
      <div class="field"><label for="b_lim">Лимит на месяц, ₽</label><input type="text" inputmode="decimal" id="b_lim" name="limit" value="${b ? esc(b.limit) : ''}"></div>`,
    onSubmit(f) {
      const limit = parseAmount(f.limit);
      if (!validAmount(limit)) return 'Введите лимит больше нуля';
      if (b) b.limit = limit;
      else { if (!f.category) return 'Выберите категорию'; data.budgets.push({ id: uid(), categoryId: f.category, limit }); }
      save(); rerender(); toast('Бюджет сохранён');
    },
  });
}

// ───────────────────────── Цели ─────────────────────────
function viewGoals() {
  const cards = data.goals.map(g => {
    const p = g.target > 0 ? g.current / g.target * 100 : 0, left = Math.max(0, round2(g.target - g.current));
    let hint = '';
    if (g.deadline && left > 0) {
      const days = Math.ceil((new Date(g.deadline + 'T12:00:00') - new Date()) / 864e5);
      hint = days < 0 ? `<span style="color:var(--exp)">срок прошёл</span>` : `<span>≈ ${esc(money(left / Math.max(1, Math.ceil(days / 30))))} / мес</span>`;
    }
    return `<div class="card item-card"><div class="top"><div class="ttl">🐷 ${esc(g.name)}</div><div>
      <button class="icon-btn" data-act="goal-edit" data-id="${esc(g.id)}" title="Изменить" aria-label="Изменить">✏️</button><button class="icon-btn" data-act="goal-del" data-id="${esc(g.id)}" title="Удалить" aria-label="Удалить">🗑️</button></div></div>
      ${progressBlock(p >= 100 ? 'Цель достигнута! 🎉' : 'Накоплено', g.current, g.target, hint)}
      <div class="muted small">${g.deadline ? 'Срок: ' + esc(fmtDate(g.deadline)) + ' · ' : ''}осталось ${esc(money(left))}</div>
      <button class="btn ghost sm mt" data-act="goal-fund" data-id="${esc(g.id)}">＋ Пополнить</button></div>`;
  }).join('');
  return `<div class="page-head"><h1>Финансовые цели</h1><button class="btn" data-act="goal-add">＋ Цель</button></div>
    ${data.goals.length ? `<div class="grid g-auto">${cards}</div>` : `<div class="card">${emptyBlock('Целей пока нет. Хотите накопить на отпуск или новый ноутбук?')}</div>`}`;
}
function goalModal(g) {
  openModal({
    title: g ? 'Изменить цель' : 'Новая цель',
    html: `<div class="field"><label for="g_n">Название</label><input type="text" id="g_n" name="name" maxlength="60" value="${esc(g ? g.name : '')}"></div>
      <div class="row2"><div class="field"><label for="g_t">Целевая сумма, ₽</label><input type="text" inputmode="decimal" id="g_t" name="target" value="${g ? esc(g.target) : ''}"></div>
      <div class="field"><label for="g_c">Уже накоплено, ₽</label><input type="text" inputmode="decimal" id="g_c" name="current" value="${g ? esc(g.current) : '0'}"></div></div>
      <div class="field"><label for="g_d">Желаемый срок (необязательно)</label><input type="date" id="g_d" name="deadline" value="${esc(g ? g.deadline || '' : '')}"></div>`,
    onSubmit(f) {
      const name = (f.name || '').trim(), target = parseAmount(f.target), current = parseAmount(f.current || '0');
      if (!name) return 'Введите название цели';
      if (!validAmount(target)) return 'Целевая сумма должна быть больше нуля';
      if (!validAmount(current, true)) return 'Накопленная сумма указана неверно';
      const rec = { name, target, current, deadline: f.deadline || '' };
      if (g) Object.assign(g, rec); else data.goals.push({ id: uid(), ...rec });
      save(); rerender(); toast('Цель сохранена');
    },
  });
}
function fundModal(g) {
  openModal({
    title: `Пополнить «${g.name}»`, okText: 'Пополнить',
    html: `<div class="field"><label for="f_a">Сумма, ₽</label><input type="text" inputmode="decimal" id="f_a" name="amount" placeholder="0.00"></div>
      <p class="muted small">Накопление добавится к цели и не создаст банковскую операцию.</p>`,
    onSubmit(f) {
      const a = parseAmount(f.amount);
      if (!validAmount(a)) return 'Введите сумму больше нуля';
      g.current = round2(g.current + a); save(); rerender(); toast('Копилка пополнена 🐷');
    },
  });
}

// ─────────────────────── Регулярные платежи ───────────────────────
const PAYMENT_TYPES = [
  ['subscription', 'Подписка'], ['utilities', 'Коммунальные услуги'],
  ['communication', 'Связь и интернет'], ['housing', 'Аренда жилья'],
  ['credit', 'Кредит или рассрочка'], ['other', 'Другое'],
];
const paymentTypeName = type => (PAYMENT_TYPES.find(x => x[0] === type) || PAYMENT_TYPES[5])[1];
function viewSubs() {
  const active = data.subscriptions.filter(s => s.active !== false);
  const monthly = round2(active.reduce((total, item) => total + subMonthly(item), 0));
  const cards = data.subscriptions.map(s => {
    const dateText = s.nextDate ? `Следующая оплата: ${fmtDate(s.nextDate)}` : `Оплата ${s.day || 1}-го числа каждого месяца`;
    return `<div class="card item-card"><div class="top"><div class="ttl">${esc(catEmoji(s.categoryId))} ${esc(s.name)}</div><div>
      <button class="icon-btn" data-act="sub-edit" data-id="${esc(s.id)}" title="Изменить" aria-label="Изменить">✏️</button><button class="icon-btn" data-act="sub-del" data-id="${esc(s.id)}" title="Удалить" aria-label="Удалить">🗑️</button></div></div>
      <div style="font-size:1.35rem;font-weight:800">${esc(money(s.amount))} <span class="muted small" style="font-weight:600">/ ${s.period === 'year' ? 'год' : 'месяц'}</span></div>
      <div class="muted small" style="margin:6px 0 4px">${esc(paymentTypeName(s.paymentType))} · ${esc(catName(s.categoryId))}</div>
      <div class="muted small" style="margin-bottom:10px">${esc(dateText)}</div>
      <span class="pill ${s.active === false ? 'off' : ''}">${s.active === false ? 'на паузе' : 'активен'}</span>
      <button class="btn ghost sm" style="float:right" data-act="sub-toggle" data-id="${esc(s.id)}">${s.active === false ? 'Возобновить' : 'Приостановить'}</button></div>`;
  }).join('');
  return `<div class="page-head"><div><h1>Регулярные платежи</h1><div class="muted">Постоянные расходы, которые повторяются по расписанию</div></div><button class="btn" data-act="sub-add">＋ Добавить платёж</button></div>
  <div class="grid g2"><div class="card stat hero"><div class="lbl">🔁 Примерная сумма в месяц</div><div class="val">${esc(money(monthly))}</div><div class="muted small">Годовые платежи пересчитаны в среднем за месяц</div></div>
  <div class="card stat"><div class="lbl">✅ Активных платежей</div><div class="val">${active.length}</div><div class="muted small">всего ${data.subscriptions.length}</div></div></div>
  <div class="mt">${data.subscriptions.length ? `<div class="grid g-auto">${cards}</div>` : `<div class="card">${emptyBlock('Регулярных платежей пока нет. Добавьте подписку, коммунальные услуги, связь или другой постоянный расход.')}</div>`}</div>
  <p class="muted small mt">Плановые платежи не добавляются в расходы автоматически. После фактической оплаты внесите операцию в разделе «Операции», чтобы избежать двойного учёта.</p>`;
}
function subModal(s) {
  const selectedType = s ? (s.paymentType || 'subscription') : 'subscription';
  openModal({
    title: s ? 'Изменить регулярный платёж' : 'Новый регулярный платёж',
    html: `<div class="field"><label for="s_n">Название платежа</label><input type="text" id="s_n" name="name" maxlength="60" value="${esc(s ? s.name : '')}" placeholder="Например, Домашний интернет"></div>
      <div class="field"><label for="s_type">Тип платежа</label><select id="s_type" name="paymentType">${PAYMENT_TYPES.map(([value, label]) => `<option value="${value}"${selectedType === value ? ' selected' : ''}>${label}</option>`).join('')}</select></div>
      <div class="row2"><div class="field"><label for="s_a">Сумма, ₽</label><input type="text" inputmode="decimal" id="s_a" name="amount" value="${s ? esc(s.amount) : ''}" placeholder="0"></div>
      <div class="field"><label for="s_p">Периодичность</label><select id="s_p" name="period"><option value="month"${!s || s.period !== 'year' ? ' selected' : ''}>Раз в месяц</option><option value="year"${s && s.period === 'year' ? ' selected' : ''}>Раз в год</option></select></div></div>
      <div class="row2"><div class="field"><label for="s_d">День оплаты (1–31)</label><input type="number" id="s_d" name="day" min="1" max="31" value="${s ? esc(s.day || 1) : '1'}"></div>
      <div class="field"><label for="s_c">Категория расходов</label><select id="s_c" name="category">${catOptions('expense', s ? s.categoryId : (data.categories.expense.find(c => /подпис|жиль|связ|коммун/i.test(c.name)) || {}).id)}</select></div></div>
      <p class="muted small">Платёж отображается в плановых расходах. Фактическая операция создаётся отдельно после оплаты.</p>`,
    onSubmit(f) {
      const name = (f.name || '').trim(), amount = parseAmount(f.amount), day = parseInt(f.day, 10);
      if (!name) return 'Введите название платежа';
      if (!validAmount(amount)) return 'Сумма должна быть больше нуля';
      if (!(day >= 1 && day <= 31)) return 'День оплаты — число от 1 до 31';
      if (!catById(f.category) || catById(f.category).type !== 'expense') return 'Выберите категорию расходов';
      const rec = { name, amount, paymentType: PAYMENT_TYPES.some(x => x[0] === f.paymentType) ? f.paymentType : 'other', period: f.period === 'year' ? 'year' : 'month', day, categoryId: f.category };
      if (s) Object.assign(s, rec); else data.subscriptions.push({ id: uid(), active: true, ...rec });
      save(); rerender(); toast('Регулярный платёж сохранён');
    },
  });
}

// ───────────────────────── Категории ─────────────────────────
function viewCats() {
  const col = (type, title) => `<div class="card"><div class="toolbar"><h2 style="margin:0">${title}</h2><button class="btn ghost sm" data-act="cat-add" data-id="${type}">＋ Добавить</button></div>
    ${data.categories[type].length ? data.categories[type].map(c => `<div class="cat-row"><span class="e">${esc(c.emoji || '🏷️')}</span><span class="n">${esc(c.name)}</span>
      <button class="icon-btn" data-act="cat-edit" data-id="${esc(c.id)}" title="Изменить" aria-label="Изменить">✏️</button><button class="icon-btn" data-act="cat-del" data-id="${esc(c.id)}" title="Удалить" aria-label="Удалить">🗑️</button></div>`).join('') : emptyBlock('Категорий нет')}</div>`;
  return `<div class="page-head"><h1>Категории</h1></div><div class="grid g2">${col('expense', 'Расходы')}${col('income', 'Доходы')}</div>`;
}
function catModal(type, c) {
  openModal({
    title: c ? 'Изменить категорию' : `Новая категория (${type === 'expense' ? 'расходы' : 'доходы'})`,
    html: `<div class="row2" style="grid-template-columns:90px 1fr"><div class="field"><label for="c_e">Значок</label><input type="text" id="c_e" name="emoji" value="${esc(c ? c.emoji : '')}" placeholder="🏷️" style="text-align:center;font-size:1.3rem"></div>
      <div class="field"><label for="c_n">Название</label><input type="text" id="c_n" name="name" maxlength="40" value="${esc(c ? c.name : '')}"></div></div>`,
    onSubmit(f) {
      const name = (f.name || '').trim();
      if (!name) return 'Введите название категории';
      if (data.categories[type].some(x => x.id !== (c && c.id) && x.name.toLowerCase() === name.toLowerCase())) return 'Такая категория уже есть';
      const emoji = cleanEmoji(f.emoji);
      if (c) { c.name = name; c.emoji = emoji; } // операции и бюджеты ссылаются на id — переименование применяется ко всем
      else data.categories[type].push({ id: (type === 'expense' ? 'e' : 'i') + uid(), name, emoji });
      save(); rerender(); toast('Категория сохранена');
    },
  });
}
function catDelete(id) {
  const c = catById(id); if (!c) return;
  const tx = data.transactions.filter(t => t.category === id).length, bg = data.budgets.filter(b => b.categoryId === id).length, sb = data.subscriptions.filter(s => s.categoryId === id).length;
  if (tx || bg || sb) {
    const parts = [tx && `операций: ${tx}`, bg && `бюджетов: ${bg}`, sb && `регулярных платежей: ${sb}`].filter(Boolean).join(', ');
    return openModal({ title: 'Удалить нельзя', html: `<p>Категория «${esc(c.name)}» используется (${esc(parts)}). Сначала измените или удалите связанные записи.</p>`, okText: 'Понятно', onSubmit() {} });
  }
  confirmModal(`Удалить категорию «${c.name}»?`, () => { data.categories[c.type] = data.categories[c.type].filter(x => x.id !== id); save(); rerender(); toast('Категория удалена'); });
}

// ───────────────────────── Таблицы маршрутов ─────────────────────────
const VIEWS = { home: viewHome, ops: viewOps, scan: viewScan, analytics: viewAnalytics, budgets: viewBudgets, goals: viewGoals, subs: viewSubs, cats: viewCats };

// ───────────────────────── События ─────────────────────────
const find = (arr, id) => arr.find(x => x.id === id);
const ACTIONS = {
  'auth-tab': id => { ui.authMode = id; renderAuth(); },
  'nav-toggle': () => {
    const sb = $('#sidebar'); const open = sb.classList.toggle('open');
    $('.scrim')?.remove();
    if (open) { const s = document.createElement('div'); s.className = 'scrim'; s.onclick = () => { sb.classList.remove('open'); s.remove(); }; document.body.appendChild(s); }
  },
  logout,
  reload: () => location.reload(),
  'sync-retry': () => { clearTimeout(saveTimer); flush(); },
  'tx-add': () => txModal(null),
  'tx-edit': id => { const t = find(data.transactions, id); if (t) txModal(t); },
  'tx-del': id => {
    const t = find(data.transactions, id); if (!t) return;
    confirmModal(`Удалить операцию «${t.description || t.store || catName(t.category)}» на сумму ${money(t.amount)}?`, () => { data.transactions = data.transactions.filter(x => x.id !== id); save(); rerender(); toast('Операция удалена'); });
  },
  'tx-more': () => { ui.limit += 100; renderTxList(); },
  'filters-reset': () => { ui.f = { q: '', type: '', cat: '', from: '', to: '' }; ui.limit = 100; rerender(); },
  'cat-add': id => catModal(id, null),
  'cat-edit': id => { const c = catById(id); if (c) catModal(c.type, find(data.categories[c.type], id)); },
  'cat-del': catDelete,
  'budget-add': () => budgetModal(null),
  'budget-edit': id => { const b = find(data.budgets, id); if (b) budgetModal(b); },
  'budget-del': id => { const b = find(data.budgets, id); if (b) confirmModal(`Удалить бюджет «${catName(b.categoryId)}»?`, () => { data.budgets = data.budgets.filter(x => x.id !== id); save(); rerender(); }); },
  'goal-add': () => goalModal(null),
  'goal-edit': id => { const g = find(data.goals, id); if (g) goalModal(g); },
  'goal-fund': id => { const g = find(data.goals, id); if (g) fundModal(g); },
  'goal-del': id => { const g = find(data.goals, id); if (g) confirmModal(`Удалить цель «${g.name}»?`, () => { data.goals = data.goals.filter(x => x.id !== id); save(); rerender(); }); },
  'sub-add': () => subModal(null),
  'sub-edit': id => { const s = find(data.subscriptions, id); if (s) subModal(s); },
  'sub-toggle': id => { const s = find(data.subscriptions, id); if (s) { s.active = s.active === false; save(); rerender(); } },
  'sub-del': id => { const s = find(data.subscriptions, id); if (s) confirmModal(`Удалить регулярный платёж «${s.name}»?`, () => { data.subscriptions = data.subscriptions.filter(x => x.id !== id); save(); rerender(); }); },
  'scan-reset': scanReset,
};
document.addEventListener('click', e => {
  const el = e.target.closest('[data-act]');
  if (!el) return;
  const fn = ACTIONS[el.dataset.act];
  if (fn) { e.preventDefault(); fn(el.dataset.id, el); }
});
document.addEventListener('submit', e => {
  if (e.target.id === 'authForm') { e.preventDefault(); submitAuth(e.target); }
  else if (e.target.id === 'scanForm') { e.preventDefault(); scanSave(e.target); }
});
function onField(e) {
  const t = e.target;
  if (t.dataset.f !== undefined) { ui.f[t.dataset.f] = t.value; ui.limit = 100; renderTxList(); }
  else if (t.dataset.bind === 'homeRange' && e.type === 'change') { ui.range = t.value; rerender(); }
  else if (t.dataset.bind === 'anMonth' && e.type === 'change' && /^\d{4}-\d\d$/.test(t.value)) { ui.anMonth = t.value; rerender(); }
  else if (t.id === 'scanFile' && e.type === 'change' && t.files[0]) runOcr(t.files[0]);
}
document.addEventListener('input', onField);
document.addEventListener('change', onField);
document.addEventListener('keydown', e => {
  if (e.key === 'Escape') { closeModal(); $('#sidebar')?.classList.remove('open'); $('.scrim')?.remove(); }
});
window.addEventListener('hashchange', () => { if (data) route(); });

// ───────────────────────── Старт ─────────────────────────
async function boot() {
  if (!token) return renderAuth();
  try {
    const res = await api('/api/data');
    user = res.user; data = normalize(res.data);
    renderShell();
  } catch (e) {
    if (e.status === 401) return; // hardLogout уже показал форму входа
    $('#app').innerHTML = `<div class="boot" style="flex-direction:column;gap:14px;text-align:center"><div>😿 ${esc(e.message)}</div><button class="btn" data-act="reload">Повторить</button></div>`;
  }
}
boot();
