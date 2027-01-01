// The Markdown of docs/ becomes pages that look like a manual page. This file changes the links and the titles for them.
const REPO = 'https://github.com/bjarneo/kaiju/blob/main/'

/** The place of a document below docs/ on the site. README.md is the first page. */
export const place = (name) => (name === 'README' ? '' : `${name}/`)

/** The address of a link in docs/. The tests of Kaiju check that each link leads to a file and a title. */
function address(link, base) {
  if (/^(https?:|#)/.test(link)) return link
  const [path, title] = link.split('#')
  if (path.startsWith('../')) return REPO + path.slice(3)
  return `${base}docs/${place(path.replace(/\.md$/, ''))}${title ? `#${title}` : ''}`
}

/** A plugin for the Markdown processor of Astro. */
export const manual = (base) => ({
  name: 'manual',
  element: [
    { filter: ['a'], visit: (node, ctx) => ctx.setProperty(node, 'href', address(node.properties.href, base)) },
    // The page shows its name in the first line, and a manual page starts with this title.
    { filter: ['h1'], visit: () => ({ type: 'element', tagName: 'h2', properties: {}, children: [{ type: 'text', value: 'Description' }] }) },
    // A name such as `font-bold-italic` stays on one line.
    { filter: ['code'], visit: (node, ctx) => /^\S{1,28}$/.test(ctx.textContent(node)) && ctx.parent(node).tagName !== 'pre' ? ctx.setProperty(node, 'className', ['name']) : undefined },
    // A long line of code scrolls, also with the keyboard.
    { filter: ['pre'], visit: (node, ctx) => ctx.setProperty(node, 'tabIndex', 0) },
  ],
})
