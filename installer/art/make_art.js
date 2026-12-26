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
const font = fs.readFileSync(path.join(fonts, fs.readdirSync(fonts).find(f => /SemiBold/.test(f)))).toString('base64');

const ground = '#15171a', board = '#2c3034', ink = '#f8f2e6', carrot = '#ff8a35', wave = '#e9e0cf';
const style = `<style>@font-face{font-family:Plex;src:url(data:font/ttf;base64,${font})}*{margin:0}body{background:transparent}text{font-family:Plex}</style>`;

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

(async () => {
  const browser = await chromium.launch();
  for (const [name, w, h, svg] of [['icon', 1024, 1024, icon], ['wizard', 656, 1256, wizard]]) {
    const page = await browser.newPage({ viewport: { width: w, height: h } });
    await page.setContent(style + svg);
    await page.evaluate(() => document.fonts.load('20px Plex').then(() => document.fonts.ready));
    await page.screenshot({ path: path.join(out, name + '.png'), omitBackground: true });
    await page.close();
  }
  await browser.close();
})();
