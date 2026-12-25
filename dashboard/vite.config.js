import { defineConfig } from "vite";
import react from "@vitejs/plugin-react";

export default defineConfig({
  plugins: [react()],
  // Must match the GitHub repository name, or every asset 404s once deployed to
  // Pages. Served from https://<user>.github.io/ResQPack/.
  base: "/ResQPack/",
  build: {
    rollupOptions: {
      output: {
        // The libraries rarely change, so a returning browser keeps them cached across
        // dashboard updates.
        manualChunks: {
          react: ["react", "react-dom/client"],
          leaflet: ["leaflet"],
          mqtt: ["mqtt"],
        },
      },
    },
  },
});
