import { describe, expect, it } from "vitest";
import { hasBearer } from "../../src/auth";

const withoutHeader = () => new Request("https://frame.test/");

describe("The bearer check", () => {
  it("lets nobody in when the secret is not configured", () => {
    expect(hasBearer(withoutHeader(), undefined)).toBe(false);
    expect(hasBearer(withoutHeader(), "")).toBe(false);
    const emptyBearer = new Request("https://frame.test/", { headers: { authorization: "Bearer " } });
    expect(hasBearer(emptyBearer, "")).toBe(false);
  });
});
