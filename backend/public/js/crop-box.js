// Where each Crop sits in its Photo: the box a Family Member drags and zooms.
// Boxes are in the Photo's pixels, the same CropBox prepareCrop takes.

// How far in a Family Member can zoom, against the largest box. Further in,
// the Crop would only show the working copy's pixels blown up.
const MAX_ZOOM = 4;

/**
 * @typedef {import("./prepare.js").CropBox} CropBox
 * @typedef {import("./prepare.js").Orientation} Orientation
 * @typedef {{ width: number, height: number }} Size
 */

/**
 * The largest box of the Crop's shape (5:3 landscape, 3:5 portrait), centred.
 * @param {Size} photo
 * @param {Orientation} orientation
 * @returns {CropBox}
 */
export function defaultBox(photo, orientation) {
  const aspect = aspectOf(orientation);
  const width = Math.min(photo.width, photo.height * aspect);
  const height = width / aspect;
  return { x: (photo.width - width) / 2, y: (photo.height - height) / 2, width, height };
}

/**
 * The box dragged by (dx, dy) Photo pixels, kept inside the Photo.
 * @param {CropBox} box @param {number} dx @param {number} dy @param {Size} photo
 * @returns {CropBox}
 */
export function moveBox(box, dx, dy, photo) {
  return keepInside({ ...box, x: box.x + dx, y: box.y + dy }, photo);
}

/**
 * The box zoomed by factor (above 1 zooms in, so the box shrinks) about the
 * point between the fingers, which stays where it is in the box.
 * @param {CropBox} box @param {number} factor
 * @param {{ x: number, y: number }} centre in the Photo's pixels
 * @param {Size} photo
 * @returns {CropBox}
 */
export function zoomBox(box, factor, centre, photo) {
  const largest = defaultBox(photo, box.width > box.height ? "landscape" : "portrait").width;
  const width = Math.min(Math.max(box.width / factor, largest / MAX_ZOOM), largest);
  const height = (width * box.height) / box.width;
  const across = (centre.x - box.x) / box.width;
  const down = (centre.y - box.y) / box.height;
  return keepInside({ x: centre.x - across * width, y: centre.y - down * height, width, height }, photo);
}

/** @param {CropBox} box @param {Size} photo @returns {CropBox} */
function keepInside(box, photo) {
  return {
    ...box,
    x: Math.min(Math.max(box.x, 0), photo.width - box.width),
    y: Math.min(Math.max(box.y, 0), photo.height - box.height),
  };
}

/** Width over height. @param {Orientation} orientation */
const aspectOf = (orientation) => (orientation === "portrait" ? 3 / 5 : 5 / 3);
