// Makes sample Crops with the Upload Page's own prepareCrop, so the bytes are
// the ones a phone would send. The Frame doesn't show them by itself any more:
// it gets its Photos from the server. One folder per Photo, 1 to 4:
//
//   for id in 1 2 3 4; do
//     uv run --with pillow tools/sample_crops/test_picture.py \
//         fonts/AtkinsonHyperlegible-Bold.ttf /tmp/test.png /tmp/test.rgba "Foto $id"
//     node tools/sample_crops/make_crops.mjs /tmp/test.rgba data/sample/$id
//   done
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
