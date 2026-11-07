// Extracts inline <svg> icons from the design screens (*.dc.html) into svg/<name>.svg + icons.json.
// Usage: node extract_icons.mjs <design folder>
import { readFileSync, writeFileSync, mkdirSync, readdirSync, rmSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const dir = process.argv[2];
if (!dir) {
  console.error('Usage: node extract_icons.mjs <design folder>');
  process.exit(1);
}

// Inner-markup fragment -> icon name (matched against the normalized inner markup, first hit wins).
const NAMES = [
  ['M20 6L9 17l-5-5', 'check'],
  ['M3 21L21 3', 'display_off'],
  ['M11 5L6 9H2v6h4l5 4V5z', 'speaker'],
  ['M9 21H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h4', 'logout'],
  ['M9 17H7A5 5 0 0 1 7 7h2', 'unlink'],
  ['M21 4H8l-7 8 7 8h13', 'backspace'],
  ['M21 12a9 9 0 1 1-3-6.7L21 8', 'refresh'],
  ['M14.5 9.5a3 3 0 0 1 0 5', 'card_tap'],
  ['<rect x="3" y="5" width="18" height="14" rx="2"></rect><path d="M7 15h4"></path>', 'card'],
  ['M10.29 3.86L1.82 18', 'warning'],
  ['<rect x="5" y="2" width="14" height="20" rx="2"></rect>', 'card_off'],
  ['M22 12h-6l-2 3h-4l-2-3H2', 'inbox'],
  ['M2 2l20 20"></path><path d="M8.5 16.1', 'wifi_off'],
  ['M18 6L6 18', 'close'],
  ['<rect x="3" y="3" width="18" height="7" rx="1.5">', 'server'],
  ['M16 21v-2a4 4 0 0 0-4-4H6', 'user_x'],
  ['M15 18l-6-6 6-6', 'chevron_left'],
  ['<rect x="5" y="11" width="14" height="10" rx="2">', 'lock'],
  ['M1 12s4-8 11-8', 'eye'],
  ['M12 4l8 8h-5v8H9v-8H4z', 'shift'],
];
const WIFI_PARTS = { a1: 'wifi_arc1', a2: 'wifi_arc2', a3: 'wifi_arc3', dot: 'wifi_dot' };

const attr = (s, n) => (s.match(new RegExp(`(?:^|\\s)${n}="([^"]*)"`)) || [])[1];
const norm = (s) => s.replace(/\s+/g, ' ').replace(/> </g, '><').trim();

const groups = new Map(); // name -> { inner, variants: Map, screens: Set }
const warnings = [];
const add = (name, inner, size, stroke, screen) => {
  let g = groups.get(name);
  if (!g) groups.set(name, (g = { inner, variants: new Map(), screens: new Set() }));
  else if (g.inner !== inner) warnings.push(`${name}: different markup in ${screen}`);
  g.variants.set(`${size}/${stroke}`, { size, stroke });
  g.screens.add(screen);
};

for (const f of readdirSync(dir).filter((n) => n.endsWith('.dc.html')).sort()) {
  const screen = f.replace(/\.dc\.html$/, '');
  const html = readFileSync(path.join(dir, f), 'utf8');
  for (const m of html.matchAll(/<svg\b([^>]*)>([\s\S]*?)<\/svg>/g)) {
    const [, head, body] = m;
    const viewBox = attr(head, 'viewBox');
    const inner = norm(body);
    if (viewBox !== '0 0 24 24') {
      warnings.push(`skipped non-icon svg (viewBox "${viewBox}") in ${screen}`);
      continue;
    }
    const size = Number(attr(head, 'width'));
    const baseStroke = Number(attr(head, 'stroke-width'));
    if (inner.includes('{{wifi.')) {
      for (const p of inner.matchAll(/<path\b([^>]*)><\/path>/g)) {
        const key = (attr(p[1], 'stroke') || '').match(/\{\{wifi\.(\w+)\}\}/)?.[1];
        const name = WIFI_PARTS[key];
        if (!name) throw new Error(`unknown wifi part in ${screen}`);
        const stroke = Number(attr(p[1], 'stroke-width') || baseStroke);
        add(name, `<path d="${attr(p[1], 'd')}"></path>`, size, stroke, screen);
      }
      continue;
    }
    const hit = NAMES.find(([frag]) => inner.includes(frag));
    let name;
    if (hit) name = hit[1];
    else {
      name = `screen_${screen.toLowerCase()}`;
      warnings.push(`unnamed icon in ${screen} -> ${name}`);
    }
    add(name, inner, size, baseStroke, screen);
  }
}

const svgDir = path.join(here, 'svg');
rmSync(svgDir, { recursive: true, force: true });
mkdirSync(svgDir, { recursive: true });
const manifest = {};
for (const name of [...groups.keys()].sort()) {
  const g = groups.get(name);
  const svg =
    '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="#FFFFFF" ' +
    `stroke-linecap="round" stroke-linejoin="round">${g.inner}</svg>\n`;
  writeFileSync(path.join(svgDir, `${name}.svg`), svg);
  manifest[name] = {
    variants: [...g.variants.values()].sort((a, b) => a.size - b.size || a.stroke - b.stroke),
    screens: [...g.screens].sort(),
  };
}
writeFileSync(path.join(here, 'icons.json'), JSON.stringify(manifest, null, 2) + '\n');
console.log(`${groups.size} icons, ${Object.values(manifest).reduce((n, i) => n + i.variants.length, 0)} variants`);
for (const w of warnings) console.warn('warning:', w);
