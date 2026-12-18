import { defineConfig } from 'vite';

// Project site on GitHub Pages: https://micpilar.github.io/cube-solver/
export default defineConfig({
  base: '/cube-solver/',
  server: { port: 5173, strictPort: true },
  preview: { port: 4173, strictPort: true },
  worker: { format: 'es' },
  build: {
    target: 'es2022',
    sourcemap: false,
    chunkSizeWarningLimit: 1200,
  },
});
