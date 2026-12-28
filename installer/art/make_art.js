// Draws the icon and the installer's pictures from the plugin's own colours and typeface.
// Usage: node make_art.js && python3 make_icons.py   (needs Playwright and Pillow)
// Writes PNG files into ./out. The committed copies are the ones the build uses.
const fs = require('fs');
const path = require('path');
const { chromium } = require('playwright');

const root = path.resolve(__dirname, '../..');
const out = path.join(__dirname, 'out');
fs.mkdirSync(out, { recursive: true });
const fonts = path.join(root, 'assets/fonts');
const font = fs.readFileSync(path.join(fonts, fs.readdirSync(fonts).find(f => /Plex.*SemiBold/.test(f)))).toString('base64');
const engraved = fs.readFileSync(path.join(fonts, 'NationalPark-Bold.ttf')).toString('base64');

const ground = '#15171a', board = '#2c3034', ink = '#f8f2e6', carrot = '#ff8a35', wave = '#e9e0cf';
const style = `<style>@font-face{font-family:Plex;src:url(data:font/ttf;base64,${font})}@font-face{font-family:NationalPark;font-weight:700;src:url(data:font/ttf;base64,${engraved})}*{margin:0}body{background:transparent}text{font-family:Plex}</style>`;

// A sound cut into thin, even strips; one of them is lifted out.
const strip = (x, y, w, h, colour) => `<rect x="${x}" y="${y - h / 2}" width="${w}" height="${h}" fill="${colour}"/>`;

// The name mark: five even strips, and one cut at a knife's angle across them, as in ui/Look.cpp.
const mark = (x, y, w, h) => {
  const each = w / 6.6, cut = at => y + 0.55 * h * (at - x) / w;
  return [0, 1, 2, 3, 4].map(i => {
    const from = x + i * each * 1.4, to = from + each;
    return `<path d="M${from} ${cut(from)}L${to} ${cut(to)}V${y + h}H${from}Z" fill="${i === 2 ? carrot : wave}"/>`;
  }).join('');
};
const icon = `<svg xmlns="http://www.w3.org/2000/svg" width="1024" height="1024" viewBox="0 0 100 100">
  <rect width="100" height="100" rx="8" fill="${board}"/>${mark(14, 16, 72, 68)}</svg>`;

const tall = i => 120 + 700 * Math.abs(Math.sin(i * 1.93 + 0.7)) * Math.exp(-0.045 * i);
const wizard = `<svg xmlns="http://www.w3.org/2000/svg" width="656" height="1256">
  <rect width="656" height="1256" fill="${ground}"/>
  <text x="54" y="176" font-size="142" fill="${ink}">Julienne</text>
  ${Array.from({ length: 14 }, (_, i) => strip(56 + i * 39.2, i === 4 ? 690 : 730, 31, tall(i), i === 4 ? carrot : wave)).join('')}</svg>`;

// Tahdistin: a pacemaker's flat case with its clear header, and one heartbeat. Colours and beat as in tahdistin/Case.*.
const around = '#27343a', titanium = '#c6cbce', resin = '#c9dde1', edge = '#8b9499', black = '#1c2327', pace = '#1660b8', paper = '#fdf6f1', square = '#efbfb2';
const beat = (x, y, w, h) => 'M' + [[0, 0], [.16, 0], [.21, .14], [.26, 0], [.36, 0], [.39, -.16], [.44, 1], [.49, -.42], [.53, 0], [.64, .02], [.71, .24], [.79, 0], [1, 0]]
  .map(([a, b]) => `${x + a * w} ${y - b * h}`).join('L');
const pacemaker = `<svg xmlns="http://www.w3.org/2000/svg" width="1024" height="1024" viewBox="0 0 100 100">
  <defs><clipPath id="c"><path d="M20 4H80C88 4 95 11 95 20V56C95 80 76 96 58 96H42C24 96 5 80 5 56V20C5 11 12 4 20 4Z"/></clipPath></defs>
  <g clip-path="url(#c)"><rect width="100" height="100" fill="${titanium}"/><rect width="100" height="31" fill="${resin}"/><rect y="31" width="100" height="1.6" fill="${edge}"/>
  <rect x="0" y="12" width="46" height="10" rx="3" fill="${around}"/></g><circle cx="57" cy="17" r="4.6" fill="${edge}"/>
  <path d="${beat(19, 71, 62, 30)}" fill="none" stroke="${pace}" stroke-width="6" stroke-linejoin="round" stroke-linecap="round"/></svg>`;
const lines = Array.from({ length: 33 }, (_, i) => `<path d="M${i * 41} 0V1256M0 ${i * 41}H656" stroke="${square}" stroke-width="${i % 4 ? 1 : 3}"/>`).join('');
const tahdistinWizard = `<svg xmlns="http://www.w3.org/2000/svg" width="656" height="1256"><rect width="656" height="1256" fill="${paper}"/>${lines}
  <rect width="656" height="246" fill="${resin}"/><rect y="246" width="656" height="6" fill="${edge}"/>
  <text x="50" y="160" font-size="108" style="font-family:NationalPark;font-weight:700" fill="${black}">Tahdistin</text>
  <path d="${beat(-120, 800, 460, 330)}L${beat(340, 800, 460, 330).slice(1)}" fill="none" stroke="${black}" stroke-width="13" stroke-linejoin="round"/>
  <rect x="75" y="280" width="7" height="60" fill="${pace}"/><rect x="535" y="280" width="7" height="60" fill="${pace}"/></svg>`;

(async () => {
  const browser = await chromium.launch();
  for (const [name, w, h, svg] of [['icon', 1024, 1024, icon], ['wizard', 656, 1256, wizard],
    ['tahdistin-icon', 1024, 1024, pacemaker], ['tahdistin-wizard', 656, 1256, tahdistinWizard]]) {
    const page = await browser.newPage({ viewport: { width: w, height: h } });
    await page.setContent(style + svg);
    await page.evaluate(() => Promise.all([document.fonts.load('20px Plex'), document.fonts.load('700 20px NationalPark')]).then(() => document.fonts.ready));
    await page.screenshot({ path: path.join(out, name + '.png'), omitBackground: true });
    await page.close();
  }
  await browser.close();
})();
