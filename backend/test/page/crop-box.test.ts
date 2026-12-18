import { describe, expect, it } from "vitest";
import { defaultBox, moveBox, zoomBox } from "../../public/js/crop-box.js";

describe("The default Crop box", () => {
  it("is the widest 5:3 box centred on a landscape Photo", () => {
    expect(defaultBox({ width: 4000, height: 3000 }, "landscape")).toEqual({
      x: 0,
      y: 300,
      width: 4000,
      height: 2400,
    });
  });

  it("is the tallest 3:5 box centred on a landscape Photo, for portrait", () => {
    expect(defaultBox({ width: 4000, height: 3000 }, "portrait")).toEqual({
      x: 1100,
      y: 0,
      width: 1800,
      height: 3000,
    });
  });
});

describe("Dragging a Crop box", () => {
  const photo = { width: 4000, height: 3000 };
  const portrait = { x: 1100, y: 0, width: 1800, height: 3000 };

  it("moves the box by the distance dragged", () => {
    expect(moveBox(portrait, -600, 0, photo)).toEqual({ x: 500, y: 0, width: 1800, height: 3000 });
  });

  it("stops at the Photo's edges", () => {
    expect(moveBox(portrait, 5000, 40, photo)).toEqual({ x: 2200, y: 0, width: 1800, height: 3000 });
    expect(moveBox(portrait, -5000, -40, photo)).toEqual({ x: 0, y: 0, width: 1800, height: 3000 });
  });
});

describe("Zooming a Crop box", () => {
  const photo = { width: 4000, height: 3000 };
  const landscape = { x: 0, y: 300, width: 4000, height: 2400 };

  it("keeps the point between the fingers where it is", () => {
    expect(zoomBox(landscape, 2, { x: 1000, y: 900 }, photo)).toEqual({
      x: 500,
      y: 600,
      width: 2000,
      height: 1200,
    });
  });

  it("can't zoom out past the largest box that fits the Photo", () => {
    const zoomedIn = { x: 500, y: 600, width: 2000, height: 1200 };
    expect(zoomBox(zoomedIn, 0.25, { x: 1000, y: 900 }, photo)).toEqual(landscape);
  });

  it("can't zoom in past 4×", () => {
    expect(zoomBox(landscape, 10, { x: 2000, y: 1500 }, photo)).toEqual({
      x: 1500,
      y: 1200,
      width: 1000,
      height: 600,
    });
  });
});
