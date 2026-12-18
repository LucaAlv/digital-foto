import { hasBearer, hasPassword } from "./auth";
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
      if (!hasPassword(req, env.FAMILY_PASSWORD)) return unauthorized();
      // Refused before it is read: reading it could take all the memory there is.
      if (Number(req.headers.get("content-length")) > MAX_FORM_BYTES) {
        return new Response(ORIGINAL_TOO_LARGE, { status: 400 });
      }
      const form = await req.formData().catch(() => null);
      if (!form) return new Response("Expected a multipart form", { status: 400 });
      const photo = await readSentPhoto(form);
      if (typeof photo === "string") return new Response(photo, { status: 400 });
      const id = await addPhoto(env.PHOTOS, photo);
      return Response.json({ id }, { status: 201 });
    }

    if (req.method === "GET" && url.pathname === "/api/frame-status") {
      if (!hasPassword(req, env.FAMILY_PASSWORD)) return unauthorized();
      return Response.json({ status: await loadFrameStatus(env.PHOTOS) });
    }

    return new Response("Not found", { status: 404 });
  },
} satisfies ExportedHandler<Env>;

// Roughly what one line of the Caption Strip shows; the Upload Page's inputs
// carry the same maxlength. Also keeps both well inside R2's metadata limit.
const MAX_NAME = 40;
const MAX_CAPTION = 100;
// Far above any phone Photo. The form is held in memory while it is read, and
// a Worker has 128 MB in all.
const MAX_ORIGINAL_BYTES = 50 * 1024 * 1024;
const ORIGINAL_TOO_LARGE = "original must be at most 50 MB";
// The whole request: the original, both Crops, and room for the text fields
// and the form's own headers.
const MAX_FORM_BYTES = MAX_ORIGINAL_BYTES + 2 * CROP_BYTES + 16 * 1024;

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
  if (original.size > MAX_ORIGINAL_BYTES) return ORIGINAL_TOO_LARGE;
  const from = String(form.get("from") ?? "").trim();
  if (!from) return "from must name the Family Member";
  if (from.length > MAX_NAME) return `from must be at most ${MAX_NAME} characters`;
  const caption = String(form.get("caption") ?? "").trim();
  if (caption.length > MAX_CAPTION) return `caption must be at most ${MAX_CAPTION} characters`;
  return {
    from,
    caption,
    landscape: await (landscape as File).arrayBuffer(),
    portrait: await (portrait as File).arrayBuffer(),
    original, // stored as it is, without a second copy in memory
    originalType: original.type,
  };
}
