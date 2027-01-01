// The chess pieces, from TrickyStray. F is the fill, S the outline, A the small details.
const foot = '<path d="M11 39.5v-2c0-2.2 1.5-3.5 3.5-3.5h16c2 0 3.5 1.3 3.5 3.5v2z" fill="F" stroke="S"/>';
const wrap = s => `<g stroke-width="1.9" stroke-linejoin="round" stroke-linecap="round">${s}</g>`;
const shapes = {
  p: wrap(`<path d="M17 34c2.5-3.5 3.2-7 2.5-11h6c-.7 4 0 7.5 2.5 11z" fill="F" stroke="S"/>${foot}<circle cx="22.5" cy="16.5" r="7" fill="F" stroke="S"/>`),
  r: wrap(`<path d="M15 34l1-14h13l1 14z" fill="F" stroke="S"/>${foot}<path d="M12 9h5.5v4h2.5V9h5v4h2.5V9H33v9.5c0 1.5-1 2.5-2.5 2.5h-16C13 21 12 20 12 18.5z" fill="F" stroke="S"/>`),
  n: wrap(`<path d="M15 34c-.5-7 5-9 5.5-13l-5.8 2.8c-3 1.4-6-1.6-4.2-4.4L16 11l.8-4.5 4.6 3C30 9.5 34 17 31.5 34z" fill="F" stroke="S"/>${foot}<circle cx="18.8" cy="15.2" r="1.5" fill="A"/><path d="M26 13.5c2.6 3.5 3.2 8 2.6 13" fill="none" stroke="A" stroke-width="1.7"/>`),
  b: wrap(`<path d="M17.5 34l1-6c-3-1.3-4.5-3.8-4.5-7 0-4.5 4-9 8.5-12 4.5 3 8.5 7.5 8.5 12 0 3.2-1.5 5.7-4.5 7l1 6z" fill="F" stroke="S"/>${foot}<circle cx="22.5" cy="6.8" r="2.4" fill="F" stroke="S"/><path d="M25.8 14l-4.3 7" fill="none" stroke="A" stroke-width="2.2"/>`),
  q: wrap(`<path d="M15 34l-4.5-19 6.5 6.5L22.5 11 28 21.5l6.5-6.5L30 34z" fill="F" stroke="S"/>${foot}<g fill="F" stroke="S"><circle cx="10.5" cy="13" r="2.5"/><circle cx="22.5" cy="8.5" r="2.8"/><circle cx="34.5" cy="13" r="2.5"/></g><path d="M16.5 29.5h12" stroke="A" stroke-width="2"/>`),
  k: wrap(`<path d="M15 34l-3.5-10c-1.5-5 5-8 11-3.5C28.5 16 35 19 33.5 24L30 34z" fill="F" stroke="S"/>${foot}<path d="M20.7 18.5v-5h-4V10h4V6h3.6v4h4v3.5h-4v5z" fill="F" stroke="S"/><path d="M16.5 29.5h12" stroke="A" stroke-width="2"/>`)
};
const colours = { w: { F: '#fff4e6', S: '#3b2a63', A: '#c4567a' }, b: { F: '#3b2a63', S: '#17122e', A: '#f58a5b' } };
export const piece = code => { // 'N' is a white knight, 'n' a black one
  const c = colours[code < 'a' ? 'w' : 'b'];
  return `<svg viewBox="0 0 45 45" aria-hidden="true">${shapes[code.toLowerCase()].replace(/"([FSA])"/g, (_, k) => `"${c[k]}"`)}</svg>`;
};
