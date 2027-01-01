// The documents of the repository. docs/README.md has the table of the other documents, with a title and the content of each one.
const files = import.meta.glob('../../docs/*.md', { eager: true })
const names = Object.keys(files).map((path) => path.replace(/^.*\/|\.md$/g, ''))

const read = (name, title, about) => {
  if (!names.includes(name)) throw new Error(`documents.js: docs/README.md lists ${name}.md, and there is no such file`)
  const { Content, getHeadings, rawContent } = files[`../../docs/${name}.md`]
  return { name, title, about, Content, headings: getHeadings(), text: rawContent() }
}

const first = read('README', 'Documentation', 'The documentation of Kaiju')

/** Each document has its file name, title, content in one line, text, headings and component. */
export const DOCUMENTS = [first, ...[...first.text.matchAll(/^\| \[(.+?)\]\((.+?)\.md\) \| (.+?) \|$/gm)].map(([, title, name, about]) => read(name, title, about))]

const missing = names.filter((name) => !DOCUMENTS.some((doc) => doc.name === name))
if (missing.length) throw new Error(`documents.js: docs/README.md does not list ${missing.join(', ')}`)
