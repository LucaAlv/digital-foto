// Makes the sample Crops for the drawing check in src/main.cpp, with the
// Upload Page's own prepareCrop, so the bytes are the ones a phone would send.
//
//   uv run --with pillow tools/sample_crops/test_picture.py \
//       fonts/AtkinsonHyperlegible-Bold.ttf /tmp/test.png /tmp/test.rgba
//   node tools/sample_crops/make_crops.mjs /tmp/test.rgba data/sample
//   pio run -t uploadfs
import { readFileSync, writeFileSync, mkdirSync } from "node:fs";
import { prepareCrop } from "../../backend/public/js/prepare.js";
const [raw, outDir] = process.argv.slice(2);
const photo = { width: 1600, height: 1600, data: new Uint8ClampedArray(readFileSync(raw)) };
mkdirSync(outDir, { recursive: true });
const l = prepareCrop(photo, { x: 0, y: 320, width: 1600, height: 960 }, "landscape");
const p = prepareCrop(photo, { x: 320, y: 0, width: 960, height: 1600 }, "portrait");
writeFileSync(`${outDir}/landscape.bin`, l);
writeFileSync(`${outDir}/portrait.bin`, p);
console.log(l.length, p.length);
