import { cloudflareTest } from "@cloudflare/vitest-plugin";
import { defineConfig } from "vitest/config";

export default defineConfig({
  test: {
    projects: [
      {
        // The Worker, run inside workerd with a local R2.
        plugins: [
          cloudflareTest({
            wrangler: { configPath: "./wrangler.jsonc" },
            miniflare: {
              bindings: {
                // Two Frames, so every test can check that nothing crosses
                // over. Nord comes first and keeps the old test secrets.
                FRAMES: JSON.stringify([
                  { id: "nord", name: "Oma & Opa Nord", key: "test-frame-key", password: "test-family-password" },
                  { id: "sued", name: "Oma & Opa Süd", key: "other-frame-key", password: "other-family-password" },
                ]),
              },
            },
          }),
        ],
        test: {
          name: "worker",
          include: ["test/worker/**/*.test.ts"],
          setupFiles: ["./test/worker/setup.ts"],
        },
      },
      {
        // The Upload Page's browser modules; they use no DOM APIs.
        test: { name: "page", include: ["test/page/**/*.test.ts"], environment: "node" },
      },
    ],
  },
});
