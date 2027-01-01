// The board on the page, the download button and the sun you can drag.
import { Game, colorOf, sqName } from './chess.js';
import { piece } from './pieces.js';

const $ = id => document.getElementById(id), board = $('board'), squares = [];
const moving = !matchMedia('(prefers-reduced-motion: reduce)').matches;
let game, you = 'w', picked = null, engine = null, thinking = false, cursor = 52, plan = '';

// ---- the engine
function startEngine() {
  engine?.terminate();
  const mine = engine = new Worker('engine/horizonxyz.js');
  mine.onmessage = e => { if (mine === engine) hear(e.data); };
  mine.onerror = () => { if (mine === engine) { thinking = false; $('status').textContent = "The engine couldn't start in this browser"; } };
  mine.postMessage('ucinewgame');
}
const full = () => $('level').value === $('level').max;
function think() {
  if (!engine) startEngine();
  thinking = true;
  engine.postMessage(`setoption name UCI_LimitStrength value ${!full()}\nsetoption name UCI_Elo value ${$('level').value}\nposition startpos moves ${game.ucis().join(' ')}\ngo movetime 1200`);
}
function hear(text) {
  const word = text.split(' ');
  if (word[0] === 'info' && word.includes('score')) showThoughts(word);
  if (word[0] !== 'bestmove' || !thinking) return;
  thinking = false;
  const m = game.pos.fromUci(word[1]);
  if (m && plan !== word[1]) $('line').textContent = `It changed its mind at the last second and went for ${game.pos.san(m)}.`;
  if (m) setTimeout(() => { game.push(m); draw(); slide(); }, 250);
}
function showThoughts(word) {
  const after = w => word[word.indexOf(w) + 1], mate = word.includes('mate'), n = +after(mate ? 'mate' : 'cp'), side = game.pos.turn, white = side === 'w' ? n : -n;
  $('depth').textContent = after('depth');
  $('nodes').textContent = Number(after('nodes')).toLocaleString('en');
  const gap = Math.abs(n) / 100, who = (n > 0) ? 'HorizonXYZ' : 'You';
  $('score').textContent = mate ? `${who} can force mate in ${Math.abs(n)}` : gap < .3 ? 'Dead even' : `${who}, by ${gap.toFixed(1)}`;
  $('bar').style.width = `${mate ? (white > 0 ? 100 : 0) : 100 / (1 + Math.exp(-white / 250))}%`;
  let pos = game.pos; // its plan, written the way people write moves
  const line = [];
  plan = after('pv');
  for (const u of word.slice(word.indexOf('pv') + 1, word.indexOf('pv') + 7)) { const m = pos.fromUci(u); if (!m) break; line.push(pos.san(m)); pos = pos.play(m); }
  $('line').textContent = line.length > 1 ? `It wants to play ${line[0]} and expects ${line.slice(1).join(' ')}.` : `It wants to play ${line[0] || 'something'}.`;
}

// ---- the board
for (let i = 0; i < 64; i++) { const b = document.createElement('button'); b.type = 'button'; board.append(b); squares.push(b); }
const at = i => (you === 'w' ? i : 63 - i); // the screen's square i is this square of the game
const names = { p: 'pawn', n: 'knight', b: 'bishop', r: 'rook', q: 'queen', k: 'king' };
const target = m => { const u = game.pos.uci(m); return u.slice(2, 4); };

function draw() {
  const pos = game.pos, last = game.moves.length ? game.positions.at(-2).uci(game.moves.at(-1)) : '', end = game.outcome();
  const check = pos.inCheck() ? pos.kingSq(pos.turn) : -1, to = picked === null ? [] : pos.movesFrom(picked).map(target);
  squares.forEach((el, i) => {
    const s = at(i), name = sqName(s), p = pos.board[s], file = i >= 56 ? `<small class="f">${name[0]}</small>` : '', rank = i % 8 === 0 ? `<small class="r">${name[1]}</small>` : '';
    el.className = ['sq', ((s >> 3) + s) % 2 && 'dark', (last.startsWith(name) || last.slice(2, 4) === name) && 'last', s === check && 'check', s === picked && 'picked', to.includes(name) && 'to', p && 'full'].filter(Boolean).join(' ');
    el.innerHTML = (p ? piece(p) : '') + file + rank;
    el.tabIndex = i === cursor ? 0 : -1;
    el.setAttribute('aria-label', `${name}${p ? `, ${colorOf(p) === 'w' ? 'white' : 'black'} ${names[p.toLowerCase()]}` : ''}${to.includes(name) ? ', you can move here' : ''}`);
  });
  const won = end && (end.winner === you ? 'You won! ' : end.winner ? 'HorizonXYZ won. ' : 'A draw. ');
  $('status').textContent = end ? won + { checkmate: 'Checkmate', stalemate: 'Stalemate', repetition: 'Same position three times', 'fifty-move rule': 'Fifty moves without progress', 'insufficient material': 'Nobody can give mate' }[end.reason] : pos.turn === you ? (check >= 0 ? "You're in check" : 'Your move') : 'HorizonXYZ is thinking';
  $('status').classList.toggle('busy', !end && pos.turn !== you);
  $('moves').textContent = game.sans.map((s, i) => (i % 2 ? s : `${i / 2 + 1}. ${s}`)).join(' ');
  $('moves').scrollTop = 1e6;
  $('undo').disabled = !game.moves.some((_, i) => (i % 2 === 0) === (you === 'w'));
  if (!end && pos.turn !== you && !thinking) think();
}
function slide() { // the last move, from where the piece was to where it is
  if (!moving) return;
  const u = game.positions.at(-2).uci(game.moves.at(-1)), go = (a, b) => {
    const from = squareOf(a), to = squareOf(b), svg = to.querySelector('svg');
    if (!svg) return;
    to.style.zIndex = 2; // over the squares in between
    svg.animate([{ transform: `translate(${from.offsetLeft - to.offsetLeft}px, ${from.offsetTop - to.offsetTop}px)` }, { transform: 'none' }], { duration: 190, easing: 'ease-out' }).onfinish = () => { to.style.zIndex = ''; };
  };
  go(u.slice(0, 2), u.slice(2, 4));
  const castled = game.sans.at(-1).startsWith('O-O') && u[1];
  if (castled) game.sans.at(-1).startsWith('O-O-O') ? go(`a${castled}`, `d${castled}`) : go(`h${castled}`, `f${castled}`);
}
const squareOf = name => squares.find((_, i) => sqName(at(i)) === name);
function choose(list) { // which piece a pawn turns into
  return new Promise(done => {
    const box = $('promo'); box.hidden = false; box.innerHTML = '';
    for (const k of 'qnrb') { const b = document.createElement('button'); b.type = 'button'; b.innerHTML = piece(you === 'w' ? k.toUpperCase() : k); b.setAttribute('aria-label', names[k]); b.onclick = () => { box.hidden = true; done(list.find(m => game.pos.uci(m)[4] === k)); }; box.append(b); }
    box.firstChild.focus();
  });
}
async function move(from, to, dropped) {
  const name = sqName(to), list = game.pos.movesFrom(from).filter(m => target(m) === name);
  if (!list.length) return false;
  const now = game, m = list.length > 1 ? await choose(list) : list[0];
  if (!m || game !== now || game.pos.turn !== you) return true;
  picked = null;
  game.push(m);
  draw();
  if (!dropped) slide();
  return true;
}
const canPick = s => !game.outcome() && game.pos.turn === you && colorOf(game.pos.board[s]) === you;
async function press(i) {
  const s = at(i), was = picked;
  cursor = i;
  if (was !== null && was !== s && await move(was, s)) return;
  picked = was !== s && canPick(s) ? s : null;
  draw();
}
let drag = null;
board.addEventListener('pointerdown', e => {
  const i = squares.indexOf(e.target.closest('button'));
  if (i < 0 || e.button) return;
  e.preventDefault();
  const s = at(i), again = picked === s;
  if (!canPick(s)) { press(i); return; }
  cursor = i; picked = s; draw(); squares[i].focus({ preventScroll: true });
  drag = { i, s, again, x: e.clientX, y: e.clientY, ghost: null };
  board.setPointerCapture(e.pointerId);
});
board.addEventListener('pointermove', e => {
  if (!drag) return;
  if (!drag.ghost && Math.hypot(e.clientX - drag.x, e.clientY - drag.y) > 5) {
    const g = drag.ghost = document.createElement('div'), w = squares[0].offsetWidth;
    g.className = 'drag'; g.style.width = `${w}px`; g.innerHTML = piece(game.pos.board[drag.s]);
    document.body.append(g); squares[drag.i].classList.add('lifted');
  }
  if (drag.ghost) { drag.ghost.style.left = `${e.clientX}px`; drag.ghost.style.top = `${e.clientY}px`; }
});
const drop = async e => {
  if (!drag) return;
  const d = drag; drag = null; d.ghost?.remove();
  if (!d.ghost) { if (d.again) { picked = null; draw(); } return; }
  const i = e.type === 'pointerup' ? squares.indexOf(document.elementFromPoint(e.clientX, e.clientY)?.closest('button')) : -1;
  if (i < 0 || i === d.i || !await move(d.s, at(i), true)) draw();
};
board.addEventListener('pointerup', drop);
board.addEventListener('pointercancel', drop);
board.addEventListener('keydown', e => {
  const step = { ArrowLeft: -1, ArrowRight: 1, ArrowUp: -8, ArrowDown: 8 }[e.key];
  if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); press(cursor).then(() => squares[cursor].focus()); }
  else if (e.key === 'Escape') { picked = null; draw(); }
  else if (step) {
    e.preventDefault();
    const to = cursor + step;
    if (to < 0 || to > 63 || (Math.abs(step) === 1 && to >> 3 !== cursor >> 3)) return;
    squares[cursor].tabIndex = -1; cursor = to; squares[to].tabIndex = 0; squares[to].focus();
  }
});

function fresh() {
  if (thinking) startEngine(); // a search can't be stopped, so close it and open another
  else engine?.postMessage('ucinewgame');
  thinking = false; picked = null; $('promo').hidden = true;
  game = new Game();
  $('score').textContent = 'Nobody yet'; $('depth').textContent = $('nodes').textContent = '0'; $('bar').style.width = '50%';
  $('line').textContent = 'Make a move and it will show you its plan.';
  draw();
}
$('new').onclick = fresh;
$('swap').onclick = () => { you = you === 'w' ? 'b' : 'w'; fresh(); };
$('undo').onclick = () => {
  if (thinking) { startEngine(); thinking = false; }
  do game.pop(); while (game.pos.turn !== you);
  picked = null; $('promo').hidden = true; draw();
};
$('level').oninput = () => { $('rating').textContent = full() ? 'Full strength' : $('level').value; $('level').setAttribute('aria-valuetext', $('rating').textContent); };
$('level').oninput();
fresh();

// ---- the big button, pointed at the right file
const ua = navigator.userAgent, os = /Windows/.test(ua) ? 0 : /Macintosh/.test(ua) && navigator.maxTouchPoints < 2 ? 1 : /Linux|CrOS/.test(ua) && !/Android/.test(ua) ? 2 : -1;
if (os >= 0) document.querySelectorAll('.files > div')[os].classList.add('yours');
if (os === 0 || os === 2) { $('get').href = `downloads/HorizonXYZ-1.0-${os ? 'linux' : 'windows'}-avx2.zip`; $('what').textContent = `For ${os ? 'Linux' : 'Windows'}. Something else? There's more below`; }
else if (os === 1) $('what').textContent = 'For Mac. Pick your chip below';
else if (/Android|iPhone|iPad|Macintosh/.test(ua)) $('what').textContent = 'The download is for computers. On a phone, play it here';

// ---- the XYZ arrows move the sun. Z takes it up and down, and the sky follows
const sun = $('sun'), sky = document.querySelector('.sky'), place = { x: 0, y: 0, z: 0 };
let rising = moving;
const limit = { x: 260, y: 260, z: 130 };
function put() {
  const dx = (place.x - place.y) * .95, dy = (place.x + place.y) * .3;
  $('disc').setAttribute('transform', `translate(${dx} ${Math.max(-110, dy - place.z)})`);
  $('shine').setAttribute('transform', `translate(${dx} 0)`);
  $('mover').setAttribute('transform', `translate(${dx} ${Math.min(0, Math.max(-80, dy * .2 - place.z * .55))})`);
  const down = Math.max(0, Math.min(1, (dy - place.z) / 80));
  sky.style.setProperty('--dusk', (down * .62).toFixed(2)); $('shine').style.opacity = 1 - down;
}
sun.querySelectorAll('.axis').forEach(el => {
  const k = el.dataset.axis, way = { x: [.95, .3], y: [-.95, .3], z: [0, -1] }[k];
  let from = null;
  el.addEventListener('pointerdown', e => { rising = false; e.preventDefault(); el.setPointerCapture(e.pointerId); from = { x: e.clientX, y: e.clientY, was: place[k] }; });
  el.addEventListener('pointermove', e => {
    if (!from) return;
    const px = 340 / sun.getBoundingClientRect().width, go = ((e.clientX - from.x) * way[0] + (e.clientY - from.y) * way[1]) * px;
    place[k] = Math.max(-limit[k], Math.min(limit[k], from.was + go)); put();
  });
  for (const t of ['pointerup', 'pointercancel']) el.addEventListener(t, () => { from = null; });
});
sun.addEventListener('dblclick', () => { rising = false; place.x = place.y = place.z = 0; put(); });

if (moving) { // sunrise
  const began = performance.now(), up = now => {
    if (!rising) return;
    const t = Math.min(1, Math.max(0, (now - began) / 2200));
    place.z = -84 * (1 - t) ** 3; put();
    if (t < 1) requestAnimationFrame(up); else rising = false;
  };
  requestAnimationFrame(up);
  const chart = document.querySelector('.steps'); // the chart grows when you get to it
  chart.classList.add('waiting');
  new IntersectionObserver(([e], me) => { if (e.isIntersecting) { chart.classList.remove('waiting'); me.disconnect(); } }, { threshold: .4 }).observe(chart);
}
