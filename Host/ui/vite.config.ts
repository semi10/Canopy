import { svelte } from '@sveltejs/vite-plugin-svelte'
import { defineConfig } from 'vite'

// Only index.html is built into Canopy.exe; preview.html is for `npm run preview-states`.
export default defineConfig({
  plugins: [svelte()],
  build: { target: 'chrome120', modulePreload: false },
})
