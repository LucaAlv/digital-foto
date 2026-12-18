import { hasBearer } from "./auth";
import { loadFrameStatus, readFrameReport, saveFrameStatus } from "./frame-status";
import {
  addPhoto,
  CROP_BYTES,
  getCrop,
  listPhotos,
  type NewPhoto,
  type Orientation,
} from "./photos";
import { SCHEDULE } from "./schedule";

const unauthorized = () => new Response("Unauthorized", { status: 401 });

export default {
  async fetch(req, env): Promise<Response> {
    const url = new URL(req.url);

    if (req.method === "POST" && url.pathname === "/api/frame/check-in") {
      if (!hasBearer(req, env.FRAME_KEY)) return unauthorized();
      const report = readFrameReport(await req.json().catch(() => null));
      if (!report) return new Response("Expected { power, showing }", { status: 400 });
      await saveFrameStatus(env.PHOTOS, report);
      return Response.json({
        photos: await listPhotos(env.PHOTOS),
        schedule: SCHEDULE,
        time: Math.floor(Date.now() / 1000),
      });
    }

    const cropRoute = /^\/api\/frame\/photos\/(\d+)\/(landscape|portrait)$/.exec(url.pathname);
    if (req.method === "GET" && cropRoute) {
      if (!hasBearer(req, env.FRAME_KEY)) return unauthorized();
      const body = await getCrop(env.PHOTOS, Number(cropRoute[1]), cropRoute[2] as Orientation);
      if (!body) return new Response("Not found", { status: 404 });
      return new Response(body, { headers: { "content-type": "application/octet-stream" } });
    }

    if (req.method === "POST" && url.pathname === "/api/photos") {
      if (!hasBearer(req, env.FAMILY_PASSWORD)) return unauthorized();
      const photo = await readSentPhoto(await req.formData());
      if (typeof photo === "string") return new Response(photo, { status: 400 });
      const id = await addPhoto(env.PHOTOS, photo);
      return Response.json({ id }, { status: 201 });
    }

    if (req.method === "GET" && url.pathname === "/api/frame-status") {
      if (!hasBearer(req, env.FAMILY_PASSWORD)) return unauthorized();
      return Response.json({ status: await loadFrameStatus(env.PHOTOS) });
    }

    return new Response("Not found", { status: 404 });
  },
} satisfies ExportedHandler<Env>;

// The Upload Page's form, checked. Returns what is wrong as text.
async function readSentPhoto(form: FormData): Promise<NewPhoto | string> {
  const landscape = form.get("landscape");
  const portrait = form.get("portrait");
  const original = form.get("original");
  for (const [name, crop] of [["landscape", landscape], ["portrait", portrait]] as const) {
    if (!(crop instanceof File) || crop.size !== CROP_BYTES) {
      return `${name} must be a ${CROP_BYTES}-byte Crop`;
    }
  }
  if (!(original instanceof File)) return "original is missing";
  const from = String(form.get("from") ?? "").trim();
  if (!from) return "from must name the Family Member";
  return {
    from,
    caption: String(form.get("caption") ?? "").trim(),
    landscape: await (landscape as File).arrayBuffer(),
    portrait: await (portrait as File).arrayBuffer(),
    original: await original.arrayBuffer(),
    originalType: original.type,
  };
}
