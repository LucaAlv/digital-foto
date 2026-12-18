import { describe, expect, it } from "vitest";
import { drawStrip, stripText } from "../../public/js/strip.js";

describe("The Caption Strip's text", () => {
  it("is what the Frame writes: the sender in German, then the Caption", () => {
    expect(stripText("Luca", "Weihnachten zu Hause")).toBe("Von Luca · Weihnachten zu Hause");
    expect(stripText("Luca", "")).toBe("Von Luca");
  });

  it("leaves out what the Frame's font lacks, such as emoji", () => {
    expect(stripText("Oma Grete 🌷", "Grüße – „Äpfel“ für 3,50 € ❄️")).toBe("Von Oma Grete · Grüße – „Äpfel“ für 3,50 €");
    expect(stripText("Luca", "🎄🎄")).toBe("Von Luca");
    expect(stripText("🎄", "Weihnachten")).toBe("Weihnachten");
  });
});

// Stands in for a canvas: every character is 20 pixels wide.
function fakeContext(width: number, height: number) {
  const rects: unknown[] = [];
  const texts: { text: string; x: number }[] = [];
  const context = {
    canvas: { width, height },
    fillStyle: "",
    font: "",
    textBaseline: "",
    measureText: (text: string) => ({ width: [...text].length * 20 }),
    fillRect: (...rect: number[]) => rects.push([context.fillStyle, ...rect]),
    fillText: (text: string, x: number) => texts.push({ text, x }),
  };
  return { context: context as unknown as CanvasRenderingContext2D, rects, texts };
}

describe("Drawing the Caption Strip on a preview", () => {
  it.each([
    ["landscape", 800, 480, 424],
    ["portrait", 480, 800, 744],
  ])("covers the lowest 56 rows of a %s Crop in white, as the Frame does", (_, width, height, top) => {
    const { context, rects, texts } = fakeContext(width, height);

    drawStrip(context, "Luca", "Schnee");

    expect(rects).toEqual([["#fff", 0, top, width, 56]]);
    expect(texts).toEqual([{ text: "Von Luca · Schnee", x: 16 }]);
  });

  it("cuts a text that is too wide, never after a space", () => {
    // 448 pixels between the margins: 21 characters and the ellipsis.
    const { context, texts } = fakeContext(480, 800);

    drawStrip(context, "Luca", "Weihnachten zu Hause");
    expect(texts.at(-1)?.text).toBe("Von Luca · Weihnachte…");

    drawStrip(context, "Luca", "Schnee an Heiligabend");
    expect(texts.at(-1)?.text).toBe("Von Luca · Schnee an…");
  });
});
