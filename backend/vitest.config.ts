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
                FRAME_KEY: "test-frame-key",
                FAMILY_PASSWORD: "test-family-password",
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
