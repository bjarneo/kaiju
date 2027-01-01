import { satteri } from '@astrojs/markdown-satteri'
import tailwindcss from '@tailwindcss/vite'
import { defineConfig } from 'astro/config'
import { manual } from './docs.js'
import kaiju from './kaiju.js'

const base = '/kaiju'

export default defineConfig({
  site: 'https://bjarneo.github.io',
  base,
  trailingSlash: 'always',
  markdown: {
    syntaxHighlight: false,
    processor: satteri({ hastPlugins: [manual(`${base}/`)], features: { smartPunctuation: false } }),
  },
  vite: { plugins: [tailwindcss(), kaiju()] },
})
