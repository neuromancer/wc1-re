// The browser side of tests/net/crossplay.sh: dosbox3d's Wing Commander page
// in headless Chrome joins a lobbylink room and flies, as the host (it joins
// first and presses Fly) or as the wingman of the SDL2 port.
//
//   node crossplay.mjs PAGE_URL ROOM host|wingman SECONDS [SERIES MISSION]
//
// GAME_FILE is the GOG installer of Wing Commander (the page unpacks it),
// PLAYWRIGHT_DIR a folder whose node_modules has playwright, LOBBY a lobby
// server other than the page's own, CHROME the browser (google-chrome).
import { createRequire } from "node:module";
import path from "node:path";

const [pageUrl, room, role, secondsArg = "120", series = "1", mission = "0"] = process.argv.slice(2);
if (!pageUrl || !room || (role !== "host" && role !== "wingman") || !process.env.GAME_FILE) {
  console.error("usage: GAME_FILE=installer.exe node crossplay.mjs PAGE_URL ROOM host|wingman [SECONDS]");
  process.exit(2);
}
const require = createRequire(path.join(process.env.PLAYWRIGHT_DIR || process.cwd(), "package.json"));
const { chromium } = require("playwright");
const browser = await chromium.launch({
  headless: true,
  executablePath: process.env.CHROME || "/usr/bin/google-chrome",
  args: ["--no-sandbox", "--autoplay-policy=no-user-gesture-required"],
});
const page = await browser.newPage();
const lines = [];
page.on("console", (m) => {
  const t = m.text();
  lines.push(t);
  if (/wcnet|lobby:|installed/.test(t) && !/frame \d+: slot/.test(t)) console.log(`[page] ${t.slice(0, 200)}`);
});
page.on("pageerror", (e) => console.log(`[page] PAGE ERROR: ${e.message}`));

const u = new URL(pageUrl);
u.searchParams.set("room", room);
if (process.env.LOBBY) u.searchParams.set("server", process.env.LOBBY);
u.searchParams.set("callsign", role === "host" ? "PAGEHOST" : "PAGEWING");
u.searchParams.set("env.MIS", mission);
u.searchParams.set("env.SERIES", series);
u.searchParams.set("env.WCNET_AUTOKEYS", "1");
u.searchParams.set("env.WCNET_LOG", "2");
await page.goto(u.toString());
await page.setInputFiles("#gamefile", process.env.GAME_FILE);
await page.waitForFunction(() => /^(ready|error)$/.test(document.getElementById("sourceStatus").dataset.state || ""),
  null, { timeout: 300000 });
const source = await page.$eval("#sourceStatus", (el) => `${el.dataset.state}: ${el.textContent}`);
console.log(`[page] ${source.slice(0, 160)}`);
if (!source.startsWith("ready")) process.exit(1);
await page.waitForFunction(() => !document.getElementById("lobby").hidden &&
  document.getElementById("roster").children.length > 0, null, { timeout: 60000 });
// A wingman's page waits a few seconds for a host page's hello, then flies
// with a native host.
await page.waitForFunction(() => !document.getElementById("fly").disabled, null, { timeout: 60000 });
await page.click("#fly");
console.log(`[page] pressed Fly as the ${role}`);
await new Promise((r) => setTimeout(r, Number(secondsArg) * 1000));
if (process.env.SHOT) await page.screenshot({ path: process.env.SHOT });
const roster = await page.$eval("#roster", (el) => el.innerText.replace(/\n+/g, " | "));
const chat = await page.$eval("#chatLog", (el) => el.innerText.replace(/\n+/g, " | "));
console.log(`[page] roster: ${roster.slice(0, 200)}`);
console.log(`[page] chat: ${chat.slice(0, 300)}`);
const frames = lines.reduce((m, l) => { const f = /frame (\d+): own health/.exec(l); return f ? Math.max(m, Number(f[1])) : m; }, 0);
const linked = lines.some((l) => role === "host" ? /connected as player/.test(l) : /connected to /.test(l));
console.log(`[page] linked with the port: ${linked}; frames logged up to ${frames}`);
await browser.close();
process.exit(linked ? 0 : 1);
