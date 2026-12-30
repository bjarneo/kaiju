import tailwindcss from '@tailwindcss/vite'
import { defineConfig } from 'astro/config'
import kaiju from './kaiju.js'

export default defineConfig({
  site: 'https://bjarneo.github.io',
  base: '/kaiju',
  trailingSlash: 'always',
  vite: { plugins: [tailwindcss(), kaiju()] },
})
