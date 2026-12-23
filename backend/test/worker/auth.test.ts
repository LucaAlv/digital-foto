import { describe, expect, it } from "vitest";
import { hasBearer, hasPassword } from "../../src/auth";

const withoutHeader = () => new Request("https://frame.test/");
const withHeader = (authorization: string) => new Request("https://frame.test/", { headers: { authorization } });

describe("The bearer check", () => {
  it("lets nobody in when the secret is not configured", () => {
    expect(hasBearer(withoutHeader(), undefined)).toBe(false);
    expect(hasBearer(withoutHeader(), "")).toBe(false);
    expect(hasBearer(withHeader("Bearer "), "")).toBe(false);
  });

  it("refuses the right key when it is sent without Bearer", () => {
    expect(hasBearer(withHeader("Bearer frame-key"), "frame-key")).toBe(true);
    expect(hasBearer(withHeader("frame-key"), "frame-key")).toBe(false);
    expect(hasBearer(withHeader("Basic frame-key"), "frame-key")).toBe(false);
  });
});

describe("The family password check", () => {
  it("lets nobody in when the password is not configured", () => {
    expect(hasPassword(withoutHeader(), undefined)).toBe(false);
    expect(hasPassword(withHeader("Bearer "), "")).toBe(false);
  });

  it("takes a password with any characters, percent-encoded", () => {
    expect(hasPassword(withHeader("Bearer Gr%C3%BC%C3%9Fe%20f%C3%BCr%205%E2%82%AC"), "Grüße für 5€")).toBe(true);
    expect(hasPassword(withHeader("Bearer apfelbaum"), "apfelbaum")).toBe(true);
    expect(hasPassword(withHeader("Bearer birnbaum"), "apfelbaum")).toBe(false);
  });

  it("refuses the right password when it is sent without Bearer", () => {
    expect(hasPassword(withHeader("apfelbaum"), "apfelbaum")).toBe(false);
  });
});
