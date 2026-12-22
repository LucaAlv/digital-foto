// Sends test charts from make_charts.mjs as Photos, so the Frame shows them:
//
//   node tools/palette_chart/send_charts.mjs [inks] [compare] [photo] [server]
//
// The inks and compare charts unless named.
//
// The server is the one in settings.ini unless given. Asks for the family
// password, which also picks the Frame the charts go to. Sending the same chart again replaces it. Delete them afterwards in All
// Photos, or the Slideshow keeps showing them.
import { execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { readFileSync } from "node:fs";
import { createInterface } from "node:readline/promises";
import { sendAll } from "../../backend/public/js/send.js";

const ROOT = new URL("../../", import.meta.url);

function serverFromSettings() {
  const line = readFileSync(new URL("settings.ini", ROOT), "utf8").match(/^server\s*=\s*(\S+)/m);
  if (!line) throw new Error("No server in settings.ini");
  return line[1];
}

async function askPassword() {
  const terminal = process.stdin.isTTY;
  const stty = (mode) => terminal && execFileSync("stty", [mode], { stdio: "inherit" });
  const input = createInterface({ input: process.stdin });
  process.stdout.write("Family password: ");
  stty("-echo");
  try {
    for await (const line of input) return line;
    return "";
  } finally {
    stty("echo");
    input.close();
    console.log();
  }
}

// Both Orientations get the same bytes: the chart then always lies the same way
// on the panel, only the Caption Strip moves.
function chart(name, caption) {
  const read = (file) => readFileSync(new URL(`data/palette_chart/${file}`, ROOT));
  const crop = new Uint8Array(read(`${name}.bin`));
  return {
    key: `palette-chart-${name}-${createHash("sha256").update(crop).digest("hex").slice(0, 8)}`,
    landscape: crop,
    portrait: crop,
    original: new File([read(`${name}.png`)], `${name}.png`, { type: "image/png" }),
    caption,
  };
}

const CAPTIONS = { inks: "Farben", compare: "Vergleich", photo: "Vergleich Foto" };
const names = process.argv.slice(2).filter((arg) => arg in CAPTIONS);
const address = process.argv.slice(2).find((arg) => !(arg in CAPTIONS));
const server = new URL(address ?? serverFromSettings());
if (server.protocol !== "https:" && server.hostname !== "localhost") {
  throw new Error("The password may only go over https, or to localhost");
}
const charts = (names.length ? names : ["inks", "compare"]).map((name) => chart(name, CAPTIONS[name]));
console.log(`Sending to ${server.origin}`);
const { outcomes, wrongPassword } = await sendAll(charts, {
  from: "Test",
  caption: "",
  password: await askPassword(),
  fetch: (path, init) => fetch(new URL(path, server), init),
});
if (wrongPassword) console.error("Wrong password");
for (const outcome of outcomes) {
  console.log(outcome.status === "sent" ? `Sent as Photo ${outcome.id}` : `Not sent${outcome.reason ? `: ${outcome.reason}` : ""}`);
}
if (outcomes.some((outcome) => outcome.status !== "sent")) process.exitCode = 1;
