import { describe, expect, it } from "vitest";
import { forgetPassword, loadIdentity, rememberName, rememberPassword } from "../../public/js/identity.js";

// A phone's localStorage, as far as the Upload Page uses it.
function phoneStorage() {
  const items = new Map<string, string>();
  return {
    getItem: (key: string) => items.get(key) ?? null,
    setItem: (key: string, value: string) => void items.set(key, value),
    removeItem: (key: string) => void items.delete(key),
  };
}

describe("Who is sending", () => {
  it("is unknown on a phone that hasn't been asked yet", () => {
    expect(loadIdentity(phoneStorage())).toEqual({ name: null, password: null });
  });

  it("is remembered on the phone once given", () => {
    const storage = phoneStorage();
    rememberName(storage, "  Oma Liesel ");
    expect(loadIdentity(storage).name).toBe("Oma Liesel");
  });

  it("isn't remembered when the name is blank", () => {
    const storage = phoneStorage();
    expect(rememberName(storage, "   ")).toBe(false);
    expect(loadIdentity(storage).name).toBeNull();
  });
});

describe("The family password", () => {
  it("is remembered on the phone once given", () => {
    const storage = phoneStorage();
    rememberPassword(storage, "apfelbaum");
    expect(loadIdentity(storage).password).toBe("apfelbaum");
  });

  it("is forgotten when it turns out wrong, but the name stays", () => {
    const storage = phoneStorage();
    rememberName(storage, "Luca");
    rememberPassword(storage, "old-password");
    forgetPassword(storage);
    expect(loadIdentity(storage)).toEqual({ name: "Luca", password: null });
  });
});
