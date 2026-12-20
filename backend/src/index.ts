import { hasBearer, hasPassword } from "./auth";
import { currentFirmware, getFirmware } from "./firmware";
import { loadFrameStatus, readFrameReport, saveFrameStatus } from "./frame-status";
import {
  addPhoto,
  cleanUp,
  CROP_BYTES,
  deletePhoto,
  getCrop,
  listPhotos,
  loadAlbum,
  type NewPhoto,
  type Orientation,
  restorePhoto,
} from "./photos";
import { loadSettings, readSettings, saveSettings, scheduleFor } from "./settings";

const unauthorized = () => new Response("Unauthorized", { status: 401 });

// The answer for anyone without the family password, or null for a Family
// Member. Every try counts, right or wrong: if only wrong ones did, a guesser
// over the limit would still find out when a guess is right.
async function refuseStranger(req: Request, env: Env): Promise<Response | null> {
  const address = req.headers.get("cf-connecting-ip") ?? "unknown";
  const { success } = await env.PASSWORD_TRIES.limit({ key: address });
  if (!success) return new Response("Too many requests", { status: 429, headers: { "retry-after": "60" } });
  return hasPassword(req, env.FAMILY_PASSWORD) ? null : unauthorized();
}

export default {
  async fetch(req, env): Promise<Response> {
    const url = new URL(req.url);

    if (req.method === "POST" && url.pathname === "/api/frame/check-in") {
      if (!hasBearer(req, env.FRAME_KEY)) return unauthorized();
      const report = readFrameReport(await req.json().catch(() => null));
      if (!report) return new Response("Expected { power, showing, firmware? }", { status: 400 });
      await saveFrameStatus(env.PHOTOS, report);
      const [photos, settings] = await Promise.all([listPhotos(env.PHOTOS), loadSettings(env.PHOTOS)]);
      return Response.json({
        photos,
        schedule: scheduleFor(settings),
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

    if (req.method === "GET" && url.pathname === "/api/frame/firmware") {
      if (!hasBearer(req, env.FRAME_KEY)) return unauthorized();
      const firmware = await currentFirmware(env.PHOTOS);
      return firmware ? Response.json(firmware) : new Response("Not found", { status: 404 });
    }

    const firmwareRoute = /^\/api\/frame\/firmware\/([0-9a-f]{64})$/.exec(url.pathname);
    if (req.method === "GET" && firmwareRoute) {
      if (!hasBearer(req, env.FRAME_KEY)) return unauthorized();
      const body = await getFirmware(env.PHOTOS, firmwareRoute[1]!);
      if (!body) return new Response("Not found", { status: 404 });
      return new Response(body, { headers: { "content-type": "application/octet-stream" } });
    }

    if (req.method === "POST" && url.pathname === "/api/photos") {
      const refusal = await refuseStranger(req, env);
      if (refusal) return refusal;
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

    if (req.method === "GET" && url.pathname === "/api/photos") {
      const refusal = await refuseStranger(req, env);
      if (refusal) return refusal;
      const { photos, trash } = await loadAlbum(env.PHOTOS);
      return Response.json({ photos: photos.reverse(), trash: trash.reverse() });
    }

    const previewRoute = /^\/api\/photos\/(\d+)\/(landscape|portrait)$/.exec(url.pathname);
    if (req.method === "GET" && previewRoute) {
      const refusal = await refuseStranger(req, env);
      if (refusal) return refusal;
      const body = await getCrop(env.PHOTOS, Number(previewRoute[1]), previewRoute[2] as Orientation);
      if (!body) return new Response("Not found", { status: 404 });
      // Kept by the phone, so looking through All Photos again loads little. The
      // page adds ?v=<version>, so other Crops are another address.
      return new Response(body, {
        headers: { "content-type": "application/octet-stream", "cache-control": "private, max-age=86400" },
      });
    }

    const photoRoute = /^\/api\/photos\/(\d+)(\/restore)?$/.exec(url.pathname);
    if (photoRoute && req.method === (photoRoute[2] ? "POST" : "DELETE")) {
      const refusal = await refuseStranger(req, env);
      if (refusal) return refusal;
      const change = photoRoute[2] ? restorePhoto : deletePhoto;
      const found = await change(env.PHOTOS, Number(photoRoute[1]));
      return found ? new Response(null, { status: 204 }) : new Response("Not found", { status: 404 });
    }

    if (req.method === "GET" && url.pathname === "/api/frame-status") {
      const refusal = await refuseStranger(req, env);
      if (refusal) return refusal;
      return Response.json({ status: await loadFrameStatus(env.PHOTOS) });
    }

    if (url.pathname === "/api/settings" && (req.method === "GET" || req.method === "PUT")) {
      const refusal = await refuseStranger(req, env);
      if (refusal) return refusal;
      if (req.method === "GET") return Response.json(await loadSettings(env.PHOTOS));
      const settings = readSettings(await req.json().catch(() => null));
      if (typeof settings === "string") return new Response(settings, { status: 400 });
      await saveSettings(env.PHOTOS, settings);
      return new Response(null, { status: 204 });
    }

    return new Response("Not found", { status: 404 });
  },

  // Once a day (triggers in wrangler.jsonc).
  async scheduled(controller, env): Promise<void> {
    await cleanUp(env.PHOTOS, controller.scheduledTime);
  },
} satisfies ExportedHandler<Env>;

// Roughly what one line of the Caption Strip shows; the Upload Page's inputs
// carry the same maxlength. Also keeps both well inside R2's metadata limit.
const MAX_NAME = 40;
const MAX_CAPTION = 100;
// Enough for most phone Photos; the Upload Page warns about larger ones
// (send.js has the same limit). The form is held in memory while it is read,
// and a Worker has 128 MB for all uploads of the moment.
const MAX_ORIGINAL_BYTES = 10 * 1024 * 1024;
const ORIGINAL_TOO_LARGE = "original must be at most 10 MB";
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
  const key = form.get("key") ?? undefined;
  // It becomes part of a storage key, so nothing but letters, digits, _ and -.
  if (key !== undefined && !(typeof key === "string" && /^[\w-]{16,64}$/.test(key))) {
    return "key must be 16 to 64 letters or digits";
  }
  return {
    key,
    from,
    caption,
    landscape: await (landscape as File).arrayBuffer(),
    portrait: await (portrait as File).arrayBuffer(),
    original, // stored as it is, without a second copy in memory
    originalType: original.type,
  };
}
